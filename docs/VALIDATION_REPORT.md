# Validation report — clinical vignettes (Phase 2)

Status: **internal consistency check, not clinical validation.** The cases, the expected verdicts and the
rules were all written by the project team (with an AI assistant). Agreement here shows the app does what the
brief says; it does not show the brief is clinically right. Clinician review of each expected verdict is still needed.

## Method

- 19 synthetic cases in `app/tests/vignettes/*.json`: Q1–Q10 plus Q8b (from the CONTRAST-QUEST quiz, exam switched
  to a cerebral CT preset) and N1–N8 (neuro cases from the brief).
- `CONTRAST-QUEST.pptx` is **not in the repository**. Patient data and expected verdicts come from the table in
  the project brief, cross-checked against CIRTACI V2.4. [À VÉRIFIER against the original deck]
- Runner: `app/tests/test_vignettes.cpp` (ctest `Vignettes.GoldenCases`). Each case is evaluated with the
  production rules engine on reference date 2026-11-27.
- Verdict = Bloquante present → **CONTRE_INDIQUE**; else Avertissement present → **PRECAUTIONS**; else **POSSIBLE**.
- Each case also checks rules that must / must not fire, prevention-plan lines, iodine ledger, delay and eGFR.
- Metric, matching the quiz's asymmetric scoring: (a) exact verdict match, (b) missed contraindications (must be 0).

Run: `cmake --build app/build && (cd app/build && ctest -R Vignettes --output-on-failure)`.

## Results

| Cas | Verdict attendu | Verdict obtenu | Règles déclenchées | Écarts |
|---|---|---|---|---|
| Q1 | POSSIBLE | POSSIBLE | — | — |
| Q2 | PRECAUTIONS | PRECAUTIONS | R-REN-03, R-REN-14, R-DOS-02 | — |
| Q3 | POSSIBLE | POSSIBLE | R-REN-06 | — |
| Q4 | PRECAUTIONS | PRECAUTIONS | R-REN-03, R-MED-01, R-REN-14, R-DOS-02 | — |
| Q5 | POSSIBLE | POSSIBLE | R-REN-07 | — |
| Q6 | PRECAUTIONS | PRECAUTIONS | R-REN-03, R-REN-14, R-DOS-02 | — |
| Q7 | POSSIBLE | POSSIBLE | R-ALL-03 | — |
| Q8 | CONTRE_INDIQUE | CONTRE_INDIQUE | R-ALL-01 | — |
| Q8b | CONTRE_INDIQUE | CONTRE_INDIQUE | R-ALL-01 | — |
| Q9 | POSSIBLE | POSSIBLE | R-PRG-01 | — |
| Q10 | POSSIBLE | POSSIBLE | — | — |
| N1 | POSSIBLE | POSSIBLE | R-REN-11, R-REN-14, R-DOS-01 | — |
| N2 | PRECAUTIONS | PRECAUTIONS | R-REN-02, R-REN-03, R-REN-14, R-DOS-01, R-DOS-02 | — |
| N3 | PRECAUTIONS | PRECAUTIONS | R-REN-03, R-REN-12, R-REN-14, R-DOS-02 | — |
| N4 | CONTRE_INDIQUE | CONTRE_INDIQUE | R-PAR-04 | — |
| N5 | POSSIBLE | POSSIBLE | — | — |
| N6 | CONTRE_INDIQUE | CONTRE_INDIQUE | R-PAR-02 | — |
| N7 | PRECAUTIONS | PRECAUTIONS | R-REN-03, R-DEL-01, R-REN-14, R-DOS-01, R-DOS-02 | — |
| N8 | POSSIBLE | POSSIBLE | R-PAR-03 | — |

Correspondance exacte du verdict : 19/19 (100 %). Contre-indications manquées : 0.

## Observations and disagreements

| Case | Observation | Status |
|---|---|---|
| N1 | First run of the design showed R-DEL-01 (4 h delay) firing on every Code AVC chain, because the TSA CTA counted as a prior exam. Fixed: injections flagged *même séance* count in the 72 h iodine ledger but not in the inter-exam delay. | Fixed, tested (`SameSessionAcquisitionCountsInLedgerNotInDelay`) |
| N2 | Also fires **R-REN-02** (creatinine 30 days old; 7-day validity applies to acute patients, CIRTACI). Not listed in the brief. Verdict unchanged (Avertissement, overridable). | Kept — consistent with CIRTACI; flag for clinician review |
| Q2, Q4, Q6, N2, N3, N7 | Also fire **R-DOS-02** (low-kV advice, Information). Not listed in the brief; never changes the protocol. Low-kV studies are abdominal (LOWKV-2011, LOWKV-2017): extrapolation to brain CT. | Kept as Information |
| Q8b | The app has no "premedication" field, so nothing can lift R-ALL-01. Expected behaviour, but it is tested by absence, not by an explicit input. | Noted |
| Q9 | Brief's wording "injection after 12 weeks" has no verified source; the rule only says "neonatal thyroid check in the 1st week" (ESUR-PREG-2005). | 12-week wording omitted [À VÉRIFIER] |
| Q10 | ICU threshold 45 (ESUR, level C) does not apply: eGFR 80. R-REN-13 correctly silent. | As expected |
| N8 | Schwartz eGFR 91.3 ✔. Volume 40 mL chosen for the case; Fiche 17 value not verified. | [À VÉRIFIER] |
| Q1–Q10, N2, N7 | Cases give an eGFR, not a creatinine. The vignette stores the creatinine that CKD-EPI 2021 maps to that eGFR (checked to ±0.1). A first version injected the eGFR directly; the UI recomputed it from a different creatinine, so the Q4 screenshot showed « metformine : poursuite » instead of « arrêt ». Fixed so tests and screenshots see the same data. | Fixed |

## Limits

- Same authors for cases, expectations and code: risk of shared blind spots.
- 19 cases; no real patient data; no prospective use.
- Alert wording was checked by reading, not by clinicians.
