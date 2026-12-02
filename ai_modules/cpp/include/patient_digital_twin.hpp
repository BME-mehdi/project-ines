#pragma once

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ines::ai {

enum class HemodynamicState { NORMAL, HEART_FAILURE_LOW_CO, HYPERDYNAMIC };

enum class InjectionDiagnosis {
    NOMINAL_INJECTION,
    EXTRAVASATION_SUSPECTED,
    PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION,
    LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS,
    SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH
};

struct PatientTwinInput {
    double age_years;
    char sex; // 'M' or 'F'
    double weight_kg;
    double height_cm;
    HemodynamicState hemodynamic_state = HemodynamicState::NORMAL;
    double baseline_arterial_hu = 42.0;
};

struct PlannedProtocolInput {
    std::string exam_type; // "CTP", "TSA_CTA", or "AUTRE_CT"
    double volume_ml;
    double flow_rate_ml_s;
    double concentration_mg_ml;
    double saline_chaser_ml;
    int catheter_gauge;
    double acquisition_window_s;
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

class PatientDigitalTwin {
public:
    static std::pair<double, double> estimate_physiology(const PatientTwinInput& patient) {
        if (patient.age_years < 0.0 || patient.weight_kg <= 0.0 || patient.height_cm <= 0.0) {
            throw std::invalid_argument("Invalid patient anthropometrics (age >= 0, weight > 0, height > 0 required).");
        }
        if (patient.sex != 'M' && patient.sex != 'm' && patient.sex != 'F' && patient.sex != 'f') {
            throw std::invalid_argument("sex must be 'M' or 'F'.");
        }

        const double bv_per_kg = (patient.sex == 'M' || patient.sex == 'm') ? 70.0 : 65.0;
        const double blood_vol_l = std::max(2.5, (patient.weight_kg * bv_per_kg) / 1000.0);

        const double bsa = std::sqrt((patient.height_cm * patient.weight_kg) / 3600.0);
        const double age_factor = std::max(0.78, 1.0 - std::max(0.0, patient.age_years - 40.0) * 0.004);
        double co = 3.05 * bsa * age_factor;

        if (patient.hemodynamic_state == HemodynamicState::HEART_FAILURE_LOW_CO) {
            co *= 0.62;
        } else if (patient.hemodynamic_state == HemodynamicState::HYPERDYNAMIC) {
            co *= 1.25;
        }
        return {blood_vol_l, std::max(2.0, co)};
    }

    static TwinExpectedProfile build_curve(
        const PatientTwinInput& patient,
        const PlannedProtocolInput& protocol,
        double dt_s = 1.0) {

        validate_inputs(patient, protocol, dt_s);

        const auto [blood_vol_l, co_l_min] = estimate_physiology(patient);
        const double co_ml_s = (co_l_min * 1000.0) / 60.0;

        const double inj_dur_s = protocol.volume_ml / protocol.flow_rate_ml_s;
        const double idr_g_s = (protocol.concentration_mg_ml * protocol.flow_rate_ml_s) / 1000.0;
        const double total_iodine_g = (protocol.concentration_mg_ml * protocol.volume_ml) / 1000.0;

        const double chaser_compaction = (protocol.saline_chaser_ml >= 20.0) ? 1.06 : 0.92;
        constexpr double kHuPerMgMl = 26.0;
        constexpr double kCoRef = 5.5;
        const double site_offset_s = (protocol.exam_type == "CTP") ? 0.0 : -1.5;
        const double bat_exp = std::max(5.0, (11.5 * (kCoRef / co_l_min)) + site_offset_s);

        const double bolus_vol_factor = std::min(1.0, inj_dur_s / 4.0);
        const double dispersion = 0.68 * std::pow(co_l_min / kCoRef, 0.15);
        const double raw_peak_mg_ml = (idr_g_s * 1000.0) / co_ml_s;
        const double delta_hu_peak = raw_peak_mg_ml * dispersion * chaser_compaction * kHuPerMgMl * bolus_vol_factor;

        constexpr double kAlpha = 2.8;
        const double fwhm_target = std::max(
            6.0,
            inj_dur_s * ((protocol.saline_chaser_ml >= 20.0) ? 1.12 : 1.28) * std::pow(kCoRef / co_l_min, 0.45)
        );
        const double beta = fwhm_target / 3.76;
        const double ttp_exp = bat_exp + kAlpha * beta;
        const double recirc_amp = 0.12 * delta_hu_peak;

        const int n_steps = static_cast<int>(protocol.acquisition_window_s / dt_s) + 1;
        std::vector<double> times;
        std::vector<double> expected_hu;
        times.reserve(static_cast<std::size_t>(n_steps));
        expected_hu.reserve(static_cast<std::size_t>(n_steps));

        for (int i = 0; i < n_steps; ++i) {
            const double t = i * dt_s;
            times.push_back(t);
            const double first_pass = delta_hu_peak * gamma_variate_bolus(t, bat_exp, kAlpha, beta);
            double recirc = 0.0;
            if (t > ttp_exp) {
                recirc = recirc_amp * (1.0 - std::exp(-(t - ttp_exp) / 6.0)) * std::exp(-(t - ttp_exp) / 45.0);
            }
            expected_hu.push_back(patient.baseline_arterial_hu + first_pass + recirc);
        }

        double auc = 0.0;
        for (std::size_t i = 1; i < times.size(); ++i) {
            const double d0 = std::max(0.0, expected_hu[i - 1] - patient.baseline_arterial_hu);
            const double d1 = std::max(0.0, expected_hu[i] - patient.baseline_arterial_hu);
            auc += 0.5 * (d0 + d1) * (times[i] - times[i - 1]);
        }

        return {
            co_l_min,
            blood_vol_l,
            idr_g_s,
            total_iodine_g,
            bat_exp,
            ttp_exp,
            fwhm_target,
            delta_hu_peak,
            auc,
            std::move(times),
            std::move(expected_hu)
        };
    }

    static double interp_expected(const TwinExpectedProfile& twin, double t) {
        if (t <= twin.times_s.front()) return twin.expected_hu.front();
        if (t >= twin.times_s.back()) return twin.expected_hu.back();
        for (std::size_t i = 1; i < twin.times_s.size(); ++i) {
            if (twin.times_s[i] >= t) {
                const double w = (t - twin.times_s[i - 1]) / std::max(1e-6, twin.times_s[i] - twin.times_s[i - 1]);
                return twin.expected_hu[i - 1] + w * (twin.expected_hu[i] - twin.expected_hu[i - 1]);
            }
        }
        return twin.expected_hu.back();
    }

    static TwinSurveillanceReport diagnose(
        const PatientTwinInput& patient,
        const PlannedProtocolInput& protocol,
        std::vector<TacSample> samples,
        const InjectorTelemetry& injector = {}) {

        if (samples.size() < 4) {
            throw std::invalid_argument("At least 4 CT time-attenuation samples are required.");
        }
        std::stable_sort(samples.begin(), samples.end(), [](const auto& a, const auto& b) {
            return a.time_s < b.time_s;
        });
        if (samples.back().time_s <= samples.front().time_s) {
            throw std::invalid_argument("Observed samples must span a positive time interval.");
        }

        const auto twin = build_curve(patient, protocol, 1.0);

        const double bat_thresh = std::max(20.0, 0.12 * twin.expected_delta_hu_peak);
        double twin_bat_thresh = twin.expected_bat_s;
        for (std::size_t i = 0; i < twin.times_s.size(); ++i) {
            if ((twin.expected_hu[i] - patient.baseline_arterial_hu) >= bat_thresh) {
                twin_bat_thresh = twin.times_s[i];
                break;
            }
        }

        // Robust pre-arrival arterial baseline estimation clamped to [20, 75] HU
        std::vector<double> pre_bolus;
        const double pre_cutoff = std::max(samples.front().time_s + 1.0, twin_bat_thresh - 2.0);
        for (const auto& s : samples) {
            if (s.time_s <= pre_cutoff) pre_bolus.push_back(s.hu);
        }
        if (pre_bolus.empty()) pre_bolus.push_back(samples.front().hu);
        const double raw_baseline = compute_median(std::move(pre_bolus));
        const double obs_baseline = std::clamp(std::min(raw_baseline, patient.baseline_arterial_hu + 20.0), 20.0, 75.0);

        std::vector<double> obs_times;
        std::vector<double> obs_delta;
        obs_times.reserve(samples.size());
        obs_delta.reserve(samples.size());
        double obs_peak = 0.0;
        double obs_ttp = samples.front().time_s;
        for (const auto& s : samples) {
            obs_times.push_back(s.time_s);
            const double d = std::max(0.0, s.hu - obs_baseline);
            obs_delta.push_back(d);
            if (d > obs_peak) {
                obs_peak = d;
                obs_ttp = s.time_s;
            }
        }

        std::optional<double> obs_bat;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            if (obs_delta[i] >= bat_thresh) {
                obs_bat = samples[i].time_s;
                break;
            }
        }

        const double obs_fwhm = compute_interpolated_fwhm(obs_times, obs_delta, obs_peak);

        double obs_auc = 0.0;
        double sq_err = 0.0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const double exp_delta = std::max(0.0, interp_expected(twin, samples[i].time_s) - patient.baseline_arterial_hu);
            const double diff = obs_delta[i] - exp_delta;
            sq_err += diff * diff;
            if (i > 0) {
                obs_auc += 0.5 * (obs_delta[i - 1] + obs_delta[i]) * (samples[i].time_s - samples[i - 1].time_s);
            }
        }
        const double rmse_hu = std::sqrt(sq_err / static_cast<double>(samples.size()));

        const double peak_ratio = obs_peak / std::max(1.0, twin.expected_delta_hu_peak);
        const double auc_ratio = obs_auc / std::max(1.0, twin.expected_auc_hu_s);
        const double bat_delay_s = obs_bat.has_value() ? (*obs_bat - twin_bat_thresh) : 999.0;
        const double fwhm_ratio = (obs_fwhm > 0.0) ? (obs_fwhm / std::max(1.0, twin.expected_fwhm_s)) : 0.0;
        const double tail_fraction = obs_delta.back() / std::max(1.0, obs_peak);
        const bool truncated_at_end = (obs_peak >= 35.0) && (tail_fraction > 0.60 || obs_ttp >= samples.back().time_s - 3.0);

        const double twin_tail_fraction =
            std::max(0.0, twin.expected_hu.back() - patient.baseline_arterial_hu) / std::max(1.0, twin.expected_delta_hu_peak);
        const bool twin_truncated = (twin_tail_fraction > 0.60) || (twin.expected_ttp_s >= samples.back().time_s - 3.0);
        const bool unexpected_truncation = truncated_at_end && (!twin_truncated || bat_delay_s > 2.5 || fwhm_ratio > 1.25);

        const bool catheter_under_gauged =
            (protocol.catheter_gauge >= 20 && protocol.flow_rate_ml_s >= 5.0) ||
            (protocol.catheter_gauge >= 18 && protocol.flow_rate_ml_s > 5.0);

        InjectionDiagnosis diagnosis = InjectionDiagnosis::NOMINAL_INJECTION;
        std::string severity = "INFO";
        double confidence = 0.92;
        std::vector<std::string> actions;

        if ((obs_peak < 0.35 * twin.expected_delta_hu_peak && auc_ratio < 0.35) ||
            (injector.pressure_limit_triggered && peak_ratio < 0.55) ||
            !obs_bat.has_value()) {
            diagnosis = InjectionDiagnosis::EXTRAVASATION_SUSPECTED;
            severity = "CRITICAL";
            confidence = (injector.pressure_limit_triggered || auc_ratio < 0.25) ? 0.94 : 0.85;
            actions = {
                "Pic artériel effondré (" + fmt0(peak_ratio * 100.0) + " %, AUC " + fmt0(auc_ratio * 100.0) + " %) : inspecter immédiatement le site d'abord veineux (œdème / douleur / extravasation).",
                "NE PAS interpréter les cartes CTP (risque majeur de faux cœur ischémique / 'ghost core' par défaut de pic AIF).",
                "Assurer la surveillance locale (membre surélevé, protocole extravasation) et déclarer l'incident (Traçabilité / CNPV)."
            };
        } else if (obs_bat.has_value() &&
                   (bat_delay_s < -4.0 || (*obs_bat <= samples.front().time_s + 0.5 && obs_delta.front() > 0.25 * twin.expected_delta_hu_peak))) {
            diagnosis = InjectionDiagnosis::SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH;
            severity = "WARNING";
            confidence = 0.88;
            actions = {
                "L'acquisition CT a démarré trop tard par rapport à l'injection (ΔBAT = " + fmt1(bat_delay_s) + " s : bolus déjà arrivé).",
                "Vérifier le délai post-injection et le positionnement du ROI de suivi de bolus."
            };
        } else if ((bat_delay_s > 4.5 || fwhm_ratio > 1.40 || unexpected_truncation) &&
                   peak_ratio >= 0.40 && !injector.pressure_limit_triggered) {
            diagnosis = InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS;
            severity = "WARNING";
            confidence = 0.88;
            actions = {
                "Arrivée retardée (ΔBAT = +" + fmt1(bat_delay_s) + " s) et/ou élargissement du bolus (FWHM ×" + fmt2(fwhm_ratio) + ") évocateurs d'un bas débit cardiaque ou d'une stase veineuse.",
                "En CTP (Fiche 20 à 40 s), risque de troncature de la courbe : vérifier l'absence de troncature et privilégier une fenêtre étendue de 60-70 s.",
                "Informer le radiologue de la dispersion de l'AIF lors de la lecture des cartes TTP / Tmax / MTT."
            };
        } else if (auc_ratio < 0.68 || peak_ratio < 0.65 ||
                   (injector.peak_pressure_psi.has_value() && *injector.peak_pressure_psi > 270.0) ||
                   (injector.achieved_flow_ml_s.has_value() && *injector.achieved_flow_ml_s < 0.78 * protocol.flow_rate_ml_s)) {
            diagnosis = InjectionDiagnosis::PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION;
            severity = "WARNING";
            confidence = 0.84;
            actions = {
                "Rehaussement artériel inférieur aux prédictions du jumeau numérique (pic " + fmt0(peak_ratio * 100.0) + " %, AUC " + fmt0(auc_ratio * 100.0) + " %).",
                "Vérifier le cathéter (plicature, calibre 16 G vs 18 G), les raccords de tubulure et l'efficacité du relais sérum physiologique."
            };
            if (catheter_under_gauged) {
                actions.push_back("Alerte calibre : cathéter " + std::to_string(protocol.catheter_gauge) + " G sous-dimensionné pour " + fmt1(protocol.flow_rate_ml_s) + " mL/s.");
            }
        } else {
            actions = {
                "Injection nominale (pic " + fmt0(peak_ratio * 100.0) + " %, AUC " + fmt0(auc_ratio * 100.0) + " %, ΔBAT = " + fmt1(bat_delay_s) + " s) conforme aux prédictions du jumeau numérique.",
                "Poursuivre la surveillance clinique réglementaire de 30 minutes post-injection (CIRTACI Allergie)."
            };
        }

        return {
            diagnosis,
            severity,
            confidence,
            twin,
            obs_bat,
            obs_ttp,
            obs_fwhm,
            obs_peak,
            obs_auc,
            peak_ratio,
            auc_ratio,
            bat_delay_s,
            fwhm_ratio,
            rmse_hu,
            truncated_at_end,
            actions
        };
    }

private:
    static void validate_inputs(const PatientTwinInput& patient, const PlannedProtocolInput& protocol, double dt_s) {
        if (patient.age_years < 0.0 || patient.weight_kg <= 0.0 || patient.height_cm <= 0.0) {
            throw std::invalid_argument("Invalid patient anthropometrics.");
        }
        if (patient.sex != 'M' && patient.sex != 'm' && patient.sex != 'F' && patient.sex != 'f') {
            throw std::invalid_argument("sex must be 'M' or 'F'.");
        }
        if (protocol.exam_type != "CTP" && protocol.exam_type != "TSA_CTA" && protocol.exam_type != "AUTRE_CT") {
            throw std::invalid_argument("Unsupported exam_type: " + protocol.exam_type);
        }
        if (protocol.volume_ml <= 0.0 || protocol.flow_rate_ml_s <= 0.0 || protocol.concentration_mg_ml <= 0.0) {
            throw std::invalid_argument("volume_ml, flow_rate_ml_s, and concentration_mg_ml must be > 0.");
        }
        if (protocol.saline_chaser_ml < 0.0 || protocol.acquisition_window_s <= 0.0 || dt_s <= 0.0) {
            throw std::invalid_argument("saline_chaser_ml >= 0 and acquisition_window_s, dt_s > 0 required.");
        }
    }

    static double gamma_variate_bolus(double t, double bat, double alpha, double beta) {
        if (t <= bat) return 0.0;
        const double tau = t - bat;
        const double tau_peak = std::max(1e-3, alpha * beta);
        const double ratio = tau / tau_peak;
        return std::pow(ratio, alpha) * std::exp(alpha * (1.0 - ratio));
    }

    static double compute_median(std::vector<double> vals) {
        std::sort(vals.begin(), vals.end());
        const std::size_t n = vals.size();
        if (n % 2 == 1) return vals[n / 2];
        return 0.5 * (vals[n / 2 - 1] + vals[n / 2]);
    }

    static double compute_interpolated_fwhm(const std::vector<double>& times, const std::vector<double>& deltas, double peak) {
        if (peak < 25.0 || times.size() < 2) return 0.0;
        const double half_max = 0.5 * peak;
        const std::size_t peak_idx = static_cast<std::size_t>(
            std::distance(deltas.begin(), std::max_element(deltas.begin(), deltas.end()))
        );

        double t_left = times.front();
        bool found_left = false;
        for (std::size_t i = peak_idx; i > 0; --i) {
            if (deltas[i] >= half_max && half_max >= deltas[i - 1]) {
                const double denom = deltas[i] - deltas[i - 1];
                const double frac = (denom > 1e-9) ? (half_max - deltas[i - 1]) / denom : 0.0;
                t_left = times[i - 1] + frac * (times[i] - times[i - 1]);
                found_left = true;
                break;
            }
        }
        if (!found_left && deltas.front() >= half_max) t_left = times.front();

        double t_right = times.back();
        bool found_right = false;
        for (std::size_t i = peak_idx; i + 1 < times.size(); ++i) {
            if (deltas[i] >= half_max && half_max >= deltas[i + 1]) {
                const double denom = deltas[i] - deltas[i + 1];
                const double frac = (denom > 1e-9) ? (deltas[i] - half_max) / denom : 0.0;
                t_right = times[i] + frac * (times[i + 1] - times[i]);
                found_right = true;
                break;
            }
        }
        if (!found_right && deltas.back() >= half_max) t_right = times.back();

        return std::max(0.0, t_right - t_left);
    }

    static std::string fmt0(double v) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(0) << v;
        return oss.str();
    }
    static std::string fmt1(double v) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << v;
        return oss.str();
    }
    static std::string fmt2(double v) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2) << v;
        return oss.str();
    }
};

} // namespace ines::ai
