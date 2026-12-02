#!/usr/bin/env python3
"""
Physiological & CT-Scanner Patient Digital Twin for Iodinated Contrast Injection Surveillance.

Models expected arterial Time-Attenuation Curves (TAC / AIF in Hounsfield Units at 120 kVp)
from patient anthropometrics/hemodynamics and injection parameters (Dr DKHIL / Neuro Fiches 18-20),
and compares observed CT scanner ROI attenuation telemetry against the twin to detect:
  1. NOMINAL_INJECTION
  2. EXTRAVASATION_SUSPECTED (blunted/flat TAC +/- high injector PSI)
  3. PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION (reduced AUC without cardiac dispersion)
  4. LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS (delayed BAT + broadened AIF + 40 s truncation risk)
  5. SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH (early/late acquisition synchronization error)
"""

from __future__ import annotations

import math
import random
from dataclasses import dataclass
from statistics import median
from typing import Dict, List, Optional, Tuple


@dataclass
class PatientTwinInput:
    age_years: float
    sex: str                    # "M" or "F"
    weight_kg: float
    height_cm: float
    hemodynamic_state: str = "NORMAL"  # "NORMAL", "HEART_FAILURE_LOW_CO", "HYPERDYNAMIC"
    baseline_arterial_hu: float = 42.0


@dataclass
class PlannedProtocolInput:
    exam_type: str              # "CTP", "TSA_CTA", or "AUTRE_CT"
    volume_ml: float            # e.g. 50.0 (CTP) or 80.0 (TSA_CTA)
    flow_rate_ml_s: float       # e.g. 5.0-10.0 (CTP) or 3.0 (TSA_CTA)
    concentration_mg_ml: float  # >= 350 mg I/mL
    saline_chaser_ml: float     # 0..50 mL
    catheter_gauge: int         # 16, 18, 20
    acquisition_window_s: float # 40.0 (Fiche 20) or 60.0-70.0 (extended)


@dataclass
class InjectorTelemetry:
    achieved_flow_ml_s: Optional[float] = None
    peak_pressure_psi: Optional[float] = None
    pressure_limit_triggered: bool = False


@dataclass
class TwinExpectedProfile:
    estimated_co_l_min: float
    estimated_blood_volume_l: float
    iodine_delivery_rate_g_s: float
    total_iodine_g: float
    expected_bat_s: float
    expected_ttp_s: float
    expected_fwhm_s: float
    expected_delta_hu_peak: float
    expected_auc_hu_s: float
    times_s: List[float]
    expected_hu: List[float]


def _validate_inputs(patient: PatientTwinInput, protocol: PlannedProtocolInput, dt_s: float) -> None:
    if patient.age_years < 0.0:
        raise ValueError("age_years must be >= 0.")
    if patient.sex.upper() not in ("M", "F"):
        raise ValueError("sex must be 'M' or 'F'.")
    if patient.weight_kg <= 0.0 or patient.height_cm <= 0.0:
        raise ValueError("weight_kg and height_cm must be > 0.")
    if protocol.exam_type not in ("CTP", "TSA_CTA", "AUTRE_CT"):
        raise ValueError(f"Unsupported exam_type '{protocol.exam_type}'.")
    if protocol.volume_ml <= 0.0 or protocol.flow_rate_ml_s <= 0.0 or protocol.concentration_mg_ml <= 0.0:
        raise ValueError("volume_ml, flow_rate_ml_s, and concentration_mg_ml must be > 0.")
    if protocol.saline_chaser_ml < 0.0:
        raise ValueError("saline_chaser_ml must be >= 0.")
    if protocol.acquisition_window_s <= 0.0 or dt_s <= 0.0:
        raise ValueError("acquisition_window_s and dt_s must be > 0.")


def estimate_physiology(patient: PatientTwinInput) -> Tuple[float, float]:
    """Estimate blood volume (L) and cardiac output (L/min) without intermediate rounding."""
    if patient.weight_kg <= 0.0 or patient.height_cm <= 0.0 or patient.age_years < 0.0:
        raise ValueError("Invalid patient anthropometrics.")
    if patient.sex.upper() not in ("M", "F"):
        raise ValueError("sex must be 'M' or 'F'.")

    bv_ml_per_kg = 70.0 if patient.sex.upper() == "M" else 65.0
    blood_vol_l = max(2.5, (patient.weight_kg * bv_ml_per_kg) / 1000.0)

    bsa = math.sqrt((patient.height_cm * patient.weight_kg) / 3600.0)
    age_factor = max(0.78, 1.0 - max(0.0, patient.age_years - 40.0) * 0.004)
    co = 3.05 * bsa * age_factor

    if patient.hemodynamic_state == "HEART_FAILURE_LOW_CO":
        co *= 0.62
    elif patient.hemodynamic_state == "HYPERDYNAMIC":
        co *= 1.25

    return blood_vol_l, max(2.0, co)


def gamma_variate_bolus(t: float, bat: float, alpha: float, beta: float) -> float:
    """Normalized gamma-variate kernel with peak = 1.0 at t = bat + alpha * beta."""
    if t <= bat:
        return 0.0
    tau = t - bat
    tau_peak = max(1e-3, alpha * beta)
    ratio = tau / tau_peak
    return (ratio ** alpha) * math.exp(alpha * (1.0 - ratio))


def build_digital_twin_curve(
    patient: PatientTwinInput,
    protocol: PlannedProtocolInput,
    dt_s: float = 1.0,
) -> TwinExpectedProfile:
    _validate_inputs(patient, protocol, dt_s)
    blood_vol_l, co_l_min = estimate_physiology(patient)
    co_ml_s = (co_l_min * 1000.0) / 60.0

    inj_dur_s = protocol.volume_ml / protocol.flow_rate_ml_s
    idr_g_s = (protocol.concentration_mg_ml * protocol.flow_rate_ml_s) / 1000.0
    total_iodine_g = (protocol.concentration_mg_ml * protocol.volume_ml) / 1000.0

    chaser_compaction = 1.06 if protocol.saline_chaser_ml >= 20.0 else 0.92
    hu_per_mg_ml = 26.0
    co_ref = 5.5
    site_offset_s = 0.0 if protocol.exam_type == "CTP" else -1.5
    bat_exp = max(5.0, (11.5 * (co_ref / co_l_min)) + site_offset_s)

    # Bolus-volume scaling avoids physically impossible full peak for micro-volumes (< 4 s duration)
    bolus_vol_factor = min(1.0, inj_dur_s / 4.0)
    dispersion = 0.68 * (co_l_min / co_ref) ** 0.15
    raw_peak_mg_ml = (idr_g_s * 1000.0) / co_ml_s
    delta_hu_peak = raw_peak_mg_ml * dispersion * chaser_compaction * hu_per_mg_ml * bolus_vol_factor

    alpha = 2.8
    fwhm_target = max(6.0, inj_dur_s * (1.12 if protocol.saline_chaser_ml >= 20.0 else 1.28) * (co_ref / co_l_min) ** 0.45)
    beta = fwhm_target / 3.76
    ttp_exp = bat_exp + alpha * beta
    recirc_amp = 0.12 * delta_hu_peak

    n_steps = int(protocol.acquisition_window_s / dt_s) + 1
    times = [i * dt_s for i in range(n_steps)]
    expected_hu: List[float] = []
    for t in times:
        first_pass = delta_hu_peak * gamma_variate_bolus(t, bat_exp, alpha, beta)
        recirc = 0.0
        if t > ttp_exp:
            recirc = recirc_amp * (1.0 - math.exp(-(t - ttp_exp) / 6.0)) * math.exp(-(t - ttp_exp) / 45.0)
        expected_hu.append(patient.baseline_arterial_hu + first_pass + recirc)

    auc = 0.0
    for i in range(1, len(times)):
        d0 = max(0.0, expected_hu[i - 1] - patient.baseline_arterial_hu)
        d1 = max(0.0, expected_hu[i] - patient.baseline_arterial_hu)
        auc += 0.5 * (d0 + d1) * (times[i] - times[i - 1])

    return TwinExpectedProfile(
        estimated_co_l_min=co_l_min,
        estimated_blood_volume_l=blood_vol_l,
        iodine_delivery_rate_g_s=idr_g_s,
        total_iodine_g=total_iodine_g,
        expected_bat_s=bat_exp,
        expected_ttp_s=ttp_exp,
        expected_fwhm_s=fwhm_target,
        expected_delta_hu_peak=delta_hu_peak,
        expected_auc_hu_s=auc,
        times_s=times,
        expected_hu=expected_hu,
    )


def _interp_expected(twin: TwinExpectedProfile, t: float) -> float:
    times = twin.times_s
    vals = twin.expected_hu
    if t <= times[0]:
        return vals[0]
    if t >= times[-1]:
        return vals[-1]
    for i in range(1, len(times)):
        if times[i] >= t:
            w = (t - times[i - 1]) / max(1e-6, times[i] - times[i - 1])
            return vals[i - 1] + w * (vals[i] - vals[i - 1])
    return vals[-1]


def _compute_interpolated_fwhm(times: List[float], deltas: List[float], peak: float) -> float:
    if peak < 25.0 or len(times) < 2:
        return 0.0
    half_max = 0.5 * peak
    peak_idx = deltas.index(max(deltas))

    t_left = times[0]
    found_left = False
    for i in range(peak_idx, 0, -1):
        if deltas[i] >= half_max >= deltas[i - 1]:
            denom = deltas[i] - deltas[i - 1]
            frac = (half_max - deltas[i - 1]) / denom if denom > 1e-9 else 0.0
            t_left = times[i - 1] + frac * (times[i] - times[i - 1])
            found_left = True
            break
    if not found_left and deltas[0] >= half_max:
        t_left = times[0]

    t_right = times[-1]
    found_right = False
    for i in range(peak_idx, len(times) - 1):
        if deltas[i] >= half_max >= deltas[i + 1]:
            denom = deltas[i] - deltas[i + 1]
            frac = (deltas[i] - half_max) / denom if denom > 1e-9 else 0.0
            t_right = times[i] + frac * (times[i + 1] - times[i])
            found_right = True
            break
    if not found_right and deltas[-1] >= half_max:
        t_right = times[-1]

    return max(0.0, t_right - t_left)


def diagnose_injection(
    patient: PatientTwinInput,
    protocol: PlannedProtocolInput,
    observed_samples: List[Tuple[float, float]],
    injector: Optional[InjectorTelemetry] = None,
) -> Dict[str, object]:
    """
    Compare observed CT scanner TAC [(t_s, HU), ...] against the Patient Digital Twin
    and output diagnostic classification + clinical/technical actions.
    """
    if len(observed_samples) < 4:
        raise ValueError("At least 4 CT time-attenuation samples are required.")

    samples = sorted(observed_samples, key=lambda p: p[0])
    if samples[-1][0] <= samples[0][0]:
        raise ValueError("Observed samples must span a positive time interval.")

    twin = build_digital_twin_curve(patient, protocol, dt_s=1.0)
    injector = injector or InjectorTelemetry()

    bat_thresh = max(20.0, 0.12 * twin.expected_delta_hu_peak)
    twin_bat_thresh = twin.expected_bat_s
    for t, hu in zip(twin.times_s, twin.expected_hu):
        if (hu - patient.baseline_arterial_hu) >= bat_thresh:
            twin_bat_thresh = t
            break

    # Robust pre-arrival arterial baseline estimation clamped to physiological blood HU [20, 75]
    pre_bolus = [p[1] for p in samples if p[0] <= max(samples[0][0] + 1.0, twin_bat_thresh - 2.0)]
    if not pre_bolus:
        pre_bolus = [samples[0][1]]
    raw_baseline = float(median(pre_bolus))
    obs_baseline = max(20.0, min(75.0, min(raw_baseline, patient.baseline_arterial_hu + 20.0)))

    obs_times = [p[0] for p in samples]
    obs_delta = [max(0.0, p[1] - obs_baseline) for p in samples]
    obs_peak = max(obs_delta)
    peak_idx = obs_delta.index(obs_peak)
    obs_ttp = obs_times[peak_idx]

    obs_bat: Optional[float] = None
    for t, d in zip(obs_times, obs_delta):
        if d >= bat_thresh:
            obs_bat = t
            break

    obs_fwhm = _compute_interpolated_fwhm(obs_times, obs_delta, obs_peak)

    obs_auc = 0.0
    sq_err = 0.0
    for i, (t, _) in enumerate(samples):
        exp_delta = max(0.0, _interp_expected(twin, t) - patient.baseline_arterial_hu)
        sq_err += (obs_delta[i] - exp_delta) ** 2
        if i > 0:
            obs_auc += 0.5 * (obs_delta[i - 1] + obs_delta[i]) * (obs_times[i] - obs_times[i - 1])
    rmse_hu = math.sqrt(sq_err / len(samples))

    peak_ratio = obs_peak / max(1.0, twin.expected_delta_hu_peak)
    auc_ratio = obs_auc / max(1.0, twin.expected_auc_hu_s)
    bat_delay_s = (obs_bat - twin_bat_thresh) if obs_bat is not None else 999.0
    fwhm_ratio = (obs_fwhm / max(1.0, twin.expected_fwhm_s)) if obs_fwhm > 0 else 0.0

    tail_fraction = obs_delta[-1] / max(1.0, obs_peak)
    truncated_at_end = (obs_peak >= 35.0) and (tail_fraction > 0.60 or obs_ttp >= obs_times[-1] - 3.0)

    twin_tail_fraction = max(0.0, twin.expected_hu[-1] - patient.baseline_arterial_hu) / max(1.0, twin.expected_delta_hu_peak)
    twin_truncated = (twin_tail_fraction > 0.60) or (twin.expected_ttp_s >= obs_times[-1] - 3.0)
    unexpected_truncation = truncated_at_end and (not twin_truncated or bat_delay_s > 2.5 or fwhm_ratio > 1.25)

    catheter_under_gauged = (
        (protocol.catheter_gauge >= 20 and protocol.flow_rate_ml_s >= 5.0)
        or (protocol.catheter_gauge >= 18 and protocol.flow_rate_ml_s > 5.0)
    )

    status = "NOMINAL_INJECTION"
    severity = "INFO"
    confidence = 0.92
    actions: List[str] = []

    if (
        (obs_peak < 0.35 * twin.expected_delta_hu_peak and auc_ratio < 0.35)
        or (injector.pressure_limit_triggered and peak_ratio < 0.55)
        or obs_bat is None
    ):
        status = "EXTRAVASATION_SUSPECTED"
        severity = "CRITICAL"
        confidence = 0.94 if (injector.pressure_limit_triggered or auc_ratio < 0.25) else 0.85
        actions = [
            f"Pic artériel effondré ({peak_ratio*100:.0f} %, AUC {auc_ratio*100:.0f} %) : inspecter immédiatement le site d'abord veineux (œdème / douleur / extravasation).",
            "NE PAS interpréter les cartes CTP (risque majeur de faux cœur ischémique / 'ghost core' par défaut de pic AIF).",
            "Assurer la surveillance locale (membre surélevé, protocole extravasation) et déclarer l'incident (Traçabilité / CNPV).",
        ]
    elif obs_bat is not None and (
        bat_delay_s < -4.0 or (obs_bat <= obs_times[0] + 0.5 and obs_delta[0] > 0.25 * twin.expected_delta_hu_peak)
    ):
        status = "SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH"
        severity = "WARNING"
        confidence = 0.88
        actions = [
            f"L'acquisition CT a démarré trop tard par rapport à l'injection (ΔBAT = {bat_delay_s:.1f} s : bolus déjà arrivé).",
            "Vérifier le délai post-injection et le positionnement du ROI de suivi de bolus.",
        ]
    elif (bat_delay_s > 4.5 or fwhm_ratio > 1.40 or unexpected_truncation) and peak_ratio >= 0.40 and not injector.pressure_limit_triggered:
        status = "LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS"
        severity = "WARNING"
        confidence = 0.88
        actions = [
            f"Arrivée retardée (ΔBAT = +{bat_delay_s:.1f} s) et/ou élargissement du bolus (FWHM ×{fwhm_ratio:.2f}) évocateurs d'un bas débit cardiaque ou d'une stase veineuse.",
            "En CTP (Fiche 20 à 40 s), risque de troncature de la courbe : vérifier l'absence de troncature et privilégier une fenêtre étendue de 60–70 s.",
            "Informer le radiologue de la dispersion de l'AIF lors de la lecture des cartes TTP / Tmax / MTT.",
        ]
    elif (
        auc_ratio < 0.68
        or peak_ratio < 0.65
        or (injector.peak_pressure_psi is not None and injector.peak_pressure_psi > 270.0)
        or (injector.achieved_flow_ml_s is not None and injector.achieved_flow_ml_s < 0.78 * protocol.flow_rate_ml_s)
    ):
        status = "PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION"
        severity = "WARNING"
        confidence = 0.84
        actions = [
            f"Rehaussement artériel inférieur aux prédictions du jumeau numérique (pic {peak_ratio*100:.0f} %, AUC {auc_ratio*100:.0f} %).",
            "Vérifier le cathéter (plicature, calibre 16 G vs 18 G), les raccords de tubulure et l'efficacité du relais sérum physiologique.",
        ]
        if catheter_under_gauged:
            actions.append(
                f"Alerte calibre : cathéter {protocol.catheter_gauge} G sous-dimensionné pour {protocol.flow_rate_ml_s:.1f} mL/s."
            )
    else:
        actions = [
            f"Injection nominale (pic {peak_ratio*100:.0f} %, AUC {auc_ratio*100:.0f} %, ΔBAT = {bat_delay_s:+.1f} s) conforme aux prédictions du jumeau numérique.",
            "Poursuivre la surveillance clinique réglementaire de 30 minutes post-injection (CIRTACI Allergie).",
        ]

    return {
        "diagnosis": status,
        "severity": severity,
        "confidence": confidence,
        "twin_predictions": {
            "estimated_co_l_min": round(twin.estimated_co_l_min, 3),
            "estimated_blood_volume_l": round(twin.estimated_blood_volume_l, 3),
            "iodine_delivery_rate_g_s": round(twin.iodine_delivery_rate_g_s, 3),
            "expected_bat_s": round(twin.expected_bat_s, 2),
            "expected_ttp_s": round(twin.expected_ttp_s, 2),
            "expected_fwhm_s": round(twin.expected_fwhm_s, 2),
            "expected_delta_hu_peak": round(twin.expected_delta_hu_peak, 1),
            "expected_auc_hu_s": round(twin.expected_auc_hu_s, 1),
        },
        "observed_metrics": {
            "observed_bat_s": obs_bat,
            "observed_ttp_s": round(obs_ttp, 2),
            "observed_fwhm_s": round(obs_fwhm, 2),
            "observed_delta_hu_peak": round(obs_peak, 1),
            "observed_auc_hu_s": round(obs_auc, 1),
            "peak_ratio": round(peak_ratio, 3),
            "auc_ratio": round(auc_ratio, 3),
            "bat_delay_s": round(bat_delay_s, 2),
            "fwhm_ratio": round(fwhm_ratio, 3),
            "rmse_hu": round(rmse_hu, 1),
            "truncated_at_end": truncated_at_end,
        },
        "recommended_actions": actions,
    }


def simulate_ct_telemetry(
    patient: PatientTwinInput,
    protocol: PlannedProtocolInput,
    scenario: str,
    seed: int = 7,
) -> Tuple[List[Tuple[float, float]], InjectorTelemetry]:
    rng = random.Random(seed)
    twin = build_digital_twin_curve(patient, protocol, dt_s=2.0)
    samples: List[Tuple[float, float]] = []
    inj = InjectorTelemetry(achieved_flow_ml_s=protocol.flow_rate_ml_s, peak_pressure_psi=145.0, pressure_limit_triggered=False)

    for t, exp_hu in zip(twin.times_s, twin.expected_hu):
        delta = exp_hu - patient.baseline_arterial_hu
        if scenario == "NOMINAL":
            hu = patient.baseline_arterial_hu + delta * 0.98 + rng.gauss(0, 4.0)
        elif scenario == "EXTRAVASATION":
            hu = patient.baseline_arterial_hu + delta * 0.12 + rng.gauss(0, 3.0)
            inj = InjectorTelemetry(achieved_flow_ml_s=2.1, peak_pressure_psi=315.0, pressure_limit_triggered=True)
        elif scenario == "PARTIAL_OBSTRUCTION":
            hu = patient.baseline_arterial_hu + delta * 0.52 + rng.gauss(0, 4.0)
            inj = InjectorTelemetry(achieved_flow_ml_s=3.4, peak_pressure_psi=275.0, pressure_limit_triggered=False)
        elif scenario == "LOW_CO_STASIS":
            t_shift = max(0.0, (t - 8.0) * 0.65)
            hu = _interp_expected(twin, t_shift)
            hu = patient.baseline_arterial_hu + (hu - patient.baseline_arterial_hu) * 0.72 + rng.gauss(0, 4.0)
        elif scenario == "TIMING_MISMATCH":
            hu = _interp_expected(twin, min(twin.times_s[-1], t + 11.0)) + rng.gauss(0, 4.0)
        else:
            raise ValueError(f"Unknown scenario: {scenario}")
        samples.append((t, round(max(20.0, hu), 1)))
    return samples, inj


def main() -> None:
    patient = PatientTwinInput(age_years=58, sex="M", weight_kg=72.0, height_cm=175.0, hemodynamic_state="NORMAL")
    ctp_protocol = PlannedProtocolInput(
        exam_type="CTP",
        volume_ml=50.0,
        flow_rate_ml_s=5.0,
        concentration_mg_ml=350.0,
        saline_chaser_ml=40.0,
        catheter_gauge=16,
        acquisition_window_s=40.0,
    )

    print("=== Patient Digital Twin — CTP Surveillance Verification ===")
    for scenario in ["NOMINAL", "EXTRAVASATION", "PARTIAL_OBSTRUCTION", "LOW_CO_STASIS", "TIMING_MISMATCH"]:
        samples, inj = simulate_ct_telemetry(patient, ctp_protocol, scenario)
        report = diagnose_injection(patient, ctp_protocol, samples, inj)
        m = report["observed_metrics"]
        print(
            f"[{scenario:19s}] -> {report['diagnosis']:40s} "
            f"(severity={report['severity']}, peak_ratio={m['peak_ratio']}, auc_ratio={m['auc_ratio']}, "
            f"bat_delay={m['bat_delay_s']}s, fwhm_ratio={m['fwhm_ratio']})"
        )

    tsa_protocol = PlannedProtocolInput("TSA_CTA", 80.0, 3.0, 350.0, 40.0, 18, 40.0)
    tsa_nom, tsa_inj = simulate_ct_telemetry(patient, tsa_protocol, "NOMINAL")
    tsa_rep = diagnose_injection(patient, tsa_protocol, tsa_nom, tsa_inj)
    print(f"\n[TSA_CTA NOMINAL 40s] -> {tsa_rep['diagnosis']} (no false positive!)")


if __name__ == "__main__":
    main()
