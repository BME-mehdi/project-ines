#pragma once

#include "core/domain/types.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ines::math {

/// Converts serum creatinine from umol/L to mg/dL (umol_l / 88.4).
double creatinine_umol_to_mg_dl(double umol_l);

/// Computes adult relative eGFR (mL/min/1.73 m^2) via the race-free CKD-EPI 2021 equation.
double compute_ckd_epi_2021(double creatinine_umol_l, int age_years, ines::domain::Sexe sexe);

/// Computes pediatric relative eGFR (mL/min/1.73 m^2) via the Revised Schwartz 2009 equation.
double compute_revised_schwartz_2009(double creatinine_umol_l, double height_cm);

/// Computes body surface area (m^2) via the Mosteller formula.
double compute_mosteller_bsa(double weight_kg, double height_cm);

/// Computes relative eGFR (mL/min/1.73 m^2), selecting Schwartz (< 18 y) or CKD-EPI 2021 (>= 18 y).
double compute_relative_egfr(double creatinine_umol_l,
                             int age_years,
                             ines::domain::Sexe sexe,
                             std::optional<double> height_cm);

/// Converts relative eGFR (mL/min/1.73 m^2) to absolute eGFR (mL/min) using Mosteller BSA.
double compute_absolute_egfr(double relative_egfr, double weight_kg, double height_cm);

/// Populates patient.dossier.bilan_renal.edfg_relatif, edfg_absolu (if height & weight valid), and formule.
void update_patient_renal_calculations(ines::domain::Patient& patient);

/// Computes total iodine load in grams from contrast volume (mL) and concentration (mg I/mL).
double compute_iodine_dose_g(double volume_ml, double concentration_mg_i_ml);

/// Computes contrast injection duration in seconds from volume (mL) and flow rate (mL/s).
double compute_injection_duration_s(double volume_ml, double flow_ml_s);

/// Computes CIRTACI V2.4 IV parenteral hydration range (7.0 to 15.0 mL/kg) in mL.
std::pair<double, double> compute_hydration_range_ml(double weight_kg);

/// Returns the canonical cerebral CT protocol presets matching CANONICAL_SPEC.md section 2.
std::vector<ines::domain::Protocole> default_protocols();

/// Loads protocol presets from a JSON file using Qt6Core, falling back to default_protocols() on failure.
std::vector<ines::domain::Protocole> load_protocols_from_json(const std::string& json_path);

/// Returns the canonical protocol preset for the given TypeExamen.
ines::domain::Protocole preset_for_type(ines::domain::TypeExamen type);

} // namespace ines::math
