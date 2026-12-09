#include <gtest/gtest.h>
#include <sqlite3.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "allergy_recommender.hpp"
#include "core/domain/types.hpp"
#include "core/interop/fhir_exporter.hpp"
#include "core/math/clinical_math.hpp"
#include "core/rules/rules_engine.hpp"
#include "core/storage/database.hpp"
#include "core/workflow/alert_targets.hpp"
#include "core/workflow/propositions.hpp"
#include "core/workflow/worklist.hpp"
#include "patient_digital_twin.hpp"

namespace {

using ines::ai::AllergyRecommender;
using ines::ai::EpitopeGroup;
using ines::ai::ExamType;
using ines::ai::InjectionDiagnosis;
using ines::ai::InjectorTelemetry;
using ines::ai::ReactionType;
using ines::ai::TacSample;
using ines::ai::TwinSurveillanceReport;
using ines::domain::AuditLog;
using ines::domain::DialyseType;
using ines::domain::EvaluationRegle;
using ines::domain::Examen;
using ines::domain::FormuleEDFG;
using ines::domain::Injection;
using ines::domain::NiveauAlerte;
using ines::domain::OverridablePolicy;
using ines::domain::Patient;
using ines::domain::ProduitContraste;
using ines::domain::Protocole;
using ines::domain::Role;
using ines::domain::Sexe;
using ines::domain::StatutExamen;
using ines::domain::TypeExamen;
using ines::domain::Utilisateur;
using ines::domain::VoieAdministration;
using ines::rules::RulesEngine;
using ines::storage::Database;

constexpr const char* kTodayIso = "2026-11-27";
constexpr const char* kRecentCreatIso = "2026-11-20";
constexpr const char* kNowTimestampIso = "2026-11-27T11:30:00Z";

std::string data_file(const std::string& filename) {
    return std::string(INES_DATA_DIR) + "/" + filename;
}

ProduitContraste make_product(const std::string& id,
                              const std::string& nom,
                              const std::string& molecule,
                              const std::string& epitope_group,
                              double concentration_mg_i_ml,
                              double osmolalite_mosm_kg,
                              const std::string& osmolalite_classe,
                              const std::string& lot_num = "LOT-TEST-2026",
                              const std::string& expiry_iso = "2028-06-30") {
    ProduitContraste p;
    p.id = id;
    p.nom = nom;
    p.molecule = molecule;
    p.epitope_group = epitope_group;
    p.concentration_mg_i_ml = concentration_mg_i_ml;
    p.osmolalite_mosm_kg = osmolalite_mosm_kg;
    p.osmolalite_classe = osmolalite_classe;
    p.volume_flacon_ml = 50;
    p.code_pct = "PCT-" + id;
    p.en_stock_tunisie = true;
    p.lot.id = "LOT_" + id;
    p.lot.numero_lot = lot_num;
    p.lot.date_peremption_iso = expiry_iso;
    p.lot.en_stock = true;
    return p;
}

ProduitContraste omnipaque_350() {
    return make_product("OMNIPAQUE_350", "Omnipaque 350", "iohexol", "GROUP_A",
                        350.0, 780.0, "LOW", "LOT-OMN350-2604A", "2028-06-30");
}

ProduitContraste mediscan_350() {
    return make_product("MEDISCAN_350", "Mediscan 350 (MédiS)", "iohexol", "GROUP_A",
                        350.0, 780.0, "LOW", "LOT-MDS350-2608B", "2028-08-31");
}

ProduitContraste xenetix_350() {
    return make_product("XENETIX_350", "Xenetix 350", "iobitridol", "GROUP_B",
                        350.0, 915.0, "LOW", "LOT-XEN350-2603J", "2028-03-31");
}

ProduitContraste visipaque_320() {
    return make_product("VISIPAQUE_320", "Visipaque 320", "iodixanol", "GROUP_A",
                        320.0, 290.0, "ISO", "LOT-VIS320-2612H", "2028-12-31");
}

ProduitContraste telebrix_350() {
    auto p = make_product("TELEBRIX_350", "Telebrix 350 (LegacyTest)", "ioxitalamate", "OTHER",
                          350.0, 2130.0, "HIGH", "LOT-TEL350-2501K", "2027-01-31");
    p.en_stock_tunisie = false;
    p.lot.en_stock = false;
    return p;
}

Patient make_slide4_patient() {
    Patient pat;
    pat.id = "PAT_SLIDE4";
    pat.identifiant_patient = "IPP-TN-2026-0001";
    pat.nom_complet = "M. Ben Ali";
    pat.age_ans = 58;
    pat.sexe = Sexe::MASCULIN;
    pat.poids_kg = 72.0;
    pat.taille_cm = 175.0;
    pat.dossier.id = "DOS_SLIDE4";
    pat.dossier.consentement_patient_ou_tuteur = true;
    pat.dossier.bilan_renal.id = "BIL_SLIDE4";
    pat.dossier.bilan_renal.date_dosage_iso = kRecentCreatIso;
    pat.dossier.bilan_renal.creatinine_umol_l = 100.0;
    ines::math::update_patient_renal_calculations(pat);
    return pat;
}

Examen make_base_ctp_exam() {
    Examen ex;
    ex.id = "EX_TEST_001";
    ex.date_prevue_iso = kTodayIso;
    ex.type = TypeExamen::CTP;
    ex.statut = StatutExamen::A_VERIFIER;
    ex.patient = make_slide4_patient();
    ex.produit = omnipaque_350();
    ex.protocole = ines::math::preset_for_type(TypeExamen::CTP);
    return ex;
}

Utilisateur make_doctor() {
    return {"USR_MED_TEST", "Médecin (test)", "medecin.test", "hash", Role::MEDECIN, true};
}

Utilisateur make_technician() {
    return {"USR_TECH_RADIO", "Technicien TDM", "tech.radio", "hash", Role::TECHNICIEN, true};
}

const EvaluationRegle* find_rule(const std::vector<EvaluationRegle>& evals,
                                 const std::string& code) {
    for (const auto& ev : evals) {
        if (ev.regle_code == code) {
            return &ev;
        }
    }
    return nullptr;
}

bool has_rule(const std::vector<EvaluationRegle>& evals, const std::string& code) {
    return find_rule(evals, code) != nullptr;
}

void acknowledge_all_warnings(std::vector<EvaluationRegle>& evals,
                              const std::string& actor_id,
                              const std::string& motif) {
    for (auto& ev : evals) {
        if (ev.niveau == NiveauAlerte::AVERTISSEMENT) {
            ev.acquittee = true;
            ev.acteur_acquittement_id = actor_id;
            ev.motif_acquittement = motif;
            ev.date_acquittement_iso = kNowTimestampIso;
        }
    }
}

RulesEngine load_canonical_engine() {
    RulesEngine engine;
    EXPECT_TRUE(engine.load_from_json(data_file("rules.json")));
    return engine;
}

// ============================================================================
// 1. ClinicalMathTests
// ============================================================================

TEST(ClinicalMathTests, CkdEpi2021MaleAndFemaleReference) {
    const double egfr_male = ines::math::compute_ckd_epi_2021(100.0, 58, Sexe::MASCULIN);
    EXPECT_NEAR(egfr_male, 75.24, 0.05);

    const double egfr_female = ines::math::compute_ckd_epi_2021(100.0, 58, Sexe::FEMININ);
    EXPECT_NEAR(egfr_female, 56.32, 0.05);
}

TEST(ClinicalMathTests, PediatricRevisedSchwartz2009) {
    const double egfr_ped = ines::math::compute_revised_schwartz_2009(88.4, 140.0);
    EXPECT_NEAR(egfr_ped, 57.82, 0.02);

    const double egfr_dispatch =
        ines::math::compute_relative_egfr(88.4, 10, Sexe::MASCULIN, 140.0);
    EXPECT_NEAR(egfr_dispatch, 57.82, 0.02);

    Patient ped;
    ped.age_ans = 10;
    ped.poids_kg = 32.0;
    ped.taille_cm = 140.0;
    ped.dossier.bilan_renal.creatinine_umol_l = 88.4;
    ines::math::update_patient_renal_calculations(ped);
    EXPECT_EQ(ped.dossier.bilan_renal.formule, FormuleEDFG::SCHWARTZ_2009_PEDIATRIQUE);
    ASSERT_TRUE(ped.dossier.bilan_renal.edfg_relatif.has_value());
    EXPECT_NEAR(*ped.dossier.bilan_renal.edfg_relatif, 57.82, 0.02);
    EXPECT_TRUE(ped.dossier.bilan_renal.edfg_absolu.has_value());
}

TEST(ClinicalMathTests, IodineDoseAndInjectionDuration) {
    EXPECT_DOUBLE_EQ(ines::math::compute_iodine_dose_g(50.0, 350.0), 17.5);
    EXPECT_DOUBLE_EQ(ines::math::compute_injection_duration_s(50.0, 5.0), 10.0);

    EXPECT_DOUBLE_EQ(ines::math::compute_iodine_dose_g(80.0, 350.0), 28.0);
    EXPECT_NEAR(ines::math::compute_injection_duration_s(80.0, 3.0), 26.67, 0.01);
}

TEST(ClinicalMathTests, LoadAllSixProtocolsFromJson) {
    const auto protocols = ines::math::load_protocols_from_json(data_file("protocols.json"));
    ASSERT_EQ(protocols.size(), 6u);

    auto has_type = [&](TypeExamen t) {
        return std::any_of(protocols.begin(), protocols.end(),
                           [&](const Protocole& p) { return p.type_examen == t; });
    };
    EXPECT_TRUE(has_type(TypeExamen::CTP));
    EXPECT_TRUE(has_type(TypeExamen::TSA_CTA));
    EXPECT_TRUE(has_type(TypeExamen::CTA_ART));
    EXPECT_TRUE(has_type(TypeExamen::CTA_VEN));
    EXPECT_TRUE(has_type(TypeExamen::BRAIN_CT));
    EXPECT_TRUE(has_type(TypeExamen::BRAIN_DEATH));
}

// ============================================================================
// 2. RulesEngineTests (35 canonical rules from rules.json)
// ============================================================================

TEST(RulesEngineTests, LoadsAll44RulesFromJsonAndEmbeddedDefaults) {
    RulesEngine engine;
    ASSERT_TRUE(engine.load_from_json(data_file("rules.json")));
    EXPECT_EQ(engine.rule_definitions().size(), 44u);
    EXPECT_EQ(RulesEngine{}.rule_definitions().size(), 44u); // embedded copy of rules.json
}

TEST(RulesEngineTests, Scenario1_NormalSlide4PatientCtpValidatesByDoctor) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.protocole.volume_ml = 50.0;
    ex.protocole.debit_ml_s = 5.0;
    ex.protocole.calibre_g = 16;

    auto evals = engine.evaluate(ex, kTodayIso);
    EXPECT_TRUE(RulesEngine::can_validate(ex, evals));

    const Utilisateur doc = make_doctor();
    EXPECT_TRUE(RulesEngine::validate_examen(ex, evals, doc, kNowTimestampIso));
    EXPECT_EQ(ex.statut, StatutExamen::VALIDE);
    EXPECT_EQ(ex.medecin_prescripteur_id, doc.id);
}

TEST(RulesEngineTests, Scenario2_AcuteStrokeCtpVitalEmergency) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.urgence_vitale = true;
    ex.patient.dossier.consentement_patient_ou_tuteur = false;
    ex.patient.dossier.bilan_renal.creatinine_umol_l.reset();
    ex.patient.dossier.bilan_renal.edfg_relatif.reset();
    ex.patient.dossier.bilan_renal.edfg_absolu.reset();
    ex.patient.dossier.bilan_renal.date_dosage_iso.clear();

    // Code AVC fast path (D2): no known renal disease -> Information only, nothing to acknowledge.
    auto evals = engine.evaluate(ex, kTodayIso);
    EXPECT_TRUE(has_rule(evals, "R-TUN-02"));
    EXPECT_TRUE(has_rule(evals, "R-REN-11"));
    EXPECT_TRUE(has_rule(evals, "R-REN-14"));
    EXPECT_FALSE(has_rule(evals, "R-REN-09"));
    EXPECT_FALSE(has_rule(evals, "R-REN-03"));
    EXPECT_FALSE(has_rule(evals, "R-TUN-01"));
    EXPECT_TRUE(RulesEngine::can_validate(ex, evals));

    // Known renal disease keeps the benefit/risk warning (never Bloquante).
    Examen known = ex;
    known.patient.dossier.pathologie_renale_connue = true;
    auto known_evals = engine.evaluate(known, kTodayIso);
    EXPECT_TRUE(has_rule(known_evals, "R-REN-09"));
    EXPECT_FALSE(has_rule(known_evals, "R-REN-11"));
    EXPECT_FALSE(RulesEngine::can_validate(known, known_evals));

    const Utilisateur doc = make_doctor();
    EXPECT_TRUE(RulesEngine::validate_examen(ex, evals, doc, kNowTimestampIso));
    EXPECT_EQ(ex.statut, StatutExamen::VALIDE);
}

TEST(RulesEngineTests, Scenario3_LowEgfrMetforminAndRoleEnforcement) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.patient.dossier.metformine = true;
    ex.patient.dossier.bilan_renal.creatinine_umol_l = 230.0;
    ex.patient.dossier.bilan_renal.edfg_relatif = 24.0;
    ex.patient.dossier.bilan_renal.edfg_absolu = 25.9;

    auto evals = engine.evaluate(ex, kTodayIso);
    const auto* r_ren_03 = find_rule(evals, "R-REN-03");
    const auto* r_med_01 = find_rule(evals, "R-MED-01");
    ASSERT_NE(r_ren_03, nullptr);
    ASSERT_NE(r_med_01, nullptr);
    EXPECT_EQ(r_ren_03->niveau, NiveauAlerte::AVERTISSEMENT);
    EXPECT_EQ(r_med_01->niveau, NiveauAlerte::AVERTISSEMENT);
    EXPECT_FALSE(RulesEngine::can_validate(ex, evals));

    // Acknowledging without rationale triggers R-TUN-03 (BLOQUANTE)
    for (auto& ev : evals) {
        if (ev.niveau == NiveauAlerte::AVERTISSEMENT) {
            ev.acquittee = true;
            ev.acteur_acquittement_id.clear();
            ev.motif_acquittement.clear();
        }
    }
    ex.evaluations = evals;
    auto evals_missing_rationale = engine.evaluate(ex, kTodayIso);
    const auto* r_tun_03 = find_rule(evals_missing_rationale, "R-TUN-03");
    ASSERT_NE(r_tun_03, nullptr);
    EXPECT_EQ(r_tun_03->niveau, NiveauAlerte::BLOQUANTE);
    EXPECT_FALSE(RulesEngine::can_validate(ex, evals_missing_rationale));

    // Proper acknowledgement with actor + rationale clears R-TUN-03
    const Utilisateur doc = make_doctor();
    const Utilisateur tech = make_technician();
    ex.evaluations.clear();
    evals = engine.evaluate(ex, kTodayIso);
    acknowledge_all_warnings(evals, doc.id, "Bénéfice/risque validé, hydratation NaCl 0.9% et arrêt metformine 48h");
    ex.evaluations = evals;
    evals = engine.evaluate(ex, kTodayIso);
    EXPECT_FALSE(has_rule(evals, "R-TUN-03"));
    EXPECT_TRUE(RulesEngine::can_validate(ex, evals));

    // Technician cannot validate even when all warnings are acknowledged
    EXPECT_FALSE(RulesEngine::validate_examen(ex, evals, tech, kNowTimestampIso));
    EXPECT_EQ(ex.statut, StatutExamen::A_VALIDER);

    // Doctor validation succeeds
    EXPECT_TRUE(RulesEngine::validate_examen(ex, evals, doc, kNowTimestampIso));
    EXPECT_EQ(ex.statut, StatutExamen::VALIDE);
}

TEST(RulesEngineTests, Scenario4_SequentialCtaPlusCtpTriggersDelayRule) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.patient.dossier.bilan_renal.edfg_relatif = 75.0;
    ex.patient.dossier.heures_depuis_derniere_injection_iodee = 3.0;

    const auto evals = engine.evaluate(ex, kTodayIso);
    const auto* r_del_01 = find_rule(evals, "R-DEL-01");
    ASSERT_NE(r_del_01, nullptr);
    EXPECT_EQ(r_del_01->niveau, NiveauAlerte::AVERTISSEMENT);
}

TEST(RulesEngineTests, Scenario5_DocumentedAllergySameMoleculeBlockedThenGroupBSwitch) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.patient.dossier.allergie.hypersensibilite_iode_documentee = true;
    ex.patient.dossier.allergie.culprit_product_id = "OMNIPAQUE_350";
    ex.patient.dossier.allergie.culprit_molecule = "iohexol";
    ex.patient.dossier.allergie.grade_ring_messmer = 2;

    // Same molecule (iohexol -> Mediscan 350) triggers R-ALL-01 (BLOQUANTE)
    ex.produit = mediscan_350();
    auto evals_same = engine.evaluate(ex, kTodayIso);
    const auto* r_all_01 = find_rule(evals_same, "R-ALL-01");
    ASSERT_NE(r_all_01, nullptr);
    EXPECT_EQ(r_all_01->niveau, NiveauAlerte::BLOQUANTE);
    EXPECT_FALSE(has_rule(evals_same, "R-ALL-02"));

    // Switch to Group B (iobitridol -> Xenetix 350): clears R-ALL-01, fires R-ALL-02 (AVERTISSEMENT)
    ex.produit = xenetix_350();
    auto evals_group_b = engine.evaluate(ex, kTodayIso);
    EXPECT_FALSE(has_rule(evals_group_b, "R-ALL-01"));
    const auto* r_all_02 = find_rule(evals_group_b, "R-ALL-02");
    ASSERT_NE(r_all_02, nullptr);
    EXPECT_EQ(r_all_02->niveau, NiveauAlerte::AVERTISSEMENT);
}

TEST(RulesEngineTests, Scenario6_CatheterSafetyAndValidHighFlowCtp) {
    const RulesEngine engine = load_canonical_engine();

    // CTP 18G at 7.0 mL/s -> R-PAR-04 (BLOQUANTE, NO override)
    Examen ex_bad = make_base_ctp_exam();
    ex_bad.protocole.debit_ml_s = 7.0;
    ex_bad.protocole.calibre_g = 18;
    const auto evals_bad = engine.evaluate(ex_bad, kTodayIso);
    const auto* r_par_04 = find_rule(evals_bad, "R-PAR-04");
    ASSERT_NE(r_par_04, nullptr);
    EXPECT_EQ(r_par_04->niveau, NiveauAlerte::BLOQUANTE);
    EXPECT_EQ(r_par_04->overridable, OverridablePolicy::NO);

    // CTP 6.0 mL/s with 16G -> valid, no R-PAR-01, no R-PAR-04
    Examen ex_ok = make_base_ctp_exam();
    ex_ok.protocole.debit_ml_s = 6.0;
    ex_ok.protocole.calibre_g = 16;
    const auto evals_ok = engine.evaluate(ex_ok, kTodayIso);
    EXPECT_FALSE(has_rule(evals_ok, "R-PAR-01"));
    EXPECT_FALSE(has_rule(evals_ok, "R-PAR-04"));
    EXPECT_TRUE(RulesEngine::can_validate(ex_ok, evals_ok));
}

TEST(RulesEngineTests, Scenario7_TsaCtaBoundsBrainCtVisipaqueAndHighOsmolality) {
    const RulesEngine engine = load_canonical_engine();

    // TSA CTA 4.5 mL/s -> R-PAR-01
    Examen ex_flow = make_base_ctp_exam();
    ex_flow.type = TypeExamen::TSA_CTA;
    ex_flow.protocole = ines::math::preset_for_type(TypeExamen::TSA_CTA);
    ex_flow.protocole.debit_ml_s = 4.5;
    const auto evals_flow = engine.evaluate(ex_flow, kTodayIso);
    const auto* r_par_01 = find_rule(evals_flow, "R-PAR-01");
    ASSERT_NE(r_par_01, nullptr);
    EXPECT_EQ(r_par_01->niveau, NiveauAlerte::BLOQUANTE);

    // TSA CTA 85 mL -> R-PAR-02
    Examen ex_vol = make_base_ctp_exam();
    ex_vol.type = TypeExamen::TSA_CTA;
    ex_vol.protocole = ines::math::preset_for_type(TypeExamen::TSA_CTA);
    ex_vol.protocole.volume_ml = 85.0;
    const auto evals_vol = engine.evaluate(ex_vol, kTodayIso);
    const auto* r_par_02 = find_rule(evals_vol, "R-PAR-02");
    ASSERT_NE(r_par_02, nullptr);
    EXPECT_EQ(r_par_02->niveau, NiveauAlerte::BLOQUANTE);

    // BRAIN_CT with Visipaque 320 (< 350 mg I/mL) -> R-PRO-02
    Examen ex_conc = make_base_ctp_exam();
    ex_conc.type = TypeExamen::BRAIN_CT;
    ex_conc.protocole = ines::math::preset_for_type(TypeExamen::BRAIN_CT);
    ex_conc.produit = visipaque_320();
    const auto evals_conc = engine.evaluate(ex_conc, kTodayIso);
    const auto* r_pro_02 = find_rule(evals_conc, "R-PRO-02");
    ASSERT_NE(r_pro_02, nullptr);
    EXPECT_EQ(r_pro_02->niveau, NiveauAlerte::BLOQUANTE);

    // TELEBRIX_350 (HIGH osmolality) -> R-PRO-01
    Examen ex_osm = make_base_ctp_exam();
    ex_osm.produit = telebrix_350();
    const auto evals_osm = engine.evaluate(ex_osm, kTodayIso);
    const auto* r_pro_01 = find_rule(evals_osm, "R-PRO-01");
    ASSERT_NE(r_pro_01, nullptr);
    EXPECT_EQ(r_pro_01->niveau, NiveauAlerte::BLOQUANTE);
}

TEST(RulesEngineTests, Scenario8_HemodialysisPatientBypassesRenalRiskAndHydration) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.patient.dossier.dialyse = DialyseType::HEMODIALYSIS;
    ex.patient.dossier.bilan_renal.creatinine_umol_l = 520.0;
    ex.patient.dossier.bilan_renal.edfg_relatif = 10.0;
    ex.patient.dossier.bilan_renal.edfg_absolu = 10.8;

    const auto evals = engine.evaluate(ex, kTodayIso);
    const auto* r_ren_07 = find_rule(evals, "R-REN-07");
    ASSERT_NE(r_ren_07, nullptr);
    EXPECT_EQ(r_ren_07->niveau, NiveauAlerte::INFORMATION);
    EXPECT_FALSE(has_rule(evals, "R-REN-03"));
    EXPECT_FALSE(has_rule(evals, "R-REN-05"));
}

TEST(RulesEngineTests, Scenario9_PediatricSkipsAdultFixedBoundsAndFiresAdvisory) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.patient.age_ans = 10;
    ex.patient.poids_kg = 32.0;
    ex.patient.taille_cm = 140.0;
    ex.patient.dossier.bilan_renal.creatinine_umol_l = 88.4;
    ex.patient.dossier.bilan_renal.edfg_relatif.reset();
    ex.patient.dossier.bilan_renal.edfg_absolu.reset();
    ines::math::update_patient_renal_calculations(ex.patient);

    // Pediatric-adapted parameters outside adult fixed bounds
    ex.protocole.volume_ml = 25.0;
    ex.protocole.debit_ml_s = 2.5;
    ex.protocole.calibre_g = 22;

    const auto evals = engine.evaluate(ex, kTodayIso);
    EXPECT_FALSE(has_rule(evals, "R-PAR-01"));
    EXPECT_FALSE(has_rule(evals, "R-PAR-02"));
    EXPECT_FALSE(has_rule(evals, "R-PAR-04"));
    const auto* r_par_03 = find_rule(evals, "R-PAR-03");
    ASSERT_NE(r_par_03, nullptr);
    EXPECT_EQ(r_par_03->niveau, NiveauAlerte::INFORMATION);
}

TEST(RulesEngineTests, Scenario10_FirstPassIaBrainDeathAndTraceability) {
    const RulesEngine engine = load_canonical_engine();

    // 1) IA_1ST_PASS with ESUR dose violation (volume / eGFR_rel >= 3.0 and gI / eGFR_abs >= 1.1)
    Examen ex_ia = make_base_ctp_exam();
    ex_ia.protocole.voie = VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE;
    ex_ia.patient.dossier.bilan_renal.edfg_relatif = 55.0;
    ex_ia.patient.dossier.bilan_renal.edfg_absolu = 55.0;
    ex_ia.protocole.volume_ml = 180.0; // 180 / 55 = 3.27 >= 3.0; 63 g / 55 = 1.145 >= 1.1
    const auto evals_ia = engine.evaluate(ex_ia, kTodayIso);
    const auto* r_ren_04 = find_rule(evals_ia, "R-REN-04");
    ASSERT_NE(r_ren_04, nullptr);
    EXPECT_EQ(r_ren_04->niveau, NiveauAlerte::AVERTISSEMENT);

    // 2) BRAIN_DEATH Fiche 21 criteria: unmet -> R-PAR-06 (BLOQUANTE); met -> cleared
    Examen ex_bd = make_base_ctp_exam();
    ex_bd.type = TypeExamen::BRAIN_DEATH;
    ex_bd.protocole = ines::math::preset_for_type(TypeExamen::BRAIN_DEATH);
    ex_bd.protocole.volume_ml = 2.0 * ex_bd.patient.poids_kg; // 144 mL
    ex_bd.protocole.pam_mmhg = 60.0;                          // <= 65 -> violation
    ex_bd.protocole.diurese_ml_h = 120.0;
    ex_bd.protocole.pvc_mmhg = 7.0;
    ex_bd.protocole.heures_depuis_diag_me = 7.0;
    const auto evals_bd_fail = engine.evaluate(ex_bd, kTodayIso);
    const auto* r_par_06 = find_rule(evals_bd_fail, "R-PAR-06");
    ASSERT_NE(r_par_06, nullptr);
    EXPECT_EQ(r_par_06->niveau, NiveauAlerte::BLOQUANTE);

    ex_bd.protocole.pam_mmhg = 75.0; // > 65 -> all Fiche 21 criteria satisfied
    const auto evals_bd_ok = engine.evaluate(ex_bd, kTodayIso);
    EXPECT_FALSE(has_rule(evals_bd_ok, "R-PAR-06"));

    // 3) Module 5 TRACABILITE: missing lot/volume -> R-TRA-03; adverse incident -> R-TRA-02
    Examen ex_tr = make_base_ctp_exam();
    ex_tr.statut = StatutExamen::VALIDE;
    ex_tr.workflow_step = "TRACABILITE";
    Injection inj_incomplete;
    inj_incomplete.id = "INJ_001";
    inj_incomplete.numero_lot = "";
    inj_incomplete.volume_reel_ml = 0.0;
    inj_incomplete.incident_survenu = true;
    ex_tr.injection = inj_incomplete;

    const auto evals_tr_bad = engine.evaluate(ex_tr, kTodayIso);
    const auto* r_tra_03 = find_rule(evals_tr_bad, "R-TRA-03");
    const auto* r_tra_02 = find_rule(evals_tr_bad, "R-TRA-02");
    ASSERT_NE(r_tra_03, nullptr);
    EXPECT_EQ(r_tra_03->niveau, NiveauAlerte::BLOQUANTE);
    ASSERT_NE(r_tra_02, nullptr);
    EXPECT_EQ(r_tra_02->niveau, NiveauAlerte::AVERTISSEMENT);

    ex_tr.injection->numero_lot = "LOT-OMN350-2604A";
    ex_tr.injection->volume_reel_ml = 50.0;
    const auto evals_tr_filled = engine.evaluate(ex_tr, kTodayIso);
    EXPECT_FALSE(has_rule(evals_tr_filled, "R-TRA-03"));
    EXPECT_TRUE(has_rule(evals_tr_filled, "R-TRA-02"));
}

// ============================================================================
// 3. DatabaseStorageTests (:memory:)
// ============================================================================

// Production: a fresh database holds the product catalogue only — no accounts, no patients.
TEST(DatabaseStorageTests, FreshDatabaseHasCatalogueButNoAccountsOrPatients) {
    Database db(":memory:");
    db.seed_product_catalog(data_file("products_tunisia.json"));
    EXPECT_TRUE(db.list_users().empty());
    EXPECT_TRUE(db.list_patients().empty());
    EXPECT_EQ(db.list_products().size(), 9u);
    for (const auto& p : db.list_products()) {
        EXPECT_EQ(p.nom.find("Test"), std::string::npos) << p.nom;  // no test products in the catalogue
    }
}

Utilisateur make_user(const char* id, const char* login, Role role) {
    return {id, std::string("Utilisateur ") + login, login, "", role, true};
}

TEST(DatabaseStorageTests, FirstAdminCanBeCreatedAndAuthenticates) {
    Database db(":memory:");
    ASSERT_TRUE(db.upsert_user(make_user("USR_A", "admin.sih", Role::ADMIN), "Service-Radio-2027", "SYSTEM", "Installation"));
    const auto ok = db.authenticate("admin.sih", "Service-Radio-2027");
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(ok->role, Role::ADMIN);
    EXPECT_FALSE(db.authenticate("admin.sih", "wrong-password-1").has_value());
    EXPECT_FALSE(db.authenticate("unknown", "Service-Radio-2027").has_value());
}

TEST(PasswordTests, Pbkdf2Sha256MatchesRfc7914Vector) {
    // RFC 7914 §11: PBKDF2-HMAC-SHA256(P="passwd", S="salt", c=1), first 32 bytes.
    EXPECT_EQ(ines::storage::pbkdf2_sha256_hex("passwd", "salt", 1),
              "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc");
}

TEST(PasswordTests, StoredHashIsSaltedPerUserAndNeverThePassword) {
    const std::string a = ines::storage::make_password_hash("Service-Radio-2027");
    const std::string b = ines::storage::make_password_hash("Service-Radio-2027");
    EXPECT_NE(a, b);  // random salt
    EXPECT_EQ(a.rfind("pbkdf2-sha256$", 0), 0u);
    EXPECT_EQ(a.find("Service-Radio-2027"), std::string::npos);
    EXPECT_TRUE(ines::storage::verify_password("Service-Radio-2027", a));
    EXPECT_FALSE(ines::storage::verify_password("Service-Radio-2028", a));
}

TEST(PasswordTests, PolicyRejectsShortOrSingleClassPasswords) {
    EXPECT_TRUE(ines::storage::password_policy_error("court1").has_value());
    EXPECT_TRUE(ines::storage::password_policy_error("seulementdeslettres").has_value());
    EXPECT_TRUE(ines::storage::password_policy_error("1234567890123").has_value());
    EXPECT_FALSE(ines::storage::password_policy_error("Service-Radio-2027").has_value());
}

TEST(DatabaseStorageTests, LegacySha256HashIsAcceptedThenUpgraded) {
    Database db(":memory:");
    Utilisateur u = make_user("USR_L", "legacy", Role::MEDECIN);
    u.mot_de_passe_hash = Database::legacy_sha256_hash("Ancien-Mot-2026");
    ASSERT_TRUE(db.upsert_user(u, "", "SYSTEM", "Migration"));
    ASSERT_TRUE(db.authenticate("legacy", "Ancien-Mot-2026").has_value());
    const auto users = db.list_users();
    ASSERT_EQ(users.size(), 1u);
    EXPECT_EQ(users[0].mot_de_passe_hash.rfind("pbkdf2-sha256$", 0), 0u);  // upgraded on login
    EXPECT_TRUE(db.authenticate("legacy", "Ancien-Mot-2026").has_value());
}

TEST(DatabaseStorageTests, AccountLocksAfterFiveFailures) {
    Database db(":memory:");
    ASSERT_TRUE(db.upsert_user(make_user("USR_M", "med", Role::MEDECIN), "Service-Radio-2027", "SYSTEM", "Installation"));
    for (int i = 0; i < 5; ++i) EXPECT_FALSE(db.authenticate("med", "mauvais-mot-1").has_value());
    EXPECT_FALSE(db.authenticate("med", "Service-Radio-2027").has_value());  // locked even with the right password
    EXPECT_TRUE(db.is_login_locked("med"));
}

TEST(DatabaseStorageTests, PatientAndExamenRoundtripPreservesEvaluationsAndInjection) {
    Database db(":memory:");
    db.seed_product_catalog(data_file("products_tunisia.json"));

    Patient pat = make_slide4_patient();
    pat.id = "PAT_RT_01";
    pat.identifiant_patient = "IPP-RT-001";
    ASSERT_TRUE(db.save_patient(pat, "USR_MED_TEST", "Médecin (test)"));

    Examen ex = make_base_ctp_exam();
    ex.id = "EX_RT_01";
    ex.patient = pat;
    ex.statut = StatutExamen::INJECTE;
    ex.workflow_step = "TRACABILITE";
    ex.medecin_prescripteur_id = "USR_MED_TEST";
    ex.medecin_prescripteur_nom = "Médecin (test)";
    ex.date_signature_iso = kNowTimestampIso;

    EvaluationRegle ev;
    ev.id = "EX_RT_01_R-DEL-01";
    ev.regle_code = "R-DEL-01";
    ev.domaine = "Inter-Injection Delay";
    ev.niveau = NiveauAlerte::AVERTISSEMENT;
    ev.overridable = OverridablePolicy::ACKNOWLEDGE;
    ev.cds_indicator = "warning";
    ev.source = "CIRTACI V2.4 §VII.5";
    ev.message_fr = "Délai minimal non respecté";
    ev.acquittee = true;
    ev.motif_acquittement = "Protocole neurovasculaire séquentiel urgent";
    ev.acteur_acquittement_id = "USR_MED_TEST";
    ev.date_acquittement_iso = kNowTimestampIso;
    ex.evaluations.push_back(ev);

    Injection inj;
    inj.id = "INJ_RT_01";
    inj.heure_debut_iso = kNowTimestampIso;
    inj.volume_reel_ml = 50.0;
    inj.debit_reel_ml_s = 5.0;
    inj.relais_saline_reel_ml = 40.0;
    inj.calibre_reel_g = 16;
    inj.produit_id = "OMNIPAQUE_350";
    inj.numero_lot = "LOT-OMN350-2604A";
    inj.surveillance_30min_effectuee = true;
    inj.incident_survenu = true;
    inj.grade_ring_messmer_incident = 1;
    inj.incidents_description = "Érythème local modéré transitoire";
    inj.tac_samples = {{0.0, 42.0}, {10.0, 45.0}, {16.0, 185.0}, {25.0, 95.0}};
    TwinSurveillanceReport legacy_twin{};  // record saved before the twin was removed (2026-12)
    legacy_twin.diagnosis = InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS;
    legacy_twin.severity = "WARNING";
    inj.twin_report = legacy_twin;
    ex.injection = inj;

    ASSERT_TRUE(db.save_examen(ex, "USR_MED_TEST", "Médecin (test)"));

    const auto loaded = db.list_examens();
    ASSERT_EQ(loaded.size(), 1u);
    const Examen& got = loaded.front();
    EXPECT_EQ(got.id, "EX_RT_01");
    EXPECT_EQ(got.statut, StatutExamen::INJECTE);
    ASSERT_EQ(got.evaluations.size(), 1u);
    EXPECT_EQ(got.evaluations[0].regle_code, "R-DEL-01");
    EXPECT_TRUE(got.evaluations[0].acquittee);
    EXPECT_EQ(got.evaluations[0].motif_acquittement, "Protocole neurovasculaire séquentiel urgent");
    ASSERT_TRUE(got.injection.has_value());
    EXPECT_DOUBLE_EQ(got.injection->volume_reel_ml, 50.0);
    EXPECT_EQ(got.injection->numero_lot, "LOT-OMN350-2604A");
    EXPECT_TRUE(got.injection->incident_survenu);
    EXPECT_EQ(got.injection->tac_samples.size(), 4u);
    ASSERT_TRUE(got.injection->twin_report.has_value());  // legacy twin data survives load/save
    EXPECT_EQ(got.injection->twin_report->diagnosis, InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS);
    EXPECT_TRUE(db.verify_audit_chain());
}

TEST(DatabaseStorageTests, AuditHashChainDetectsTampering) {
    Database db(":memory:");
    db.seed_product_catalog(data_file("products_tunisia.json"));
    ASSERT_TRUE(db.upsert_user(make_user("USR_M", "med", Role::MEDECIN), "Service-Radio-2027", "SYSTEM", "Installation"));
    ASSERT_TRUE(db.authenticate("med", "Service-Radio-2027").has_value());

    const auto logs = db.list_audit_logs();
    ASSERT_GE(logs.size(), 2u);
    EXPECT_TRUE(db.verify_audit_chain());

    char* errmsg = nullptr;
    const int rc = sqlite3_exec(
        db.raw_handle(),
        "UPDATE audit_log SET details = 'TAMPERED_RECORD' WHERE seq_id = 1;",
        nullptr, nullptr, &errmsg);
    if (errmsg) {
        sqlite3_free(errmsg);
    }
    ASSERT_EQ(rc, SQLITE_OK);
    EXPECT_FALSE(db.verify_audit_chain());
}

// ============================================================================
// 4. FhirAndAiIntegrationTests
// ============================================================================

TEST(FhirAndAiIntegrationTests, AllergyRecommenderRules) {
    AllergyRecommender recommender;
    const auto recs = recommender.recommend(
        "OMNIPAQUE_350", 2, ReactionType::IGE_ALLERGIC, ExamType::CTP, false);

    ASSERT_FALSE(recs.empty());
    auto pos = [&](const char* id) {
        return std::find_if(recs.begin(), recs.end(), [&](const auto& r) { return r.id == id; }) - recs.begin();
    };
    EXPECT_LT(pos("XENETIX_350"), pos("IOMERON_350"));  // other epitope cluster first (rules, no score)

    const auto med_it = std::find_if(recs.begin(), recs.end(),
                                     [](const auto& r) { return r.id == "MEDISCAN_350"; });
    ASSERT_NE(med_it, recs.end());
    EXPECT_EQ(med_it->guardrail_status, "BLOQUE_MEME_MOLECULE");

}

TEST(FhirAndAiIntegrationTests, FhirBundleCdsHooksAndCnpvExports) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.id = "EX_FHIR_01";
    ex.patient.dossier.heures_depuis_derniere_injection_iodee = 3.0;
    ex.evaluations = engine.evaluate(ex, kTodayIso);
    ASSERT_FALSE(ex.evaluations.empty());

    const Utilisateur doc = make_doctor();
    acknowledge_all_warnings(ex.evaluations, doc.id, "Protocole séquentiel TSA+CTP urgent");
    ex.evaluations = engine.evaluate(ex, kTodayIso);
    ASSERT_TRUE(RulesEngine::validate_examen(ex, ex.evaluations, doc, kNowTimestampIso));
    ex.signature_sha256 = ines::interop::compute_sha256_hex("EX_FHIR_01|signed");

    // Record saved before 2026-12 (twin removed since): its twin report must still export unchanged.
    const std::vector<TacSample> extrav_samples = {
        {0.0, 42.0}, {8.0, 43.0}, {16.0, 45.0}, {24.0, 44.0}
    };
    Injection inj;
    inj.id = "INJ_FHIR_01";
    inj.heure_debut_iso = kNowTimestampIso;
    inj.volume_reel_ml = 18.0;
    inj.debit_reel_ml_s = 5.0;
    inj.relais_saline_reel_ml = 40.0;
    inj.calibre_reel_g = 16;
    inj.produit_id = "OMNIPAQUE_350";
    inj.numero_lot = "LOT-OMN350-2604A";
    inj.surveillance_30min_effectuee = true;
    inj.incident_survenu = true;
    inj.grade_ring_messmer_incident = 2;
    inj.incidents_description = "Extravasation au pli du coude";
    inj.tac_samples = extrav_samples;
    inj.injector_telemetry = InjectorTelemetry{1.2, 310.0, true};
    TwinSurveillanceReport legacy{};
    legacy.diagnosis = InjectionDiagnosis::EXTRAVASATION_SUSPECTED;
    legacy.severity = "CRITICAL";
    legacy.confidence = 0.9;
    legacy.recommended_actions = {"Arrêter l'injection"};
    inj.twin_report = legacy;
    ex.injection = inj;

    AuditLog log;
    log.seq_id = 1;
    log.id = "AUD_01";
    log.horodatage_iso = kNowTimestampIso;
    log.utilisateur_id = doc.id;
    log.utilisateur_nom = doc.nom;
    log.action = "VALIDATE_EXAMEN";
    log.type_objet = "EXAMEN";
    log.id_objet = ex.id;
    log.details = "Validation médicale";

    // 1) FHIR R4 Bundle
    const std::string bundle_json = ines::interop::export_fhir_r4_bundle_json(ex, {log});
    QJsonParseError err{};
    const QJsonDocument bundle_doc = QJsonDocument::fromJson(QByteArray::fromStdString(bundle_json), &err);
    ASSERT_EQ(err.error, QJsonParseError::NoError);
    ASSERT_TRUE(bundle_doc.isObject());
    const QJsonObject bundle = bundle_doc.object();
    EXPECT_EQ(bundle.value("resourceType").toString(), QStringLiteral("Bundle"));
    const QJsonArray entries = bundle.value("entry").toArray();
    ASSERT_FALSE(entries.isEmpty());

    bool has_patient = false;
    bool has_consent = false;
    bool has_obs_creat = false;
    bool has_obs_egfr = false;
    bool has_medication_v08ab = false;
    bool has_detected_issue = false;
    bool has_med_admin = false;
    bool has_adverse_event = false;
    bool has_provenance = false;

    for (const QJsonValue& val : entries) {
        const QJsonObject res = val.toObject().value("resource").toObject();
        const QString rtype = res.value("resourceType").toString();
        if (rtype == QStringLiteral("Patient")) has_patient = true;
        if (rtype == QStringLiteral("Consent")) has_consent = true;
        if (rtype == QStringLiteral("DetectedIssue")) has_detected_issue = true;
        if (rtype == QStringLiteral("MedicationAdministration")) has_med_admin = true;
        if (rtype == QStringLiteral("AdverseEvent")) has_adverse_event = true;
        if (rtype == QStringLiteral("Provenance")) has_provenance = true;
        if (rtype == QStringLiteral("Observation")) {
            const QJsonArray codings = res.value("code").toObject().value("coding").toArray();
            for (const QJsonValue& cv : codings) {
                const QString code = cv.toObject().value("code").toString();
                if (code == QStringLiteral("2160-0")) has_obs_creat = true;
                if (code == QStringLiteral("98979-8")) has_obs_egfr = true;
            }
        }
        if (rtype == QStringLiteral("Medication")) {
            const QJsonArray codings = res.value("code").toObject().value("coding").toArray();
            for (const QJsonValue& cv : codings) {
                if (cv.toObject().value("code").toString() == QStringLiteral("V08AB")) {
                    has_medication_v08ab = true;
                }
            }
        }
    }

    EXPECT_TRUE(has_patient);
    EXPECT_TRUE(has_consent);
    EXPECT_TRUE(has_obs_creat);
    EXPECT_TRUE(has_obs_egfr);
    EXPECT_TRUE(has_medication_v08ab);
    EXPECT_TRUE(has_detected_issue);
    EXPECT_TRUE(has_med_admin);
    EXPECT_TRUE(has_adverse_event);
    EXPECT_TRUE(has_provenance);

    // 2) CDS Hooks JSON
    const std::string cds_json = ines::interop::export_cds_hooks_response_json(ex.evaluations);
    const QJsonDocument cds_doc = QJsonDocument::fromJson(QByteArray::fromStdString(cds_json), &err);
    ASSERT_EQ(err.error, QJsonParseError::NoError);
    ASSERT_TRUE(cds_doc.isObject());
    const QJsonArray cards = cds_doc.object().value("cards").toArray();
    ASSERT_EQ(cards.size(), static_cast<int>(ex.evaluations.size()));
    EXPECT_TRUE(cards[0].toObject().contains("indicator"));
    EXPECT_TRUE(cards[0].toObject().contains("summary"));

    // 3) CNPV ADR draft text
    const std::string cnpv = ines::interop::export_cnpv_adr_draft_text(ex);
    EXPECT_NE(cnpv.find("CNPV"), std::string::npos);
    EXPECT_NE(cnpv.find("LOT-OMN350-2604A"), std::string::npos);
    EXPECT_NE(cnpv.find("EXTRAVASATION_SUSPECTED"), std::string::npos);
    EXPECT_NE(cnpv.find(ex.signature_sha256), std::string::npos);
}

} // namespace

// GUI step 1: user-facing status labels are French and distinct from the storage codes.
TEST(DomainLabelTests, StatutLibelleIsFrenchAndKeepsStorageCode) {
    using ines::domain::StatutExamen;
    EXPECT_EQ(ines::domain::libelle(StatutExamen::A_VALIDER), "À signer");
    EXPECT_EQ(ines::domain::libelle(StatutExamen::VALIDE), "Signé");
    EXPECT_EQ(ines::domain::libelle(StatutExamen::INJECTE), "Injecté");
    EXPECT_EQ(ines::domain::to_string(StatutExamen::INJECTE), "INJECTE");  // storage/FHIR unchanged
    for (auto s : {StatutExamen::BROUILLON, StatutExamen::A_VERIFIER, StatutExamen::BLOQUE, StatutExamen::A_VALIDER,
                   StatutExamen::VALIDE, StatutExamen::INJECTE, StatutExamen::ARCHIVE, StatutExamen::ANNULE}) {
        EXPECT_NE(ines::domain::libelle(s), ines::domain::to_string(s));
    }
}

// GUI step 2: role home screens.
namespace {
ines::domain::Examen exam_with(const char* id, ines::domain::StatutExamen s, const char* date, bool followup = false) {
    ines::domain::Examen ex;
    ex.id = id;
    ex.statut = s;
    ex.date_prevue_iso = date;
    ex.suivi.programme = followup;
    return ex;
}
std::vector<std::string> ids(const std::vector<ines::workflow::WorklistItem>& items,
                             const std::vector<ines::domain::Examen>& exams) {
    std::vector<std::string> out;
    for (const auto& it : items) out.push_back(exams[it.index].id);
    return out;
}
} // namespace

TEST(WorklistTests, EachRoleSeesItsNextActionFirst) {
    using ines::domain::Role;
    using S = ines::domain::StatutExamen;
    const std::vector<ines::domain::Examen> exams = {
        exam_with("inj_done", S::INJECTE, "2026-12-01"),
        exam_with("signed", S::VALIDE, "2026-12-02"),
        exam_with("draft_old", S::BROUILLON, "2026-11-30"),
        exam_with("to_sign", S::A_VALIDER, "2026-12-02"),
        exam_with("inj_followup", S::INJECTE, "2026-11-29", true),
        exam_with("archived", S::ARCHIVE, "2026-11-01"),
    };
    // Physician: open drafts (newest first), then signed, then follow-up to enter, then done; archive hidden.
    EXPECT_EQ(ids(ines::workflow::worklist_for(Role::MEDECIN, exams), exams),
              (std::vector<std::string>{"to_sign", "draft_old", "signed", "inj_followup", "inj_done"}));
    // Technician: only signed prescriptions waiting for injection.
    EXPECT_EQ(ids(ines::workflow::worklist_for(Role::TECHNICIEN, exams), exams), (std::vector<std::string>{"signed"}));
    // Admin: everything, archive included.
    EXPECT_EQ(ines::workflow::worklist_for(Role::ADMIN, exams).size(), exams.size());
}

// Production: a new patient opens with age/weight "À saisir" (-1 / 0) and must be blocked until filled.
TEST(RulesEngineTests, NewPatientWithoutAgeOrWeightIsBlockedByDataCompleteness) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.patient.age_ans = -1;
    ex.patient.poids_kg = 0.0;
    ex.patient.taille_cm = std::nullopt;
    const auto evals = engine.evaluate(ex, kTodayIso);
    const auto it = std::find_if(evals.begin(), evals.end(), [](const auto& e) { return e.regle_code == "R-DAT-01"; });
    ASSERT_NE(it, evals.end());
    EXPECT_EQ(it->niveau, NiveauAlerte::BLOQUANTE);
}

// Review fix: the service must never lose its last active administrator.
TEST(DatabaseStorageTests, LastActiveAdminCannotBeDeactivatedOrDemoted) {
    Database db(":memory:");
    Utilisateur admin = make_user("USR_A", "admin.sih", Role::ADMIN);
    ASSERT_TRUE(db.upsert_user(admin, "Service-Radio-2027", "SYSTEM", "Installation"));
    Utilisateur demoted = admin;
    demoted.role = Role::MEDECIN;
    EXPECT_FALSE(db.upsert_user(demoted, "", "USR_A", "admin"));
    Utilisateur inactive = admin;
    inactive.actif = false;
    EXPECT_FALSE(db.upsert_user(inactive, "", "USR_A", "admin"));
    // With a second active admin, the first may step down.
    ASSERT_TRUE(db.upsert_user(make_user("USR_B", "admin.2", Role::ADMIN), "Service-Radio-2028", "USR_A", "admin"));
    EXPECT_TRUE(db.upsert_user(demoted, "", "USR_B", "admin.2"));
}

TEST(PasswordTests, PolicyRejectsPasswordContainingTheLogin) {
    EXPECT_TRUE(ines::storage::password_policy_error("admin.sih-2027x", "admin.sih").has_value());
    EXPECT_FALSE(ines::storage::password_policy_error("Service-Radio-2027", "admin.sih").has_value());
}

// "Modifier le protocole": each unresolved alert outlines the field to verify (red > yellow).
TEST(AlertTargetTests, UnresolvedAlertsOutlineTheirFields) {
    using ines::workflow::Cible;
    auto ev = [](const char* code, NiveauAlerte n, bool ack = false) {
        EvaluationRegle e;
        e.regle_code = code;
        e.niveau = n;
        e.acquittee = ack;
        e.message_fr = code;
        return e;
    };
    const auto h = ines::workflow::surlignages({
        ev("R-PAR-01", NiveauAlerte::BLOQUANTE),               // flow out of bounds -> red flow
        ev("R-PAR-05", NiveauAlerte::AVERTISSEMENT),           // catheter advisory -> yellow catheter
        ev("R-DAT-01", NiveauAlerte::BLOQUANTE),               // missing data -> red catheter wins over yellow
        ev("R-PAR-07", NiveauAlerte::AVERTISSEMENT, true),     // maintained with motif -> no highlight
        ev("R-PAR-03", NiveauAlerte::INFORMATION),             // information -> no highlight
        ev("R-REN-02", NiveauAlerte::AVERTISSEMENT),           // stale creatinine -> patient step
        ev("R-REN-03", NiveauAlerte::AVERTISSEMENT),           // clinical judgement -> no field, step 4
    });
    ASSERT_TRUE(h.count(Cible::DEBIT));
    EXPECT_EQ(h.at(Cible::DEBIT).niveau, NiveauAlerte::BLOQUANTE);
    ASSERT_TRUE(h.count(Cible::CATHETER));
    EXPECT_EQ(h.at(Cible::CATHETER).niveau, NiveauAlerte::BLOQUANTE);
    EXPECT_FALSE(h.count(Cible::RELAIS_SALINE));
    EXPECT_FALSE(h.count(Cible::VOLUME));
    ASSERT_TRUE(h.count(Cible::PATIENT));
    EXPECT_EQ(ines::workflow::etape_de(Cible::PATIENT), 0);
    EXPECT_EQ(ines::workflow::etape_de(Cible::DEBIT), 2);

    // Banner: every alert to act on (not one per field), blocking first.
    const auto pts = ines::workflow::points_a_verifier({
        ev("R-REN-03", NiveauAlerte::AVERTISSEMENT), ev("R-MED-01", NiveauAlerte::AVERTISSEMENT),
        ev("R-PAR-01", NiveauAlerte::BLOQUANTE), ev("R-PAR-07", NiveauAlerte::AVERTISSEMENT, true)});
    ASSERT_EQ(pts.size(), 3u);
    EXPECT_EQ(pts[0].second.code, "R-PAR-01");
    EXPECT_EQ(pts[0].first, 2);
    EXPECT_EQ(pts[2].second.code, "R-MED-01");
    EXPECT_EQ(pts[2].first, 3);  // confirmed with a motif at step 4, nothing to change on step 1

    // A blocking alert with no input to fix is still listed, with the step that handles it.
    const auto sig = ines::workflow::points_a_verifier({ev("R-TUN-03", NiveauAlerte::BLOQUANTE),
                                                        ev("R-TRA-03", NiveauAlerte::BLOQUANTE)});
    ASSERT_EQ(sig.size(), 2u);
    EXPECT_EQ(sig[0].first, 3);
    EXPECT_EQ(sig[1].first, 4);
}

// Proposed fixes must actually clear the alerts they answer once applied.
TEST(PropositionTests, ApplyingProposedFixesClearsProtocolBlocks) {
    using ines::workflow::Action;
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.protocole = ines::math::preset_for_type(TypeExamen::BRAIN_CT);  // bounds 50-80 mL, 2-3 mL/s, 20 G
    ex.type = TypeExamen::BRAIN_CT;
    ex.protocole.debit_ml_s = 6.0;   // R-PAR-01
    ex.protocole.calibre_g = 22;     // R-PAR-04
    ex.protocole.relais_saline_ml = 70.0;  // R-PAR-07
    auto evals = engine.evaluate(ex, kTodayIso);
    auto fired = [&](const char* code) {
        return std::any_of(evals.begin(), evals.end(), [&](const auto& e) { return e.regle_code == code; });
    };
    ASSERT_TRUE(fired("R-PAR-01"));
    ASSERT_TRUE(fired("R-PAR-04"));
    // Proposals agree with each other: the catheter is sized for the corrected flow (3 mL/s -> protocol's 20 G).
    for (const auto& p : ines::workflow::propositions(ex, evals)) {
        if (p.action == Action::CATHETER) {
            EXPECT_EQ(static_cast<int>(p.valeur), 20);
        }
    }

    // Apply until nothing mechanical is left to propose (each step re-evaluates, as the UI does).
    for (int round = 0; round < 3; ++round) {
        for (const auto& p : ines::workflow::propositions(ex, evals)) {
            if (p.action == Action::DEBIT) ex.protocole.debit_ml_s = p.valeur;
            if (p.action == Action::VOLUME) ex.protocole.volume_ml = p.valeur;
            if (p.action == Action::CATHETER) ex.protocole.calibre_g = static_cast<int>(p.valeur);
            if (p.action == Action::RELAIS_SALINE) ex.protocole.relais_saline_ml = p.valeur;
        }
        evals = engine.evaluate(ex, kTodayIso);
    }
    EXPECT_FALSE(fired("R-PAR-01"));
    EXPECT_FALSE(fired("R-PAR-04"));
    EXPECT_FALSE(fired("R-PAR-07"));
    EXPECT_DOUBLE_EQ(ex.protocole.debit_ml_s, 3.0);  // nearest allowed value, not an arbitrary one
}

TEST(PropositionTests, ClinicalJudgementAlertsGetNoAutomaticFix) {
    Examen ex = make_base_ctp_exam();
    EvaluationRegle renal;
    renal.regle_code = "R-REN-03";
    renal.niveau = NiveauAlerte::AVERTISSEMENT;
    EvaluationRegle metformin = renal;
    metformin.regle_code = "R-MED-01";
    EXPECT_TRUE(ines::workflow::propositions(ex, {renal, metformin}).empty());
}

// Bug (user report): an unsigned exam left at stage TRACABILITE was blocked forever by R-TRA-03 (lot number),
// which belongs to step 5 and cannot be filled before signature. It applies only once signed.
TEST(RulesEngineTests, TraceabilitySignOffOnlyAppliesAfterSignature) {
    const RulesEngine engine = load_canonical_engine();
    Examen ex = make_base_ctp_exam();
    ex.workflow_step = "TRACABILITE";
    for (auto st : {StatutExamen::BROUILLON, StatutExamen::BLOQUE, StatutExamen::A_VALIDER}) {
        ex.statut = st;
        const auto evals = engine.evaluate(ex, kTodayIso);
        EXPECT_FALSE(std::any_of(evals.begin(), evals.end(), [](const auto& e) { return e.regle_code == "R-TRA-03"; }));
    }
    ex.statut = StatutExamen::VALIDE;
    const auto evals = engine.evaluate(ex, kTodayIso);
    EXPECT_TRUE(std::any_of(evals.begin(), evals.end(), [](const auto& e) { return e.regle_code == "R-TRA-03"; }));
}
