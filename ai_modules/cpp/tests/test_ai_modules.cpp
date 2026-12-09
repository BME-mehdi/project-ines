#include "../include/allergy_recommender.hpp"
#include "../include/patient_digital_twin.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace ines::ai;

template <typename Fn>
static void assert_throws_invalid(Fn&& fn) {
    bool threw = false;
    try {
        fn();
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);
}

static std::vector<TacSample> make_synthetic_tac(
    const TwinExpectedProfile& twin,
    double baseline,
    double scale,
    double time_shift,
    double time_stretch) {
    std::vector<TacSample> samples;
    for (std::size_t i = 0; i < twin.times_s.size(); i += 2) {
        const double t = twin.times_s[i];
        const double t_query = std::clamp((t - time_shift) * time_stretch, 0.0, twin.times_s.back());
        const double exp_hu = PatientDigitalTwin::interp_expected(twin, t_query);
        const double hu = baseline + (exp_hu - baseline) * scale;
        samples.push_back({t, hu});
    }
    return samples;
}

int main() {
    // =========================================================================
    // 1. AllergyRecommender Comprehensive Tests
    // =========================================================================
    AllergyRecommender recommender;

    // 1a. Invalid inputs must throw
    assert_throws_invalid([&] {
        recommender.recommend("NON_EXISTENT", 2, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);
    });
    assert_throws_invalid([&] {
        recommender.recommend("MRI_TOF_ASL", 2, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);
    });
    assert_throws_invalid([&] {
        recommender.recommend("OMNIPAQUE_350", 0, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);
    });
    assert_throws_invalid([&] {
        recommender.recommend("OMNIPAQUE_350", 5, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);
    });

    // 1b. Grade 2 IgE allergy to Omnipaque 350 (Iohexol, Group A) for CTP
    auto recs_ctp = recommender.recommend("OMNIPAQUE_350", 2, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);
    assert(recs_ctp[0].id == "XENETIX_350");
    bool mediscan_blocked = false;
    bool visipaque_non_compliant = false;
    bool ncct_non_vascular = false;
    for (const auto& r : recs_ctp) {
        if (r.id == "MEDISCAN_350") {
            assert(r.final_score == 0.0);
            assert(r.guardrail_status == "BLOQUE_MEME_MOLECULE");
            mediscan_blocked = true;
        }
        if (r.id == "VISIPAQUE_320") {
            assert(r.guardrail_status == "NON_CONFORME_PROTOCOLE_350");
            visipaque_non_compliant = true;
        }
        if (r.id == "NCCT_PLAIN") {
            assert(r.guardrail_status == "OPTION_NON_IODEE_NON_VASCULAIRE");
            assert(r.final_score <= 0.35);
            ncct_non_vascular = true;
        }
    }
    assert(mediscan_blocked && visipaque_non_compliant && ncct_non_vascular);

    // 1c. Grade 4 Anaphylaxis Elective TSA CTA -> MRI_TOF_ASL #1, outranks NCCT_PLAIN
    auto recs_severe = recommender.recommend("IOMERON_350", 4, ReactionType::IGE_ALLERGIC, ExamType::TSA_CTA, false);
    assert(recs_severe[0].id == "MRI_TOF_ASL");
    assert(!recs_severe[0].surveillance_30_min_required);
    assert(recs_severe[0].guardrail_status == "ALTERNATIVE_NON_IODEE_RECOMMANDEE");
    for (const auto& r : recs_severe) {
        if (r.id == "XENETIX_350") {
            assert(r.guardrail_status == "AVERTISSEMENT_ANAPHYLAXIE_GRADE_3_4");
            assert(r.final_score <= 0.45);
        }
    }

    // 1d. Grade 4 Anaphylaxis in Vital Emergency -> URGENCE_VITALE_DEROGATION_ALLERGIE
    auto recs_emerg = recommender.recommend("IOMERON_350", 4, ReactionType::IGE_ALLERGIC, ExamType::CTP, true);
    for (const auto& r : recs_emerg) {
        if (r.id == "XENETIX_350") {
            assert(r.guardrail_status == "URGENCE_VITALE_DEROGATION_ALLERGIE");
            assert(r.final_score <= 0.50);
        }
    }

    // 1e. Skin tests: negative bypasses Grade 4 cap; positive overrides negative & ignores non-iodinated
    auto recs_skin = recommender.recommend(
        "OMNIPAQUE_350", 4, ReactionType::IGE_ALLERGIC, ExamType::CTP, false,
        {"XENETIX_350", "IOMERON_350"}, {"IOMERON_350", "MRI_TOF_ASL"}
    );
    bool xen_skin_ok = false, iom_skin_blocked = false, mri_not_blocked = false;
    for (const auto& r : recs_skin) {
        if (r.id == "XENETIX_350") {
            assert(r.guardrail_status == "VALIDE_TEST_CUTANE_NEGATIF");
            xen_skin_ok = true;
        }
        if (r.id == "IOMERON_350") {
            assert(r.guardrail_status == "BLOQUE_TEST_CUTANE_POSITIF");
            assert(r.final_score == 0.0);
            iom_skin_blocked = true;
        }
        if (r.id == "MRI_TOF_ASL") {
            assert(r.guardrail_status != "BLOQUE_TEST_CUTANE_POSITIF");
            mri_not_blocked = true;
        }
    }
    assert(xen_skin_ok && iom_skin_blocked && mri_not_blocked);

    // 1f. Non-allergic chemotoxic reaction: lower-osmolality agent gets positive gain
    auto recs_chemo = recommender.recommend("OMNIPAQUE_350", 1, ReactionType::NON_ALLERGIC_CHEMOTOXIC, ExamType::AUTRE_CT, false);
    double score_visipaque = 0.0, score_iopamiron = 0.0;
    for (const auto& r : recs_chemo) {
        if (r.id == "VISIPAQUE_320") {
            assert(r.guardrail_status == "AUTORISE_SOUS_VALIDATION"); // AUTRE_CT doesn't require >=350
            score_visipaque = r.final_score;
        }
        if (r.id == "IOPAMIRON_370") score_iopamiron = r.final_score;
    }
    assert(score_visipaque > score_iopamiron);

    // 1g. Group B culprit (Xenetix 350): rationale dynamically reflects Group B -> Group A
    auto recs_grp_b = recommender.recommend("XENETIX_350", 2, ReactionType::UNKNOWN, ExamType::CTP, false);
    assert(recs_grp_b[0].epitope_group == EpitopeGroup::GROUP_A || recs_grp_b[0].epitope_group == EpitopeGroup::NON_IODINATED);
    for (const auto& r : recs_grp_b) {
        if (r.id == "IOMERON_350") {
            assert(r.rationale.find("Group B") != std::string::npos);
        }
    }

    // 1h. Out-of-stock PCT filtering
    auto custom_cat = AllergyRecommender::default_catalog();
    for (auto& p : custom_cat) {
        if (p.id == "XENETIX_350") p.in_stock_tunisia_pct = false;
    }
    AllergyRecommender stock_rec(AllergyRecommender::kDefaultWeights, custom_cat);
    auto recs_stock = stock_rec.recommend("OMNIPAQUE_350", 2, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);
    for (const auto& r : recs_stock) {
        if (r.id == "XENETIX_350") {
            assert(r.guardrail_status == "RUPTURE_STOCK_PCT");
            assert(r.final_score == 0.0);
        }
    }

    // =========================================================================
    // 2. PatientDigitalTwin Comprehensive Tests
    // =========================================================================
    PatientTwinInput patient{58.0, 'M', 72.0, 175.0, HemodynamicState::NORMAL, 42.0};
    PlannedProtocolInput ctp{"CTP", 50.0, 5.0, 350.0, 40.0, 16, 40.0};

    // 2a. Invalid inputs must throw
    assert_throws_invalid([&] {
        PatientDigitalTwin::build_curve(patient, ctp, 0.0);
    });
    assert_throws_invalid([&] {
        PlannedProtocolInput bad = ctp; bad.acquisition_window_s = -5.0;
        PatientDigitalTwin::build_curve(patient, bad, 1.0);
    });
    assert_throws_invalid([&] {
        PlannedProtocolInput bad = ctp; bad.flow_rate_ml_s = 0.0;
        PatientDigitalTwin::build_curve(patient, bad, 1.0);
    });
    assert_throws_invalid([&] {
        PatientTwinInput bad = patient; bad.weight_kg = -10.0;
        PatientDigitalTwin::build_curve(bad, ctp, 1.0);
    });
    assert_throws_invalid([&] {
        PatientDigitalTwin::diagnose(patient, ctp, {{0.0, 42.0}, {1.0, 42.0}, {2.0, 42.0}});
    });
    assert_throws_invalid([&] {
        PatientDigitalTwin::diagnose(patient, ctp, {{0.0, 42.0}, {0.0, 45.0}, {0.0, 50.0}, {0.0, 43.0}});
    });

    const auto twin = PatientDigitalTwin::build_curve(patient, ctp, 1.0);
    assert(twin.estimated_co_l_min > 4.5 && twin.estimated_co_l_min < 6.5);
    assert(twin.expected_delta_hu_peak > 250.0 && twin.expected_delta_hu_peak < 450.0);

    // 2b. Nominal CTP
    auto nominal_tac = make_synthetic_tac(twin, 42.0, 1.0, 0.0, 1.0);
    auto rep_nom = PatientDigitalTwin::diagnose(patient, ctp, nominal_tac);
    assert(rep_nom.diagnosis == InjectionDiagnosis::NOMINAL_INJECTION);
    assert(std::abs(rep_nom.bat_delay_s) <= 2.0);
    assert(rep_nom.observed_fwhm_s > 4.0);

    // 2c. Nominal TSA CTA at 40 s window MUST NOT false-positive as LOW_CO
    PlannedProtocolInput tsa{"TSA_CTA", 80.0, 3.0, 350.0, 40.0, 18, 40.0};
    auto tsa_twin = PatientDigitalTwin::build_curve(patient, tsa, 1.0);
    auto tsa_nom_tac = make_synthetic_tac(tsa_twin, 42.0, 1.0, 0.0, 1.0);
    auto rep_tsa = PatientDigitalTwin::diagnose(patient, tsa, tsa_nom_tac);
    assert(rep_tsa.diagnosis == InjectionDiagnosis::NOMINAL_INJECTION);

    // 2d. Known HEART_FAILURE_LOW_CO matching its own twin MUST NOT false-positive
    PatientTwinInput hf_patient{70.0, 'F', 65.0, 162.0, HemodynamicState::HEART_FAILURE_LOW_CO, 42.0};
    auto hf_twin = PatientDigitalTwin::build_curve(hf_patient, ctp, 1.0);
    auto hf_tac = make_synthetic_tac(hf_twin, 42.0, 1.0, 0.0, 1.0);
    auto rep_hf = PatientDigitalTwin::diagnose(hf_patient, ctp, hf_tac);
    assert(rep_hf.diagnosis == InjectionDiagnosis::NOMINAL_INJECTION);

    // 2e. Extravasation (both flat-zero no-BAT and pressure-limit)
    std::vector<TacSample> flat_tac = {{0.0, 42.0}, {10.0, 43.0}, {20.0, 44.0}, {30.0, 42.0}, {40.0, 41.0}};
    auto rep_flat = PatientDigitalTwin::diagnose(patient, ctp, flat_tac);
    assert(rep_flat.diagnosis == InjectionDiagnosis::EXTRAVASATION_SUSPECTED);
    assert(!rep_flat.observed_bat_s.has_value());

    // 2f. Partial delivery / line obstruction (pressure-only trigger)
    auto rep_press = PatientDigitalTwin::diagnose(patient, ctp, nominal_tac, InjectorTelemetry{std::nullopt, 285.0, false});
    assert(rep_press.diagnosis == InjectionDiagnosis::PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION);

    // 2g. Low Cardiac Output / Venous Stasis
    auto low_co_tac = make_synthetic_tac(twin, 42.0, 0.72, 8.0, 0.65);
    auto rep_low_co = PatientDigitalTwin::diagnose(patient, ctp, low_co_tac);
    assert(rep_low_co.diagnosis == InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS);

    // 2h. Timing mismatch (started 11s late, plus unsorted input order check)
    auto late_tac = make_synthetic_tac(twin, 42.0, 1.0, -11.0, 1.0);
    std::reverse(late_tac.begin(), late_tac.end());
    auto rep_late = PatientDigitalTwin::diagnose(patient, ctp, late_tac);
    assert(rep_late.diagnosis == InjectionDiagnosis::SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH);

    // 2i. Elevated arterial baseline (e.g. 52 HU vs nominal 42 HU) should still classify NOMINAL
    auto shifted_tac = make_synthetic_tac(twin, 42.0, 1.0, 0.0, 1.0);
    for (auto& s : shifted_tac) s.hu += 10.0;
    auto rep_shifted = PatientDigitalTwin::diagnose(patient, ctp, shifted_tac);
    assert(rep_shifted.diagnosis == InjectionDiagnosis::NOMINAL_INJECTION);

    std::cout << "ALL EXTENDED C++20 AI MODULE TESTS PASSED (Allergy ML + Digital Twin).\n";
    // Deterministic alternative order (no model score shown to clinicians).
    {
        using namespace ines::ai;
        auto rec = [](const char* name, EpitopeGroup g, const char* status) {
            return AllergyRecommendation{name, name, "m", g, 350, 700, true, 0.9, 0.9, status, false, ""};
        };
        std::vector<AllergyRecommendation> v = {
            rec("Zeta", EpitopeGroup::GROUP_A, "OK"),                    // same cluster as culprit
            rec("Alpha", EpitopeGroup::GROUP_A, "BLOQUE_MEME_MOLECULE"), // blocked
            rec("Beta", EpitopeGroup::GROUP_B, "OK"),                    // other cluster
        };
        order_without_score(v, EpitopeGroup::GROUP_A);
        assert(v[0].brand_name == "Beta" && v[1].brand_name == "Zeta" && v[2].brand_name == "Alpha");
    }
    return 0;
}
