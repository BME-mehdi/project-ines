#include "database.hpp"

#include <sqlite3.h>

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QStringList>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QUuid>

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace ines::storage {

namespace {

constexpr const char* kGenesisHash =
    "0000000000000000000000000000000000000000000000000000000000000000";

class Stmt {
public:
    Stmt(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt_, nullptr) != SQLITE_OK) {
            throw std::runtime_error(
                std::string("SQLite prepare failed: ") + sqlite3_errmsg(db_));
        }
    }

    ~Stmt() {
        if (stmt_) {
            sqlite3_finalize(stmt_);
        }
    }

    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;

    sqlite3_stmt* get() const noexcept { return stmt_; }

    void bind_text(int idx, const std::string& val) {
        if (sqlite3_bind_text(stmt_, idx, val.c_str(),
                              static_cast<int>(val.size()),
                              SQLITE_TRANSIENT) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    void bind_opt_text(int idx, const std::optional<std::string>& val) {
        if (val.has_value() && !val->empty()) {
            bind_text(idx, *val);
        } else if (sqlite3_bind_null(stmt_, idx) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    void bind_int(int idx, int val) {
        if (sqlite3_bind_int(stmt_, idx, val) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    void bind_bool(int idx, bool val) { bind_int(idx, val ? 1 : 0); }

    void bind_double(int idx, double val) {
        if (sqlite3_bind_double(stmt_, idx, val) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    void bind_opt_double(int idx, const std::optional<double>& val) {
        if (val.has_value()) {
            bind_double(idx, *val);
        } else if (sqlite3_bind_null(stmt_, idx) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    int step() { return sqlite3_step(stmt_); }

    void exec_done() {
        if (step() != SQLITE_DONE) {
            throw std::runtime_error(
                std::string("SQLite step failed: ") + sqlite3_errmsg(db_));
        }
    }

    std::string col_str(int col) const {
        const unsigned char* txt = sqlite3_column_text(stmt_, col);
        if (!txt) {
            return {};
        }
        const int bytes = sqlite3_column_bytes(stmt_, col);
        return std::string(reinterpret_cast<const char*>(txt),
                           static_cast<std::size_t>(bytes));
    }

    int col_int(int col) const { return sqlite3_column_int(stmt_, col); }

    long long col_int64(int col) const { return sqlite3_column_int64(stmt_, col); }

    bool col_bool(int col) const { return sqlite3_column_int(stmt_, col) != 0; }

    double col_double(int col) const { return sqlite3_column_double(stmt_, col); }

    std::optional<double> col_opt_double(int col) const {
        if (sqlite3_column_type(stmt_, col) == SQLITE_NULL) {
            return std::nullopt;
        }
        return sqlite3_column_double(stmt_, col);
    }

private:
    sqlite3* db_ = nullptr;
    sqlite3_stmt* stmt_ = nullptr;
};

void exec_sql(sqlite3* db, const char* sql) {
    char* errmsg = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        std::string msg = errmsg ? errmsg : sqlite3_errmsg(db);
        sqlite3_free(errmsg);
        throw std::runtime_error("SQLite exec failed: " + msg);
    }
}

class TxGuard {
public:
    explicit TxGuard(sqlite3* db) : db_(db) {
        if (sqlite3_get_autocommit(db_) != 0) {
            exec_sql(db_, "BEGIN IMMEDIATE;");
            owns_tx_ = true;
        }
    }

    ~TxGuard() {
        if (owns_tx_ && !committed_) {
            try {
                exec_sql(db_, "ROLLBACK;");
            } catch (...) {
            }
        }
    }

    TxGuard(const TxGuard&) = delete;
    TxGuard& operator=(const TxGuard&) = delete;

    void commit() {
        if (owns_tx_ && !committed_) {
            exec_sql(db_, "COMMIT;");
            committed_ = true;
        }
    }

private:
    sqlite3* db_ = nullptr;
    bool owns_tx_ = false;
    bool committed_ = false;
};

// --- Table-driven enum / string conversions ---

template <typename Enum, std::size_t N>
std::string lookup_str(Enum val, const std::pair<Enum, const char*> (&tbl)[N], const char* fallback) {
    for (const auto& [k, v] : tbl) {
        if (k == val) return v;
    }
    return fallback;
}

template <typename Enum, std::size_t N>
Enum lookup_enum(const std::string& s, const std::pair<Enum, const char*> (&tbl)[N], Enum fallback) {
    for (const auto& [k, v] : tbl) {
        if (s == v) return k;
    }
    return fallback;
}

constexpr std::pair<domain::Role, const char*> kRoleMap[] = {
    {domain::Role::MEDECIN, "MEDECIN"},
    {domain::Role::TECHNICIEN, "TECHNICIEN"},
    {domain::Role::ADMIN, "ADMIN"},
};
constexpr std::pair<domain::DialyseType, const char*> kDialyseMap[] = {
    {domain::DialyseType::NONE, "NONE"},
    {domain::DialyseType::HEMODIALYSIS, "HEMODIALYSIS"},
    {domain::DialyseType::PERITONEAL_WITH_DIURESIS, "PERITONEAL_WITH_DIURESIS"},
    {domain::DialyseType::PERITONEAL_WITHOUT_DIURESIS, "PERITONEAL_WITHOUT_DIURESIS"},
};
constexpr std::pair<domain::FormuleEDFG, const char*> kFormuleMap[] = {
    {domain::FormuleEDFG::CKD_EPI_2021_ADULTE, "CKD_EPI_2021_ADULTE"},
    {domain::FormuleEDFG::SCHWARTZ_2009_PEDIATRIQUE, "SCHWARTZ_2009_PEDIATRIQUE"},
};
constexpr std::pair<ai::ReactionType, const char*> kReactionMap[] = {
    {ai::ReactionType::IGE_ALLERGIC, "IGE_ALLERGIC"},
    {ai::ReactionType::NON_ALLERGIC_CHEMOTOXIC, "NON_ALLERGIC_CHEMOTOXIC"},
    {ai::ReactionType::UNKNOWN, "UNKNOWN"},
};
constexpr std::pair<domain::TypeExamen, const char*> kTypeExMap[] = {
    {domain::TypeExamen::CTP, "CTP"},
    {domain::TypeExamen::TSA_CTA, "TSA_CTA"},
    {domain::TypeExamen::CTA_ART, "CTA_ART"},
    {domain::TypeExamen::CTA_VEN, "CTA_VEN"},
    {domain::TypeExamen::BRAIN_CT, "BRAIN_CT"},
    {domain::TypeExamen::BRAIN_DEATH, "BRAIN_DEATH"},
    {domain::TypeExamen::AUTRE_CT, "AUTRE_CT"},
};
constexpr std::pair<domain::StatutExamen, const char*> kStatutMap[] = {
    {domain::StatutExamen::BROUILLON, "BROUILLON"},
    {domain::StatutExamen::A_VERIFIER, "A_VERIFIER"},
    {domain::StatutExamen::BLOQUE, "BLOQUE"},
    {domain::StatutExamen::A_VALIDER, "A_VALIDER"},
    {domain::StatutExamen::VALIDE, "VALIDE"},
    {domain::StatutExamen::INJECTE, "INJECTE"},
    {domain::StatutExamen::ARCHIVE, "ARCHIVE"},
    {domain::StatutExamen::ANNULE, "ANNULE"},
};
constexpr std::pair<domain::NiveauAlerte, const char*> kNiveauMap[] = {
    {domain::NiveauAlerte::INFORMATION, "INFORMATION"},
    {domain::NiveauAlerte::AVERTISSEMENT, "AVERTISSEMENT"},
    {domain::NiveauAlerte::BLOQUANTE, "BLOQUANTE"},
};
constexpr std::pair<domain::OverridablePolicy, const char*> kOverridableMap[] = {
    {domain::OverridablePolicy::NO, "NO"},
    {domain::OverridablePolicy::ACKNOWLEDGE, "ACKNOWLEDGE"},
    {domain::OverridablePolicy::VITAL_EMERGENCY_ONLY, "VITAL_EMERGENCY_ONLY"},
    {domain::OverridablePolicy::NA, "NA"},
};
constexpr std::pair<domain::VoieAdministration, const char*> kVoieMap[] = {
    {domain::VoieAdministration::INTRAVEINEUSE, "INTRAVEINEUSE"},
    {domain::VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE, "INTRA_ARTERIELLE_2E_PASSAGE"},
    {domain::VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE, "INTRA_ARTERIELLE_1ER_PASSAGE"},
};
constexpr std::pair<ai::InjectionDiagnosis, const char*> kTwinDiagMap[] = {
    {ai::InjectionDiagnosis::NOMINAL_INJECTION, "NOMINAL_INJECTION"},
    {ai::InjectionDiagnosis::EXTRAVASATION_SUSPECTED, "EXTRAVASATION_SUSPECTED"},
    {ai::InjectionDiagnosis::PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION, "PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION"},
    {ai::InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS, "LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS"},
    {ai::InjectionDiagnosis::SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH, "SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH"},
};

domain::Role parse_role(const std::string& s) { return lookup_enum(s, kRoleMap, domain::Role::MEDECIN); }
std::string to_str(domain::Sexe s) { return (s == domain::Sexe::FEMININ) ? "F" : "M"; }
domain::Sexe parse_sexe(const std::string& s) { return (s == "F" || s == "FEMININ") ? domain::Sexe::FEMININ : domain::Sexe::MASCULIN; }
std::string to_str(domain::DialyseType d) { return lookup_str(d, kDialyseMap, "NONE"); }
domain::DialyseType parse_dialyse(const std::string& s) { return lookup_enum(s, kDialyseMap, domain::DialyseType::NONE); }
std::string to_str(domain::FormuleEDFG f) { return lookup_str(f, kFormuleMap, "CKD_EPI_2021_ADULTE"); }
domain::FormuleEDFG parse_formule(const std::string& s) { return lookup_enum(s, kFormuleMap, domain::FormuleEDFG::CKD_EPI_2021_ADULTE); }
std::string to_str(ai::ReactionType r) { return lookup_str(r, kReactionMap, "IGE_ALLERGIC"); }
ai::ReactionType parse_reaction_type(const std::string& s) { return lookup_enum(s, kReactionMap, ai::ReactionType::IGE_ALLERGIC); }
domain::TypeExamen parse_type_examen(const std::string& s) { return lookup_enum(s, kTypeExMap, domain::TypeExamen::CTP); }
domain::StatutExamen parse_statut_examen(const std::string& s) { return lookup_enum(s, kStatutMap, domain::StatutExamen::BROUILLON); }
domain::NiveauAlerte parse_niveau_alerte(const std::string& s) { return lookup_enum(s, kNiveauMap, domain::NiveauAlerte::INFORMATION); }
std::string to_str(domain::OverridablePolicy p) { return lookup_str(p, kOverridableMap, "NA"); }
domain::OverridablePolicy parse_overridable(const std::string& s) { return lookup_enum(s, kOverridableMap, domain::OverridablePolicy::NA); }
domain::VoieAdministration parse_voie(const std::string& s) { return lookup_enum(s, kVoieMap, domain::VoieAdministration::INTRAVEINEUSE); }
std::string to_str(ai::InjectionDiagnosis d) { return lookup_str(d, kTwinDiagMap, "NOMINAL_INJECTION"); }
ai::InjectionDiagnosis parse_twin_diagnosis(const std::string& s) { return lookup_enum(s, kTwinDiagMap, ai::InjectionDiagnosis::NOMINAL_INJECTION); }

// --- JSON helpers ---

QString qstr(const std::string& s) { return QString::fromStdString(s); }

std::string stdstr(const QJsonValue& v) { return v.toString().toStdString(); }

QJsonArray string_vec_to_json(const std::vector<std::string>& vec) {
    QJsonArray arr;
    for (const auto& item : vec) {
        arr.append(qstr(item));
    }
    return arr;
}

std::vector<std::string> json_to_string_vec(const QJsonArray& arr) {
    std::vector<std::string> vec;
    vec.reserve(static_cast<std::size_t>(arr.size()));
    for (const auto& val : arr) {
        vec.push_back(val.toString().toStdString());
    }
    return vec;
}

std::string string_vec_to_text(const std::vector<std::string>& vec) {
    return QJsonDocument(string_vec_to_json(vec))
        .toJson(QJsonDocument::Compact)
        .toStdString();
}

std::vector<std::string> text_to_string_vec(const std::string& json) {
    if (json.empty()) return {};
    const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    if (!doc.isArray()) return {};
    return json_to_string_vec(doc.array());
}

void set_opt_double(QJsonObject& obj, const char* key, const std::optional<double>& val) {
    if (val.has_value()) {
        obj.insert(key, *val);
    }
}

std::optional<double> get_opt_double(const QJsonObject& obj, const char* key) {
    if (!obj.contains(key) || obj.value(key).isNull()) {
        return std::nullopt;
    }
    return obj.value(key).toDouble();
}

QJsonObject patient_to_json(const domain::Patient& p) {
    QJsonObject br;
    br.insert("id", qstr(p.dossier.bilan_renal.id));
    br.insert("date_dosage_iso", qstr(p.dossier.bilan_renal.date_dosage_iso));
    br.insert("age_jours", p.dossier.bilan_renal.age_jours);
    set_opt_double(br, "creatinine_umol_l", p.dossier.bilan_renal.creatinine_umol_l);
    set_opt_double(br, "edfg_relatif", p.dossier.bilan_renal.edfg_relatif);
    set_opt_double(br, "edfg_absolu", p.dossier.bilan_renal.edfg_absolu);
    br.insert("formule", qstr(to_str(p.dossier.bilan_renal.formule)));
    br.insert("contexte_aigu_ou_hospitalise", p.dossier.bilan_renal.contexte_aigu_ou_hospitalise);

    QJsonObject al;
    al.insert("id", qstr(p.dossier.allergie.id));
    al.insert("hypersensibilite_iode_documentee", p.dossier.allergie.hypersensibilite_iode_documentee);
    al.insert("culprit_product_id", qstr(p.dossier.allergie.culprit_product_id));
    al.insert("culprit_molecule", qstr(p.dossier.allergie.culprit_molecule));
    al.insert("grade_ring_messmer", p.dossier.allergie.grade_ring_messmer);
    al.insert("reaction_type", qstr(to_str(p.dossier.allergie.reaction_type)));
    al.insert("reaction_description", qstr(p.dossier.allergie.reaction_description));
    al.insert("skin_negative_ids", string_vec_to_json(p.dossier.allergie.skin_negative_ids));
    al.insert("skin_positive_ids", string_vec_to_json(p.dossier.allergie.skin_positive_ids));
    al.insert("allergie_fruits_de_mer_ou_iode", p.dossier.allergie.allergie_fruits_de_mer_ou_iode);

    QJsonObject dos;
    dos.insert("id", qstr(p.dossier.id));
    dos.insert("consentement_patient_ou_tuteur", p.dossier.consentement_patient_ou_tuteur);
    dos.insert("justification_soin_urgent", qstr(p.dossier.justification_soin_urgent));
    dos.insert("hypertension", p.dossier.hypertension);
    dos.insert("diabete", p.dossier.diabete);
    dos.insert("myelome", p.dossier.myelome);
    dos.insert("pathologie_renale_connue", p.dossier.pathologie_renale_connue);
    dos.insert("insuffisance_renale_aigue", p.dossier.insuffisance_renale_aigue);
    dos.insert("hypovolemie_ou_deshydratation", p.dossier.hypovolemie_ou_deshydratation);
    dos.insert("insuffisance_cardiaque", p.dossier.insuffisance_cardiaque);
    dos.insert("risque_surcharge_hydrosodee", p.dossier.risque_surcharge_hydrosodee);
    dos.insert("insuffisance_hepatique", p.dossier.insuffisance_hepatique);
    dos.insert("dialyse", qstr(to_str(p.dossier.dialyse)));
    dos.insert("metformine", p.dossier.metformine);
    dos.insert("ains", p.dossier.ains);
    dos.insert("iec_ara2", p.dossier.iec_ara2);
    dos.insert("diuretiques", p.dossier.diuretiques);
    set_opt_double(dos, "heures_depuis_derniere_injection_iodee",
                   p.dossier.heures_depuis_derniere_injection_iodee);
    dos.insert("reanimation", p.dossier.reanimation);
    dos.insert("grossesse", p.dossier.grossesse);
    QJsonArray hist;
    for (const auto& m : p.dossier.historique_creatinine) {
        hist.append(QJsonObject{{"date_heure_iso", qstr(m.date_heure_iso)},
                                {"creatinine_umol_l", m.creatinine_umol_l}});
    }
    dos.insert("historique_creatinine", hist);
    QJsonArray prev;
    for (const auto& inj : p.dossier.injections_72h) {
        prev.append(QJsonObject{{"libelle", qstr(inj.libelle)},
                                {"heures_avant", inj.heures_avant},
                                {"volume_ml", inj.volume_ml},
                                {"concentration_mg_i_ml", inj.concentration_mg_i_ml},
                                {"meme_seance", inj.meme_seance}});
    }
    dos.insert("injections_72h", prev);
    dos.insert("bilan_renal", br);
    dos.insert("allergie", al);

    QJsonObject obj;
    obj.insert("id", qstr(p.id));
    obj.insert("identifiant_patient", qstr(p.identifiant_patient));
    obj.insert("nom_complet", qstr(p.nom_complet));
    obj.insert("age_ans", p.age_ans);
    obj.insert("sexe", qstr(to_str(p.sexe)));
    obj.insert("poids_kg", p.poids_kg);
    set_opt_double(obj, "taille_cm", p.taille_cm);
    obj.insert("dossier", dos);
    return obj;
}

domain::Patient json_to_patient(const QJsonObject& obj) {
    domain::Patient p;
    p.id = stdstr(obj.value("id"));
    p.identifiant_patient = stdstr(obj.value("identifiant_patient"));
    p.nom_complet = stdstr(obj.value("nom_complet"));
    p.age_ans = obj.value("age_ans").toInt(58);
    p.sexe = parse_sexe(stdstr(obj.value("sexe")));
    p.poids_kg = obj.value("poids_kg").toDouble(72.0);
    p.taille_cm = get_opt_double(obj, "taille_cm");

    const QJsonObject dos = obj.value("dossier").toObject();
    p.dossier.id = stdstr(dos.value("id"));
    p.dossier.consentement_patient_ou_tuteur = dos.value("consentement_patient_ou_tuteur").toBool();
    p.dossier.justification_soin_urgent = stdstr(dos.value("justification_soin_urgent"));
    p.dossier.hypertension = dos.value("hypertension").toBool();
    p.dossier.diabete = dos.value("diabete").toBool();
    p.dossier.myelome = dos.value("myelome").toBool();
    p.dossier.pathologie_renale_connue = dos.value("pathologie_renale_connue").toBool();
    p.dossier.insuffisance_renale_aigue = dos.value("insuffisance_renale_aigue").toBool();
    p.dossier.hypovolemie_ou_deshydratation = dos.value("hypovolemie_ou_deshydratation").toBool();
    p.dossier.insuffisance_cardiaque = dos.value("insuffisance_cardiaque").toBool();
    p.dossier.risque_surcharge_hydrosodee = dos.value("risque_surcharge_hydrosodee").toBool();
    p.dossier.insuffisance_hepatique = dos.value("insuffisance_hepatique").toBool();
    p.dossier.dialyse = parse_dialyse(stdstr(dos.value("dialyse")));
    p.dossier.metformine = dos.value("metformine").toBool();
    p.dossier.ains = dos.value("ains").toBool();
    p.dossier.iec_ara2 = dos.value("iec_ara2").toBool();
    p.dossier.diuretiques = dos.value("diuretiques").toBool();
    p.dossier.heures_depuis_derniere_injection_iodee =
        get_opt_double(dos, "heures_depuis_derniere_injection_iodee");
    p.dossier.reanimation = dos.value("reanimation").toBool();
    p.dossier.grossesse = dos.value("grossesse").toBool();
    for (const auto& v : dos.value("historique_creatinine").toArray()) {
        const QJsonObject o = v.toObject();
        p.dossier.historique_creatinine.push_back(
            {stdstr(o.value("date_heure_iso")), o.value("creatinine_umol_l").toDouble()});
    }
    for (const auto& v : dos.value("injections_72h").toArray()) {
        const QJsonObject o = v.toObject();
        p.dossier.injections_72h.push_back({stdstr(o.value("libelle")), o.value("heures_avant").toDouble(),
                                            o.value("volume_ml").toDouble(),
                                            o.value("concentration_mg_i_ml").toDouble(350.0),
                                            o.value("meme_seance").toBool()});
    }

    const QJsonObject br = dos.value("bilan_renal").toObject();
    p.dossier.bilan_renal.id = stdstr(br.value("id"));
    p.dossier.bilan_renal.date_dosage_iso = stdstr(br.value("date_dosage_iso"));
    p.dossier.bilan_renal.age_jours = br.value("age_jours").toInt(0);
    p.dossier.bilan_renal.creatinine_umol_l = get_opt_double(br, "creatinine_umol_l");
    p.dossier.bilan_renal.edfg_relatif = get_opt_double(br, "edfg_relatif");
    p.dossier.bilan_renal.edfg_absolu = get_opt_double(br, "edfg_absolu");
    p.dossier.bilan_renal.formule = parse_formule(stdstr(br.value("formule")));
    p.dossier.bilan_renal.contexte_aigu_ou_hospitalise =
        br.value("contexte_aigu_ou_hospitalise").toBool();

    const QJsonObject al = dos.value("allergie").toObject();
    p.dossier.allergie.id = stdstr(al.value("id"));
    p.dossier.allergie.hypersensibilite_iode_documentee =
        al.value("hypersensibilite_iode_documentee").toBool();
    p.dossier.allergie.culprit_product_id = stdstr(al.value("culprit_product_id"));
    p.dossier.allergie.culprit_molecule = stdstr(al.value("culprit_molecule"));
    p.dossier.allergie.grade_ring_messmer = al.value("grade_ring_messmer").toInt(1);
    p.dossier.allergie.reaction_type = parse_reaction_type(stdstr(al.value("reaction_type")));
    p.dossier.allergie.reaction_description = stdstr(al.value("reaction_description"));
    p.dossier.allergie.skin_negative_ids =
        json_to_string_vec(al.value("skin_negative_ids").toArray());
    p.dossier.allergie.skin_positive_ids =
        json_to_string_vec(al.value("skin_positive_ids").toArray());
    p.dossier.allergie.allergie_fruits_de_mer_ou_iode = al.value("allergie_fruits_de_mer_ou_iode").toBool();
    return p;
}

QJsonObject product_to_json(const domain::ProduitContraste& prod) {
    QJsonObject lot;
    lot.insert("id", qstr(prod.lot.id));
    lot.insert("numero_lot", qstr(prod.lot.numero_lot));
    lot.insert("date_peremption_iso", qstr(prod.lot.date_peremption_iso));
    lot.insert("en_stock", prod.lot.en_stock);

    QJsonObject obj;
    obj.insert("id", qstr(prod.id));
    obj.insert("nom", qstr(prod.nom));
    obj.insert("molecule", qstr(prod.molecule));
    obj.insert("epitope_group", qstr(prod.epitope_group));
    obj.insert("concentration_mg_i_ml", prod.concentration_mg_i_ml);
    obj.insert("osmolalite_mosm_kg", prod.osmolalite_mosm_kg);
    obj.insert("osmolalite_classe", qstr(prod.osmolalite_classe));
    obj.insert("volume_flacon_ml", prod.volume_flacon_ml);
    obj.insert("code_pct", qstr(prod.code_pct));
    obj.insert("en_stock_tunisie", prod.en_stock_tunisie);
    obj.insert("lot", lot);
    return obj;
}

domain::ProduitContraste json_to_product(const QJsonObject& obj) {
    domain::ProduitContraste prod;
    prod.id = stdstr(obj.value("id"));
    prod.nom = stdstr(obj.value("nom"));
    prod.molecule = stdstr(obj.value("molecule"));
    prod.epitope_group = stdstr(obj.value("epitope_group"));
    prod.concentration_mg_i_ml = obj.value("concentration_mg_i_ml").toDouble(350.0);
    prod.osmolalite_mosm_kg = obj.value("osmolalite_mosm_kg").toDouble(780.0);
    prod.osmolalite_classe = stdstr(obj.value("osmolalite_classe"));
    prod.volume_flacon_ml = obj.value("volume_flacon_ml").toInt(50);
    prod.code_pct = stdstr(obj.value("code_pct"));
    prod.en_stock_tunisie = obj.value("en_stock_tunisie").toBool(true);

    const QJsonObject lot = obj.value("lot").toObject();
    prod.lot.id = stdstr(lot.value("id"));
    prod.lot.numero_lot = stdstr(lot.value("numero_lot"));
    prod.lot.date_peremption_iso = stdstr(lot.value("date_peremption_iso"));
    prod.lot.en_stock = lot.value("en_stock").toBool(true);
    return prod;
}

QJsonObject protocole_to_json(const domain::Protocole& pr) {
    QJsonObject obj;
    obj.insert("id", qstr(pr.id));
    obj.insert("type_examen", qstr(domain::to_string(pr.type_examen)));
    obj.insert("nom", qstr(pr.nom));
    obj.insert("source_reference", qstr(pr.source_reference));
    obj.insert("voie", qstr(domain::to_string(pr.voie)));
    obj.insert("volume_ml", pr.volume_ml);
    obj.insert("volume_min_ml", pr.volume_min_ml);
    obj.insert("volume_max_ml", pr.volume_max_ml);
    obj.insert("debit_ml_s", pr.debit_ml_s);
    obj.insert("debit_min_ml_s", pr.debit_min_ml_s);
    obj.insert("debit_max_ml_s", pr.debit_max_ml_s);
    obj.insert("concentration_min_mg_i_ml", pr.concentration_min_mg_i_ml);
    obj.insert("calibre_g", pr.calibre_g);
    obj.insert("calibre_recommande_g", pr.calibre_recommande_g);
    obj.insert("relais_saline_ml", pr.relais_saline_ml);
    obj.insert("duree_acquisition_s", pr.duree_acquisition_s);
    obj.insert("injecteur_automatique", pr.injecteur_automatique);
    set_opt_double(obj, "pam_mmhg", pr.pam_mmhg);
    set_opt_double(obj, "diurese_ml_h", pr.diurese_ml_h);
    set_opt_double(obj, "pvc_mmhg", pr.pvc_mmhg);
    set_opt_double(obj, "heures_depuis_diag_me", pr.heures_depuis_diag_me);
    return obj;
}

domain::Protocole json_to_protocole(const QJsonObject& obj) {
    domain::Protocole pr;
    pr.id = stdstr(obj.value("id"));
    pr.type_examen = parse_type_examen(stdstr(obj.value("type_examen")));
    pr.nom = stdstr(obj.value("nom"));
    pr.source_reference = stdstr(obj.value("source_reference"));
    pr.voie = parse_voie(stdstr(obj.value("voie")));
    pr.volume_ml = obj.value("volume_ml").toDouble(50.0);
    pr.volume_min_ml = obj.value("volume_min_ml").toDouble(35.0);
    pr.volume_max_ml = obj.value("volume_max_ml").toDouble(50.0);
    pr.debit_ml_s = obj.value("debit_ml_s").toDouble(5.0);
    pr.debit_min_ml_s = obj.value("debit_min_ml_s").toDouble(5.0);
    pr.debit_max_ml_s = obj.value("debit_max_ml_s").toDouble(10.0);
    pr.concentration_min_mg_i_ml = obj.value("concentration_min_mg_i_ml").toDouble(350.0);
    pr.calibre_g = obj.value("calibre_g").toInt(16);
    pr.calibre_recommande_g = obj.value("calibre_recommande_g").toInt(16);
    pr.relais_saline_ml = obj.value("relais_saline_ml").toDouble(40.0);
    pr.duree_acquisition_s = obj.value("duree_acquisition_s").toDouble(40.0);
    pr.injecteur_automatique = obj.value("injecteur_automatique").toBool(true);
    pr.pam_mmhg = get_opt_double(obj, "pam_mmhg");
    pr.diurese_ml_h = get_opt_double(obj, "diurese_ml_h");
    pr.pvc_mmhg = get_opt_double(obj, "pvc_mmhg");
    pr.heures_depuis_diag_me = get_opt_double(obj, "heures_depuis_diag_me");
    return pr;
}

QJsonArray tac_samples_to_json(const std::vector<ai::TacSample>& samples) {
    QJsonArray arr;
    for (const auto& s : samples) {
        QJsonObject pt;
        pt.insert("time_s", s.time_s);
        pt.insert("hu", s.hu);
        arr.append(pt);
    }
    return arr;
}

std::vector<ai::TacSample> json_to_tac_samples(const QJsonArray& arr) {
    std::vector<ai::TacSample> out;
    out.reserve(static_cast<std::size_t>(arr.size()));
    for (const auto& v : arr) {
        const auto pt = v.toObject();
        out.push_back({pt.value("time_s").toDouble(), pt.value("hu").toDouble()});
    }
    return out;
}

QJsonArray double_vec_to_json(const std::vector<double>& vec) {
    QJsonArray arr;
    for (double d : vec) {
        arr.append(d);
    }
    return arr;
}

std::vector<double> json_to_double_vec(const QJsonArray& arr) {
    std::vector<double> out;
    out.reserve(static_cast<std::size_t>(arr.size()));
    for (const auto& v : arr) {
        out.push_back(v.toDouble());
    }
    return out;
}

QJsonObject twin_report_to_json(const ai::TwinSurveillanceReport& rep) {
    QJsonObject exp;
    exp.insert("estimated_co_l_min", rep.expected.estimated_co_l_min);
    exp.insert("estimated_blood_volume_l", rep.expected.estimated_blood_volume_l);
    exp.insert("iodine_delivery_rate_g_s", rep.expected.iodine_delivery_rate_g_s);
    exp.insert("total_iodine_g", rep.expected.total_iodine_g);
    exp.insert("expected_bat_s", rep.expected.expected_bat_s);
    exp.insert("expected_ttp_s", rep.expected.expected_ttp_s);
    exp.insert("expected_fwhm_s", rep.expected.expected_fwhm_s);
    exp.insert("expected_delta_hu_peak", rep.expected.expected_delta_hu_peak);
    exp.insert("expected_auc_hu_s", rep.expected.expected_auc_hu_s);
    exp.insert("times_s", double_vec_to_json(rep.expected.times_s));
    exp.insert("expected_hu", double_vec_to_json(rep.expected.expected_hu));

    QJsonObject obj;
    obj.insert("diagnosis", qstr(to_str(rep.diagnosis)));
    obj.insert("severity", qstr(rep.severity));
    obj.insert("confidence", rep.confidence);
    obj.insert("expected", exp);
    set_opt_double(obj, "observed_bat_s", rep.observed_bat_s);
    obj.insert("observed_ttp_s", rep.observed_ttp_s);
    obj.insert("observed_fwhm_s", rep.observed_fwhm_s);
    obj.insert("observed_delta_hu_peak", rep.observed_delta_hu_peak);
    obj.insert("observed_auc_hu_s", rep.observed_auc_hu_s);
    obj.insert("peak_ratio", rep.peak_ratio);
    obj.insert("auc_ratio", rep.auc_ratio);
    obj.insert("bat_delay_s", rep.bat_delay_s);
    obj.insert("fwhm_ratio", rep.fwhm_ratio);
    obj.insert("rmse_hu", rep.rmse_hu);
    obj.insert("truncated_at_end", rep.truncated_at_end);
    obj.insert("recommended_actions", string_vec_to_json(rep.recommended_actions));
    return obj;
}

ai::TwinSurveillanceReport json_to_twin_report(const QJsonObject& obj) {
    ai::TwinSurveillanceReport rep{};
    rep.diagnosis = parse_twin_diagnosis(stdstr(obj.value("diagnosis")));
    rep.severity = stdstr(obj.value("severity"));
    rep.confidence = obj.value("confidence").toDouble();

    const QJsonObject exp = obj.value("expected").toObject();
    rep.expected.estimated_co_l_min = exp.value("estimated_co_l_min").toDouble();
    rep.expected.estimated_blood_volume_l = exp.value("estimated_blood_volume_l").toDouble();
    rep.expected.iodine_delivery_rate_g_s = exp.value("iodine_delivery_rate_g_s").toDouble();
    rep.expected.total_iodine_g = exp.value("total_iodine_g").toDouble();
    rep.expected.expected_bat_s = exp.value("expected_bat_s").toDouble();
    rep.expected.expected_ttp_s = exp.value("expected_ttp_s").toDouble();
    rep.expected.expected_fwhm_s = exp.value("expected_fwhm_s").toDouble();
    rep.expected.expected_delta_hu_peak = exp.value("expected_delta_hu_peak").toDouble();
    rep.expected.expected_auc_hu_s = exp.value("expected_auc_hu_s").toDouble();
    rep.expected.times_s = json_to_double_vec(exp.value("times_s").toArray());
    rep.expected.expected_hu = json_to_double_vec(exp.value("expected_hu").toArray());

    rep.observed_bat_s = get_opt_double(obj, "observed_bat_s");
    rep.observed_ttp_s = obj.value("observed_ttp_s").toDouble();
    rep.observed_fwhm_s = obj.value("observed_fwhm_s").toDouble();
    rep.observed_delta_hu_peak = obj.value("observed_delta_hu_peak").toDouble();
    rep.observed_auc_hu_s = obj.value("observed_auc_hu_s").toDouble();
    rep.peak_ratio = obj.value("peak_ratio").toDouble();
    rep.auc_ratio = obj.value("auc_ratio").toDouble();
    rep.bat_delay_s = obj.value("bat_delay_s").toDouble();
    rep.fwhm_ratio = obj.value("fwhm_ratio").toDouble();
    rep.rmse_hu = obj.value("rmse_hu").toDouble();
    rep.truncated_at_end = obj.value("truncated_at_end").toBool();
    rep.recommended_actions =
        json_to_string_vec(obj.value("recommended_actions").toArray());
    return rep;
}

QJsonObject injection_to_json(const domain::Injection& inj) {
    QJsonObject tel;
    set_opt_double(tel, "achieved_flow_ml_s", inj.injector_telemetry.achieved_flow_ml_s);
    set_opt_double(tel, "peak_pressure_psi", inj.injector_telemetry.peak_pressure_psi);
    tel.insert("pressure_limit_triggered", inj.injector_telemetry.pressure_limit_triggered);

    QJsonObject obj;
    obj.insert("id", qstr(inj.id));
    obj.insert("heure_debut_iso", qstr(inj.heure_debut_iso));
    obj.insert("volume_reel_ml", inj.volume_reel_ml);
    obj.insert("debit_reel_ml_s", inj.debit_reel_ml_s);
    obj.insert("relais_saline_reel_ml", inj.relais_saline_reel_ml);
    obj.insert("calibre_reel_g", inj.calibre_reel_g);
    obj.insert("hydratation_ml_kg", inj.hydratation_ml_kg);
    obj.insert("produit_id", qstr(inj.produit_id));
    obj.insert("numero_lot", qstr(inj.numero_lot));
    obj.insert("surveillance_30min_effectuee", inj.surveillance_30min_effectuee);
    obj.insert("incident_survenu", inj.incident_survenu);
    obj.insert("grade_ring_messmer_incident", inj.grade_ring_messmer_incident);
    obj.insert("incidents_description", qstr(inj.incidents_description));
    obj.insert("tac_samples", tac_samples_to_json(inj.tac_samples));
    obj.insert("injector_telemetry", tel);
    if (inj.twin_report.has_value()) {
        obj.insert("twin_report", twin_report_to_json(*inj.twin_report));
    }
    return obj;
}

domain::Injection json_to_injection(const QJsonObject& obj) {
    domain::Injection inj;
    inj.id = stdstr(obj.value("id"));
    inj.heure_debut_iso = stdstr(obj.value("heure_debut_iso"));
    inj.volume_reel_ml = obj.value("volume_reel_ml").toDouble();
    inj.debit_reel_ml_s = obj.value("debit_reel_ml_s").toDouble();
    inj.relais_saline_reel_ml = obj.value("relais_saline_reel_ml").toDouble();
    inj.calibre_reel_g = obj.value("calibre_reel_g").toInt(16);
    inj.hydratation_ml_kg = obj.value("hydratation_ml_kg").toDouble();
    inj.produit_id = stdstr(obj.value("produit_id"));
    inj.numero_lot = stdstr(obj.value("numero_lot"));
    inj.surveillance_30min_effectuee = obj.value("surveillance_30min_effectuee").toBool();
    inj.incident_survenu = obj.value("incident_survenu").toBool();
    inj.grade_ring_messmer_incident = obj.value("grade_ring_messmer_incident").toInt(0);
    inj.incidents_description = stdstr(obj.value("incidents_description"));
    inj.tac_samples = json_to_tac_samples(obj.value("tac_samples").toArray());

    const QJsonObject tel = obj.value("injector_telemetry").toObject();
    inj.injector_telemetry.achieved_flow_ml_s = get_opt_double(tel, "achieved_flow_ml_s");
    inj.injector_telemetry.peak_pressure_psi = get_opt_double(tel, "peak_pressure_psi");
    inj.injector_telemetry.pressure_limit_triggered =
        tel.value("pressure_limit_triggered").toBool();

    if (obj.contains("twin_report") && obj.value("twin_report").isObject()) {
        inj.twin_report = json_to_twin_report(obj.value("twin_report").toObject());
    }
    return inj;
}

std::string serialize_examen_snapshot(const domain::Examen& ex) {
    QJsonObject obj;
    obj.insert("id", qstr(ex.id));
    obj.insert("date_prevue_iso", qstr(ex.date_prevue_iso));
    obj.insert("type", qstr(domain::to_string(ex.type)));
    obj.insert("statut", qstr(domain::to_string(ex.statut)));
    obj.insert("urgence_vitale", ex.urgence_vitale);
    obj.insert("medecin_prescripteur_id", qstr(ex.medecin_prescripteur_id));
    obj.insert("medecin_prescripteur_nom", qstr(ex.medecin_prescripteur_nom));
    obj.insert("date_signature_iso", qstr(ex.date_signature_iso));
    obj.insert("workflow_step", qstr(ex.workflow_step));
    obj.insert("signature_sha256", qstr(ex.signature_sha256));
    obj.insert("patient", patient_to_json(ex.patient));
    if (ex.produit.has_value()) {
        obj.insert("produit", product_to_json(*ex.produit));
    }
    obj.insert("protocole", protocole_to_json(ex.protocole));

    QJsonArray evals;
    for (const auto& ev : ex.evaluations) {
        QJsonObject e;
        e.insert("id", qstr(ev.id));
        e.insert("regle_code", qstr(ev.regle_code));
        e.insert("domaine", qstr(ev.domaine));
        e.insert("niveau", qstr(domain::to_string(ev.niveau)));
        e.insert("overridable", qstr(to_str(ev.overridable)));
        e.insert("cds_indicator", qstr(ev.cds_indicator));
        e.insert("source", qstr(ev.source));
        e.insert("message_fr", qstr(ev.message_fr));
        e.insert("source_key", qstr(ev.source_key));
        e.insert("version", qstr(ev.version));
        e.insert("acquittee", ev.acquittee);
        e.insert("motif_acquittement", qstr(ev.motif_acquittement));
        e.insert("derogation", ev.derogation);
        e.insert("acteur_acquittement_id", qstr(ev.acteur_acquittement_id));
        e.insert("date_acquittement_iso", qstr(ev.date_acquittement_iso));
        evals.append(e);
    }
    obj.insert("evaluations", evals);

    if (ex.injection.has_value()) {
        obj.insert("injection", injection_to_json(*ex.injection));
    }
    QJsonObject suivi;
    suivi.insert("programme", ex.suivi.programme);
    suivi.insert("echeance_iso", qstr(ex.suivi.echeance_iso));
    set_opt_double(suivi, "creatinine_controle_umol_l", ex.suivi.creatinine_controle_umol_l);
    suivi.insert("heures_apres_injection", ex.suivi.heures_apres_injection);
    suivi.insert("date_controle_iso", qstr(ex.suivi.date_controle_iso));
    obj.insert("suivi", suivi);
    obj.insert("conseil_bas_kv_accepte", ex.conseil_bas_kv_accepte);

    return QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString();
}

std::optional<domain::Examen> deserialize_examen_snapshot(const std::string& json_str) {
    const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(json_str));
    if (!doc.isObject()) {
        return std::nullopt;
    }
    const QJsonObject obj = doc.object();
    domain::Examen ex;
    ex.id = stdstr(obj.value("id"));
    ex.date_prevue_iso = stdstr(obj.value("date_prevue_iso"));
    ex.type = parse_type_examen(stdstr(obj.value("type")));
    ex.statut = parse_statut_examen(stdstr(obj.value("statut")));
    ex.urgence_vitale = obj.value("urgence_vitale").toBool();
    ex.medecin_prescripteur_id = stdstr(obj.value("medecin_prescripteur_id"));
    ex.medecin_prescripteur_nom = stdstr(obj.value("medecin_prescripteur_nom"));
    ex.date_signature_iso = stdstr(obj.value("date_signature_iso"));
    ex.workflow_step = stdstr(obj.value("workflow_step"));
    if (ex.workflow_step.empty()) ex.workflow_step = "VERIFICATION";
    ex.signature_sha256 = stdstr(obj.value("signature_sha256"));
    ex.patient = json_to_patient(obj.value("patient").toObject());

    if (obj.contains("produit") && obj.value("produit").isObject()) {
        ex.produit = json_to_product(obj.value("produit").toObject());
    }
    ex.protocole = json_to_protocole(obj.value("protocole").toObject());

    const QJsonArray evals = obj.value("evaluations").toArray();
    ex.evaluations.reserve(static_cast<std::size_t>(evals.size()));
    for (const auto& item : evals) {
        const QJsonObject e = item.toObject();
        domain::EvaluationRegle ev;
        ev.id = stdstr(e.value("id"));
        ev.regle_code = stdstr(e.value("regle_code"));
        ev.domaine = stdstr(e.value("domaine"));
        ev.niveau = parse_niveau_alerte(stdstr(e.value("niveau")));
        ev.overridable = parse_overridable(stdstr(e.value("overridable")));
        ev.cds_indicator = stdstr(e.value("cds_indicator"));
        ev.source = stdstr(e.value("source"));
        ev.message_fr = stdstr(e.value("message_fr"));
        ev.source_key = stdstr(e.value("source_key"));
        ev.version = stdstr(e.value("version"));
        ev.acquittee = e.value("acquittee").toBool();
        ev.motif_acquittement = stdstr(e.value("motif_acquittement"));
        ev.derogation = e.value("derogation").toBool();
        ev.acteur_acquittement_id = stdstr(e.value("acteur_acquittement_id"));
        ev.date_acquittement_iso = stdstr(e.value("date_acquittement_iso"));
        ex.evaluations.push_back(std::move(ev));
    }

    if (obj.contains("injection") && obj.value("injection").isObject()) {
        ex.injection = json_to_injection(obj.value("injection").toObject());
    }
    const QJsonObject suivi = obj.value("suivi").toObject();
    ex.suivi.programme = suivi.value("programme").toBool();
    ex.suivi.echeance_iso = stdstr(suivi.value("echeance_iso"));
    ex.suivi.creatinine_controle_umol_l = get_opt_double(suivi, "creatinine_controle_umol_l");
    ex.suivi.heures_apres_injection = suivi.value("heures_apres_injection").toDouble();
    ex.suivi.date_controle_iso = stdstr(suivi.value("date_controle_iso"));
    ex.conseil_bas_kv_accepte = obj.value("conseil_bas_kv_accepte").toBool();
    return ex;
}

std::string normalize_osmolalite_classe(const std::string& raw) {
    if (raw == "ISO") return "ISO";
    if (raw == "HAUTE" || raw == "HIGH") return "HIGH";
    return "LOW";
}

std::vector<domain::ProduitContraste> parse_products_json_file(const std::string& path) {
    if (path.empty()) return {};
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray()) {
        return {};
    }

    std::vector<domain::ProduitContraste> out;
    int idx = 1;
    for (const auto& val : doc.array()) {
        if (!val.isObject()) continue;
        const QJsonObject o = val.toObject();
        domain::ProduitContraste prod;
        prod.id = stdstr(o.value("id"));
        if (prod.id.empty()) continue;
        prod.nom = stdstr(o.value("nom"));
        prod.molecule = o.contains("principeActif")
                            ? stdstr(o.value("principeActif"))
                            : stdstr(o.value("molecule"));
        prod.epitope_group = o.contains("groupeEpitope")
                                 ? stdstr(o.value("groupeEpitope"))
                                 : stdstr(o.value("epitope_group"));
        prod.concentration_mg_i_ml =
            o.contains("concentrationMgIParMl")
                ? o.value("concentrationMgIParMl").toDouble(350.0)
                : o.value("concentration_mg_i_ml").toDouble(350.0);
        prod.osmolalite_mosm_kg =
            o.contains("osmolaliteMosmKg")
                ? o.value("osmolaliteMosmKg").toDouble(780.0)
                : o.value("osmolalite_mosm_kg").toDouble(780.0);
        prod.osmolalite_classe = normalize_osmolalite_classe(
            o.contains("osmolalite") ? stdstr(o.value("osmolalite"))
                                     : stdstr(o.value("osmolalite_classe")));
        prod.volume_flacon_ml = o.value("volume_flacon_ml").toInt(50);
        prod.code_pct = o.contains("code_pct") ? stdstr(o.value("code_pct"))
                                               : ("PCT-" + prod.id);
        prod.en_stock_tunisie = o.value("en_stock_tunisie").toBool(true);

        prod.lot.id = "LOT_" + prod.id;
        prod.lot.numero_lot = "TN-2026-00" + std::to_string(idx++);
        prod.lot.date_peremption_iso = "2027-12-31";
        prod.lot.en_stock = prod.en_stock_tunisie;

        if (o.contains("lot") && o.value("lot").isObject()) {
            const QJsonObject lot = o.value("lot").toObject();
            if (!stdstr(lot.value("id")).empty()) prod.lot.id = stdstr(lot.value("id"));
            if (!stdstr(lot.value("numero_lot")).empty()) {
                prod.lot.numero_lot = stdstr(lot.value("numero_lot"));
            }
            if (!stdstr(lot.value("date_peremption_iso")).empty()) {
                prod.lot.date_peremption_iso = stdstr(lot.value("date_peremption_iso"));
            }
            if (lot.contains("en_stock")) prod.lot.en_stock = lot.value("en_stock").toBool(true);
        } else {
            if (!stdstr(o.value("numero_lot")).empty()) {
                prod.lot.numero_lot = stdstr(o.value("numero_lot"));
            }
            if (!stdstr(o.value("date_peremption_iso")).empty()) {
                prod.lot.date_peremption_iso = stdstr(o.value("date_peremption_iso"));
            }
        }
        out.push_back(std::move(prod));
    }
    return out;
}

std::vector<domain::ProduitContraste> fallback_tunisia_products() {
    struct Spec {
        const char* id;
        const char* nom;
        const char* molecule;
        const char* group;
        double conc;
        double osm;
        const char* cls;
    };
    constexpr Spec kSpecs[] = {
        {"OMNIPAQUE_350", "Omnipaque 350", "iohexol", "GROUP_A", 350.0, 780.0, "LOW"},
        {"MEDISCAN_350", "Mediscan 350 (MédiS)", "iohexol", "GROUP_A", 350.0, 780.0, "LOW"},
        {"VISIPAQUE_320", "Visipaque 320", "iodixanol", "GROUP_A", 320.0, 290.0, "ISO"},
        {"IOMERON_350", "Iomeron 350", "iomeprol", "GROUP_A", 350.0, 618.0, "LOW"},
        {"IOMERON_400", "Iomeron 400", "iomeprol", "GROUP_A", 400.0, 726.0, "LOW"},
        {"XENETIX_350", "Xenetix 350", "iobitridol", "GROUP_B", 350.0, 915.0, "LOW"},
        {"IOPAMIRON_370", "Iopamiron 370", "iopamidol", "GROUP_A", 370.0, 796.0, "LOW"},
        {"ULTRAVIST_370", "Ultravist 370", "iopromide", "GROUP_A", 370.0, 774.0, "LOW"}
    };

    std::vector<domain::ProduitContraste> out;
    int idx = 1;
    for (const auto& s : kSpecs) {
        domain::ProduitContraste p;
        p.id = s.id;
        p.nom = s.nom;
        p.molecule = s.molecule;
        p.epitope_group = s.group;
        p.concentration_mg_i_ml = s.conc;
        p.osmolalite_mosm_kg = s.osm;
        p.osmolalite_classe = s.cls;
        p.volume_flacon_ml = 50;
        p.code_pct = std::string("PCT-") + s.id;
        p.en_stock_tunisie = true;
        p.lot.id = std::string("LOT_") + s.id;
        p.lot.numero_lot = "TN-2026-00" + std::to_string(idx++);
        p.lot.date_peremption_iso = "2027-12-31";
        p.lot.en_stock = true;
        out.push_back(std::move(p));
    }
    return out;
}

std::string compute_audit_hash(const std::string& prev_hash,
                               const std::string& horodatage_iso,
                               const std::string& utilisateur_id,
                               const std::string& action,
                               const std::string& type_objet,
                               const std::string& id_objet,
                               const std::string& details) {
    const std::string payload = prev_hash + "|" + horodatage_iso + "|" +
                                utilisateur_id + "|" + action + "|" +
                                type_objet + "|" + id_objet + "|" + details;
    return QCryptographicHash::hash(QByteArray::fromStdString(payload),
                                  QCryptographicHash::Sha256)
        .toHex()
        .toStdString();
}

} // namespace

std::string examen_to_json(const domain::Examen& ex) {
    return serialize_examen_snapshot(ex);
}

std::vector<domain::ProduitContraste> load_products_from_json(const std::string& path) {
    return parse_products_json_file(path);
}

std::optional<domain::Examen> examen_from_json(const std::string& json) {
    return deserialize_examen_snapshot(json);
}

Database::Database(const std::string& db_path) : db_path_(db_path) {
    if (db_path_ != ":memory:" && !db_path_.empty()) {
        const std::filesystem::path p(db_path_);
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path());
        }
    }

    if (sqlite3_open(db_path_.c_str(), &db_) != SQLITE_OK) {
        const std::string err = db_ ? sqlite3_errmsg(db_) : "unknown error";
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        throw std::runtime_error("Failed to open SQLite database '" + db_path_ + "': " + err);
    }

    init_schema();
}

Database::~Database() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

void Database::init_schema() {
    exec_sql(db_, "PRAGMA foreign_keys = ON;");

    const char* kSchemaSql = R"SQL(
        CREATE TABLE IF NOT EXISTS utilisateurs (
            id TEXT PRIMARY KEY,
            nom TEXT NOT NULL,
            login TEXT NOT NULL UNIQUE,
            mot_de_passe_hash TEXT NOT NULL,
            role TEXT NOT NULL,
            actif INTEGER NOT NULL DEFAULT 1
        );

        CREATE TABLE IF NOT EXISTS patients (
            id TEXT PRIMARY KEY,
            identifiant_patient TEXT NOT NULL,
            nom_complet TEXT NOT NULL,
            age_ans INTEGER NOT NULL,
            sexe TEXT NOT NULL,
            poids_kg REAL NOT NULL,
            taille_cm REAL
        );

        CREATE TABLE IF NOT EXISTS dossiers_medicaux (
            id TEXT PRIMARY KEY,
            patient_id TEXT NOT NULL UNIQUE REFERENCES patients(id) ON DELETE CASCADE,
            consentement_patient_ou_tuteur INTEGER NOT NULL DEFAULT 0,
            justification_soin_urgent TEXT,
            hypertension INTEGER NOT NULL DEFAULT 0,
            diabete INTEGER NOT NULL DEFAULT 0,
            myelome INTEGER NOT NULL DEFAULT 0,
            pathologie_renale_connue INTEGER NOT NULL DEFAULT 0,
            insuffisance_renale_aigue INTEGER NOT NULL DEFAULT 0,
            hypovolemie_ou_deshydratation INTEGER NOT NULL DEFAULT 0,
            insuffisance_cardiaque INTEGER NOT NULL DEFAULT 0,
            risque_surcharge_hydrosodee INTEGER NOT NULL DEFAULT 0,
            insuffisance_hepatique INTEGER NOT NULL DEFAULT 0,
            dialyse TEXT NOT NULL,
            metformine INTEGER NOT NULL DEFAULT 0,
            ains INTEGER NOT NULL DEFAULT 0,
            iec_ara2 INTEGER NOT NULL DEFAULT 0,
            diuretiques INTEGER NOT NULL DEFAULT 0,
            heures_depuis_derniere_injection_iodee REAL
        );

        CREATE TABLE IF NOT EXISTS bilans_renaux (
            id TEXT PRIMARY KEY,
            dossier_id TEXT NOT NULL UNIQUE REFERENCES dossiers_medicaux(id) ON DELETE CASCADE,
            date_dosage_iso TEXT,
            age_jours INTEGER NOT NULL DEFAULT 0,
            creatinine_umol_l REAL,
            edfg_relatif REAL,
            edfg_absolu REAL,
            formule TEXT NOT NULL,
            contexte_aigu_ou_hospitalise INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS allergies (
            id TEXT PRIMARY KEY,
            dossier_id TEXT NOT NULL UNIQUE REFERENCES dossiers_medicaux(id) ON DELETE CASCADE,
            hypersensibilite_iode_documentee INTEGER NOT NULL DEFAULT 0,
            culprit_product_id TEXT,
            culprit_molecule TEXT,
            grade_ring_messmer INTEGER NOT NULL DEFAULT 1,
            reaction_type TEXT NOT NULL,
            reaction_description TEXT,
            skin_negative_ids_json TEXT,
            skin_positive_ids_json TEXT
        );

        CREATE TABLE IF NOT EXISTS produits_contraste (
            id TEXT PRIMARY KEY,
            nom TEXT NOT NULL,
            molecule TEXT NOT NULL,
            epitope_group TEXT NOT NULL,
            concentration_mg_i_ml REAL NOT NULL,
            osmolalite_mosm_kg REAL NOT NULL,
            osmolalite_classe TEXT NOT NULL,
            volume_flacon_ml INTEGER NOT NULL,
            code_pct TEXT,
            en_stock_tunisie INTEGER NOT NULL DEFAULT 1
        );

        CREATE TABLE IF NOT EXISTS lots_produits (
            id TEXT PRIMARY KEY,
            produit_id TEXT NOT NULL UNIQUE REFERENCES produits_contraste(id) ON DELETE CASCADE,
            numero_lot TEXT NOT NULL,
            date_peremption_iso TEXT,
            en_stock INTEGER NOT NULL DEFAULT 1
        );

        CREATE TABLE IF NOT EXISTS examens (
            id TEXT PRIMARY KEY,
            patient_id TEXT NOT NULL REFERENCES patients(id) ON DELETE CASCADE,
            produit_id TEXT,
            date_prevue_iso TEXT,
            type_examen TEXT NOT NULL,
            statut TEXT NOT NULL,
            urgence_vitale INTEGER NOT NULL DEFAULT 0,
            medecin_prescripteur_id TEXT,
            medecin_prescripteur_nom TEXT,
            date_signature_iso TEXT,
            workflow_step TEXT,
            signature_sha256 TEXT,
            snapshot_json TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS evaluations_regles (
            id TEXT PRIMARY KEY,
            examen_id TEXT NOT NULL REFERENCES examens(id) ON DELETE CASCADE,
            regle_code TEXT NOT NULL,
            domaine TEXT,
            niveau TEXT NOT NULL,
            overridable TEXT NOT NULL,
            cds_indicator TEXT,
            source TEXT,
            message_fr TEXT,
            acquittee INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS acquittements (
            id TEXT PRIMARY KEY,
            evaluation_id TEXT NOT NULL UNIQUE REFERENCES evaluations_regles(id) ON DELETE CASCADE,
            examen_id TEXT NOT NULL REFERENCES examens(id) ON DELETE CASCADE,
            derogation INTEGER NOT NULL DEFAULT 0,
            motif_acquittement TEXT,
            acteur_acquittement_id TEXT,
            date_acquittement_iso TEXT
        );

        CREATE TABLE IF NOT EXISTS injections (
            id TEXT PRIMARY KEY,
            examen_id TEXT NOT NULL UNIQUE REFERENCES examens(id) ON DELETE CASCADE,
            heure_debut_iso TEXT,
            volume_reel_ml REAL,
            debit_reel_ml_s REAL,
            relais_saline_reel_ml REAL,
            calibre_reel_g INTEGER,
            hydratation_ml_kg REAL,
            produit_id TEXT,
            lot_numero TEXT,
            surveillance_30min INTEGER NOT NULL DEFAULT 0,
            incident_survenu INTEGER NOT NULL DEFAULT 0,
            grade_ring_messmer INTEGER NOT NULL DEFAULT 0,
            incidents_description TEXT,
            twin_diagnosis TEXT,
            tac_json TEXT
        );

        CREATE TABLE IF NOT EXISTS audit_log (
            seq_id INTEGER PRIMARY KEY AUTOINCREMENT,
            id TEXT NOT NULL UNIQUE,
            horodatage_iso TEXT NOT NULL,
            utilisateur_id TEXT NOT NULL,
            utilisateur_nom TEXT NOT NULL,
            action TEXT NOT NULL,
            type_objet TEXT NOT NULL,
            id_objet TEXT NOT NULL,
            details TEXT NOT NULL,
            prev_hash TEXT NOT NULL,
            entry_hash TEXT NOT NULL
        );
    )SQL";

    exec_sql(db_, kSchemaSql);
}

bool Database::table_is_empty(const char* table_name) const {
    const std::string sql = std::string("SELECT COUNT(*) FROM ") + table_name + ";";
    Stmt st(db_, sql.c_str());
    if (st.step() == SQLITE_ROW) {
        return st.col_int64(0) == 0;
    }
    return true;
}

namespace {
// ponytail: 100k keeps login ~0.4 s with Qt's software SHA-256 (OWASP 2023 suggests 600k). The count is stored
// in each hash, so raising it later only affects new/changed passwords.
constexpr int kPbkdf2Iterations = 100000;
constexpr int kMaxLoginFailures = 5;
constexpr auto kLockoutDuration = std::chrono::minutes(15);
constexpr const char* kHashScheme = "pbkdf2-sha256";
} // namespace

std::string pbkdf2_sha256_hex(const std::string& password, const std::string& salt, int iterations) {
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256, QByteArray::fromStdString(password));
    mac.addData(QByteArray::fromStdString(salt) + QByteArray("\x00\x00\x00\x01", 4));  // block index 1
    QByteArray u = mac.result();
    QByteArray t = u;
    for (int i = 1; i < iterations; ++i) {
        mac.reset();
        mac.addData(u);
        u = mac.result();
        for (int k = 0; k < t.size(); ++k) t[k] = static_cast<char>(t[k] ^ u[k]);
    }
    return t.toHex().toStdString();
}

std::string make_password_hash(const std::string& password) {
    QByteArray salt(16, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(salt.data()),
                                         reinterpret_cast<quint32*>(salt.data() + salt.size()));
    const std::string salt_hex = salt.toHex().toStdString();
    return std::string(kHashScheme) + "$" + std::to_string(kPbkdf2Iterations) + "$" + salt_hex + "$" +
           pbkdf2_sha256_hex(password, salt_hex, kPbkdf2Iterations);
}

namespace {
bool constant_time_equal(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}
} // namespace

bool verify_password(const std::string& password, const std::string& stored) {
    const QStringList parts = QString::fromStdString(stored).split(QLatin1Char('$'));
    if (parts.size() != 4 || parts[0] != QLatin1String(kHashScheme)) return false;
    bool ok = false;
    const int iterations = parts[1].toInt(&ok);
    if (!ok || iterations < 1000 || iterations > 10'000'000) return false;  // a tampered row must not hang login
    return constant_time_equal(pbkdf2_sha256_hex(password, parts[2].toStdString(), iterations), parts[3].toStdString());
}

std::optional<std::string> password_policy_error(const std::string& password, const std::string& login) {
    const QString pwd = QString::fromStdString(password);
    if (!login.empty() && pwd.contains(QString::fromStdString(login), Qt::CaseInsensitive))
        return std::string("Le mot de passe ne doit pas contenir l'identifiant.");
    if (pwd.size() < 12) return std::string("Le mot de passe doit contenir au moins 12 caractères.");
    const bool letter = std::any_of(pwd.begin(), pwd.end(), [](QChar c) { return c.isLetter(); });
    const bool digit = std::any_of(pwd.begin(), pwd.end(), [](QChar c) { return c.isDigit(); });
    if (!letter || !digit) return std::string("Le mot de passe doit contenir au moins une lettre et un chiffre.");
    return std::nullopt;
}

std::string Database::legacy_sha256_hash(const std::string& password) {
    const std::string salted = "ines_tunisia_2026:" + password;
    return QCryptographicHash::hash(QByteArray::fromStdString(salted), QCryptographicHash::Sha256)
        .toHex()
        .toStdString();
}

bool Database::is_login_locked(const std::string& login) const {
    const auto it = login_failures_.find(login);
    return it != login_failures_.end() && it->second.count >= kMaxLoginFailures &&
           std::chrono::steady_clock::now() - it->second.last < kLockoutDuration;
}

std::optional<domain::Utilisateur> Database::authenticate(const std::string& login,
                                                          const std::string& password) {
    std::optional<domain::Utilisateur> found;
    {
        Stmt st(db_,
                "SELECT id, nom, login, mot_de_passe_hash, role, actif "
                "FROM utilisateurs WHERE login = ?;");
        st.bind_text(1, login);
        if (st.step() == SQLITE_ROW) {
            domain::Utilisateur u;
            u.id = st.col_str(0);
            u.nom = st.col_str(1);
            u.login = st.col_str(2);
            u.mot_de_passe_hash = st.col_str(3);
            u.role = parse_role(st.col_str(4));
            u.actif = st.col_bool(5);
            found = std::move(u);
        }
    }

    if (is_login_locked(login)) {
        return std::nullopt;  // LOGIN_LOCKED was audited once, when the lock started
    }

    if (!found.has_value() || !found->actif) {
        (void)pbkdf2_sha256_hex(password, "timing-equaliser", kPbkdf2Iterations);  // same delay as a real check
    }
    const bool legacy_match = found.has_value() &&
                              constant_time_equal(found->mot_de_passe_hash, legacy_sha256_hash(password));
    if (found.has_value() && found->actif &&
        (legacy_match || verify_password(password, found->mot_de_passe_hash))) {
        login_failures_.erase(login);
        if (legacy_match) {  // upgrade the stored hash now that we hold the clear password
            found->mot_de_passe_hash = make_password_hash(password);
            Stmt up(db_, "UPDATE utilisateurs SET mot_de_passe_hash = ? WHERE id = ?;");
            up.bind_text(1, found->mot_de_passe_hash);
            up.bind_text(2, found->id);
            up.exec_done();
        }
        append_audit(found->id, found->nom, "LOGIN_SUCCESS", "UTILISATEUR",
                     found->id, "Authentification réussie pour " + login);
        return found;
    }

    if (found.has_value()) {  // only real accounts: unknown logins must not grow the map
        auto& failures = login_failures_[login];
        const auto now = std::chrono::steady_clock::now();
        if (failures.count > 0 && now - failures.last >= kLockoutDuration) failures.count = 0;  // stale failures expire
        failures.count += 1;
        failures.last = now;
        if (failures.count == kMaxLoginFailures) {
            append_audit(found->id, found->nom, "LOGIN_LOCKED", "UTILISATEUR", login,
                         "Compte verrouillé 15 min après 5 échecs pour " + login);
        }
    }

    const std::string actor_id = found.has_value() ? found->id : "ANONYMOUS";
    const std::string actor_nom = found.has_value() ? found->nom : login;
    const std::string reason =
        (found.has_value() && !found->actif)
            ? ("Échec d'authentification (compte désactivé) pour " + login)
            : ("Échec d'authentification pour " + login);
    append_audit(actor_id, actor_nom, "LOGIN_FAILED", "UTILISATEUR", login, reason);
    return std::nullopt;
}

void Database::seed_product_catalog(const std::string& products_json_path) {
    bool seeded_any = false;
    TxGuard tx(db_);

    if (table_is_empty("produits_contraste")) {
        auto products = parse_products_json_file(products_json_path);
        if (products.empty()) {
            products = fallback_tunisia_products();
        }
        for (const auto& prod : products) {
            save_product_internal(prod);
        }
        seeded_any = true;
    }

    if (seeded_any) {
        append_audit("SYSTEM", "Système MedFlow", "SEED_CATALOG", "DATABASE",
                     "SEED", "Chargement du catalogue des produits de contraste");
    }

    tx.commit();
}

std::vector<domain::Utilisateur> Database::list_users() const {
    std::vector<domain::Utilisateur> out;
    Stmt st(db_,
            "SELECT id, nom, login, mot_de_passe_hash, role, actif "
            "FROM utilisateurs ORDER BY id ASC;");
    while (st.step() == SQLITE_ROW) {
        domain::Utilisateur u;
        u.id = st.col_str(0);
        u.nom = st.col_str(1);
        u.login = st.col_str(2);
        u.mot_de_passe_hash = st.col_str(3);
        u.role = parse_role(st.col_str(4));
        u.actif = st.col_bool(5);
        out.push_back(std::move(u));
    }
    return out;
}

bool Database::upsert_user(const domain::Utilisateur& u,
                           const std::string& raw_password_if_new,
                           const std::string& actor_id,
                           const std::string& actor_nom) {
    if (u.id.empty() || u.login.empty()) {
        return false;
    }

    TxGuard tx(db_);

    bool exists = false;
    std::string existing_hash;
    {
        Stmt check(db_, "SELECT mot_de_passe_hash FROM utilisateurs WHERE id = ?;");
        check.bind_text(1, u.id);
        if (check.step() == SQLITE_ROW) {
            exists = true;
            existing_hash = check.col_str(0);
        }
    }

    // Never leave the service without an active administrator (no recovery path otherwise).
    if (!(u.role == domain::Role::ADMIN && u.actif)) {
        Stmt admins(db_, "SELECT COUNT(*) FROM utilisateurs WHERE role = 'ADMIN' AND actif = 1 AND id <> ?;");
        admins.bind_text(1, u.id);
        Stmt self(db_, "SELECT 1 FROM utilisateurs WHERE id = ? AND role = 'ADMIN' AND actif = 1;");
        self.bind_text(1, u.id);
        const bool was_active_admin = self.step() == SQLITE_ROW;
        if (was_active_admin && admins.step() == SQLITE_ROW && admins.col_int64(0) == 0) {
            return false;
        }
    }

    std::string effective_hash = u.mot_de_passe_hash;
    if (!raw_password_if_new.empty()) {
        effective_hash = make_password_hash(raw_password_if_new);
    } else if (effective_hash.empty() && exists) {
        effective_hash = existing_hash;
    }

    Stmt st(db_,
            "INSERT INTO utilisateurs (id, nom, login, mot_de_passe_hash, role, actif) "
            "VALUES (?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET "
            "nom = excluded.nom, "
            "login = excluded.login, "
            "mot_de_passe_hash = excluded.mot_de_passe_hash, "
            "role = excluded.role, "
            "actif = excluded.actif;");
    st.bind_text(1, u.id);
    st.bind_text(2, u.nom);
    st.bind_text(3, u.login);
    st.bind_text(4, effective_hash);
    st.bind_text(5, domain::to_string(u.role));
    st.bind_bool(6, u.actif);
    st.exec_done();

    append_audit(actor_id, actor_nom,
                 exists ? "UPDATE_USER" : "CREATE_USER",
                 "UTILISATEUR", u.id,
                 "Login=" + u.login + ", Role=" + domain::to_string(u.role) +
                     ", Actif=" + (u.actif ? "1" : "0"));
    tx.commit();
    return true;
}

bool Database::save_patient_internal(const domain::Patient& p) {
    if (p.id.empty()) {
        return false;
    }

    const std::string dos_id = p.dossier.id.empty() ? ("DOS_" + p.id) : p.dossier.id;
    const std::string bil_id =
        p.dossier.bilan_renal.id.empty() ? ("BIL_" + p.id) : p.dossier.bilan_renal.id;
    const std::string all_id =
        p.dossier.allergie.id.empty() ? ("ALL_" + p.id) : p.dossier.allergie.id;

    {
        Stmt st(db_,
                "INSERT INTO patients (id, identifiant_patient, nom_complet, age_ans, sexe, poids_kg, taille_cm) "
                "VALUES (?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(id) DO UPDATE SET "
                "identifiant_patient = excluded.identifiant_patient, "
                "nom_complet = excluded.nom_complet, "
                "age_ans = excluded.age_ans, "
                "sexe = excluded.sexe, "
                "poids_kg = excluded.poids_kg, "
                "taille_cm = excluded.taille_cm;");
        st.bind_text(1, p.id);
        st.bind_text(2, p.identifiant_patient);
        st.bind_text(3, p.nom_complet);
        st.bind_int(4, p.age_ans);
        st.bind_text(5, to_str(p.sexe));
        st.bind_double(6, p.poids_kg);
        st.bind_opt_double(7, p.taille_cm);
        st.exec_done();
    }

    {
        Stmt st(db_,
                "INSERT INTO dossiers_medicaux ("
                "id, patient_id, consentement_patient_ou_tuteur, justification_soin_urgent, "
                "hypertension, diabete, myelome, pathologie_renale_connue, insuffisance_renale_aigue, "
                "hypovolemie_ou_deshydratation, insuffisance_cardiaque, risque_surcharge_hydrosodee, "
                "insuffisance_hepatique, dialyse, metformine, ains, iec_ara2, diuretiques, "
                "heures_depuis_derniere_injection_iodee) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(patient_id) DO UPDATE SET "
                "consentement_patient_ou_tuteur = excluded.consentement_patient_ou_tuteur, "
                "justification_soin_urgent = excluded.justification_soin_urgent, "
                "hypertension = excluded.hypertension, "
                "diabete = excluded.diabete, "
                "myelome = excluded.myelome, "
                "pathologie_renale_connue = excluded.pathologie_renale_connue, "
                "insuffisance_renale_aigue = excluded.insuffisance_renale_aigue, "
                "hypovolemie_ou_deshydratation = excluded.hypovolemie_ou_deshydratation, "
                "insuffisance_cardiaque = excluded.insuffisance_cardiaque, "
                "risque_surcharge_hydrosodee = excluded.risque_surcharge_hydrosodee, "
                "insuffisance_hepatique = excluded.insuffisance_hepatique, "
                "dialyse = excluded.dialyse, "
                "metformine = excluded.metformine, "
                "ains = excluded.ains, "
                "iec_ara2 = excluded.iec_ara2, "
                "diuretiques = excluded.diuretiques, "
                "heures_depuis_derniere_injection_iodee = excluded.heures_depuis_derniere_injection_iodee;");
        st.bind_text(1, dos_id);
        st.bind_text(2, p.id);
        st.bind_bool(3, p.dossier.consentement_patient_ou_tuteur);
        st.bind_text(4, p.dossier.justification_soin_urgent);
        st.bind_bool(5, p.dossier.hypertension);
        st.bind_bool(6, p.dossier.diabete);
        st.bind_bool(7, p.dossier.myelome);
        st.bind_bool(8, p.dossier.pathologie_renale_connue);
        st.bind_bool(9, p.dossier.insuffisance_renale_aigue);
        st.bind_bool(10, p.dossier.hypovolemie_ou_deshydratation);
        st.bind_bool(11, p.dossier.insuffisance_cardiaque);
        st.bind_bool(12, p.dossier.risque_surcharge_hydrosodee);
        st.bind_bool(13, p.dossier.insuffisance_hepatique);
        st.bind_text(14, to_str(p.dossier.dialyse));
        st.bind_bool(15, p.dossier.metformine);
        st.bind_bool(16, p.dossier.ains);
        st.bind_bool(17, p.dossier.iec_ara2);
        st.bind_bool(18, p.dossier.diuretiques);
        st.bind_opt_double(19, p.dossier.heures_depuis_derniere_injection_iodee);
        st.exec_done();
    }

    // Resolve actual dossier_id in case patient_id conflicted with a different dossier.id
    std::string actual_dos_id = dos_id;
    {
        Stmt lookup(db_, "SELECT id FROM dossiers_medicaux WHERE patient_id = ?;");
        lookup.bind_text(1, p.id);
        if (lookup.step() == SQLITE_ROW) {
            actual_dos_id = lookup.col_str(0);
        }
    }

    {
        const auto& br = p.dossier.bilan_renal;
        Stmt st(db_,
                "INSERT INTO bilans_renaux ("
                "id, dossier_id, date_dosage_iso, age_jours, creatinine_umol_l, "
                "edfg_relatif, edfg_absolu, formule, contexte_aigu_ou_hospitalise) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(dossier_id) DO UPDATE SET "
                "date_dosage_iso = excluded.date_dosage_iso, "
                "age_jours = excluded.age_jours, "
                "creatinine_umol_l = excluded.creatinine_umol_l, "
                "edfg_relatif = excluded.edfg_relatif, "
                "edfg_absolu = excluded.edfg_absolu, "
                "formule = excluded.formule, "
                "contexte_aigu_ou_hospitalise = excluded.contexte_aigu_ou_hospitalise;");
        st.bind_text(1, bil_id);
        st.bind_text(2, actual_dos_id);
        st.bind_text(3, br.date_dosage_iso);
        st.bind_int(4, br.age_jours);
        st.bind_opt_double(5, br.creatinine_umol_l);
        st.bind_opt_double(6, br.edfg_relatif);
        st.bind_opt_double(7, br.edfg_absolu);
        st.bind_text(8, to_str(br.formule));
        st.bind_bool(9, br.contexte_aigu_ou_hospitalise);
        st.exec_done();
    }

    {
        const auto& al = p.dossier.allergie;
        Stmt st(db_,
                "INSERT INTO allergies ("
                "id, dossier_id, hypersensibilite_iode_documentee, culprit_product_id, "
                "culprit_molecule, grade_ring_messmer, reaction_type, reaction_description, "
                "skin_negative_ids_json, skin_positive_ids_json) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(dossier_id) DO UPDATE SET "
                "hypersensibilite_iode_documentee = excluded.hypersensibilite_iode_documentee, "
                "culprit_product_id = excluded.culprit_product_id, "
                "culprit_molecule = excluded.culprit_molecule, "
                "grade_ring_messmer = excluded.grade_ring_messmer, "
                "reaction_type = excluded.reaction_type, "
                "reaction_description = excluded.reaction_description, "
                "skin_negative_ids_json = excluded.skin_negative_ids_json, "
                "skin_positive_ids_json = excluded.skin_positive_ids_json;");
        st.bind_text(1, all_id);
        st.bind_text(2, actual_dos_id);
        st.bind_bool(3, al.hypersensibilite_iode_documentee);
        st.bind_text(4, al.culprit_product_id);
        st.bind_text(5, al.culprit_molecule);
        st.bind_int(6, al.grade_ring_messmer);
        st.bind_text(7, to_str(al.reaction_type));
        st.bind_text(8, al.reaction_description);
        st.bind_text(9, string_vec_to_text(al.skin_negative_ids));
        st.bind_text(10, string_vec_to_text(al.skin_positive_ids));
        st.exec_done();
    }

    return true;
}

bool Database::save_patient(const domain::Patient& p,
                            const std::string& actor_id,
                            const std::string& actor_nom) {
    if (p.id.empty()) {
        return false;
    }
    TxGuard tx(db_);
    if (!save_patient_internal(p)) {
        return false;
    }
    append_audit(actor_id, actor_nom, "SAVE_PATIENT", "PATIENT", p.id,
                 "Patient=" + p.nom_complet + ", IPP=" + p.identifiant_patient);
    tx.commit();
    return true;
}

std::vector<domain::Patient> Database::list_patients() const {
    std::vector<domain::Patient> out;
    const char* kSql = R"SQL(
        SELECT
            p.id, p.identifiant_patient, p.nom_complet, p.age_ans, p.sexe, p.poids_kg, p.taille_cm,
            d.id, d.consentement_patient_ou_tuteur, d.justification_soin_urgent,
            d.hypertension, d.diabete, d.myelome, d.pathologie_renale_connue,
            d.insuffisance_renale_aigue, d.hypovolemie_ou_deshydratation, d.insuffisance_cardiaque,
            d.risque_surcharge_hydrosodee, d.insuffisance_hepatique, d.dialyse,
            d.metformine, d.ains, d.iec_ara2, d.diuretiques, d.heures_depuis_derniere_injection_iodee,
            b.id, b.date_dosage_iso, b.age_jours, b.creatinine_umol_l, b.edfg_relatif,
            b.edfg_absolu, b.formule, b.contexte_aigu_ou_hospitalise,
            a.id, a.hypersensibilite_iode_documentee, a.culprit_product_id, a.culprit_molecule,
            a.grade_ring_messmer, a.reaction_type, a.reaction_description,
            a.skin_negative_ids_json, a.skin_positive_ids_json
        FROM patients p
        LEFT JOIN dossiers_medicaux d ON d.patient_id = p.id
        LEFT JOIN bilans_renaux b ON b.dossier_id = d.id
        LEFT JOIN allergies a ON a.dossier_id = d.id
        ORDER BY p.id ASC;
    )SQL";

    Stmt st(db_, kSql);
    while (st.step() == SQLITE_ROW) {
        domain::Patient p;
        p.id = st.col_str(0);
        p.identifiant_patient = st.col_str(1);
        p.nom_complet = st.col_str(2);
        p.age_ans = st.col_int(3);
        p.sexe = parse_sexe(st.col_str(4));
        p.poids_kg = st.col_double(5);
        p.taille_cm = st.col_opt_double(6);

        p.dossier.id = st.col_str(7);
        p.dossier.consentement_patient_ou_tuteur = st.col_bool(8);
        p.dossier.justification_soin_urgent = st.col_str(9);
        p.dossier.hypertension = st.col_bool(10);
        p.dossier.diabete = st.col_bool(11);
        p.dossier.myelome = st.col_bool(12);
        p.dossier.pathologie_renale_connue = st.col_bool(13);
        p.dossier.insuffisance_renale_aigue = st.col_bool(14);
        p.dossier.hypovolemie_ou_deshydratation = st.col_bool(15);
        p.dossier.insuffisance_cardiaque = st.col_bool(16);
        p.dossier.risque_surcharge_hydrosodee = st.col_bool(17);
        p.dossier.insuffisance_hepatique = st.col_bool(18);
        p.dossier.dialyse = parse_dialyse(st.col_str(19));
        p.dossier.metformine = st.col_bool(20);
        p.dossier.ains = st.col_bool(21);
        p.dossier.iec_ara2 = st.col_bool(22);
        p.dossier.diuretiques = st.col_bool(23);
        p.dossier.heures_depuis_derniere_injection_iodee = st.col_opt_double(24);

        p.dossier.bilan_renal.id = st.col_str(25);
        p.dossier.bilan_renal.date_dosage_iso = st.col_str(26);
        p.dossier.bilan_renal.age_jours = st.col_int(27);
        p.dossier.bilan_renal.creatinine_umol_l = st.col_opt_double(28);
        p.dossier.bilan_renal.edfg_relatif = st.col_opt_double(29);
        p.dossier.bilan_renal.edfg_absolu = st.col_opt_double(30);
        p.dossier.bilan_renal.formule = parse_formule(st.col_str(31));
        p.dossier.bilan_renal.contexte_aigu_ou_hospitalise = st.col_bool(32);

        p.dossier.allergie.id = st.col_str(33);
        p.dossier.allergie.hypersensibilite_iode_documentee = st.col_bool(34);
        p.dossier.allergie.culprit_product_id = st.col_str(35);
        p.dossier.allergie.culprit_molecule = st.col_str(36);
        const int grade = st.col_int(37);
        p.dossier.allergie.grade_ring_messmer = (grade >= 1 && grade <= 4) ? grade : 1;
        p.dossier.allergie.reaction_type = parse_reaction_type(st.col_str(38));
        p.dossier.allergie.reaction_description = st.col_str(39);
        p.dossier.allergie.skin_negative_ids = text_to_string_vec(st.col_str(40));
        p.dossier.allergie.skin_positive_ids = text_to_string_vec(st.col_str(41));

        out.push_back(std::move(p));
    }
    return out;
}

bool Database::save_product_internal(const domain::ProduitContraste& prod) {
    if (prod.id.empty()) {
        return false;
    }

    {
        Stmt st(db_,
                "INSERT INTO produits_contraste ("
                "id, nom, molecule, epitope_group, concentration_mg_i_ml, "
                "osmolalite_mosm_kg, osmolalite_classe, volume_flacon_ml, code_pct, en_stock_tunisie) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(id) DO UPDATE SET "
                "nom = excluded.nom, "
                "molecule = excluded.molecule, "
                "epitope_group = excluded.epitope_group, "
                "concentration_mg_i_ml = excluded.concentration_mg_i_ml, "
                "osmolalite_mosm_kg = excluded.osmolalite_mosm_kg, "
                "osmolalite_classe = excluded.osmolalite_classe, "
                "volume_flacon_ml = excluded.volume_flacon_ml, "
                "code_pct = excluded.code_pct, "
                "en_stock_tunisie = excluded.en_stock_tunisie;");
        st.bind_text(1, prod.id);
        st.bind_text(2, prod.nom);
        st.bind_text(3, prod.molecule);
        st.bind_text(4, prod.epitope_group);
        st.bind_double(5, prod.concentration_mg_i_ml);
        st.bind_double(6, prod.osmolalite_mosm_kg);
        st.bind_text(7, prod.osmolalite_classe);
        st.bind_int(8, prod.volume_flacon_ml);
        st.bind_text(9, prod.code_pct);
        st.bind_bool(10, prod.en_stock_tunisie);
        st.exec_done();
    }

    const std::string lot_id =
        prod.lot.id.empty() ? ("LOT_" + prod.id) : prod.lot.id;
    const std::string num_lot =
        prod.lot.numero_lot.empty() ? ("TN-" + prod.id) : prod.lot.numero_lot;

    {
        Stmt st(db_,
                "INSERT INTO lots_produits (id, produit_id, numero_lot, date_peremption_iso, en_stock) "
                "VALUES (?, ?, ?, ?, ?) "
                "ON CONFLICT(produit_id) DO UPDATE SET "
                "numero_lot = excluded.numero_lot, "
                "date_peremption_iso = excluded.date_peremption_iso, "
                "en_stock = excluded.en_stock;");
        st.bind_text(1, lot_id);
        st.bind_text(2, prod.id);
        st.bind_text(3, num_lot);
        st.bind_text(4, prod.lot.date_peremption_iso);
        st.bind_bool(5, prod.lot.en_stock);
        st.exec_done();
    }

    return true;
}

bool Database::save_product(const domain::ProduitContraste& prod,
                            const std::string& actor_id,
                            const std::string& actor_nom) {
    if (prod.id.empty()) {
        return false;
    }
    TxGuard tx(db_);
    if (!save_product_internal(prod)) {
        return false;
    }
    append_audit(actor_id, actor_nom, "SAVE_PRODUCT", "PRODUIT", prod.id,
                 "Produit=" + prod.nom + ", Lot=" + prod.lot.numero_lot +
                     ", StockTN=" + (prod.en_stock_tunisie ? "1" : "0"));
    tx.commit();
    return true;
}

std::vector<domain::ProduitContraste> Database::list_products() const {
    std::vector<domain::ProduitContraste> out;
    const char* kSql = R"SQL(
        SELECT
            p.id, p.nom, p.molecule, p.epitope_group, p.concentration_mg_i_ml,
            p.osmolalite_mosm_kg, p.osmolalite_classe, p.volume_flacon_ml,
            p.code_pct, p.en_stock_tunisie,
            l.id, l.numero_lot, l.date_peremption_iso, l.en_stock
        FROM produits_contraste p
        LEFT JOIN lots_produits l ON l.produit_id = p.id
        ORDER BY p.id ASC;
    )SQL";
    Stmt st(db_, kSql);
    while (st.step() == SQLITE_ROW) {
        domain::ProduitContraste prod;
        prod.id = st.col_str(0);
        prod.nom = st.col_str(1);
        prod.molecule = st.col_str(2);
        prod.epitope_group = st.col_str(3);
        prod.concentration_mg_i_ml = st.col_double(4);
        prod.osmolalite_mosm_kg = st.col_double(5);
        prod.osmolalite_classe = st.col_str(6);
        prod.volume_flacon_ml = st.col_int(7);
        prod.code_pct = st.col_str(8);
        prod.en_stock_tunisie = st.col_bool(9);
        prod.lot.id = st.col_str(10);
        prod.lot.numero_lot = st.col_str(11);
        prod.lot.date_peremption_iso = st.col_str(12);
        prod.lot.en_stock = st.col_bool(13);
        out.push_back(std::move(prod));
    }
    return out;
}

bool Database::save_examen(const domain::Examen& ex,
                           const std::string& actor_id,
                           const std::string& actor_nom) {
    if (ex.id.empty()) {
        return false;
    }

    TxGuard tx(db_);

    // Ensure FK target patient exists
    domain::Patient pat = ex.patient;
    if (pat.id.empty()) {
        pat.id = "PAT_" + ex.id;
    }
    bool patient_exists = false;
    {
        Stmt check(db_, "SELECT 1 FROM patients WHERE id = ?;");
        check.bind_text(1, pat.id);
        patient_exists = (check.step() == SQLITE_ROW);
    }
    if (!patient_exists) {
        save_patient_internal(pat);
    }

    const std::string snapshot = serialize_examen_snapshot(ex);

    {
        Stmt st(db_,
                "INSERT INTO examens ("
                "id, patient_id, produit_id, date_prevue_iso, type_examen, statut, "
                "urgence_vitale, medecin_prescripteur_id, medecin_prescripteur_nom, "
                "date_signature_iso, workflow_step, signature_sha256, snapshot_json) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(id) DO UPDATE SET "
                "patient_id = excluded.patient_id, "
                "produit_id = excluded.produit_id, "
                "date_prevue_iso = excluded.date_prevue_iso, "
                "type_examen = excluded.type_examen, "
                "statut = excluded.statut, "
                "urgence_vitale = excluded.urgence_vitale, "
                "medecin_prescripteur_id = excluded.medecin_prescripteur_id, "
                "medecin_prescripteur_nom = excluded.medecin_prescripteur_nom, "
                "date_signature_iso = excluded.date_signature_iso, "
                "workflow_step = excluded.workflow_step, "
                "signature_sha256 = excluded.signature_sha256, "
                "snapshot_json = excluded.snapshot_json;");
        st.bind_text(1, ex.id);
        st.bind_text(2, pat.id);
        st.bind_opt_text(
            3, ex.produit.has_value()
                   ? std::optional<std::string>(ex.produit->id)
                   : std::nullopt);
        st.bind_text(4, ex.date_prevue_iso);
        st.bind_text(5, domain::to_string(ex.type));
        st.bind_text(6, domain::to_string(ex.statut));
        st.bind_bool(7, ex.urgence_vitale);
        st.bind_text(8, ex.medecin_prescripteur_id);
        st.bind_text(9, ex.medecin_prescripteur_nom);
        st.bind_text(10, ex.date_signature_iso);
        st.bind_text(11, ex.workflow_step);
        st.bind_text(12, ex.signature_sha256);
        st.bind_text(13, snapshot);
        st.exec_done();
    }

    // Replace normalized evaluations and acknowledgements
    {
        Stmt del_acq(db_, "DELETE FROM acquittements WHERE examen_id = ?;");
        del_acq.bind_text(1, ex.id);
        del_acq.exec_done();
    }
    {
        Stmt del_ev(db_, "DELETE FROM evaluations_regles WHERE examen_id = ?;");
        del_ev.bind_text(1, ex.id);
        del_ev.exec_done();
    }

    for (std::size_t i = 0; i < ex.evaluations.size(); ++i) {
        const auto& ev = ex.evaluations[i];
        const std::string ev_id =
            ev.id.empty() ? (ex.id + "_EV_" + std::to_string(i)) : ev.id;
        {
            Stmt ins_ev(db_,
                        "INSERT INTO evaluations_regles ("
                        "id, examen_id, regle_code, domaine, niveau, overridable, "
                        "cds_indicator, source, message_fr, acquittee) "
                        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
            ins_ev.bind_text(1, ev_id);
            ins_ev.bind_text(2, ex.id);
            ins_ev.bind_text(3, ev.regle_code);
            ins_ev.bind_text(4, ev.domaine);
            ins_ev.bind_text(5, domain::to_string(ev.niveau));
            ins_ev.bind_text(6, to_str(ev.overridable));
            ins_ev.bind_text(7, ev.cds_indicator);
            ins_ev.bind_text(8, ev.source);
            ins_ev.bind_text(9, ev.message_fr);
            ins_ev.bind_bool(10, ev.acquittee);
            ins_ev.exec_done();
        }
        if (ev.acquittee) {
            Stmt ins_acq(db_,
                         "INSERT INTO acquittements ("
                         "id, evaluation_id, examen_id, derogation, motif_acquittement, "
                         "acteur_acquittement_id, date_acquittement_iso) "
                         "VALUES (?, ?, ?, ?, ?, ?, ?);");
            ins_acq.bind_text(1, "ACQ_" + ev_id);
            ins_acq.bind_text(2, ev_id);
            ins_acq.bind_text(3, ex.id);
            ins_acq.bind_bool(4, ev.derogation);
            ins_acq.bind_text(5, ev.motif_acquittement);
            ins_acq.bind_text(6, ev.acteur_acquittement_id);
            ins_acq.bind_text(7, ev.date_acquittement_iso);
            ins_acq.exec_done();
        }
    }

    // Replace normalized injection row
    {
        Stmt del_inj(db_, "DELETE FROM injections WHERE examen_id = ?;");
        del_inj.bind_text(1, ex.id);
        del_inj.exec_done();
    }
    if (ex.injection.has_value()) {
        const auto& inj = *ex.injection;
        const std::string inj_id =
            inj.id.empty() ? ("INJ_" + ex.id) : inj.id;
        const std::string twin_diag =
            inj.twin_report.has_value() ? to_str(inj.twin_report->diagnosis) : "";
        const std::string tac_json =
            QJsonDocument(tac_samples_to_json(inj.tac_samples))
                .toJson(QJsonDocument::Compact)
                .toStdString();

        Stmt ins_inj(db_,
                     "INSERT INTO injections ("
                     "id, examen_id, heure_debut_iso, volume_reel_ml, debit_reel_ml_s, "
                     "relais_saline_reel_ml, calibre_reel_g, hydratation_ml_kg, produit_id, "
                     "lot_numero, surveillance_30min, incident_survenu, grade_ring_messmer, "
                     "incidents_description, twin_diagnosis, tac_json) "
                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
        ins_inj.bind_text(1, inj_id);
        ins_inj.bind_text(2, ex.id);
        ins_inj.bind_text(3, inj.heure_debut_iso);
        ins_inj.bind_double(4, inj.volume_reel_ml);
        ins_inj.bind_double(5, inj.debit_reel_ml_s);
        ins_inj.bind_double(6, inj.relais_saline_reel_ml);
        ins_inj.bind_int(7, inj.calibre_reel_g);
        ins_inj.bind_double(8, inj.hydratation_ml_kg);
        ins_inj.bind_text(9, inj.produit_id);
        ins_inj.bind_text(10, inj.numero_lot);
        ins_inj.bind_bool(11, inj.surveillance_30min_effectuee);
        ins_inj.bind_bool(12, inj.incident_survenu);
        ins_inj.bind_int(13, inj.grade_ring_messmer_incident);
        ins_inj.bind_text(14, inj.incidents_description);
        ins_inj.bind_text(15, twin_diag);
        ins_inj.bind_text(16, tac_json);
        ins_inj.exec_done();
    }

    append_audit(actor_id, actor_nom, "SAVE_EXAMEN", "EXAMEN", ex.id,
                 "Type=" + domain::to_string(ex.type) +
                     ", Statut=" + domain::to_string(ex.statut) +
                     ", Patient=" + pat.id);
    tx.commit();
    return true;
}

std::vector<domain::Examen> Database::list_examens() const {
    std::vector<domain::Examen> out;
    Stmt st(db_, "SELECT snapshot_json FROM examens ORDER BY rowid ASC;");
    while (st.step() == SQLITE_ROW) {
        auto parsed = deserialize_examen_snapshot(st.col_str(0));
        if (parsed.has_value()) {
            out.push_back(std::move(*parsed));
        }
    }
    return out;
}

void Database::append_audit(const std::string& utilisateur_id,
                            const std::string& utilisateur_nom,
                            const std::string& action,
                            const std::string& type_objet,
                            const std::string& id_objet,
                            const std::string& details) {
    TxGuard tx(db_);

    std::string prev_hash = kGenesisHash;
    {
        Stmt last(db_, "SELECT entry_hash FROM audit_log ORDER BY seq_id DESC LIMIT 1;");
        if (last.step() == SQLITE_ROW) {
            prev_hash = last.col_str(0);
        }
    }

    const std::string id =
        QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    const std::string horodatage_iso =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toStdString();
    const std::string entry_hash =
        compute_audit_hash(prev_hash, horodatage_iso, utilisateur_id, action,
                           type_objet, id_objet, details);

    Stmt ins(db_,
             "INSERT INTO audit_log ("
             "id, horodatage_iso, utilisateur_id, utilisateur_nom, action, "
             "type_objet, id_objet, details, prev_hash, entry_hash) "
             "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
    ins.bind_text(1, id);
    ins.bind_text(2, horodatage_iso);
    ins.bind_text(3, utilisateur_id);
    ins.bind_text(4, utilisateur_nom);
    ins.bind_text(5, action);
    ins.bind_text(6, type_objet);
    ins.bind_text(7, id_objet);
    ins.bind_text(8, details);
    ins.bind_text(9, prev_hash);
    ins.bind_text(10, entry_hash);
    ins.exec_done();

    tx.commit();
}

std::vector<domain::AuditLog> Database::list_audit_logs() const {
    std::vector<domain::AuditLog> out;
    Stmt st(db_,
            "SELECT seq_id, id, horodatage_iso, utilisateur_id, utilisateur_nom, "
            "action, type_objet, id_objet, details, prev_hash, entry_hash "
            "FROM audit_log ORDER BY seq_id ASC;");
    while (st.step() == SQLITE_ROW) {
        domain::AuditLog entry;
        entry.seq_id = st.col_int64(0);
        entry.id = st.col_str(1);
        entry.horodatage_iso = st.col_str(2);
        entry.utilisateur_id = st.col_str(3);
        entry.utilisateur_nom = st.col_str(4);
        entry.action = st.col_str(5);
        entry.type_objet = st.col_str(6);
        entry.id_objet = st.col_str(7);
        entry.details = st.col_str(8);
        entry.prev_hash = st.col_str(9);
        entry.entry_hash = st.col_str(10);
        out.push_back(std::move(entry));
    }
    return out;
}

bool Database::verify_audit_chain() const {
    const auto entries = list_audit_logs();
    long long expected_seq = 1;
    std::string expected_prev = kGenesisHash;

    for (const auto& entry : entries) {
        if (entry.seq_id != expected_seq) {
            return false;
        }
        if (entry.prev_hash != expected_prev) {
            return false;
        }
        const std::string recomputed = compute_audit_hash(
            entry.prev_hash, entry.horodatage_iso, entry.utilisateur_id,
            entry.action, entry.type_objet, entry.id_objet, entry.details);
        if (entry.entry_hash != recomputed) {
            return false;
        }
        expected_prev = entry.entry_hash;
        ++expected_seq;
    }
    return true;
}

} // namespace ines::storage
