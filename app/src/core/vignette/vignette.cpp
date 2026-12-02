#include "core/vignette/vignette.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "core/math/clinical_math.hpp"

namespace ines::vignette {

using namespace ines::domain;

namespace {

std::string s(const QJsonObject& o, const char* k) { return o.value(k).toString().toStdString(); }

std::vector<std::string> strings(const QJsonValue& v) {
    std::vector<std::string> out;
    for (const auto& x : v.toArray()) out.push_back(x.toString().toStdString());
    return out;
}

std::optional<double> opt(const QJsonObject& o, const char* k) {
    return o.contains(k) ? std::optional<double>(o.value(k).toDouble()) : std::nullopt;
}

VoieAdministration voie(const std::string& v) {
    if (v == "IA_1ER_PASSAGE") return VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE;
    if (v == "IA_2E_PASSAGE") return VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE;
    return VoieAdministration::INTRAVEINEUSE;
}

DialyseType dialyse(const std::string& v) {
    if (v == "HEMODIALYSIS") return DialyseType::HEMODIALYSIS;
    if (v == "PERITONEAL_WITH_DIURESIS") return DialyseType::PERITONEAL_WITH_DIURESIS;
    if (v == "PERITONEAL_WITHOUT_DIURESIS") return DialyseType::PERITONEAL_WITHOUT_DIURESIS;
    return DialyseType::NONE;
}

} // namespace

std::optional<Vignette> load_vignette(const std::string& path, const std::vector<ProduitContraste>& produits,
                                      const std::vector<Protocole>& protocoles, std::string* error) {
    auto fail = [error](const std::string& m) -> std::optional<Vignette> {
        if (error) *error = m;
        return std::nullopt;
    };
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return fail("cannot open " + path);
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.isEmpty()) return fail("invalid JSON " + path);

    Vignette v;
    v.id = s(root, "id");
    v.titre = s(root, "titre");
    v.today = s(root, "today");
    v.source = s(root, "source");
    v.notes = s(root, "notes");

    Examen& ex = v.examen;
    ex.id = "VIG_" + v.id;
    ex.statut = StatutExamen::A_VERIFIER;

    // Patient (synthetic)
    const QJsonObject p = root.value("patient").toObject();
    Patient& pat = ex.patient;
    pat.id = "PAT_" + v.id;
    pat.identifiant_patient = "SYNTH-" + v.id;
    pat.nom_complet = s(p, "nom");
    pat.age_ans = p.value("age").toInt(58);
    pat.sexe = s(p, "sexe") == "F" ? Sexe::FEMININ : Sexe::MASCULIN;
    pat.poids_kg = p.value("poids_kg").toDouble(70.0);
    pat.taille_cm = opt(p, "taille_cm");
    DossierMedical& d = pat.dossier;
    d.consentement_patient_ou_tuteur = p.value("consentement").toBool(true);
    for (const auto& flag : p.value("antecedents").toArray()) {
        const auto k = flag.toString();
        if (k == "hta") d.hypertension = true;
        else if (k == "diabete") d.diabete = true;
        else if (k == "myelome") d.myelome = true;
        else if (k == "irc") d.pathologie_renale_connue = true;
        else if (k == "ira") d.insuffisance_renale_aigue = true;
        else if (k == "deshydratation") d.hypovolemie_ou_deshydratation = true;
        else if (k == "insuffisance_cardiaque") d.insuffisance_cardiaque = true;
        else if (k == "reanimation") d.reanimation = true;
        else if (k == "grossesse") d.grossesse = true;
        else if (k == "metformine") d.metformine = true;
        else if (k == "ains") d.ains = true;
        else if (k == "iec_ara2") d.iec_ara2 = true;
        else if (k == "diuretiques") d.diuretiques = true;
        else if (k == "allergie_fruits_de_mer") d.allergie.allergie_fruits_de_mer_ou_iode = true;
        else return fail(v.id + ": unknown antecedent " + k.toStdString());
    }
    d.dialyse = dialyse(s(p, "dialyse"));
    d.heures_depuis_derniere_injection_iodee = opt(p, "heures_depuis_derniere_injection");

    BilanRenal& b = d.bilan_renal;
    b.contexte_aigu_ou_hospitalise = p.value("contexte_aigu").toBool(false);
    b.creatinine_umol_l = opt(p, "creatinine_umol_l");
    if (b.creatinine_umol_l) {
        b.date_dosage_iso = s(p, "date_creatinine");
        b.age_jours = static_cast<int>(QDate::fromString(QString::fromStdString(b.date_dosage_iso), Qt::ISODate)
                                           .daysTo(QDate::fromString(QString::fromStdString(v.today), Qt::ISODate)));
    }
    for (const auto& m : p.value("historique_creatinine").toArray()) {
        const QJsonObject o = m.toObject();
        d.historique_creatinine.push_back({s(o, "date"), o.value("umol_l").toDouble()});
    }
    for (const auto& m : p.value("injections_72h").toArray()) {
        const QJsonObject o = m.toObject();
        InjectionAnterieure inj{s(o, "libelle"), o.value("heures_avant").toDouble(), o.value("volume_ml").toDouble(),
                                o.value("mg_i_ml").toDouble(350.0)};
        inj.meme_seance = o.value("meme_seance").toBool();
        d.injections_72h.push_back(inj);
    }
    const QJsonObject al = p.value("allergie").toObject();
    if (!al.isEmpty()) {
        d.allergie.hypersensibilite_iode_documentee = true;
        d.allergie.culprit_product_id = s(al, "produit_id");
        d.allergie.culprit_molecule = s(al, "molecule");
        d.allergie.grade_ring_messmer = al.value("grade").toInt(2);
        d.allergie.reaction_description = s(al, "description");
    }
    ines::math::update_patient_renal_calculations(pat);
    if (const auto egfr = opt(p, "dfg_saisi")) {
        // The source case gives an eGFR, not a creatinine: use it as entered.
        b.edfg_relatif = egfr;
    }

    // Exam
    const QJsonObject e = root.value("examen").toObject();
    const std::string proto_id = s(e, "protocole");
    bool found = false;
    for (const auto& pr : protocoles) {
        if (pr.id == proto_id) {
            ex.protocole = pr;
            found = true;
        }
    }
    if (!found) return fail(v.id + ": unknown protocol " + proto_id);
    ex.type = ex.protocole.type_examen;
    ex.protocole.voie = voie(s(e, "voie"));
    if (e.contains("volume_ml")) ex.protocole.volume_ml = e.value("volume_ml").toDouble();
    if (e.contains("debit_ml_s")) ex.protocole.debit_ml_s = e.value("debit_ml_s").toDouble();
    if (e.contains("calibre_g")) ex.protocole.calibre_g = e.value("calibre_g").toInt();
    ex.urgence_vitale = e.value("urgence_vitale").toBool(false);
    const std::string prod_id = s(e, "produit");
    for (const auto& pr : produits) {
        if (pr.id == prod_id) ex.produit = pr;
    }
    if (!ex.produit) return fail(v.id + ": unknown product " + prod_id);

    const QJsonObject a = root.value("attendu").toObject();
    v.verdict_attendu = s(a, "verdict");
    v.doit_declencher = strings(a.value("doit_declencher"));
    v.ne_doit_pas_declencher = strings(a.value("ne_doit_pas_declencher"));
    v.plan_contient = strings(a.value("plan_contient"));
    v.cumul_iode_g = opt(a, "cumul_iode_g");
    v.dfg_attendu = opt(a, "dfg");
    v.delai_min_h = opt(a, "delai_min_h");
    return v;
}

std::string verdict(const std::vector<EvaluationRegle>& evaluations) {
    bool warn = false;
    for (const auto& ev : evaluations) {
        if (ev.niveau == NiveauAlerte::BLOQUANTE) return "CONTRE_INDIQUE";
        if (ev.niveau == NiveauAlerte::AVERTISSEMENT) warn = true;
    }
    return warn ? "PRECAUTIONS" : "POSSIBLE";
}

} // namespace ines::vignette
