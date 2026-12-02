#pragma once

#include "core/domain/types.hpp"

#include <optional>
#include <string>
#include <vector>

/// Renal-risk logic for the IRA post-contraste pivot (R1–R7).
/// Pure functions: they inform and calculate, they never change the protocol.
namespace ines::renal {

// ---------- R1: eGFR ----------

/// Relative eGFR (mL/min/1.73 m²): stored value, else CKD-EPI 2021 (≥ 18 y) or Schwartz 2009 (< 18 y, needs height).
std::optional<double> dfg_relatif(const ines::domain::Examen& examen);

enum class BandeDFG { SUP_EGAL_45, DE_30_A_44, INF_30, DIALYSE, INCONNU };

BandeDFG bande_dfg(std::optional<double> egfr, ines::domain::DialyseType dialyse);
std::string libelle_bande(BandeDFG bande);

// ---------- R2: AKI in progress (KDIGO 2012) ----------

struct PointCreatinine {
    double heure_h = 0.0; // hours from any fixed origin
    double creatinine_umol_l = 0.0;
};

struct ResultatKdigo {
    bool ira = false;
    int stade = 0;                 // 0 = no AKI, 1..3
    double ratio = 0.0;            // latest / lowest value in the ratio window
    double delta_umol_l = 0.0;     // latest - lowest value in the delta window
    double reference_umol_l = 0.0; // lowest value in the ratio window
    double derniere_umol_l = 0.0;
    std::string critere;           // human-readable criterion that fired
};

/// KDIGO 2012: rise ≥ 26.5 µmol/L within `fenetre_delta_h`, or ≥ 1.5× the lowest value within `fenetre_ratio_h`.
/// Stage 3 also if the latest value ≥ 353.6 µmol/L (4.0 mg/dL) with an AKI. Renal replacement is not modelled.
ResultatKdigo evaluer_kdigo(std::vector<PointCreatinine> points,
                            double fenetre_delta_h = 48.0,
                            double fenetre_ratio_h = 168.0);

/// Same, from dated history (ISO date-times). Pre-exam detection: 48 h / 7 days (KDIGO 2012).
ResultatKdigo evaluer_kdigo_historique(const std::vector<ines::domain::MesureCreatinine>& historique);

/// Post-exam check (CIRTACI V2.4 §II): rise ≥ 26.5 µmol/L or ≥ 1.5× baseline within 48–72 h of the injection.
ResultatKdigo evaluer_suivi_post_contraste(double reference_umol_l, double controle_umol_l, double heures);

/// Chen 2013 algebraic kinetic GFR (as restated by Chen & Chiaramonte, Kidney Med 2019, eq. 8):
/// KeGFR = (SScr × eGFR_ss / meanCr) × (1 − ΔCr / (ΔCrmax/day × Δt_days)). Information only.
std::optional<double> dfg_cinetique_chen(double cr0_umol_l,
                                         double crt_umol_l,
                                         double heures,
                                         double cr_etat_stable_umol_l,
                                         double dfg_etat_stable,
                                         double hausse_max_umol_l_jour);

/// Default max daily creatinine rise if anuric = generation / volume (Chen & Chiaramonte 2019),
/// with volume = 0.5 L/kg as in their worked example. Exposed so the clinician can override it.
double hausse_max_defaut_umol_l_jour(double cr_etat_stable_umol_l, double dfg_etat_stable, double poids_kg);

/// Convenience: kinetic eGFR from the first and last points of the history, or nullopt if < 2 points.
std::optional<double> dfg_cinetique_historique(const ines::domain::Examen& examen);

// ---------- R4: cumulative iodine ----------

/// Grams of iodine injected within the last 72 h plus the planned injection.
double cumul_iode_72h_g(const std::vector<ines::domain::InjectionAnterieure>& anterieures,
                        double volume_actuel_ml,
                        double concentration_actuelle_mg_i_ml);

/// Hours since the most recent previous injection (field or 72 h list, same-session acquisitions excluded), if known.
std::optional<double> heures_depuis_derniere_injection(const ines::domain::DossierMedical& dossier);

// ---------- R3: risk profile ----------

struct FacteurRisque {
    std::string libelle;
    bool present = false;
    bool independant = true; // false = "évalué mais non facteur indépendant"
    std::string explication;
    std::string source_key;
};

/// True if the patient has a known or suspected AKI (checkbox or KDIGO on the history).
bool ira_connue_ou_detectee(const ines::domain::Examen& examen);

std::vector<FacteurRisque> profil_risque(const ines::domain::Examen& examen);

// ---------- R4 / R5 / R6 / R7: prevention plan ----------

struct LignePlan {
    std::string texte;
    std::string source_key;
};

struct PlanPrevention {
    bool hydratation = false;
    double hydratation_min_ml = 0.0;
    double hydratation_max_ml = 0.0;
    double delai_min_h = 4.0;
    double cumul_iode_g = 0.0;
    bool suivi_creatinine = false;
    bool conseil_bas_kv = false;
    std::vector<LignePlan> lignes;
};

/// Hydration indicated per CIRTACI V2.4 (IV/IA 2nd pass eGFR < 30, IA 1st pass < 45, or AKI; not HD/anuric PD).
bool hydratation_indiquee(const ines::domain::Examen& examen);

/// Post-exam creatinine at 48–72 h is advised (at-risk patient, or emergency without creatinine).
bool suivi_creatinine_indique(const ines::domain::Examen& examen);

PlanPrevention plan_prevention(const ines::domain::Examen& examen);

} // namespace ines::renal
