#include "rules_engine.hpp"

#include "core/renal/renal_assessment.hpp"
#include "embedded_rules.hpp"

#include <QDate>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ines::rules {

namespace {

using ines::domain::DialyseType;
using ines::domain::EvaluationRegle;
using ines::domain::Examen;
using ines::domain::NiveauAlerte;
using ines::domain::OverridablePolicy;
using ines::domain::RegleClinique;
using ines::domain::Role;
using ines::domain::Sexe;
using ines::domain::StatutExamen;
using ines::domain::TypeExamen;
using ines::domain::Utilisateur;
using ines::domain::VoieAdministration;

bool iequals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string to_upper_trimmed(const QString& s) {
    return s.trimmed().toUpper().toStdString();
}

std::string cds_indicator_for(NiveauAlerte niveau) {
    switch (niveau) {
        case NiveauAlerte::INFORMATION:   return "info";
        case NiveauAlerte::AVERTISSEMENT: return "warning";
        case NiveauAlerte::BLOQUANTE:     return "critical";
    }
    return "info";
}

std::optional<NiveauAlerte> parse_niveau(const std::string& s) {
    if (s == "INFORMATION")   return NiveauAlerte::INFORMATION;
    if (s == "AVERTISSEMENT") return NiveauAlerte::AVERTISSEMENT;
    if (s == "BLOQUANTE")     return NiveauAlerte::BLOQUANTE;
    return std::nullopt;
}

std::optional<OverridablePolicy> parse_overridable(const std::string& s) {
    if (s == "NO")                                            return OverridablePolicy::NO;
    if (s == "ACKNOWLEDGE")                                   return OverridablePolicy::ACKNOWLEDGE;
    if (s == "VITAL_EMERGENCY_ONLY" || s == "VITAL EMERGENCY ONLY")
                                                              return OverridablePolicy::VITAL_EMERGENCY_ONLY;
    if (s == "NA" || s == "N/A")                              return OverridablePolicy::NA;
    return std::nullopt;
}

OverridablePolicy default_overridable_for(const std::string& code, NiveauAlerte niveau) {
    if (code == "R-ALL-01" || code == "R-PAR-01" || code == "R-PAR-02") {
        return OverridablePolicy::VITAL_EMERGENCY_ONLY;
    }
    switch (niveau) {
        case NiveauAlerte::BLOQUANTE:     return OverridablePolicy::NO;
        case NiveauAlerte::AVERTISSEMENT: return OverridablePolicy::ACKNOWLEDGE;
        case NiveauAlerte::INFORMATION:   return OverridablePolicy::NA;
    }
    return OverridablePolicy::NA;
}

QDate parse_iso_date(const std::string& iso) {
    if (iso.size() < 10) {
        return {};
    }
    return QDate::fromString(QString::fromStdString(iso.substr(0, 10)), Qt::ISODate);
}

bool is_cerebral_ct_preset(TypeExamen t) {
    return t == TypeExamen::CTP ||
           t == TypeExamen::TSA_CTA ||
           t == TypeExamen::CTA_ART ||
           t == TypeExamen::CTA_VEN ||
           t == TypeExamen::BRAIN_CT ||
           t == TypeExamen::BRAIN_DEATH;
}

bool is_tsa_or_cta_preset(TypeExamen t) {
    return t == TypeExamen::TSA_CTA ||
           t == TypeExamen::CTA_ART ||
           t == TypeExamen::CTA_VEN;
}

std::optional<double> resolve_egfr(const Examen& examen) {
    return ines::renal::dfg_relatif(examen);
}

std::optional<double> resolve_egfr_abs(const Examen& examen, const std::optional<double>& egfr_rel) {
    const auto& patient = examen.patient;
    const auto& bilan = patient.dossier.bilan_renal;
    if (bilan.edfg_absolu.has_value()) {
        return bilan.edfg_absolu;
    }
    if (egfr_rel.has_value() &&
        patient.taille_cm.has_value() &&
        *patient.taille_cm > 0.0 &&
        patient.poids_kg > 0.0) {
        const double bsa = std::sqrt((*patient.taille_cm * patient.poids_kg) / 3600.0);
        return (*egfr_rel) * (bsa / 1.73);
    }
    return std::nullopt;
}

int resolve_bilan_age_days(const Examen& examen, const std::string& today_iso) {
    const auto& bilan = examen.patient.dossier.bilan_renal;
    const QDate dosage_date = parse_iso_date(bilan.date_dosage_iso);
    const QDate today_date = parse_iso_date(today_iso);
    if (dosage_date.isValid() && today_date.isValid()) {
        const qint64 diff = dosage_date.daysTo(today_date);
        if (diff > 0) {
            return static_cast<int>(diff);
        }
    }
    return bilan.age_jours;
}

struct EvalContext {
    explicit EvalContext(const Examen& ex, const std::string& t)
        : examen(ex), today_iso(t) {}

    const Examen& examen;
    const std::string& today_iso;
    std::optional<double> egfr;
    std::optional<double> egfr_abs;
    int bilan_age_days = 0;
    bool is_hemodialysis_or_anuric_pd = false;
    bool suspected_aki = false;
    bool hydration_indicated = false;
    bool r_all_01_triggered = false;
    ines::renal::ResultatKdigo kdigo;
    std::optional<double> hours_since_icm;
};

EvalContext build_context(const Examen& examen, const std::string& today_iso) {
    EvalContext ctx(examen, today_iso);
    const auto& dossier = examen.patient.dossier;
    const auto& allergie = dossier.allergie;

    ctx.egfr = resolve_egfr(examen);
    ctx.egfr_abs = resolve_egfr_abs(examen, ctx.egfr);
    ctx.bilan_age_days = resolve_bilan_age_days(examen, today_iso);

    ctx.is_hemodialysis_or_anuric_pd =
        (dossier.dialyse == DialyseType::HEMODIALYSIS ||
         dossier.dialyse == DialyseType::PERITONEAL_WITHOUT_DIURESIS);
    ctx.kdigo = ines::renal::evaluer_kdigo_historique(dossier.historique_creatinine);
    ctx.suspected_aki = dossier.insuffisance_renale_aigue || ctx.kdigo.ira;
    ctx.hours_since_icm = ines::renal::heures_depuis_derniere_injection(dossier);

    ctx.hydration_indicated = ines::renal::hydratation_indiquee(examen);

    if (allergie.hypersensibilite_iode_documentee && examen.produit.has_value()) {
        const auto& prod = *examen.produit;
        const bool same_molecule =
            !allergie.culprit_molecule.empty() && iequals(allergie.culprit_molecule, prod.molecule);
        const bool same_product =
            !allergie.culprit_product_id.empty() && allergie.culprit_product_id == prod.id;
        const bool skin_positive =
            std::find(allergie.skin_positive_ids.begin(),
                      allergie.skin_positive_ids.end(),
                      prod.id) != allergie.skin_positive_ids.end();
        ctx.r_all_01_triggered = (same_molecule || same_product || skin_positive);
    }

    return ctx;
}

bool evaluate_rule_code(const std::string& code, const EvalContext& ctx) {
    const auto& examen = ctx.examen;
    const auto& patient = examen.patient;
    const auto& dossier = patient.dossier;
    const auto& bilan = dossier.bilan_renal;
    const auto& allergie = dossier.allergie;
    const auto& proto = examen.protocole;
    const TypeExamen preset = examen.type;
    const VoieAdministration route = proto.voie;
    const int age = patient.age_ans;

    // R-TUN-01..03: Tunisian legal & responsibility
    if (code == "R-TUN-01") {
        return !dossier.consentement_patient_ou_tuteur && !examen.urgence_vitale;
    }
    if (code == "R-TUN-02") {
        return !dossier.consentement_patient_ou_tuteur && examen.urgence_vitale;
    }
    if (code == "R-TUN-03") {
        return std::any_of(examen.evaluations.begin(), examen.evaluations.end(),
                           [](const EvaluationRegle& ev) {
                               return (ev.acquittee || ev.derogation) &&
                                      (ev.acteur_acquittement_id.empty() || ev.motif_acquittement.empty());
                           });
    }

    // R-DAT-01: Data completeness
    if (code == "R-DAT-01") {
        const bool missing_age = (age <= 0);
        const bool missing_weight = (patient.poids_kg <= 0.0);
        const bool missing_product = !examen.produit.has_value() || examen.produit->id.empty();
        const bool missing_catheter = (proto.calibre_g <= 0);
        const bool missing_creat_date =
            bilan.creatinine_umol_l.has_value() && bilan.date_dosage_iso.empty();
        const bool height_required =
            (age < 18 || route == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE);
        const bool missing_height =
            height_required && (!patient.taille_cm.has_value() || *patient.taille_cm <= 0.0);
        return missing_age || missing_weight || missing_product || missing_catheter ||
               missing_creat_date || missing_height;
    }

    // R-ALL-01..02: Allergy
    if (code == "R-ALL-01") {
        return ctx.r_all_01_triggered;
    }
    if (code == "R-ALL-02") {
        return allergie.hypersensibilite_iode_documentee &&
               examen.produit.has_value() &&
               !ctx.r_all_01_triggered;
    }

    // R-PRO-01..03: Product safety & expiry
    if (code == "R-PRO-01") {
        return examen.produit.has_value() && iequals(examen.produit->osmolalite_classe, "HIGH");
    }
    if (code == "R-PRO-02") {
        return examen.produit.has_value() &&
               is_cerebral_ct_preset(preset) &&
               examen.produit->concentration_mg_i_ml < 350.0;
    }
    if (code == "R-PRO-03") {
        if (!examen.produit.has_value()) {
            return false;
        }
        const std::string& exp = examen.produit->lot.date_peremption_iso;
        if (exp.empty() || ctx.today_iso.empty()) {
            return false;
        }
        const QDate exp_date = parse_iso_date(exp);
        const QDate today_date = parse_iso_date(ctx.today_iso);
        if (exp_date.isValid() && today_date.isValid()) {
            return exp_date < today_date;
        }
        return exp < ctx.today_iso;
    }

    // R-PAR-01..07: Protocol parameters
    if (code == "R-PAR-01") {
        if (age < 18) {
            return false;
        }
        const double flow = proto.debit_ml_s;
        if (preset == TypeExamen::CTP) {
            return flow < 5.0 || flow > 10.0;
        }
        if (is_tsa_or_cta_preset(preset)) {
            return flow < 3.0 || flow > 4.0;
        }
        if (preset == TypeExamen::BRAIN_CT) {
            return flow < 2.0 || flow > 3.0;
        }
        if (preset == TypeExamen::BRAIN_DEATH) {
            return std::abs(flow - 3.0) > 1e-6;
        }
        return false;
    }
    if (code == "R-PAR-02") {
        if (age < 18) {
            return false;
        }
        const double vol = proto.volume_ml;
        if (preset == TypeExamen::CTP) {
            return vol < 35.0 || vol > 50.0;
        }
        if (is_tsa_or_cta_preset(preset)) {
            return vol < 60.0 || vol > 80.0;
        }
        if (preset == TypeExamen::BRAIN_CT) {
            return vol < 50.0 || vol > 80.0;
        }
        return false;
    }
    if (code == "R-PAR-03") {
        if (age < 18) {
            return true;
        }
        const double vol = proto.volume_ml;
        if (preset == TypeExamen::CTP && vol >= 35.0 && vol < 50.0) {
            return true;
        }
        if (is_tsa_or_cta_preset(preset) && vol >= 60.0 && vol < 80.0) {
            return true;
        }
        return false;
    }
    if (code == "R-PAR-04") {
        if (age < 18 || proto.calibre_g <= 0) {
            return false;
        }
        const int g = proto.calibre_g;
        const double flow = proto.debit_ml_s;
        return (preset == TypeExamen::CTP && g >= 20) ||
               (flow > 5.0 && g >= 18) ||
               (is_tsa_or_cta_preset(preset) && g >= 22) ||
               (preset == TypeExamen::BRAIN_CT && g >= 22);
    }
    if (code == "R-PAR-05") {
        if (proto.calibre_g <= 0) {
            return false;
        }
        return (preset == TypeExamen::CTP && proto.debit_ml_s <= 5.0 && proto.calibre_g == 18) ||
               (is_tsa_or_cta_preset(preset) && proto.calibre_g == 20);
    }
    if (code == "R-PAR-06") {
        if (preset != TypeExamen::BRAIN_DEATH) {
            return false;
        }
        const bool bad_map = !proto.pam_mmhg.has_value() || *proto.pam_mmhg <= 65.0;
        const bool bad_diuresis = !proto.diurese_ml_h.has_value() || *proto.diurese_ml_h <= 100.0;
        const bool bad_cvp = !proto.pvc_mmhg.has_value() || *proto.pvc_mmhg < 6.0 || *proto.pvc_mmhg > 8.0;
        const bool bad_delay = !proto.heures_depuis_diag_me.has_value() || *proto.heures_depuis_diag_me < 6.0;
        const bool bad_vol = patient.poids_kg <= 0.0 ||
                             std::abs(proto.volume_ml - 2.0 * patient.poids_kg) > 0.1 * patient.poids_kg;
        return bad_map || bad_diuresis || bad_cvp || bad_delay || !proto.injecteur_automatique || bad_vol;
    }
    if (code == "R-PAR-07") {
        return proto.relais_saline_ml > 0.0 &&
               (proto.relais_saline_ml < 20.0 || proto.relais_saline_ml > 50.0);
    }

    // R-REN-01..10: Renal safety & hydration
    if (code == "R-REN-01") {
        const bool at_risk = dossier.pathologie_renale_connue ||
                             dossier.insuffisance_renale_aigue ||
                             dossier.hypertension ||
                             dossier.diabete;
        return !examen.urgence_vitale && !bilan.creatinine_umol_l.has_value() && at_risk;
    }
    if (code == "R-REN-02") {
        if (!bilan.creatinine_umol_l.has_value() || bilan.date_dosage_iso.empty()) {
            return false;
        }
        if (bilan.contexte_aigu_ou_hospitalise) {
            return ctx.bilan_age_days > 7;
        }
        return ctx.bilan_age_days > 90;
    }
    if (code == "R-REN-03") {
        const bool route_match = (route == VoieAdministration::INTRAVEINEUSE ||
                                  route == VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE);
        return route_match &&
               !ctx.is_hemodialysis_or_anuric_pd &&
               ((ctx.egfr.has_value() && *ctx.egfr < 30.0) || ctx.suspected_aki);
    }
    if (code == "R-REN-04") {
        if (route != VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE ||
            ctx.is_hemodialysis_or_anuric_pd) {
            return false;
        }
        if ((ctx.egfr.has_value() && *ctx.egfr < 45.0) || ctx.suspected_aki) {
            return true;
        }
        if (ctx.egfr.has_value() && *ctx.egfr > 0.0 && examen.produit.has_value()) {
            const auto& prod = *examen.produit;
            const bool vol_ratio_exceeded =
                (std::abs(prod.concentration_mg_i_ml - 350.0) < 1e-6) &&
                ((proto.volume_ml / *ctx.egfr) >= 3.0);
            const double iodine_g = (proto.volume_ml * prod.concentration_mg_i_ml) / 1000.0;
            const bool esur_ratio_exceeded =
                ctx.egfr_abs.has_value() &&
                *ctx.egfr_abs > 0.0 &&
                ((iodine_g / *ctx.egfr_abs) >= 1.1);
            return vol_ratio_exceeded || esur_ratio_exceeded;
        }
        return false;
    }
    if (code == "R-REN-05") {
        return ctx.hydration_indicated &&
               (dossier.insuffisance_cardiaque ||
                (ctx.egfr.has_value() && *ctx.egfr < 15.0) ||
                dossier.risque_surcharge_hydrosodee);
    }
    if (code == "R-REN-06") {
        return dossier.myelome &&
               (!ctx.egfr.has_value() || *ctx.egfr >= 30.0) &&
               !ctx.suspected_aki;
    }
    if (code == "R-REN-07") {
        return dossier.dialyse == DialyseType::HEMODIALYSIS;
    }
    if (code == "R-REN-08") {
        return dossier.dialyse == DialyseType::PERITONEAL_WITH_DIURESIS;
    }
    if (code == "R-REN-09") {
        // Known renal disease: benefit/risk warning. Otherwise the Code AVC fast path (R-REN-11) applies.
        return examen.urgence_vitale && !bilan.creatinine_umol_l.has_value() &&
               (dossier.pathologie_renale_connue || dossier.insuffisance_renale_aigue);
    }
    if (code == "R-REN-11") {
        return examen.urgence_vitale && !bilan.creatinine_umol_l.has_value() &&
               !dossier.pathologie_renale_connue && !dossier.insuffisance_renale_aigue;
    }
    if (code == "R-REN-12") {
        return ctx.kdigo.ira;
    }
    if (code == "R-REN-13") {
        return dossier.reanimation &&
               (route == VoieAdministration::INTRAVEINEUSE ||
                route == VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE) &&
               !ctx.is_hemodialysis_or_anuric_pd &&
               ctx.egfr.has_value() && *ctx.egfr >= 30.0 && *ctx.egfr < 45.0;
    }
    if (code == "R-REN-14") {
        return ines::renal::suivi_creatinine_indique(examen);
    }
    if (code == "R-REN-15") {
        if (!examen.suivi.creatinine_controle_umol_l.has_value() || !bilan.creatinine_umol_l.has_value()) {
            return false;
        }
        return ines::renal::evaluer_suivi_post_contraste(*bilan.creatinine_umol_l,
                                                         *examen.suivi.creatinine_controle_umol_l,
                                                         examen.suivi.heures_apres_injection).ira;
    }
    if (code == "R-DOS-01") {
        return std::any_of(dossier.injections_72h.begin(), dossier.injections_72h.end(),
                           [](const auto& inj) { return inj.heures_avant >= 0.0 && inj.heures_avant <= 72.0; });
    }
    if (code == "R-DOS-02") {
        return ines::renal::plan_prevention(examen).conseil_bas_kv;
    }
    if (code == "R-ALL-03") {
        return allergie.allergie_fruits_de_mer_ou_iode;
    }
    if (code == "R-PRG-01") {
        return dossier.grossesse;
    }
    if (code == "R-REN-10") {
        return dossier.hypovolemie_ou_deshydratation && !ctx.hydration_indicated;
    }

    // R-DEL-01: Inter-injection delay
    if (code == "R-DEL-01") {
        if (!ctx.hours_since_icm.has_value()) {
            return false;
        }
        const double hours = *ctx.hours_since_icm;
        // eGFR unknown (no dialysis): the 4 h minimum still applies to everyone.
        const bool normal_renal_window =
            (dossier.dialyse == DialyseType::NONE &&
             (!ctx.egfr.has_value() || *ctx.egfr >= 30.0) &&
             hours < 4.0);
        const bool impaired_or_dialysis_window =
            (((ctx.egfr.has_value() && *ctx.egfr < 30.0) ||
              dossier.dialyse != DialyseType::NONE) &&
             hours < 48.0);
        return normal_renal_window || impaired_or_dialysis_window;
    }

    // R-MED-01..05: Concomitant medications
    if (code == "R-MED-01") {
        return dossier.metformine &&
               (route == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE ||
                ctx.suspected_aki ||
                (ctx.egfr.has_value() && *ctx.egfr < 30.0));
    }
    if (code == "R-MED-02") {
        return dossier.metformine &&
               (route == VoieAdministration::INTRAVEINEUSE ||
                route == VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE) &&
               !ctx.suspected_aki &&
               ctx.egfr.has_value() &&
               *ctx.egfr >= 30.0;
    }
    if (code == "R-MED-03") {
        return dossier.ains &&
               (ctx.suspected_aki || (ctx.egfr.has_value() && *ctx.egfr < 30.0));
    }
    if (code == "R-MED-04") {
        return dossier.iec_ara2 && dossier.hypovolemie_ou_deshydratation;
    }
    if (code == "R-MED-05") {
        return dossier.diuretiques &&
               ((ctx.egfr.has_value() && *ctx.egfr < 30.0) ||
                dossier.hypovolemie_ou_deshydratation);
    }

    // R-TRA-01..03: Post-injection surveillance & traceability
    if (code == "R-TRA-01") {
        return examen.statut == StatutExamen::VALIDE ||
               examen.statut == StatutExamen::INJECTE ||
               examen.statut == StatutExamen::ARCHIVE;
    }
    if (code == "R-TRA-02") {
        return examen.injection.has_value() && examen.injection->incident_survenu;
    }
    if (code == "R-TRA-03") {
        // Step-5 sign-off: lot and volume are entered after signature, so it never applies before it.
        const bool signe = examen.statut == StatutExamen::VALIDE || examen.statut == StatutExamen::INJECTE;
        if (!signe || examen.workflow_step != "TRACABILITE") {
            return false;
        }
        if (!examen.injection.has_value()) {
            return true;
        }
        return examen.injection->numero_lot.empty() ||
               examen.injection->volume_reel_ml <= 0.0;
    }

    return false;
}

bool is_blocking_resolved(const Examen& examen, const EvaluationRegle& ev) {
    if (ev.niveau != NiveauAlerte::BLOQUANTE) {
        return true;
    }
    if (ev.overridable != OverridablePolicy::VITAL_EMERGENCY_ONLY) {
        return false;
    }
    return examen.urgence_vitale &&
           (ev.derogation || ev.acquittee) &&
           !ev.motif_acquittement.empty();
}

bool is_warning_acknowledged(const EvaluationRegle& ev) {
    if (ev.niveau != NiveauAlerte::AVERTISSEMENT) {
        return true;
    }
    return ev.acquittee && !ev.motif_acquittement.empty();
}

} // namespace

RulesEngine::RulesEngine() {
    load_defaults();
}

void RulesEngine::load_defaults() {
    // rules.json is embedded at build time (generated header), so the fallback can never drift from the file.
    if (!load_from_bytes(QByteArray(ines::rules::kEmbeddedRulesJson))) {
        rules_.clear();
    }
}

bool RulesEngine::load_from_json(const std::string& path) {
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    return load_from_bytes(file.readAll());
}

bool RulesEngine::load_from_bytes(const QByteArray& bytes) {
    QJsonParseError parse_error{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parse_error);
    if (parse_error.error != QJsonParseError::NoError || doc.isNull()) {
        return false;
    }

    QJsonArray array;
    if (doc.isArray()) {
        array = doc.array();
    } else if (doc.isObject() && doc.object().value("rules").isArray()) {
        array = doc.object().value("rules").toArray();
    } else {
        return false;
    }

    if (array.isEmpty()) {
        return false;
    }

    std::vector<RegleClinique> loaded;
    loaded.reserve(static_cast<std::size_t>(array.size()));
    std::unordered_set<std::string> seen_codes;

    for (const QJsonValue& val : array) {
        if (!val.isObject()) {
            return false;
        }
        const QJsonObject obj = val.toObject();
        const std::string code = obj.value("code").toString().trimmed().toStdString();
        if (code.empty() || !seen_codes.insert(code).second) {
            return false;
        }

        const auto niveau = parse_niveau(to_upper_trimmed(obj.value("niveau").toString()));
        if (!niveau.has_value()) {
            return false;
        }

        OverridablePolicy overridable = default_overridable_for(code, *niveau);
        if (obj.contains("overridable")) {
            const auto parsed_policy =
                parse_overridable(to_upper_trimmed(obj.value("overridable").toString()));
            if (!parsed_policy.has_value()) {
                return false;
            }
            overridable = *parsed_policy;
        }

        RegleClinique rule;
        rule.code = code;
        rule.domaine = obj.value("domaine").toString().toStdString();
        rule.description = obj.contains("description")
                               ? obj.value("description").toString().toStdString()
                               : obj.value("condition").toString().toStdString();
        rule.niveau = *niveau;
        rule.overridable = overridable;
        rule.source = obj.value("source").toString().toStdString();
        rule.message_fr = obj.contains("message_fr")
                              ? obj.value("message_fr").toString().toStdString()
                              : obj.value("message").toString().toStdString();
        rule.source_key = obj.value("source_key").toString().toStdString();
        rule.section = obj.value("section").toString().toStdString();
        rule.evidence_level = obj.value("evidence_level").toString().toStdString();
        rule.rationale_fr = obj.value("rationale_fr").toString().toStdString();
        rule.version = obj.value("version").toString().toStdString();
        rule.last_reviewed = obj.value("last_reviewed").toString().toStdString();

        loaded.push_back(std::move(rule));
    }

    rules_ = std::move(loaded);
    return true;
}

const std::vector<RegleClinique>& RulesEngine::rule_definitions() const {
    return rules_;
}

std::vector<EvaluationRegle> RulesEngine::evaluate(
    const Examen& examen,
    const std::string& today_iso) const {
    const EvalContext ctx = build_context(examen, today_iso);

    std::unordered_map<std::string, const EvaluationRegle*> existing_by_code;
    existing_by_code.reserve(examen.evaluations.size());
    for (const auto& prev : examen.evaluations) {
        existing_by_code[prev.regle_code] = &prev;
    }

    std::vector<EvaluationRegle> triggered;
    for (const auto& rule : rules_) {
        if (!evaluate_rule_code(rule.code, ctx)) {
            continue;
        }
        EvaluationRegle eval;
        eval.id = examen.id.empty() ? rule.code : (examen.id + "_" + rule.code);
        eval.regle_code = rule.code;
        eval.domaine = rule.domaine;
        eval.niveau = rule.niveau;
        eval.overridable = rule.overridable;
        eval.cds_indicator = cds_indicator_for(rule.niveau);
        eval.source = rule.source;
        eval.message_fr = rule.message_fr;
        eval.source_key = rule.source_key;
        eval.version = rule.version;

        if (const auto it = existing_by_code.find(rule.code); it != existing_by_code.end()) {
            eval.acquittee = it->second->acquittee;
            eval.motif_acquittement = it->second->motif_acquittement;
            eval.derogation = it->second->derogation;
            eval.acteur_acquittement_id = it->second->acteur_acquittement_id;
            eval.date_acquittement_iso = it->second->date_acquittement_iso;
        }

        triggered.push_back(std::move(eval));
    }

    return triggered;
}

bool RulesEngine::can_validate(
    const Examen& examen,
    const std::vector<EvaluationRegle>& evals) {
    for (const auto& ev : evals) {
        if (ev.niveau == NiveauAlerte::BLOQUANTE && !is_blocking_resolved(examen, ev)) {
            return false;
        }
        if (ev.niveau == NiveauAlerte::AVERTISSEMENT && !is_warning_acknowledged(ev)) {
            return false;
        }
    }
    return true;
}

bool RulesEngine::validate_examen(
    Examen& examen,
    std::vector<EvaluationRegle>& evals,
    const Utilisateur& actor,
    const std::string& now_iso) {
    const bool has_unresolved_blocking = std::any_of(
        evals.begin(), evals.end(),
        [&](const EvaluationRegle& ev) {
            return ev.niveau == NiveauAlerte::BLOQUANTE && !is_blocking_resolved(examen, ev);
        });
    if (has_unresolved_blocking) {
        examen.statut = StatutExamen::BLOQUE;
        examen.evaluations = evals;
        return false;
    }

    const bool has_unacknowledged_warning = std::any_of(
        evals.begin(), evals.end(),
        [](const EvaluationRegle& ev) {
            return ev.niveau == NiveauAlerte::AVERTISSEMENT && !is_warning_acknowledged(ev);
        });
    if (has_unacknowledged_warning) {
        examen.statut = StatutExamen::A_VALIDER;
        examen.evaluations = evals;
        return false;
    }

    if (actor.role != Role::MEDECIN || !actor.actif || actor.id.empty()) {
        examen.statut = StatutExamen::A_VALIDER;
        examen.evaluations = evals;
        return false;
    }

    for (auto& ev : evals) {
        if (ev.acquittee || ev.derogation) {
            if (ev.acteur_acquittement_id.empty()) {
                ev.acteur_acquittement_id = actor.id;
            }
            if (ev.date_acquittement_iso.empty()) {
                ev.date_acquittement_iso = now_iso;
            }
        }
    }

    examen.statut = StatutExamen::VALIDE;
    examen.medecin_prescripteur_id = actor.id;
    examen.medecin_prescripteur_nom = actor.nom;
    examen.date_signature_iso = now_iso;
    examen.evaluations = evals;
    return true;
}

std::map<std::string, Reference> load_references(const std::string& path) {
    std::map<std::string, Reference> out;
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return out;
    }
    for (const QJsonValue& v : QJsonDocument::fromJson(file.readAll()).array()) {
        const QJsonObject o = v.toObject();
        Reference r;
        r.key = o.value("key").toString().toStdString();
        r.citation = o.value("citation_vancouver").toString().toStdString();
        r.doi = o.value("doi").toString().toStdString();
        r.pmid = o.value("pmid").toString().toStdString();
        r.note = o.value("note").toString().toStdString();
        r.verified = o.value("verified").toBool();
        out[r.key] = r;
    }
    return out;
}

} // namespace ines::rules
