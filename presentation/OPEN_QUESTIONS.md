# Open questions and unverified items

Items below are **not** on the slides. Each needs a source check or a decision by the team or clinicians before it can be presented as fact. Last updated 2026-12-02.

## References to verify (`verified: false` in `app/data/references.json`)

| Key | Used by | What to check |
|---|---|---|
| `CIRTACI-ALLERGIE` | R-ALL-01, R-TRA-01 | The CIRTACI "Allergie" fiche is not in the repository. Confirm version, date and the 30-minute surveillance wording. |
| `KDIGO-AKI-2012` | none (R-REN-12 now cites `KDIGO-KHWAJA-2012`) | Original guideline (Kidney Int Suppl 2012;2(1):1-138) cited from the brief, not checked in PubMed. Kept for completeness. |
| `AHA-AIS-2026` | none | Exact wording, class and level of evidence on not waiting for creatinine before CTA/CTP. Slides cite CIRTACI §VI.2 instead. |
| `CNPV-LOI-84-84` | R-TRA-02 | Law number taken from project documents; confirm the Tunisian pharmacovigilance text and number. |

## Clinical statements without a source in the repository

- **Contrast-induced nephropathy mechanisms:** only the two CIRTACI mechanisms (ischaemic, direct cellular toxicity) are shown. A viscosity/osmolality branch from earlier drafts has no source and was dropped.
- **Renal elimination of iodinated contrast (glomerular filtration, no tubular secretion):** not stated in the sources read; kept off slides.
- **Pregnancy "12 weeks" wording** (vignette Q9 note): unsourced. R-PRG-01 cites Webb 2005 (ESUR) for the general rule only.
- **ICU threshold (vignette Q10):** R-REN-13 uses ESUR part 1 (eGFR < 45 in ICU) as *Information*; CIRTACI does not mention ICU. Clinician to confirm the tier.

## Protocol values to confirm with Dr DKHIL

- Saline chaser volume (30–40 mL on a dual-head injector) and the aortic-arch bolus-tracking threshold (100–150 HU) for TSA CTA.
- **Fiche 17 flow rate (2–3 mL/s)** is an engineering default; the fiche gives no number. Marked as a project choice on slide 10.
- **Vignette N8 volume (40 mL)** depends on Fiche 17, which has not been re-read for this case `[À VÉRIFIER]`.
- Hospital stock list of ≥ 350 mg I/mL products.

## Project choices (stated as such, not guideline requirements)

- CKD-EPI **2021** (race-free). CIRTACI V2.4 cites CKD-EPI without a version.
- **EKFC equation not implemented.**
- Kinetic eGFR (Chen) is shown as information only, with a default distribution volume of 0.5 L/kg.
- No rule interpreter (CQL / FHIR Clinical Reasoning): rule logic stays in C++; texts, tiers and sources are in JSON.

## Material missing from the repository

- `CONTRAST-QUEST.pptx` (quiz source of vignettes Q1–Q10): the vignettes were transcribed from the brief.
- `Recap_Imagerie_X_1.pdf`.
- Pregnancy source document referred to in the brief.

## Vendor and literature claims

- Guerbet Contrast&Care and Bayer Certegra P3T features are as the manufacturers describe them (brochure / product page), not independently tested.
- The ✔/✘/? comparison matrix (slide 13) reflects only the sources read; "?" means not documented, not absent.

## To fill in before presenting

- Team member names, course name and submission deadline (title slide currently says "Équipe projet INES").
- Clinician review of the expected verdicts in `app/tests/vignettes/` (current validation is internal consistency only).
