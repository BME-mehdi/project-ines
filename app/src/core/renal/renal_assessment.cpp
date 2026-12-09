#include "core/renal/renal_assessment.hpp"

#include "core/math/clinical_math.hpp"

#include <QDate>
#include <QDateTime>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ines::renal {

using ines::domain::DialyseType;
using ines::domain::Examen;
using ines::domain::VoieAdministration;

namespace {

constexpr double kDeltaKdigoUmol = 26.5;   // 0.3 mg/dL
constexpr double kStade3Umol = 353.6;      // 4.0 mg/dL

std::string fmt(const char* pattern, double v) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), pattern, v);
    return buf;
}

std::optional<double> heures_iso(const std::string& iso) {
    const QString s = QString::fromStdString(iso);
    QDateTime dt = QDateTime::fromString(s, Qt::ISODate);
    if (!dt.isValid()) dt = QDateTime::fromString(s.left(10) + QStringLiteral("T00:00:00"), Qt::ISODate);
    if (!dt.isValid()) return std::nullopt;
    return static_cast<double>(dt.toSecsSinceEpoch()) / 3600.0;
}

bool route_iv_ou_2e(VoieAdministration v) {
    return v == VoieAdministration::INTRAVEINEUSE || v == VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE;
}

bool hd_ou_dp_anurique(DialyseType d) {
    return d == DialyseType::HEMODIALYSIS || d == DialyseType::PERITONEAL_WITHOUT_DIURESIS;
}

double concentration_actuelle(const Examen& ex) {
    return ex.produit.has_value() ? ex.produit->concentration_mg_i_ml : 350.0;
}

} // namespace

// ---------- R1 ----------

std::optional<double> dfg_relatif(const Examen& examen) {
    const auto& patient = examen.patient;
    const auto& bilan = patient.dossier.bilan_renal;
    if (bilan.edfg_relatif.has_value()) return bilan.edfg_relatif;
    if (!bilan.creatinine_umol_l.has_value() || *bilan.creatinine_umol_l <= 0.0) return std::nullopt;
    if (patient.age_ans < 0) return std::nullopt;  // age not entered yet
    if (patient.age_ans < 18 && (!patient.taille_cm.has_value() || *patient.taille_cm <= 0.0)) {
        return std::nullopt;
    }
    return ines::math::compute_relative_egfr(*bilan.creatinine_umol_l, patient.age_ans, patient.sexe,
                                              patient.taille_cm);
}

BandeDFG bande_dfg(std::optional<double> egfr, DialyseType dialyse) {
    if (dialyse != DialyseType::NONE) return BandeDFG::DIALYSE;
    if (!egfr.has_value()) return BandeDFG::INCONNU;
    if (*egfr >= 45.0) return BandeDFG::SUP_EGAL_45;
    if (*egfr >= 30.0) return BandeDFG::DE_30_A_44;
    return BandeDFG::INF_30;
}

std::string libelle_bande(BandeDFG bande) {
    switch (bande) {
        case BandeDFG::SUP_EGAL_45: return "DFGe ≥ 45";
        case BandeDFG::DE_30_A_44:  return "DFGe 30–44";
        case BandeDFG::INF_30:      return "DFGe < 30";
        case BandeDFG::DIALYSE:     return "Dialyse";
        case BandeDFG::INCONNU:     return "DFGe inconnu";
    }
    return "DFGe inconnu";
}

// ---------- R2 ----------

ResultatKdigo evaluer_kdigo(std::vector<PointCreatinine> points, double fenetre_delta_h, double fenetre_ratio_h) {
    ResultatKdigo r;
    if (points.size() < 2) return r;
    std::sort(points.begin(), points.end(),
              [](const auto& a, const auto& b) { return a.heure_h < b.heure_h; });
    const auto& last = points.back();
    r.derniere_umol_l = last.creatinine_umol_l;

    double min_delta = last.creatinine_umol_l;
    double min_ratio = last.creatinine_umol_l;
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const double dt = last.heure_h - points[i].heure_h;
        if (dt <= fenetre_delta_h) min_delta = std::min(min_delta, points[i].creatinine_umol_l);
        if (dt <= fenetre_ratio_h) min_ratio = std::min(min_ratio, points[i].creatinine_umol_l);
    }
    r.reference_umol_l = min_ratio;
    r.delta_umol_l = last.creatinine_umol_l - min_delta;
    r.ratio = min_ratio > 0.0 ? last.creatinine_umol_l / min_ratio : 0.0;

    const bool par_delta = r.delta_umol_l >= kDeltaKdigoUmol;
    const bool par_ratio = r.ratio >= 1.5;
    r.ira = par_delta || par_ratio;
    if (!r.ira) return r;

    if (r.ratio >= 3.0 || last.creatinine_umol_l >= kStade3Umol) r.stade = 3;
    else if (r.ratio >= 2.0) r.stade = 2;
    else r.stade = 1;

    if (par_delta && par_ratio) r.critere = "hausse ≥ 26,5 µmol/L et ≥ 1,5× la valeur de base";
    else if (par_delta) r.critere = "hausse ≥ 26,5 µmol/L";
    else r.critere = "hausse ≥ 1,5× la valeur de base";
    return r;
}

ResultatKdigo evaluer_kdigo_historique(const std::vector<ines::domain::MesureCreatinine>& historique) {
    std::vector<PointCreatinine> pts;
    for (const auto& m : historique) {
        const auto h = heures_iso(m.date_heure_iso);
        if (h.has_value() && m.creatinine_umol_l > 0.0) pts.push_back({*h, m.creatinine_umol_l});
    }
    return evaluer_kdigo(std::move(pts));
}

ResultatKdigo evaluer_suivi_post_contraste(double reference_umol_l, double controle_umol_l, double heures) {
    // CIRTACI V2.4 §II: both criteria apply within 48–72 h after the injection.
    const double fenetre = std::max(72.0, heures);
    return evaluer_kdigo({{0.0, reference_umol_l}, {heures, controle_umol_l}}, fenetre, fenetre);
}

std::optional<double> dfg_cinetique_chen(double cr0, double crt, double heures, double cr_ss, double dfg_ss,
                                         double hausse_max_jour) {
    if (cr0 <= 0.0 || crt <= 0.0 || heures <= 0.0 || cr_ss <= 0.0 || dfg_ss <= 0.0 || hausse_max_jour <= 0.0) {
        return std::nullopt;
    }
    const double moyenne = (cr0 + crt) / 2.0;
    const double jours = heures / 24.0;
    const double k = (cr_ss * dfg_ss / moyenne) * (1.0 - (crt - cr0) / (hausse_max_jour * jours));
    return std::max(0.0, k);
}

double hausse_max_defaut_umol_l_jour(double cr_ss, double dfg_ss, double poids_kg) {
    // generation (µmol/L × mL/min → per day) / volume (mL); volume = 0.5 L/kg
    if (poids_kg <= 0.0) return 0.0;
    return cr_ss * dfg_ss * 1440.0 / (0.5 * poids_kg * 1000.0);
}

std::optional<double> dfg_cinetique_historique(const Examen& examen) {
    const auto& hist = examen.patient.dossier.historique_creatinine;
    std::vector<std::pair<double, double>> pts;
    for (const auto& m : hist) {
        const auto h = heures_iso(m.date_heure_iso);
        if (h.has_value() && m.creatinine_umol_l > 0.0) pts.emplace_back(*h, m.creatinine_umol_l);
    }
    if (pts.size() < 2) return std::nullopt;
    std::sort(pts.begin(), pts.end());
    const auto& p = examen.patient;
    const double cr_ss = pts.front().second;
    if (p.age_ans < 0) return std::nullopt;  // age not entered yet
    if (p.age_ans < 18 && (!p.taille_cm.has_value() || *p.taille_cm <= 0.0)) return std::nullopt;
    const double dfg_ss = ines::math::compute_relative_egfr(cr_ss, p.age_ans, p.sexe, p.taille_cm);
    return dfg_cinetique_chen(pts.front().second, pts.back().second, pts.back().first - pts.front().first,
                              cr_ss, dfg_ss, hausse_max_defaut_umol_l_jour(cr_ss, dfg_ss, p.poids_kg));
}

// ---------- R4 ledger ----------

double cumul_iode_72h_g(const std::vector<ines::domain::InjectionAnterieure>& anterieures,
                        double volume_actuel_ml, double concentration_actuelle_mg_i_ml) {
    double total = volume_actuel_ml * concentration_actuelle_mg_i_ml / 1000.0;
    for (const auto& inj : anterieures) {
        if (inj.heures_avant >= 0.0 && inj.heures_avant <= 72.0) {
            total += inj.volume_ml * inj.concentration_mg_i_ml / 1000.0;
        }
    }
    return total;
}

std::optional<double> heures_depuis_derniere_injection(const ines::domain::DossierMedical& dossier) {
    std::optional<double> h = dossier.heures_depuis_derniere_injection_iodee;
    for (const auto& inj : dossier.injections_72h) {
        if (inj.meme_seance) continue; // one exam session, not a second exam
        if (!h.has_value() || inj.heures_avant < *h) h = inj.heures_avant;
    }
    return h;
}

// ---------- R3 ----------

bool ira_connue_ou_detectee(const Examen& examen) {
    return examen.patient.dossier.insuffisance_renale_aigue ||
           evaluer_kdigo_historique(examen.patient.dossier.historique_creatinine).ira;
}

std::vector<FacteurRisque> profil_risque(const Examen& examen) {
    const auto& p = examen.patient;
    const auto& d = p.dossier;
    const auto egfr = dfg_relatif(examen);
    const auto voie = examen.protocole.voie;
    const bool ia1 = voie == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE;
    const double seuil = ia1 ? 45.0 : 30.0;
    const auto h_inj = heures_depuis_derniere_injection(d);

    std::vector<FacteurRisque> f;
    f.push_back({ia1 ? "Insuffisance rénale chronique : DFGe < 45 (IA 1er passage)"
                     : "Insuffisance rénale chronique : DFGe < 30 (voie IV)",
                 egfr.has_value() && *egfr < seuil && d.dialyse == DialyseType::NONE, true,
                 "Seuil de risque d'IRA-PC selon la voie d'administration.", "CIRTACI-REIN-2.4"});
    f.push_back({"IRA connue ou suspectée (dont détection KDIGO sur l'historique)",
                 ira_connue_ou_detectee(examen), true,
                 "Facteur de risque majeur ; le DFGe n'est pas fiable si la créatinine n'est pas stable.",
                 "CIRTACI-REIN-2.4"});
    f.push_back({"Déshydratation marquée", d.hypovolemie_ou_deshydratation, true,
                 "Facteur de risque lié au patient.", "CIRTACI-REIN-2.4"});
    f.push_back({"Injection intra-artérielle de 1er passage", ia1, true,
                 "Facteur lié à la procédure (hors scanner, mode angiographie).", "CIRTACI-REIN-2.4"});
    f.push_back({"Injections multiples dans les 48–72 h", h_inj.has_value() && *h_inj <= 72.0, true,
                 "Facteur lié à la procédure.", "CIRTACI-REIN-2.4"});
    f.push_back({"Réanimation avec DFGe < 45", d.reanimation && egfr.has_value() && *egfr < 45.0, true,
                 "Retenu par l'ESUR 2018 (niveau de preuve C), non repris par la fiche CIRTACI : information.",
                 "ESUR-PCAKI-1"});

    f.push_back({"Diabète", d.diabete, false,
                 "Pas un facteur indépendant ; question de dépistage (peut révéler une IRC méconnue).",
                 "CIRTACI-REIN-2.4"});
    f.push_back({"Hypertension artérielle", d.hypertension, false,
                 "Pas un facteur indépendant ; question de dépistage d'une IRC méconnue.", "CIRTACI-REIN-2.4"});
    f.push_back({"Âge", p.age_ans >= 70, false,
                 "L'âge n'est pas retenu comme facteur de risque indépendant.", "CIRTACI-REIN-2.4"});
    f.push_back({"Metformine", d.metformine, false,
                 "Pas un facteur de risque d'IRA-PC ; gestion du traitement selon DFGe et voie.",
                 "CIRTACI-REIN-2.4"});
    f.push_back({"Myélome sans insuffisance rénale", d.myelome, false,
                 "Pas à risque sans insuffisance rénale ; corriger une hypercalcémie.", "CIRTACI-REIN-2.4"});
    return f;
}

// ---------- R4–R7 ----------

bool hydratation_indiquee(const Examen& examen) {
    const auto& d = examen.patient.dossier;
    if (hd_ou_dp_anurique(d.dialyse)) return false;
    const auto egfr = dfg_relatif(examen);
    const bool ira = ira_connue_ou_detectee(examen);
    const auto voie = examen.protocole.voie;
    if (route_iv_ou_2e(voie)) return ira || (egfr.has_value() && *egfr < 30.0);
    return ira || (egfr.has_value() && *egfr < 45.0);
}

bool suivi_creatinine_indique(const Examen& examen) {
    const auto& d = examen.patient.dossier;
    if (hd_ou_dp_anurique(d.dialyse)) return false;
    const auto egfr = dfg_relatif(examen);
    const bool sans_creat = !d.bilan_renal.creatinine_umol_l.has_value();
    return hydratation_indiquee(examen) || d.hypovolemie_ou_deshydratation ||
           (examen.urgence_vitale && sans_creat) ||
           (d.reanimation && egfr.has_value() && *egfr < 45.0);
}

PlanPrevention plan_prevention(const Examen& examen) {
    PlanPrevention plan;
    const auto& p = examen.patient;
    const auto& d = p.dossier;
    const auto egfr = dfg_relatif(examen);
    const bool ira = ira_connue_ou_detectee(examen);
    const auto voie = examen.protocole.voie;
    auto add = [&](std::string t, const char* key) { plan.lignes.push_back({std::move(t), key}); };

    // Hydration
    plan.hydratation = hydratation_indiquee(examen);
    if (plan.hydratation) {
        const auto [lo, hi] = ines::math::compute_hydration_range_ml(p.poids_kg);
        plan.hydratation_min_ml = lo;
        plan.hydratation_max_ml = hi;
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "Hydratation IV 7–15 mL/kg : %.0f–%.0f mL de NaCl 0,9 %% ou NaHCO3 1,4 %%, "
                      "à répartir avant, pendant et après l'injection. Hydratation orale non recommandée.",
                      lo, hi);
        add(buf, "CIRTACI-REIN-2.4");
        if (d.insuffisance_cardiaque || (egfr.has_value() && *egfr < 15.0) || d.risque_surcharge_hydrosodee) {
            add("Adapter l'hydratation (insuffisance cardiaque, DFGe < 15 ou risque de surcharge) — "
                "avis clinicien/néphrologue.", "CIRTACI-REIN-2.4");
        }
        add("Aucune prémédication médicamenteuse n'a montré d'efficacité pour prévenir l'IRA-PC.",
            "CIRTACI-REIN-2.4");
    }
    if (d.dialyse == DialyseType::HEMODIALYSIS) {
        add("Hémodialyse : pas d'hydratation, pas de séance supplémentaire ni d'ajustement.", "CIRTACI-REIN-2.4");
    } else if (d.dialyse == DialyseType::PERITONEAL_WITH_DIURESIS) {
        add("Dialyse péritonéale avec diurèse : une hydratation IV peut être proposée (contacter le néphrologue).",
            "CIRTACI-REIN-2.4");
    }
    if (d.reanimation && egfr.has_value() && *egfr >= 30.0 && *egfr < 45.0 && route_iv_ou_2e(voie)) {
        add("Réanimation avec DFGe 30–44 : l'ESUR 2018 recommande des mesures préventives (niveau C) ; "
            "non repris par la fiche CIRTACI — décision du clinicien.", "ESUR-PCAKI-1");
    }

    // Drugs
    if (d.metformine) {
        const bool stop = voie == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE || ira ||
                          (egfr.has_value() && *egfr < 30.0);
        add(stop ? "Metformine : arrêt le jour de l'examen pendant 48 h."
                 : "Metformine : poursuite (DFGe ≥ 30, voie IV, pas d'IRA).",
            "CIRTACI-REIN-2.4");
    }
    if (d.ains && (ira || (egfr.has_value() && *egfr < 30.0))) {
        add("AINS : contre-indiqués en IRC stade IV–V ; suspension selon le rapport bénéfice/risque.",
            "CIRTACI-REIN-2.4");
    }
    if (d.iec_ara2 && d.hypovolemie_ou_deshydratation) {
        add("IEC/ARA2 : arrêt à discuter en cas d'hypovolémie (sinon pas d'arrêt).", "CIRTACI-REIN-2.4");
    }
    if (d.diuretiques) {
        add("Diurétiques : décision individualisée (risque d'IRA-PC vs surcharge hydrosodée).", "CIRTACI-REIN-2.4");
    }

    // Delay between injections
    const bool delai_long = d.dialyse != DialyseType::NONE || (egfr.has_value() && *egfr < 30.0);
    plan.delai_min_h = delai_long ? 48.0 : 4.0;
    add(delai_long ? "Délai minimal avant une nouvelle injection iodée : 48 h (DFGe < 30 ou dialyse)."
                   : "Délai minimal avant une nouvelle injection iodée : 4 h.",
        "CIRTACI-REIN-2.4");

    // Ledger
    plan.cumul_iode_g = cumul_iode_72h_g(d.injections_72h, examen.protocole.volume_ml, concentration_actuelle(examen));
    if (!d.injections_72h.empty()) {
        add(fmt("Iode cumulé sur 72 h (examen prévu inclus) : %.1f g.", plan.cumul_iode_g), "CIRTACI-REIN-2.4");
    }

    // Follow-up
    plan.suivi_creatinine = suivi_creatinine_indique(examen);
    if (plan.suivi_creatinine) {
        add(examen.urgence_vitale && !d.bilan_renal.creatinine_umol_l.has_value()
                ? "Créatinine en attente : dosage dès que possible puis contrôle à 48–72 h."
                : "Créatinine de contrôle à 48–72 h après l'injection.",
            "CIRTACI-REIN-2.4");
    }

    // Low kV (Information only)
    plan.conseil_bas_kv = route_iv_ou_2e(voie) && (ira || (egfr.has_value() && *egfr < 30.0)) &&
                          d.dialyse == DialyseType::NONE;
    if (plan.conseil_bas_kv) {
        add("À discuter avec le radiologue/physicien : basse tension (80–100 kV) avec réduction "
            "proportionnelle de l'iode. Ne modifie pas le protocole.", "LOWKV-2011");
    }
    return plan;
}

} // namespace ines::renal
