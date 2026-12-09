#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace ines::ai {

enum class EpitopeGroup { GROUP_A, GROUP_B, NON_IODINATED };
enum class ReactionType { IGE_ALLERGIC, NON_ALLERGIC_CHEMOTOXIC, UNKNOWN };
enum class ExamType { CTP, TSA_CTA, AUTRE_CT };

struct ContrastProduct {
    std::string id;
    std::string brand_name;
    std::string molecule;
    EpitopeGroup epitope_group;
    bool is_dimer;
    int concentration_mg_ml;
    int osmolality_mosm_kg;
    bool in_stock_tunisia_pct;
    bool is_iodinated;
};

struct AllergyRecommendation {
    std::string id;
    std::string brand_name;
    std::string molecule;
    EpitopeGroup epitope_group;
    int concentration_mg_ml;
    int osmolality_mosm_kg;
    bool in_stock_tunisia_pct;
    double ml_raw_score;
    double final_score;
    std::string guardrail_status;
    bool surveillance_30_min_required;
    std::string rationale;
};

/// Blocking statuses: same molecule, positive skin test, out of stock.
inline bool is_blocking_status(const std::string& status) {
    return status == "BLOQUE_MEME_MOLECULE" || status == "BLOQUE_TEST_CUTANE_POSITIF" || status == "RUPTURE_STOCK_PCT";
}

/// Deterministic order shown to clinicians (no model score): usable first, then another epitope cluster
/// before the culprit's cluster, then brand name.
inline void order_without_score(std::vector<AllergyRecommendation>& recs, EpitopeGroup culprit_group) {
    auto key = [&](const AllergyRecommendation& r) {
        const bool same_cluster = r.concentration_mg_ml > 0 && r.epitope_group == culprit_group;  // iodinated only
        return std::make_tuple(is_blocking_status(r.guardrail_status), same_cluster, r.brand_name);
    };
    std::stable_sort(recs.begin(), recs.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
}

class AllergyRecommender {
public:
    // Trained L2-regularized logistic regression weights exported from
    // ai_modules/models/allergy_model_weights.json (16 features).
    static constexpr std::array<double, 16> kDefaultWeights = {
        -0.196053, 0.203147, 0.479839, -1.048142,
        1.479873, 0.093806, -1.966141, -0.536333,
        -0.608472, -0.572944, 0.100994, 0.232195,
        0.550481, 0.168468, 0.883538, -0.852763
    };

    explicit AllergyRecommender(
        std::array<double, 16> weights = kDefaultWeights,
        std::vector<ContrastProduct> catalog = default_catalog())
        : weights_(weights), catalog_(std::move(catalog)) {}

    static std::vector<ContrastProduct> default_catalog() {
        return {
            {"OMNIPAQUE_350", "Omnipaque 350", "iohexol", EpitopeGroup::GROUP_A, false, 350, 780, true, true},
            {"MEDISCAN_350", "Mediscan 350 (MédiS)", "iohexol", EpitopeGroup::GROUP_A, false, 350, 780, true, true},
            {"IOMERON_350", "Iomeron 350", "iomeprol", EpitopeGroup::GROUP_A, false, 350, 618, true, true},
            {"IOMERON_400", "Iomeron 400", "iomeprol", EpitopeGroup::GROUP_A, false, 400, 726, true, true},
            {"IOPAMIRON_370", "Iopamiron 370", "iopamidol", EpitopeGroup::GROUP_A, false, 370, 796, true, true},
            {"ULTRAVIST_370", "Ultravist 370", "iopromide", EpitopeGroup::GROUP_A, false, 370, 774, true, true},
            {"VISIPAQUE_320", "Visipaque 320", "iodixanol", EpitopeGroup::GROUP_A, true, 320, 290, true, true},
            {"XENETIX_350", "Xenetix 350", "iobitridol", EpitopeGroup::GROUP_B, false, 350, 915, true, true},
            {"MRI_TOF_ASL", "IRM sans iode (ARM-TOF / Perfusion ASL)", "non_iodine_mri", EpitopeGroup::NON_IODINATED, false, 0, 0, true, false},
            {"NCCT_PLAIN", "Scanner cérébral sans injection (TDM non injectée)", "no_contrast", EpitopeGroup::NON_IODINATED, false, 0, 0, true, false}
        };
    }

    std::vector<AllergyRecommendation> recommend(
        const std::string& culprit_id,
        int ring_messmer_grade,
        ReactionType reaction_type,
        ExamType exam_type,
        bool is_vital_emergency,
        const std::vector<std::string>& skin_negative_ids = {},
        const std::vector<std::string>& skin_positive_ids = {}) const {

        if (ring_messmer_grade < 1 || ring_messmer_grade > 4) {
            throw std::invalid_argument("ring_messmer_grade must be in [1, 4].");
        }

        const ContrastProduct* culprit = nullptr;
        for (const auto& p : catalog_) {
            if (p.id == culprit_id) {
                culprit = &p;
                break;
            }
        }
        if (!culprit) {
            throw std::invalid_argument("Unknown culprit_id: " + culprit_id);
        }
        if (!culprit->is_iodinated) {
            throw std::invalid_argument("Culprit product must be an iodinated contrast agent: " + culprit_id);
        }

        std::vector<AllergyRecommendation> recs;
        recs.reserve(catalog_.size());

        for (const auto& cand : catalog_) {
            const bool in_pos = std::find(skin_positive_ids.begin(), skin_positive_ids.end(), cand.id) != skin_positive_ids.end();
            const bool in_neg = std::find(skin_negative_ids.begin(), skin_negative_ids.end(), cand.id) != skin_negative_ids.end();
            const bool s_pos = cand.is_iodinated && in_pos;
            const bool s_neg = cand.is_iodinated && in_neg && !s_pos;

            const auto feats = extract_features(*culprit, cand, ring_messmer_grade, reaction_type, exam_type, is_vital_emergency, s_neg, s_pos);
            double z = 0.0;
            for (std::size_t i = 0; i < weights_.size(); ++i) {
                z += weights_[i] * feats[i];
            }
            const double raw_prob = sigmoid(z);
            double effective_score = raw_prob;
            std::string status = "AUTORISE_SOUS_VALIDATION";
            std::string rationale;

            const bool needs_350 = (exam_type == ExamType::CTP || exam_type == ExamType::TSA_CTA);
            const std::string exam_str = exam_label(exam_type);

            if (cand.is_iodinated && cand.molecule == culprit->molecule) {
                status = "BLOQUE_MEME_MOLECULE";
                effective_score = 0.0;
                rationale = "Contre-indiqué : même molécule (" + cand.molecule + ") que l'agent incriminé (" + culprit->brand_name + ").";
            } else if (s_pos) {
                status = "BLOQUE_TEST_CUTANE_POSITIF";
                effective_score = 0.0;
                rationale = "Contre-indiqué : test cutané allergologique positif.";
            } else if (cand.is_iodinated && !cand.in_stock_tunisia_pct) {
                status = "RUPTURE_STOCK_PCT";
                effective_score = 0.0;
                rationale = "Indisponible dans le stock PCT/service sélectionné.";
            } else if (cand.is_iodinated && needs_350 && cand.concentration_mg_ml < 350) {
                status = "NON_CONFORME_PROTOCOLE_350";
                effective_score = std::min(effective_score, 0.15);
                rationale = "Concentration insuffisante (" + std::to_string(cand.concentration_mg_ml) + " mg I/mL < 350 mg I/mL requis pour " + exam_str + ").";
            } else if (!cand.is_iodinated) {
                if (cand.id == "NCCT_PLAIN" && needs_350) {
                    status = "OPTION_NON_IODEE_NON_VASCULAIRE";
                    effective_score = std::min(effective_score, 0.35);
                    rationale = "TDM sans injection : n'explore pas la perfusion ni les vaisseaux (" + exam_str + ") ; utile uniquement pour éliminer une hémorragie avant IRM.";
                } else {
                    status = (ring_messmer_grade >= 3) ? "ALTERNATIVE_NON_IODEE_RECOMMANDEE" : "OPTION_NON_IODEE";
                    rationale = "Aucune exposition iodée (éviction complète du risque d'hypersensibilité aux PCI).";
                }
            } else {
                if (ring_messmer_grade >= 3 && !s_neg) {
                    if (is_vital_emergency) {
                        status = "URGENCE_VITALE_DEROGATION_ALLERGIE";
                        effective_score = std::min(effective_score, 0.50);
                        rationale = "Urgence vitale (Grade 3-4 antérieur) : bilan allergologique différé ; privilégier un changement de cluster avec chariot de réanimation prêt et avis radiologue senior.";
                    } else {
                        status = "AVERTISSEMENT_ANAPHYLAXIE_GRADE_3_4";
                        effective_score = std::min(effective_score, 0.45);
                        rationale = "Réaction sévère (Grade 3-4) hors urgence vitale : bilan allergologique impératif avant réintroduction iodée ; privilégier l'imagerie non iodée.";
                    }
                }
                if (cand.epitope_group != culprit->epitope_group) {
                    append_part(rationale, "Changement de cluster structurel : " + epitope_label(culprit->epitope_group) + " -> " + epitope_label(cand.epitope_group) + " (Lerondeau et al.).");
                } else {
                    append_part(rationale, "Même cluster (" + epitope_label(cand.epitope_group) + ") : risque de réactivité croisée ; validation par tests cutanés recommandée.");
                }
                if (reaction_type == ReactionType::NON_ALLERGIC_CHEMOTOXIC && cand.osmolality_mosm_kg < culprit->osmolality_mosm_kg) {
                    append_part(rationale, "Osmolalité réduite (" + std::to_string(cand.osmolality_mosm_kg) + " vs " + std::to_string(culprit->osmolality_mosm_kg) + " mOsm/kg).");
                }
                if (s_neg) {
                    status = "VALIDE_TEST_CUTANE_NEGATIF";
                    append_part(rationale, "Tolérance étayée par test cutané négatif.");
                }
            }

            recs.push_back({
                cand.id,
                cand.brand_name,
                cand.molecule,
                cand.epitope_group,
                cand.concentration_mg_ml,
                cand.osmolality_mosm_kg,
                cand.in_stock_tunisia_pct,
                raw_prob,
                effective_score,
                status,
                cand.is_iodinated,
                rationale
            });
        }

        std::stable_sort(recs.begin(), recs.end(), [](const auto& a, const auto& b) {
            return a.final_score > b.final_score;
        });
        return recs;
    }

private:
    std::array<double, 16> weights_;
    std::vector<ContrastProduct> catalog_;

    static void append_part(std::string& base, const std::string& extra) {
        if (!base.empty()) base += " ";
        base += extra;
    }

    static std::string epitope_label(EpitopeGroup g) {
        switch (g) {
            case EpitopeGroup::GROUP_A: return "Group A (N-(2,3-dihydroxypropyl) carbamoyle)";
            case EpitopeGroup::GROUP_B: return "Group B (N-méthyl-carbamoyle)";
            case EpitopeGroup::NON_IODINATED: return "Non iodé";
        }
        return "Non iodé";
    }

    static std::string exam_label(ExamType e) {
        switch (e) {
            case ExamType::CTP: return "CTP";
            case ExamType::TSA_CTA: return "TSA_CTA";
            case ExamType::AUTRE_CT: return "AUTRE_CT";
        }
        return "AUTRE_CT";
    }

    static double sigmoid(double z) {
        if (z >= 0.0) {
            return 1.0 / (1.0 + std::exp(-z));
        }
        const double ez = std::exp(z);
        return ez / (1.0 + ez);
    }

    static std::array<double, 16> extract_features(
        const ContrastProduct& culprit,
        const ContrastProduct& cand,
        int ring_messmer_grade,
        ReactionType reaction_type,
        ExamType exam_type,
        bool is_vital_emergency,
        bool s_neg,
        bool s_pos) {

        const double same_mol = (cand.is_iodinated && culprit.molecule == cand.molecule) ? 1.0 : 0.0;
        const double same_grp = (cand.is_iodinated && culprit.epitope_group == cand.epitope_group && same_mol == 0.0) ? 1.0 : 0.0;
        const double cross_grp = (cand.is_iodinated && culprit.epitope_group != cand.epitope_group) ? 1.0 : 0.0;
        const double non_iod = (!cand.is_iodinated) ? 1.0 : 0.0;
        const double non_iod_severe = (!cand.is_iodinated && ring_messmer_grade >= 3) ? 1.0 : 0.0;

        const bool needs_350 = (exam_type == ExamType::CTP || exam_type == ExamType::TSA_CTA);
        const double non_diag_vasc = (cand.id == "NCCT_PLAIN" && needs_350) ? 1.0 : 0.0;

        const double grade_norm_iod = cand.is_iodinated ? (static_cast<double>(ring_messmer_grade) / 4.0) : 0.0;
        const double is_severe_iod = (cand.is_iodinated && ring_messmer_grade >= 3) ? 1.0 : 0.0;
        const double is_ige = (cand.is_iodinated && reaction_type == ReactionType::IGE_ALLERGIC) ? 1.0 : 0.0;
        const double is_chemo = (cand.is_iodinated && reaction_type == ReactionType::NON_ALLERGIC_CHEMOTOXIC) ? 1.0 : 0.0;

        double osm_gain = 0.0;
        if (cand.is_iodinated && culprit.osmolality_mosm_kg > 0 && is_chemo > 0.0) {
            osm_gain = std::clamp((culprit.osmolality_mosm_kg - cand.osmolality_mosm_kg) / 600.0, -0.5, 1.0);
        }

        const double meets_350 = (!cand.is_iodinated || !needs_350 || cand.concentration_mg_ml >= 350) ? 1.0 : 0.0;
        const double urgent_iod = (cand.is_iodinated && is_vital_emergency) ? 1.0 : 0.0;

        return {
            1.0,
            non_iod,
            non_iod_severe,
            non_diag_vasc,
            cross_grp,
            same_grp,
            same_mol,
            grade_norm_iod,
            is_severe_iod,
            is_ige,
            is_chemo,
            osm_gain,
            meets_350,
            urgent_iod,
            s_neg ? 1.0 : 0.0,
            s_pos ? 1.0 : 0.0
        };
    }
};

} // namespace ines::ai
