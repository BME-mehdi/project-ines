#pragma once
// Data types of the former "digital twin" HU(t) surveillance (removed from the app in 2026-12: unvalidated).
// Kept only so injection records saved before the removal still load, re-save and export unchanged.
// The simulator itself is in git history (tag pre-ai-removal).

#include <optional>
#include <string>
#include <vector>

namespace ines::ai {

enum class InjectionDiagnosis {
    NOMINAL_INJECTION,
    EXTRAVASATION_SUSPECTED,
    PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION,
    LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS,
    SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH
};

struct InjectorTelemetry {
    std::optional<double> achieved_flow_ml_s;
    std::optional<double> peak_pressure_psi;
    bool pressure_limit_triggered = false;
};

struct TwinExpectedProfile {
    double estimated_co_l_min;
    double estimated_blood_volume_l;
    double iodine_delivery_rate_g_s;
    double total_iodine_g;
    double expected_bat_s;
    double expected_ttp_s;
    double expected_fwhm_s;
    double expected_delta_hu_peak;
    double expected_auc_hu_s;
    std::vector<double> times_s;
    std::vector<double> expected_hu;
};

struct TacSample {
    double time_s;
    double hu;
};

struct TwinSurveillanceReport {
    InjectionDiagnosis diagnosis;
    std::string severity; // "INFO", "WARNING", "CRITICAL"
    double confidence;
    TwinExpectedProfile expected;
    std::optional<double> observed_bat_s;
    double observed_ttp_s;
    double observed_fwhm_s;
    double observed_delta_hu_peak;
    double observed_auc_hu_s;
    double peak_ratio;
    double auc_ratio;
    double bat_delay_s;
    double fwhm_ratio;
    double rmse_hu;
    bool truncated_at_end;
    std::vector<std::string> recommended_actions;
};

} // namespace ines::ai
