#include "rules_engine.hpp"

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
    const auto& patient = examen.patient;
    const auto& bilan = patient.dossier.bilan_renal;
    if (bilan.edfg_relatif.has_value()) {
        return bilan.edfg_relatif;
    }
    if (!bilan.creatinine_umol_l.has_value() || *bilan.creatinine_umol_l <= 0.0) {
        return std::nullopt;
    }
    const double scr_mg_dl = *bilan.creatinine_umol_l / 88.4;
    if (patient.age_ans >= 18) {
        const bool female = (patient.sexe == Sexe::FEMININ);
        const double kappa = female ? 0.7 : 0.9;
        const double alpha = female ? -0.241 : -0.302;
        const double f_sex = female ? 1.012 : 1.000;
        const double ratio = scr_mg_dl / kappa;
        return 142.0 *
               std::pow(std::min(ratio, 1.0), alpha) *
               std::pow(std::max(ratio, 1.0), -1.200) *
               std::pow(0.9938, static_cast<double>(patient.age_ans)) *
               f_sex;
    }
    if (patient.taille_cm.has_value() && *patient.taille_cm > 0.0) {
        return (0.413 * (*patient.taille_cm)) / scr_mg_dl;
    }
    return std::nullopt;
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
};

EvalContext build_context(const Examen& examen, const std::string& today_iso) {
    EvalContext ctx(examen, today_iso);
    const auto& dossier = examen.patient.dossier;
    const auto& allergie = dossier.allergie;
    const VoieAdministration route = examen.protocole.voie;

    ctx.egfr = resolve_egfr(examen);
    ctx.egfr_abs = resolve_egfr_abs(examen, ctx.egfr);
    ctx.bilan_age_days = resolve_bilan_age_days(examen, today_iso);

    ctx.is_hemodialysis_or_anuric_pd =
        (dossier.dialyse == DialyseType::HEMODIALYSIS ||
         dossier.dialyse == DialyseType::PERITONEAL_WITHOUT_DIURESIS);
    ctx.suspected_aki = dossier.insuffisance_renale_aigue;

    const bool route_iv_or_2nd =
        (route == VoieAdministration::INTRAVEINEUSE ||
         route == VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE);
    const bool route_1st = (route == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE);

    ctx.hydration_indicated =
        (ctx.egfr.has_value() || ctx.suspected_aki) &&
        !ctx.is_hemodialysis_or_anuric_pd &&
        ((route_iv_or_2nd && ((ctx.egfr.has_value() && *ctx.egfr < 30.0) || ctx.suspected_aki)) ||
         (route_1st && ((ctx.egfr.has_value() && *ctx.egfr < 45.0) || ctx.suspected_aki)));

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
        return examen.urgence_vitale && !bilan.creatinine_umol_l.has_value();
    }
    if (code == "R-REN-10") {
        return dossier.hypovolemie_ou_deshydratation && !ctx.hydration_indicated;
    }

    // R-DEL-01: Inter-injection delay
    if (code == "R-DEL-01") {
        if (!dossier.heures_depuis_derniere_injection_iodee.has_value()) {
            return false;
        }
        const double hours = *dossier.heures_depuis_derniere_injection_iodee;
        const bool normal_renal_window =
            (dossier.dialyse == DialyseType::NONE &&
             ctx.egfr.has_value() &&
             *ctx.egfr >= 30.0 &&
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
        if (examen.workflow_step != "TRACABILITE") {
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
    rules_ = {
        {"R-TUN-01", "Legal / Consent", "!consent_obtained && !is_vital_emergency",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "Loi 2004-63 Art. 28, 62(4°) / Décret 93-1155",
         "Consentement clinique éclairé (Décret 93-1155) / consentement tuteur légal si mineur (Loi 2004-63 Art. 28) non cochés. Si patient incapable de consentir en situation urgente de soin (Loi 2004-63 Art. 62(4°)), documenter le motif clinique avant validation."},
        {"R-TUN-02", "Legal / Emergency", "!consent_obtained && is_vital_emergency",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "Loi 2004-63 / CIRTACI",
         "Dérogation d'urgence vitale activée (ex. AVC aigu / sauvetage de vie) — base thérapeutique (Loi 2004-63 Art. 62(4°)) et traçabilité renforcée appliquées."},
        {"R-TUN-03", "Legal / Responsibility", "has_acknowledged_warnings && (clinician_id == null || override_rationale == \"\")",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "Décret 93-1155",
         "Identité du médecin prescripteur/radiologue et justification écrite obligatoires pour toute dérogation ou acquittement d'alerte."},
        {"R-DAT-01", "Data Completeness", "Missing mandatory patient, product, catheter, creatinine date, or required height",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "Deck Slide 2 / CIRTACI",
         "Base patient/examen incomplète : renseigner les champs obligatoires (y compris taille si < 18 ans ou IA 1er passage, date de créatinine, produit et calibre cathéter)."},
        {"R-ALL-01", "Allergy (Immediate)", "documented_icm_allergy && (culprit_molecule == product.molecule || skin_test_positive_for_product)",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::VITAL_EMERGENCY_ONLY,
         "CIRTACI Allergie / Lerondeau",
         "Hypersensibilité immédiate documentée à cette molécule / test cutané positif : injection contre-indiquée. Choisir une alternative validée (cluster distinct / IRM sans iode). (La prémédication ne remplace pas l'éviction.)"},
        {"R-ALL-02", "Allergy (Cross-Risk)", "documented_icm_allergy && culprit_molecule != product.molecule && !skin_test_positive_for_product",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI Allergie / Lerondeau",
         "Antécédent de réaction à un autre PCI (Grade 1–4 / EAACI) : privilégier changement de cluster (Group A <-> Group B iobitridol), vérifier le bilan allergologique cutané et assurer une surveillance stricte de 30 min avec chariot d'urgence."},
        {"R-PRO-01", "Product Osmolality", "product.osmolality_class == \"HIGH\"",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "CIRTACI V2.4",
         "Produit de haute osmolalité interdit : utiliser uniquement un PCI de basse osmolalité ou iso-osmolaire (ATC V08AB)."},
        {"R-PRO-02", "Product Concentration", "cerebral_ct_preset && product.concentration_mg_ml < 350",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "Dr DKHIL & Fiches 17–21",
         "Concentration insuffisante (< 350 mg I/mL) pour le protocole cérébral sélectionné."},
        {"R-PRO-03", "Product Expiry", "product.expiry_date != null && product.expiry_date < today",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "PCT / ANMPS",
         "Flacon périmé : remplacer par un lot valide avant validation."},
        {"R-PAR-01", "Protocol Flow Bounds", "age >= 18 && flow outside canonical preset bounds",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::VITAL_EMERGENCY_ONLY,
         "Dr DKHIL & Fiches 17–21",
         "Débit d'injection hors bornes du protocole adulte (CTP : 5–10 ; TSA/CTA : 3–4 ; Brain CT : 2–3 ; Mort encéphalique : 3,0 mL/s)."},
        {"R-PAR-02", "Protocol Volume Bounds", "age >= 18 && volume outside canonical preset bounds",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::VITAL_EMERGENCY_ONLY,
         "Dr DKHIL & Fiches 17–20",
         "Volume de PDC hors bornes de sécurité du protocole adulte (CTP : 35–50 ; TSA/CTA : 60–80 ; Brain CT : 50–80 mL)."},
        {"R-PAR-03", "ALADA / Pediatric Band", "age < 18 || reduced ALADA volume within valid band",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI ALADA / Dr DKHIL",
         "Si adulte : volume réduit cohérent avec ALADA. Si pédiatrique (< 18 ans) : vérifier l'adaptation pondérale du volume et du débit par le radiologue."},
        {"R-PAR-04", "Catheter Safety (Hard)", "age >= 18 && catheter gauge insufficient for preset or flow > 5.0 mL/s",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "Neuro Fiches 17–20",
         "Calibre de cathéter insuffisant pour ce débit (risque d'extravasation / surpression). Fiche 20 : 16 G en CTP (> 5 mL/s) ; Fiches 18–19 : 18 G en CTA ; Fiche 17 : 20 G."},
        {"R-PAR-05", "Catheter Advisory", "(CTP && flow <= 5.0 && 18G) || (TSA/CTA && 20G)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "Neuro Fiches 18–20",
         "Calibre inférieur à la recommandation optimale (16 G en CTP / 18 G en TSA-CTA). Confirmer veine antécubitale perméable et limite de pression de l'injecteur."},
        {"R-PAR-06", "Brain-Death Criteria", "BRAIN_DEATH hemodynamic, delay, automatic injector, or 2 mL/kg criteria unmet",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "Neuro Fiche 21 (SFNR)",
         "Critères SFNR de mort encéphalique non remplis (PAM > 65, diurèse > 100 mL/h, PVC 6–8, délai >= 6 h, injecteur automatique, 2 mL/kg)."},
        {"R-PAR-07", "Saline Chaser Bounds", "saline_chaser_ml > 0 && (saline_chaser_ml < 20 || saline_chaser_ml > 50)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "Pratique standard (C6)",
         "Volume du relais sérum physiologique inhabituel (20–50 mL recommandés si activé sur injecteur double-corps)."},
        {"R-REN-01", "Creatinine Screen", "!is_vital_emergency && creatinine == null && risk_factors",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VI.1",
         "Dépistage de créatininémie / DFG requis avant injection (terrain à risque : HTA, diabète, néphropathie)."},
        {"R-REN-02", "Creatinine Validity", "creatinine != null && ((acute && age_days > 7) || (!acute && age_days > 90))",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VI.2",
         "Dosage de créatinine périmé (> 7 jours si hospitalisé/aigu, > 3 mois sinon). Recontrôler avant injection hors urgence."},
        {"R-REN-03", "eGFR Risk (IV / 2nd-pass IA)", "route in [IV, IA_2ND_PASS] && !is_hemodialysis_or_anuric_pd && (egfr < 30 || suspected_aki)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §IV, §VII",
         "Risque d'IRA-PC (DFG < 30 ou IRA suspectée). Pas de contre-indication formelle : valider bénéfice/risque, vérifier alternatives, et prescrire hydratation IV 7–15 mL/kg (NaCl 0,9 % ou NaHCO3 1,4 %)."},
        {"R-REN-04", "eGFR Risk (1st-pass IA)", "route == IA_1ST_PASS && !is_hemodialysis_or_anuric_pd && (egfr < 45 || suspected_aki || ESUR ratio exceeded)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §IV, §VII.3",
         "Risque en voie artérielle 1er passage (DFG < 45, IRA, ou dépassement dose ESUR g I / DFG abs < 1,1 ou vol / DFG rel < 3 à 350 mg I/mL). Hydratation IV 7–15 mL/kg et réduction de dose requises."},
        {"R-REN-05", "Hydration Adaptation", "hydration_indicated && (heart_failure || egfr < 15 || fluid_overload_risk)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VII.1",
         "Risque de surcharge hydrosodée (IC, DFG < 15) : adapter le protocole d'hydratation IV (7–15 mL/kg) à l'état hémodynamique. (Hydratation orale non recommandée.)"},
        {"R-REN-06", "Myeloma", "myeloma && (egfr == null || egfr >= 30) && !suspected_aki",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI V2.4 §VII.2",
         "Myélome sans insuffisance rénale : pas de sur-risque d'IRA-PC ni d'hydratation systématique ; corriger une éventuelle hypercalcémie."},
        {"R-REN-07", "Hemodialysis", "dialysis_type == HEMODIALYSIS",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI V2.4 §VII.7",
         "Hémodialyse : pas de contre-indication au PCI ; ni hydratation IV systématique ni séance supplémentaire requise."},
        {"R-REN-08", "Peritoneal Dialysis", "dialysis_type == PERITONEAL_WITH_DIURESIS",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI V2.4 §VII.7",
         "Dialyse péritonéale avec diurèse résiduelle : envisager hydratation IV pour préserver la fonction résiduelle (avis néphrologique)."},
        {"R-REN-09", "Emergency Unknown eGFR", "is_vital_emergency && creatinine == null",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VI.2",
         "Urgence vitale sans créatininémie disponible : ne pas retarder l'imagerie (ex. AVC) ; réaliser un dosage post-examen, prévoir hydratation si DFG < 30 découvert et suspendre la metformine 48 h le cas échéant."},
        {"R-REN-10", "Marked Dehydration", "hypovolemia_or_dehydration && !hydration_indicated",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §III",
         "Déshydratation marquée (facteur de risque indépendant d'IRA-PC) : corriger la volémie par hydratation parentérale adaptée avant/pendant l'examen."},
        {"R-DEL-01", "Inter-Injection Delay", "hours_since_last_icm < 4 (eGFR >= 30) or < 48 (eGFR < 30 or dialysis)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VII.5",
         "Délai minimal entre deux injections iodées non respecté (4 h si DFG >= 30 ; 48 h si DFG < 30 ou dialyse). Confirmer si protocole neurovasculaire séquentiel urgent (TSA + CTP)."},
        {"R-MED-01", "Metformin Stop", "on_metformin && (route == IA_1ST_PASS || suspected_aki || egfr < 30)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VII.6",
         "Arrêt de la metformine le jour de l'examen pendant 48 heures (contrôle de la fonction rénale avant reprise)."},
        {"R-MED-02", "Metformin Continue", "on_metformin && route in [IV, IA_2ND_PASS] && !suspected_aki && egfr >= 30",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI V2.4 §VII.6",
         "Metformine : ne pas interrompre avant scanner injecté (DFG >= 30 sans IRA)."},
        {"R-MED-03", "NSAIDs", "on_nsaids && (suspected_aki || egfr < 30)",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VII.6",
         "AINS contre-indiqués en MRC stade IV/V (DFG < 30) ; suspension recommandée selon bénéfice/risque."},
        {"R-MED-04", "ACEi / ARB", "on_acei_arb && hypovolemia_or_dehydration",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CIRTACI V2.4 §VII.6",
         "IEC / ARA2 en contexte d'hypovolémie / déshydratation : évaluer suspension temporaire et corriger la volémie. (Pas d'arrêt systématique si normovolémique.)"},
        {"R-MED-05", "Diuretics", "on_diuretics && (egfr < 30 || hypovolemia_or_dehydration)",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI V2.4 §VII.6",
         "Diurétiques : décision individualisée selon risque d'IRA-PC vs. surcharge hydrosodée."},
        {"R-TRA-01", "Post-Injection Safety", "validated == true",
         NiveauAlerte::INFORMATION, OverridablePolicy::NA,
         "CIRTACI Allergie",
         "Surveillance clinique obligatoire 30 min post-injection (chariot d'urgence disponible)."},
        {"R-TRA-02", "CNPV Incident Export", "adverse_event_occurred == true",
         NiveauAlerte::AVERTISSEMENT, OverridablePolicy::ACKNOWLEDGE,
         "CNPV (Loi 84-84)",
         "Incident ou réaction indésirable signalé : génération obligatoire de la fiche de pharmacovigilance CNPV (AdverseEvent FHIR + notification électronique/postale)."},
        {"R-TRA-03", "Traceability Sign-Off", "step == TRACABILITE && (lot_number == \"\" || actual_volume_ml <= 0)",
         NiveauAlerte::BLOQUANTE, OverridablePolicy::NO,
         "PCT / ANMPS / Loi 2000-83",
         "Numéro de lot (Medication.batch.lotNumber) et volume réellement injecté obligatoires pour clôturer et signer le rapport de traçabilité."}
    };
}

bool RulesEngine::load_from_json(const std::string& path) {
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QJsonParseError parse_error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parse_error);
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

} // namespace ines::rules
