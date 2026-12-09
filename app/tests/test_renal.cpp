// Renal-risk pivot tests (R1–R8): pure maths, new rules, provenance schema, storage round-trip.
#include <gtest/gtest.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <set>
#include <string>
#include <vector>

#include "core/domain/types.hpp"
#include "core/interop/fhir_exporter.hpp"
#include "core/math/clinical_math.hpp"
#include "core/renal/renal_assessment.hpp"
#include "core/rules/rules_engine.hpp"
#include "core/storage/database.hpp"

namespace {

using namespace ines::domain;
using ines::rules::RulesEngine;
namespace renal = ines::renal;

constexpr const char* kToday = "2026-11-27";

std::string data_path(const std::string& f) { return std::string(INES_DATA_DIR) + "/" + f; }

Examen base_exam() {
    Examen ex;
    ex.id = "EX_RENAL";
    ex.type = TypeExamen::CTP;
    ex.protocole = ines::math::preset_for_type(TypeExamen::CTP);
    ex.patient.nom_complet = "Patient Synthétique";
    ex.patient.age_ans = 58;
    ex.patient.sexe = Sexe::MASCULIN;
    ex.patient.poids_kg = 72.0;
    ex.patient.taille_cm = 175.0;
    ex.patient.dossier.consentement_patient_ou_tuteur = true;
    ex.patient.dossier.bilan_renal.creatinine_umol_l = 100.0;
    ex.patient.dossier.bilan_renal.date_dosage_iso = "2026-11-22";
    ProduitContraste p;
    p.id = "OMNIPAQUE_350";
    p.nom = "Omnipaque 350";
    p.molecule = "iohexol";
    p.concentration_mg_i_ml = 350.0;
    ex.produit = p;
    return ex;
}

void set_egfr(Examen& ex, double egfr) { ex.patient.dossier.bilan_renal.edfg_relatif = egfr; }

bool fired(const std::vector<EvaluationRegle>& evals, const std::string& code) {
    for (const auto& e : evals) if (e.regle_code == code) return true;
    return false;
}

RulesEngine engine() {
    RulesEngine e;
    EXPECT_TRUE(e.load_from_json(data_path("rules.json")));
    return e;
}

// ---------- R1 ----------

TEST(RenalR1, SchwartzChildAcceptance) {
    EXPECT_NEAR(ines::math::compute_revised_schwartz_2009(60.0, 150.0), 91.27, 0.05);
}

TEST(RenalR1, CkdEpiAdultAcceptance) {
    EXPECT_NEAR(ines::math::compute_ckd_epi_2021(100.0, 58, Sexe::MASCULIN), 75.24, 0.05);
}

TEST(RenalR1, Bands) {
    using renal::BandeDFG;
    EXPECT_EQ(renal::bande_dfg(75.0, DialyseType::NONE), BandeDFG::SUP_EGAL_45);
    EXPECT_EQ(renal::bande_dfg(45.0, DialyseType::NONE), BandeDFG::SUP_EGAL_45);
    EXPECT_EQ(renal::bande_dfg(44.9, DialyseType::NONE), BandeDFG::DE_30_A_44);
    EXPECT_EQ(renal::bande_dfg(30.0, DialyseType::NONE), BandeDFG::DE_30_A_44);
    EXPECT_EQ(renal::bande_dfg(29.9, DialyseType::NONE), BandeDFG::INF_30);
    EXPECT_EQ(renal::bande_dfg(80.0, DialyseType::HEMODIALYSIS), BandeDFG::DIALYSE);
    EXPECT_EQ(renal::bande_dfg(std::nullopt, DialyseType::NONE), BandeDFG::INCONNU);
}

// ---------- R2 ----------

TEST(RenalR2, KdigoAcceptance80To140In36h) {
    const auto r = renal::evaluer_kdigo({{0.0, 80.0}, {36.0, 140.0}});
    EXPECT_TRUE(r.ira);
    EXPECT_EQ(r.stade, 1);
    EXPECT_NEAR(r.ratio, 1.75, 1e-9);
    EXPECT_NEAR(r.delta_umol_l, 60.0, 1e-9);
}

TEST(RenalR2, KdigoStagesAndWindows) {
    EXPECT_EQ(renal::evaluer_kdigo({{0, 80}, {24, 170}}).stade, 2);   // 2.1x
    EXPECT_EQ(renal::evaluer_kdigo({{0, 80}, {24, 250}}).stade, 3);   // 3.1x
    EXPECT_EQ(renal::evaluer_kdigo({{0, 200}, {24, 360}}).stade, 3);  // ≥ 353.6 µmol/L
    EXPECT_FALSE(renal::evaluer_kdigo({{0, 80}, {24, 95}}).ira);      // +15, 1.19x
    const auto delta_only = renal::evaluer_kdigo({{0, 100}, {24, 130}});
    EXPECT_TRUE(delta_only.ira);                                       // +30 within 48 h
    EXPECT_EQ(delta_only.stade, 1);
    EXPECT_FALSE(renal::evaluer_kdigo({{0, 100}, {72, 130}}).ira);    // +30 but after 48 h, 1.3x
    EXPECT_FALSE(renal::evaluer_kdigo({{0, 80}, {200, 140}}).ira);    // 1.75x but outside 7 days
    EXPECT_FALSE(renal::evaluer_kdigo({{0, 80}}).ira);                // a single value is not enough
}

TEST(RenalR2, KdigoFromIsoHistory) {
    const auto r = renal::evaluer_kdigo_historique(
        {{"2026-11-25T08:00", 80.0}, {"2026-11-26T20:00", 140.0}});
    EXPECT_TRUE(r.ira);
    EXPECT_EQ(r.stade, 1);
}

TEST(RenalR2, PostContrastWindowIs72h) {
    EXPECT_TRUE(renal::evaluer_suivi_post_contraste(100.0, 130.0, 60.0).ira);  // +30 at 60 h
    EXPECT_FALSE(renal::evaluer_suivi_post_contraste(100.0, 110.0, 60.0).ira);
}

TEST(RenalR2, KineticEgfrChen) {
    // Steady state: KeGFR equals the steady-state eGFR (Chen & Chiaramonte 2019).
    EXPECT_NEAR(*renal::dfg_cinetique_chen(100, 100, 24, 100, 75.24, 150), 75.24, 1e-9);
    // Worked hand calculation with the paper's case inputs and eq. 8 (fixed volume):
    // SScr 0.88 mg/dL, eGFR 100, Cr 2.22 -> 3.49 mg/dL over 21.45 h, max rise = Gen/V0 (V0 = 0.5 L/kg x 101.4 kg).
    const double k = 88.4;
    const double max_rise = renal::hausse_max_defaut_umol_l_jour(0.88 * k, 100.0, 101.4);
    EXPECT_NEAR(max_rise / k, 2.4994, 1e-3);
    EXPECT_NEAR(*renal::dfg_cinetique_chen(2.22 * k, 3.49 * k, 21.45, 0.88 * k, 100.0, max_rise), 13.30, 0.01);
    EXPECT_FALSE(renal::dfg_cinetique_chen(100, 140, 0, 100, 75, 150).has_value());
}

// ---------- R3 ----------

TEST(RenalR3, DiabetesIsScreeningNotIndependent) {
    Examen ex = base_exam();
    ex.patient.dossier.diabete = true;
    ex.patient.dossier.hypertension = true;
    for (const auto& f : renal::profil_risque(ex)) {
        if (f.libelle == "Diabète" || f.libelle == "Hypertension artérielle") {
            EXPECT_TRUE(f.present);
            EXPECT_FALSE(f.independant);
        }
        if (f.independant) {
            EXPECT_FALSE(f.present) << f.libelle;  // eGFR 75: no true risk factor
        }
    }
}

// ---------- R4 ----------

TEST(RenalR4, IodineLedgerTsaPlusCtp) {
    const std::vector<InjectionAnterieure> prev{{"TSA", 0.2, 80.0, 350.0}, {"old", 80.0, 100.0, 350.0}};
    EXPECT_NEAR(renal::cumul_iode_72h_g(prev, 50.0, 350.0), 45.5, 1e-9);
}

TEST(RenalR4, HydrationPlan72kg) {
    Examen ex = base_exam();
    set_egfr(ex, 25.0);
    ex.patient.dossier.metformine = true;
    const auto plan = renal::plan_prevention(ex);
    EXPECT_TRUE(plan.hydratation);
    EXPECT_NEAR(plan.hydratation_min_ml, 504.0, 1e-9);
    EXPECT_NEAR(plan.hydratation_max_ml, 1080.0, 1e-9);
    EXPECT_EQ(plan.delai_min_h, 48.0);
    EXPECT_TRUE(plan.suivi_creatinine);
    EXPECT_TRUE(plan.conseil_bas_kv);
    bool metformin_stop = false;
    for (const auto& l : plan.lignes) metformin_stop |= l.texte.find("arrêt le jour") != std::string::npos;
    EXPECT_TRUE(metformin_stop);
}

TEST(RenalR4, HaemodialysisNoHydration) {
    Examen ex = base_exam();
    set_egfr(ex, 8.0);
    ex.patient.dossier.dialyse = DialyseType::HEMODIALYSIS;
    const auto plan = renal::plan_prevention(ex);
    EXPECT_FALSE(plan.hydratation);
    EXPECT_EQ(plan.delai_min_h, 48.0);
    EXPECT_FALSE(plan.suivi_creatinine);
}

// ---------- New rules ----------

TEST(RenalRules, AkiInProgressFromHistory) {
    Examen ex = base_exam();
    ex.patient.dossier.historique_creatinine = {{"2026-11-25T08:00", 80.0}, {"2026-11-26T20:00", 140.0}};
    const auto evals = engine().evaluate(ex, kToday);
    EXPECT_TRUE(fired(evals, "R-REN-12"));
    EXPECT_TRUE(fired(evals, "R-REN-03"));  // AKI is a risk factor for IV
    EXPECT_TRUE(fired(evals, "R-REN-14"));
}

TEST(RenalRules, DelayRuleFiresWhenEgfrUnknown) {
    Examen ex = base_exam();
    ex.patient.dossier.bilan_renal.creatinine_umol_l.reset();
    ex.patient.dossier.bilan_renal.date_dosage_iso.clear();
    ex.patient.dossier.heures_depuis_derniere_injection_iodee = 1.0;
    EXPECT_TRUE(fired(engine().evaluate(ex, kToday), "R-DEL-01"));
    ex.patient.dossier.heures_depuis_derniere_injection_iodee = 5.0;
    EXPECT_FALSE(fired(engine().evaluate(ex, kToday), "R-DEL-01"));
}

TEST(RenalRules, SameSessionAcquisitionCountsInLedgerNotInDelay) {
    Examen ex = base_exam();
    ex.protocole.volume_ml = 50.0;
    InjectionAnterieure tsa{"Angioscanner TSA", 0.25, 80.0, 350.0};
    tsa.meme_seance = true;
    ex.patient.dossier.injections_72h = {tsa};
    const auto evals = engine().evaluate(ex, kToday);
    EXPECT_FALSE(fired(evals, "R-DEL-01"));
    EXPECT_TRUE(fired(evals, "R-DOS-01"));
    EXPECT_FALSE(ines::renal::heures_depuis_derniere_injection(ex.patient.dossier).has_value());
    ex.patient.dossier.injections_72h[0].meme_seance = false; // a separate earlier exam
    EXPECT_TRUE(fired(engine().evaluate(ex, kToday), "R-DEL-01"));
}

TEST(RenalRules, IcuThresholdIsInformationOnly) {
    Examen ex = base_exam();
    set_egfr(ex, 40.0);
    ex.patient.dossier.reanimation = true;
    const auto evals = engine().evaluate(ex, kToday);
    EXPECT_TRUE(fired(evals, "R-REN-13"));
    EXPECT_FALSE(fired(evals, "R-REN-03"));
    EXPECT_TRUE(RulesEngine::can_validate(ex, evals));
}

TEST(RenalRules, FollowUpCaAki) {
    Examen ex = base_exam();
    ex.suivi.creatinine_controle_umol_l = 140.0;
    ex.suivi.heures_apres_injection = 60.0;
    EXPECT_TRUE(fired(engine().evaluate(ex, kToday), "R-REN-15"));
    ex.suivi.creatinine_controle_umol_l = 105.0;
    EXPECT_FALSE(fired(engine().evaluate(ex, kToday), "R-REN-15"));
}

TEST(RenalRules, InformationRulesSeafoodPregnancyLedgerLowKv) {
    Examen ex = base_exam();
    ex.patient.dossier.allergie.allergie_fruits_de_mer_ou_iode = true;
    ex.patient.dossier.grossesse = true;
    ex.patient.dossier.injections_72h = {{"TSA", 0.5, 80.0, 350.0}};
    auto evals = engine().evaluate(ex, kToday);
    EXPECT_TRUE(fired(evals, "R-ALL-03"));
    EXPECT_TRUE(fired(evals, "R-PRG-01"));
    EXPECT_TRUE(fired(evals, "R-DOS-01"));
    EXPECT_FALSE(fired(evals, "R-ALL-01"));
    EXPECT_FALSE(fired(evals, "R-DOS-02"));
    set_egfr(ex, 25.0);
    EXPECT_TRUE(fired(engine().evaluate(ex, kToday), "R-DOS-02"));
}

TEST(RenalR5, StrokeFastPathAddsNoMandatoryInput) {
    auto needs_input = [](const std::vector<EvaluationRegle>& evals) {
        int n = 0;
        for (const auto& e : evals) n += e.niveau != NiveauAlerte::INFORMATION;
        return n;
    };
    Examen normal = base_exam();
    const auto normal_evals = engine().evaluate(normal, kToday);

    Examen stroke = base_exam();
    stroke.urgence_vitale = true;
    stroke.patient.dossier.consentement_patient_ou_tuteur = false;
    stroke.patient.dossier.bilan_renal.creatinine_umol_l.reset();
    stroke.patient.dossier.bilan_renal.date_dosage_iso.clear();
    const auto stroke_evals = engine().evaluate(stroke, kToday);

    EXPECT_LE(needs_input(stroke_evals), needs_input(normal_evals));
    EXPECT_TRUE(RulesEngine::can_validate(stroke, stroke_evals));
    EXPECT_TRUE(renal::plan_prevention(stroke).suivi_creatinine);
}

// ---------- R8 ----------

TEST(RenalR8, EveryRuleHasVerifiedProvenance) {
    QFile f(QString::fromStdString(data_path("references.json")));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    std::set<std::string> keys;
    for (const auto& v : QJsonDocument::fromJson(f.readAll()).array()) {
        keys.insert(v.toObject().value("key").toString().toStdString());
    }
    const auto e = engine();
    ASSERT_EQ(e.rule_definitions().size(), 44u);
    for (const auto& r : e.rule_definitions()) {
        EXPECT_FALSE(r.source_key.empty()) << r.code;
        EXPECT_TRUE(keys.count(r.source_key)) << r.code << " -> " << r.source_key;
        EXPECT_FALSE(r.section.empty()) << r.code;
        EXPECT_FALSE(r.rationale_fr.empty()) << r.code;
        EXPECT_FALSE(r.version.empty()) << r.code;
        EXPECT_EQ(r.last_reviewed.size(), 10u) << r.code;
    }
}

TEST(RenalStorage, NewFieldsRoundTrip) {
    Examen ex = base_exam();
    ex.patient.dossier.historique_creatinine = {{"2026-11-25T08:00", 80.0}};
    ex.patient.dossier.injections_72h = {{"TSA", 0.5, 80.0, 350.0}};
    ex.patient.dossier.reanimation = true;
    ex.patient.dossier.grossesse = true;
    ex.patient.dossier.allergie.allergie_fruits_de_mer_ou_iode = true;
    ex.suivi.programme = true;
    ex.suivi.creatinine_controle_umol_l = 120.0;
    ex.suivi.heures_apres_injection = 48.0;
    ex.conseil_bas_kv_accepte = true;
    const auto back = ines::storage::examen_from_json(ines::storage::examen_to_json(ex));
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->patient.dossier.historique_creatinine.size(), 1u);
    EXPECT_EQ(back->patient.dossier.injections_72h.at(0).volume_ml, 80.0);
    EXPECT_TRUE(back->patient.dossier.reanimation);
    EXPECT_TRUE(back->patient.dossier.grossesse);
    EXPECT_TRUE(back->patient.dossier.allergie.allergie_fruits_de_mer_ou_iode);
    EXPECT_EQ(*back->suivi.creatinine_controle_umol_l, 120.0);
    EXPECT_TRUE(back->conseil_bas_kv_accepte);
}

TEST(RenalFhir, CarePlanFollowUpAndCaAkiExported) {
    Examen ex = base_exam();
    set_egfr(ex, 25.0);
    ex.suivi.creatinine_controle_umol_l = 140.0;
    ex.suivi.heures_apres_injection = 60.0;
    ex.evaluations = engine().evaluate(ex, kToday);
    const std::string bundle = ines::interop::export_fhir_r4_bundle_json(ex);
    EXPECT_NE(bundle.find("\"CarePlan\""), std::string::npos);
    EXPECT_NE(bundle.find("obs-creat-suivi-"), std::string::npos);
    EXPECT_NE(bundle.find("N17.9"), std::string::npos);
    const std::string cnpv = ines::interop::export_cnpv_adr_draft_text(ex);
    EXPECT_NE(cnpv.find("CA-AKI"), std::string::npos);
}

} // namespace

// Production: age not entered yet (-1, "À saisir") must give "no eGFR", never throw.
TEST(RenalTests, UnknownAgeGivesNoEgfrInsteadOfThrowing) {
    ines::domain::Examen ex;
    ex.patient.age_ans = -1;
    ex.patient.dossier.bilan_renal.creatinine_umol_l = 230.7;
    ex.patient.dossier.bilan_renal.edfg_relatif.reset();
    EXPECT_NO_THROW({ EXPECT_FALSE(ines::renal::dfg_relatif(ex).has_value()); });
}
