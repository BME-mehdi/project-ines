#!/usr/bin/env python3
"""
ML Allergy Alternative Recommender for Iodinated Contrast Media (ICM) in Cerebral CT.

Clinical & Guideline Basis:
- SFR-CIRTACI: "Produits de contraste et Allergie : Hypersensibilité de type immédiat"
  (EAACI classification, Ring & Messmer Grades 1-4, mandatory 30-min surveillance).
- Lerondeau et al. / EAACI / ESUR structural side-chain cross-reactivity clusters:
  - Group A (N-(2,3-dihydroxypropyl) carbamoyl epitope): iohexol (Omnipaque, Mediscan),
    iomeprol (Iomeron), iodixanol (Visipaque), iopamidol (Iopamiron), iopromide (Ultravist).
  - Group B (N-methyl-carbamoyl epitope): iobitridol (Xenetix).
- Dr DKHIL / Neuro Fiches 18-20: CTP and TSA CTA require >= 350 mg I/mL (IV).

IMPORTANT DISCLAIMER:
Because no real hospital allergy-provocation dataset is present in the workspace,
this model is trained on a literature-grounded synthetic benchmark encoding published
cross-reactivity rates and CIRTACI safety constraints. It is a clinician decision-support
ranking aid ONLY and NEVER replaces allergology skin testing or clinician validation.
"""

from __future__ import annotations

import json
import math
import random
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Dict, List, Optional, Tuple


@dataclass(frozen=True)
class ContrastProduct:
    id: str
    brand_name: str
    molecule: str
    epitope_group: str          # "GROUP_A", "GROUP_B", "NON_IODINATED"
    is_dimer: bool
    concentration_mg_ml: int    # 0 for non-iodinated imaging alternatives
    osmolality_mosm_kg: int     # 0 for non-iodinated
    in_stock_tunisia_pct: bool
    is_iodinated: bool = True


CATALOG: List[ContrastProduct] = [
    ContrastProduct("OMNIPAQUE_350", "Omnipaque 350", "iohexol", "GROUP_A", False, 350, 780, True, True),
    ContrastProduct("MEDISCAN_350", "Mediscan 350 (MédiS)", "iohexol", "GROUP_A", False, 350, 780, True, True),
    ContrastProduct("IOMERON_350", "Iomeron 350", "iomeprol", "GROUP_A", False, 350, 618, True, True),
    ContrastProduct("IOMERON_400", "Iomeron 400", "iomeprol", "GROUP_A", False, 400, 726, True, True),
    ContrastProduct("IOPAMIRON_370", "Iopamiron 370", "iopamidol", "GROUP_A", False, 370, 796, True, True),
    ContrastProduct("ULTRAVIST_370", "Ultravist 370", "iopromide", "GROUP_A", False, 370, 774, True, True),
    ContrastProduct("VISIPAQUE_320", "Visipaque 320", "iodixanol", "GROUP_A", True, 320, 290, True, True),
    ContrastProduct("XENETIX_350", "Xenetix 350", "iobitridol", "GROUP_B", False, 350, 915, True, True),
    ContrastProduct("MRI_TOF_ASL", "IRM sans iode (ARM-TOF / Perfusion ASL)", "non_iodine_mri", "NON_IODINATED", False, 0, 0, True, False),
    ContrastProduct("NCCT_PLAIN", "Scanner cérébral sans injection (TDM non injectée)", "no_contrast", "NON_IODINATED", False, 0, 0, True, False),
]

CATALOG_BY_ID: Dict[str, ContrastProduct] = {p.id: p for p in CATALOG}

FEATURE_NAMES = [
    "bias",
    "is_non_iodinated",
    "is_non_iodinated_severe",     # Non-iodinated option when reaction was Grade >= 3
    "is_non_diagnostic_vascular",  # Plain NCCT for CTP / TSA_CTA vascular exams
    "cross_group_switch",          # Group A <-> Group B switch
    "same_group_switch",           # Intra-Group A switch (different molecule)
    "same_molecule",               # Exact same molecule (e.g. Omnipaque -> Mediscan)
    "grade_norm_iodinated",        # Ring & Messmer grade / 4.0 (only applies to iodinated)
    "is_severe_iodinated",         # Grade >= 3 on iodinated candidate
    "is_ige_mediated",             # Confirmed/suspected immediate IgE reaction
    "is_chemotoxic_non_allergic",  # Histamine-release / chemotoxic
    "chemotoxic_lower_osm_gain",   # Interaction: is_chemo * osmolality reduction
    "meets_350_protocol",          # >= 350 mg I/mL for CTP/TSA CTA (or non-iodinated)
    "is_vital_emergency_iodinated",
    "skin_test_negative_candidate",
    "skin_test_positive_candidate",
]


def extract_features(
    culprit: ContrastProduct,
    candidate: ContrastProduct,
    ring_messmer_grade: int,
    reaction_type: str,         # "IGE_ALLERGIC", "NON_ALLERGIC_CHEMOTOXIC", "UNKNOWN"
    exam_type: str,             # "CTP", "TSA_CTA", "AUTRE_CT"
    is_vital_emergency: bool,
    skin_tested_negative: bool = False,
    skin_tested_positive: bool = False,
) -> List[float]:
    if not culprit.is_iodinated:
        raise ValueError(f"Culprit product '{culprit.id}' must be an iodinated contrast agent.")
    if ring_messmer_grade < 1 or ring_messmer_grade > 4:
        raise ValueError(f"ring_messmer_grade must be in [1, 4], got {ring_messmer_grade}.")
    if exam_type not in ("CTP", "TSA_CTA", "AUTRE_CT"):
        raise ValueError(f"Unsupported exam_type '{exam_type}'.")

    same_mol = 1.0 if (candidate.is_iodinated and culprit.molecule == candidate.molecule) else 0.0
    same_grp = 1.0 if (candidate.is_iodinated and culprit.epitope_group == candidate.epitope_group and same_mol == 0.0) else 0.0
    cross_grp = 1.0 if (candidate.is_iodinated and culprit.epitope_group != candidate.epitope_group) else 0.0
    non_iod = 1.0 if not candidate.is_iodinated else 0.0
    non_iod_severe = 1.0 if (not candidate.is_iodinated and ring_messmer_grade >= 3) else 0.0

    needs_350 = exam_type in ("CTP", "TSA_CTA")
    non_diag_vasc = 1.0 if (candidate.id == "NCCT_PLAIN" and needs_350) else 0.0

    grade_norm_iod = (ring_messmer_grade / 4.0) if candidate.is_iodinated else 0.0
    is_severe_iod = 1.0 if (candidate.is_iodinated and ring_messmer_grade >= 3) else 0.0
    is_ige = 1.0 if (candidate.is_iodinated and reaction_type == "IGE_ALLERGIC") else 0.0
    is_chemo = 1.0 if (candidate.is_iodinated and reaction_type == "NON_ALLERGIC_CHEMOTOXIC") else 0.0

    if candidate.is_iodinated and culprit.osmolality_mosm_kg > 0 and is_chemo > 0.0:
        osm_gain = max(-0.5, min(1.0, (culprit.osmolality_mosm_kg - candidate.osmolality_mosm_kg) / 600.0))
    else:
        osm_gain = 0.0

    meets_350 = 1.0 if (not candidate.is_iodinated or not needs_350 or candidate.concentration_mg_ml >= 350) else 0.0
    urgent_iod = 1.0 if (candidate.is_iodinated and is_vital_emergency) else 0.0

    s_neg = 1.0 if (candidate.is_iodinated and skin_tested_negative and not skin_tested_positive) else 0.0
    s_pos = 1.0 if (candidate.is_iodinated and skin_tested_positive) else 0.0

    return [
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
        s_neg,
        s_pos,
    ]


def sigmoid(z: float) -> float:
    if z >= 0:
        ez = math.exp(-z)
        return 1.0 / (1.0 + ez)
    ez = math.exp(z)
    return ez / (1.0 + ez)


def generate_literature_benchmark_dataset(seed: int = 42, n_samples: int = 2400) -> Tuple[List[List[float]], List[int]]:
    """
    Generates a synthetic clinical tolerance dataset grounded in published ICM
    cross-reactivity rates (Lerondeau et al.) and CIRTACI Hypersensitivity rules.
    """
    rng = random.Random(seed)
    iodinated = [p for p in CATALOG if p.is_iodinated]
    X: List[List[float]] = []
    y: List[int] = []

    for _ in range(n_samples):
        culprit = rng.choice(iodinated)
        candidate = rng.choice(CATALOG)
        grade = rng.choices([1, 2, 3, 4], weights=[0.42, 0.30, 0.18, 0.10])[0]
        rx_type = rng.choices(
            ["IGE_ALLERGIC", "NON_ALLERGIC_CHEMOTOXIC", "UNKNOWN"],
            weights=[0.45, 0.35, 0.20],
        )[0]
        exam = rng.choice(["CTP", "TSA_CTA", "AUTRE_CT"])
        urgent = rng.random() < 0.40
        skin_neg = False
        skin_pos = False
        if candidate.is_iodinated and not urgent and rng.random() < 0.25:
            if culprit.molecule == candidate.molecule:
                skin_pos = rng.random() < 0.90
            elif culprit.epitope_group == candidate.epitope_group:
                skin_pos = rng.random() < 0.40
                skin_neg = not skin_pos and (rng.random() < 0.5)
            else:
                skin_neg = rng.random() < 0.85
                skin_pos = not skin_neg and (rng.random() < 0.10)

        feats = extract_features(culprit, candidate, grade, rx_type, exam, urgent, skin_neg, skin_pos)

        if not candidate.is_iodinated:
            if candidate.id == "NCCT_PLAIN" and exam in ("CTP", "TSA_CTA"):
                prob = 0.32 if grade >= 3 else 0.18
            else:
                prob = 0.90 if grade >= 3 else (0.74 if not urgent else 0.62)
        elif skin_pos or culprit.molecule == candidate.molecule:
            prob = 0.03
        else:
            if culprit.epitope_group != candidate.epitope_group:
                base = 0.89
            else:
                base = 0.42 if rx_type == "IGE_ALLERGIC" else 0.65

            if rx_type == "NON_ALLERGIC_CHEMOTOXIC" and culprit.osmolality_mosm_kg > candidate.osmolality_mosm_kg:
                base += 0.15
            if grade >= 3:
                base -= 0.38 if not urgent else 0.20
            elif grade == 2:
                base -= 0.08
            if exam in ("CTP", "TSA_CTA") and candidate.concentration_mg_ml < 350:
                base -= 0.35
            if skin_neg:
                base = max(base, 0.93)
            prob = max(0.02, min(0.97, base))

        label = 1 if rng.random() < prob else 0
        X.append(feats)
        y.append(label)

    return X, y


class LogisticRegressionModel:
    def __init__(self, n_features: int, lr: float = 0.15, l2: float = 1e-3, epochs: int = 900):
        self.weights = [0.0] * n_features
        self.lr = lr
        self.l2 = l2
        self.epochs = epochs

    def fit(self, X: List[List[float]], y: List[int]) -> None:
        n = len(X)
        d = len(self.weights)
        for epoch in range(self.epochs):
            grad = [0.0] * d
            for xi, yi in zip(X, y):
                z = sum(w * xj for w, xj in zip(self.weights, xi))
                p = sigmoid(z)
                err = p - yi
                for j in range(d):
                    grad[j] += err * xi[j]
            step = self.lr / (1.0 + 0.002 * epoch)
            for j in range(d):
                reg = self.l2 * self.weights[j] if j > 0 else 0.0
                self.weights[j] -= step * ((grad[j] / n) + reg)

    def predict_proba(self, x: List[float]) -> float:
        return sigmoid(sum(w * xj for w, xj in zip(self.weights, x)))

    def evaluate(self, X: List[List[float]], y: List[int]) -> Dict[str, float]:
        correct = 0
        tp = fp = tn = fn = 0
        brier = 0.0
        for xi, yi in zip(X, y):
            p = self.predict_proba(xi)
            pred = 1 if p >= 0.5 else 0
            if pred == yi:
                correct += 1
            if pred == 1 and yi == 1:
                tp += 1
            elif pred == 1 and yi == 0:
                fp += 1
            elif pred == 0 and yi == 0:
                tn += 1
            else:
                fn += 1
            brier += (p - yi) ** 2
        precision = tp / (tp + fp) if (tp + fp) else 0.0
        recall = tp / (tp + fn) if (tp + fn) else 0.0
        return {
            "accuracy": round(correct / len(y), 4),
            "precision": round(precision, 4),
            "recall": round(recall, 4),
            "brier_score": round(brier / len(y), 4),
        }


def _epitope_label(group: str) -> str:
    if group == "GROUP_A":
        return "Group A (N-(2,3-dihydroxypropyl) carbamoyle)"
    if group == "GROUP_B":
        return "Group B (N-méthyl-carbamoyle)"
    return "Non iodé"


def recommend_alternatives(
    model: LogisticRegressionModel,
    culprit_id: str,
    ring_messmer_grade: int,
    reaction_type: str,
    exam_type: str,
    is_vital_emergency: bool,
    skin_negative_ids: Optional[List[str]] = None,
    skin_positive_ids: Optional[List[str]] = None,
    catalog: Optional[List[ContrastProduct]] = None,
) -> List[Dict[str, object]]:
    active_catalog = catalog if catalog is not None else CATALOG
    by_id = {p.id: p for p in active_catalog}
    if culprit_id not in by_id:
        raise ValueError(f"Unknown culprit_id '{culprit_id}'.")
    culprit = by_id[culprit_id]
    if not culprit.is_iodinated:
        raise ValueError(f"Culprit '{culprit_id}' must be an iodinated contrast agent.")

    skin_neg_set = set(skin_negative_ids or [])
    skin_pos_set = set(skin_positive_ids or [])

    results = []
    for cand in active_catalog:
        s_pos = cand.is_iodinated and (cand.id in skin_pos_set)
        s_neg = cand.is_iodinated and (cand.id in skin_neg_set) and not s_pos
        feats = extract_features(
            culprit, cand, ring_messmer_grade, reaction_type, exam_type, is_vital_emergency, s_neg, s_pos
        )
        raw_prob = model.predict_proba(feats)

        # --- CIRTACI & Clinical Non-Negotiable Safety Guardrails ---
        guardrail_status = "AUTORISE_SOUS_VALIDATION"
        rationale_parts: List[str] = []
        effective_score = raw_prob

        if cand.is_iodinated and cand.molecule == culprit.molecule:
            guardrail_status = "BLOQUE_MEME_MOLECULE"
            effective_score = 0.0
            rationale_parts.append(
                f"Contre-indiqué : même molécule ({cand.molecule}) que l'agent incriminé ({culprit.brand_name})."
            )
        elif s_pos:
            guardrail_status = "BLOQUE_TEST_CUTANE_POSITIF"
            effective_score = 0.0
            rationale_parts.append("Contre-indiqué : test cutané allergologique positif.")
        elif cand.is_iodinated and not cand.in_stock_tunisia_pct:
            guardrail_status = "RUPTURE_STOCK_PCT"
            effective_score = 0.0
            rationale_parts.append("Indisponible dans le stock PCT/service sélectionné.")
        elif cand.is_iodinated and exam_type in ("CTP", "TSA_CTA") and cand.concentration_mg_ml < 350:
            guardrail_status = "NON_CONFORME_PROTOCOLE_350"
            effective_score = min(effective_score, 0.15)
            rationale_parts.append(
                f"Concentration insuffisante ({cand.concentration_mg_ml} mg I/mL < 350 mg I/mL requis pour {exam_type})."
            )
        elif not cand.is_iodinated:
            if cand.id == "NCCT_PLAIN" and exam_type in ("CTP", "TSA_CTA"):
                guardrail_status = "OPTION_NON_IODEE_NON_VASCULAIRE"
                effective_score = min(effective_score, 0.35)
                rationale_parts.append(
                    f"TDM sans injection : n'explore pas la perfusion ni les vaisseaux ({exam_type}) ; "
                    "utile uniquement pour éliminer une hémorragie avant IRM."
                )
            else:
                guardrail_status = "ALTERNATIVE_NON_IODEE_RECOMMANDEE" if ring_messmer_grade >= 3 else "OPTION_NON_IODEE"
                rationale_parts.append("Aucune exposition iodée (éviction complète du risque d'hypersensibilité aux PCI).")
        else:
            if ring_messmer_grade >= 3 and not s_neg:
                if is_vital_emergency:
                    guardrail_status = "URGENCE_VITALE_DEROGATION_ALLERGIE"
                    effective_score = min(effective_score, 0.50)
                    rationale_parts.append(
                        "Urgence vitale (Grade 3–4 antérieur) : bilan allergologique différé ; "
                        "privilégier un changement de cluster avec chariot de réanimation prêt et avis radiologue senior."
                    )
                else:
                    guardrail_status = "AVERTISSEMENT_ANAPHYLAXIE_GRADE_3_4"
                    effective_score = min(effective_score, 0.45)
                    rationale_parts.append(
                        "Réaction sévère (Grade 3–4) hors urgence vitale : bilan allergologique impératif avant "
                        "réintroduction iodée ; privilégier l'imagerie non iodée."
                    )
            if cand.epitope_group != culprit.epitope_group:
                rationale_parts.append(
                    f"Changement de cluster structurel : {_epitope_label(culprit.epitope_group)} → "
                    f"{_epitope_label(cand.epitope_group)} (Lerondeau et al.)."
                )
            else:
                rationale_parts.append(
                    f"Même cluster ({_epitope_label(cand.epitope_group)}) : risque de réactivité croisée ; "
                    "validation par tests cutanés recommandée."
                )
            if reaction_type == "NON_ALLERGIC_CHEMOTOXIC" and cand.osmolality_mosm_kg < culprit.osmolality_mosm_kg:
                rationale_parts.append(
                    f"Osmolalité réduite ({cand.osmolality_mosm_kg} vs {culprit.osmolality_mosm_kg} mOsm/kg)."
                )
            if s_neg:
                guardrail_status = "VALIDE_TEST_CUTANE_NEGATIF"
                rationale_parts.append("Tolérance étayée par test cutané négatif.")

        results.append({
            "id": cand.id,
            "brand_name": cand.brand_name,
            "molecule": cand.molecule,
            "epitope_group": cand.epitope_group,
            "concentration_mg_ml": cand.concentration_mg_ml,
            "osmolality_mosm_kg": cand.osmolality_mosm_kg,
            "in_stock_tunisia_pct": cand.in_stock_tunisia_pct,
            "ml_raw_score": raw_prob,
            "final_recommendation_score": effective_score,
            "guardrail_status": guardrail_status,
            "surveillance_30_min_required": cand.is_iodinated,
            "rationale": " ".join(rationale_parts).strip(),
        })

    results.sort(key=lambda r: float(r["final_recommendation_score"]), reverse=True)
    for r in results:
        r["ml_raw_score"] = round(float(r["ml_raw_score"]), 4)
        r["final_recommendation_score"] = round(float(r["final_recommendation_score"]), 4)
    return results


def main() -> None:
    base_dir = Path(__file__).resolve().parents[1]
    models_dir = base_dir / "models"
    models_dir.mkdir(parents=True, exist_ok=True)

    X, y = generate_literature_benchmark_dataset(seed=42, n_samples=2400)
    split = int(0.8 * len(X))
    X_train, y_train = X[:split], y[:split]
    X_test, y_test = X[split:], y[split:]

    model = LogisticRegressionModel(n_features=len(FEATURE_NAMES))
    model.fit(X_train, y_train)
    metrics = model.evaluate(X_test, y_test)

    rounded_weights = [round(w, 6) for w in model.weights]
    model.weights = rounded_weights

    artifact = {
        "model_type": "logistic_regression_l2",
        "disclaimer": (
            "Trained on literature-grounded synthetic cross-reactivity benchmark (Lerondeau et al. + "
            "SFR-CIRTACI Allergie). Decision-support ranking only; clinician & allergology validation required."
        ),
        "feature_names": FEATURE_NAMES,
        "weights": rounded_weights,
        "validation_metrics_synthetic_holdout": metrics,
        "catalog": [asdict(p) for p in CATALOG],
    }

    weights_path = models_dir / "allergy_model_weights.json"
    weights_path.write_text(json.dumps(artifact, indent=2, ensure_ascii=False), encoding="utf-8")

    print("=== Allergy ML Model Trained & Exported ===")
    print(f"Weights saved to: {weights_path}")
    print(f"Synthetic holdout metrics (n={len(X_test)}): {metrics}")
    print(f"chemotoxic_lower_osm_gain weight: {rounded_weights[FEATURE_NAMES.index('chemotoxic_lower_osm_gain')]}")

    print("\n--- Case 1: Grade 2 IgE reaction to Omnipaque 350 | Exam: CTP ---")
    for rec in recommend_alternatives(model, "OMNIPAQUE_350", 2, "IGE_ALLERGIC", "CTP", False)[:4]:
        print(f"  [{rec['final_recommendation_score']:.2f}] {rec['brand_name']} ({rec['guardrail_status']}) -> {rec['rationale']}")

    print("\n--- Case 2: Grade 4 Anaphylaxis to Iomeron 350 | Exam: TSA_CTA (Elective) ---")
    for rec in recommend_alternatives(model, "IOMERON_350", 4, "IGE_ALLERGIC", "TSA_CTA", False)[:4]:
        print(f"  [{rec['final_recommendation_score']:.2f}] {rec['brand_name']} ({rec['guardrail_status']}) -> {rec['rationale']}")

    print("\n--- Case 3: Grade 4 Anaphylaxis to Iomeron 350 | Exam: CTP (Vital Emergency Stroke) ---")
    for rec in recommend_alternatives(model, "IOMERON_350", 4, "IGE_ALLERGIC", "CTP", True)[:4]:
        print(f"  [{rec['final_recommendation_score']:.2f}] {rec['brand_name']} ({rec['guardrail_status']}) -> {rec['rationale']}")


if __name__ == "__main__":
    main()
