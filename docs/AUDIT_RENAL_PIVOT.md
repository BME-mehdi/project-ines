# Audit — Renal-risk pivot (Phase 0)

Date: 2026-12-02. Scope: read-only audit before the "IRA post-contraste" pivot. No code was changed.

> **Status (2026-12-02): implemented.** R1–R8 are in `app/` (44 rules, 44/44 tests pass); vignettes Q1–Q10, Q8b, N1–N8 pass 19/19 with 0 missed contraindications (`docs/VALIDATION_REPORT.md`); the stale docs listed in §4 are fixed; the deck is `presentation/Presentation_PCI_IRA.pptx`. Remaining items: `presentation/OPEN_QUESTIONS.md`.

## 1. Repo map and build status

| Area | Content | State |
|---|---|---|
| `app/src/core/` | `math/clinical_math` (eGFR, BSA, iodine dose, duration, hydration range), `rules/rules_engine` (35 rules), `storage/database` (SQLite, hash-chained audit log), `interop/fhir_exporter` (FHIR R4 bundle, CDS Hooks, CNPV draft) | Builds |
| `app/src/ui/` | Login, 5 step widgets, TAC chart, admin panel, main window (Qt 6 Widgets) | Builds |
| `app/data/` | `rules.json` (35), `protocols.json`, `products_tunisia.json` (10 products) | — |
| `app/tests/test_core_suite.cpp` | 20 GoogleTest cases (maths, 10 rule scenarios, storage, FHIR/AI) | **20/20 pass** (`ctest`, 0.28 s) |
| `ai_modules/` | Allergy recommender + Patient Digital Twin (Python + header-only C++), `models/allergy_model_weights.json` | C++ test binary passes when compiled by hand; **not wired into `ctest`** |
| Specs | `CONTEXT.md`, `CANONICAL_SPEC.md`, `DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md`, `app/ARCHITECTURE.md` | Partly stale (§6) |
| References in repo | CIRTACI Rein V2.4 PDF, `Neurologie-33-44.pdf`, preliminary report PDF, deck `.pptx`, 3 mock-up PNGs | — |
| **Missing references** | `CONTRAST-QUEST.pptx`, `Recap_Imagerie_X_1.pdf`, CIRTACI *Allergie* fiche, any source for pregnancy rule | **Not in repo (no `refs/`)** |

### Architecture finding that shapes the plan

The rules are only **half externalised**. `rules.json` holds metadata (code, level, overridable, source, message). The **triggers are hard-coded** in `rules_engine.cpp` (`if (code == "R-REN-03") {...}`), and `load_defaults()` duplicates every message in C++ as a fallback.

Consequence: "new logic in `rules.json`" cannot be done literally without writing an expression interpreter. **Proposal:** keep triggers as small pure C++ functions (as today), move **thresholds and provenance** into JSON, and add a schema test. No rule DSL. CQL/FHIR Clinical Reasoning stays in Perspectives.

## 2. Rule inventory (35)

Tier: B = Bloquante, A = Avertissement, I = Information.

| Code | Tier | Override | Category | Condition (short) | Source (as written) |
|---|---|---|---|---|---|
| R-TUN-01 | A | ack | Legal | no consent, not emergency | Loi 2004-63 / Décret 93-1155 |
| R-TUN-02 | I | — | Legal | no consent, emergency | Loi 2004-63 / CIRTACI |
| R-TUN-03 | B | no | Legal | acknowledged warning without clinician id or rationale | Décret 93-1155 |
| R-DAT-01 | B | no | Data | missing age/sex/weight/product/catheter/allergy status; creatinine without date; height if < 18 y or IA 1st pass | Deck slide 2 / CIRTACI |
| R-ALL-01 | B | vital emergency only | Allergy | documented allergy, same molecule or positive skin test | CIRTACI Allergie / Lerondeau |
| R-ALL-02 | A | ack | Allergy | documented allergy, other molecule | CIRTACI Allergie / Lerondeau |
| R-PRO-01 | B | no | Protocol | high-osmolality product | CIRTACI V2.4 |
| R-PRO-02 | B | no | Protocol | < 350 mg I/mL on cerebral preset | Dr DKHIL, Fiches 17–21 |
| R-PRO-03 | B | no | Protocol | lot expired | PCT / ANMPS |
| R-PAR-01 | B | vital emergency only | Protocol | adult flow outside preset bounds | Dr DKHIL, Fiches |
| R-PAR-02 | B | vital emergency only | Protocol | adult volume outside preset bounds | Dr DKHIL, Fiches |
| R-PAR-03 | I | — | Protocol | ALADA reduced band or paediatric | CIRTACI ALADA / Dr DKHIL |
| R-PAR-04 | B | no | Protocol | catheter too small for flow/preset | Fiches 17–20 |
| R-PAR-05 | A | ack | Protocol | sub-optimal catheter | Fiches 18–20 |
| R-PAR-06 | B | no | Protocol | brain-death criteria unmet | Fiche 21 (SFNR) |
| R-PAR-07 | A | ack | Protocol | saline chaser outside 20–50 mL | "Pratique standard" (no source) |
| R-REN-01 | A | ack | Renal | no creatinine, not emergency, screening history (CKD/AKI/HTN/diabetes) | CIRTACI §VI.1 |
| R-REN-02 | A | ack | Renal | creatinine > 7 d (acute/hospitalised) or > 90 d | CIRTACI §VI |
| R-REN-03 | A | ack | Renal | IV / IA 2nd pass, eGFR < 30 or AKI, not HD/anuric PD | CIRTACI §IV, §VII |
| R-REN-04 | A | ack | Renal | IA 1st pass, eGFR < 45, AKI, or ESUR dose ratio | CIRTACI §IV, §VII.3 |
| R-REN-05 | A | ack | Renal | hydration indicated + HF / eGFR < 15 / overload risk | CIRTACI §VII.1 |
| R-REN-06 | I | — | Renal | myeloma without renal failure | CIRTACI §VII.2 |
| R-REN-07 | I | — | Renal | haemodialysis | CIRTACI §VII.7 |
| R-REN-08 | I | — | Renal | peritoneal dialysis with diuresis | CIRTACI §VII.7 |
| R-REN-09 | A | ack | Renal | emergency without creatinine | CIRTACI §VI.2 |
| R-REN-10 | A | ack | Renal | dehydration without hydration already triggered | CIRTACI §III |
| R-DEL-01 | A | ack | Renal | < 4 h (eGFR ≥ 30) or < 48 h (eGFR < 30 / dialysis) since last ICM | CIRTACI §VII.5 |
| R-MED-01 | A | ack | Renal/drug | metformin + (IA 1st pass / AKI / eGFR < 30) | CIRTACI §VII.6 |
| R-MED-02 | I | — | Renal/drug | metformin may continue | CIRTACI §VII.6 |
| R-MED-03 | A | ack | Renal/drug | NSAIDs + (eGFR < 30 / AKI) | CIRTACI §VII.6 |
| R-MED-04 | A | ack | Renal/drug | ACEi/ARB + hypovolaemia | CIRTACI §VII.6 |
| R-MED-05 | I | — | Renal/drug | diuretics + (eGFR < 30 / hypovolaemia) | CIRTACI §VII.6 |
| R-TRA-01 | I | — | Traceability | 30-min surveillance after validation | CIRTACI Allergie |
| R-TRA-02 | A | ack | Traceability | adverse event → CNPV | Loi 84-84 |
| R-TRA-03 | B | no | Traceability | lot or actual volume missing at sign-off | PCT / ANMPS / Loi 2000-83 |

Counts: Renal and renal-related drugs 16, Protocol 10, Legal 3, Allergy 2, Traceability 3, Data 1. **No rule has a structured `source_key`, section, evidence level, version or review date.**

## 3. Gap analysis R1–R8

| # | Feature | Status | Evidence / what is missing |
|---|---|---|---|
| R1 | eGFR hardening | **Partial** | CKD-EPI 2021 and Schwartz 2009 exist (`clinical_math.cpp`), test `75.24` passes (`test_core_suite.cpp:196`). Validity rule exists (R-REN-02). Missing: explicit eGFR **band** display, EKFC (info), child test `≈ 91.3` (hand check: 0.413 × 150 / 0.679 = 91.27 ✓), ICU decision. |
| R2 | AKI-in-progress detection | **Missing** | `BilanRenal` holds a **single** creatinine value. `insuffisance_renale_aigue` is a manual checkbox. No history, no KDIGO staging, no "DFGe non fiable", no kinetic eGFR. Needs a DB schema change (SQLite). |
| R3 | Profil de risque rénal card | **Missing** | Risk inputs exist as checkboxes in Step 1; no card separating true risk factors from "évalués mais non indépendants". Note: R-REN-01 already uses diabetes/HTN correctly as **screening** triggers only. |
| R4 | Prevention plan | **Partial** | `compute_hydration_range_ml()` exists; drug rules R-MED-01..05 and R-DEL-01 exist as alerts. Missing: a consolidated plan output, before/during/after split, "no proven premedication" line, **72 h iodine ledger** (only one `heures_depuis_derniere_injection_iodee` field, no grams), export in report/FHIR (`CarePlan` absent). |
| R5 | Code AVC fast path | **Partial** | `urgence_vitale` toggle exists (Step 1, "AVC / Alerte thrombolyse-thrombectomie"). Missing creatinine does not block (R-DAT-01 only needs a date if a value exists). **But** R-REN-09 is an *Avertissement* → must be acknowledged, and R-TUN-03 then **requires a written rationale**. That is an extra mandatory field on the fast path. No post-exam creatinine task. |
| R6 | Post-contrast surveillance loop | **Missing** | No follow-up task, no "Suivi" list, no follow-up creatinine entry, no CA-AKI label. FHIR has `Observation` (LOINC 2160-0, 98979-8, 50384-7), `Condition`, `DetectedIssue`, `AdverseEvent` to reuse. |
| R7 | Low-kV advisor | **Missing** | Nothing in code. Pure information card + audit log entry. |
| R8 | Rule provenance | **Partial** | Free-text `source` shown in small italics on each alert card (`step4_verification_widget.cpp:352`). Missing: structured fields, "Pourquoi ?" dialog, schema test, fired rule ids + versions in the report. |
| Scope | ML allergy / Digital Twin labelling | **Partial** | Disclaimer exists in `allergy_model_weights.json` and the Python docstring ("synthetic benchmark"), but **no "non validé" label found in UI strings**. |

## 4. Stale documentation (confirmed)

- `CONTEXT.md:142` "Ready to build in Codex" and `:171` "Build the … App": the app is built and 20/20 tests pass.
- `CONTEXT.md:186` "32-rule table": `rules.json` and `CANONICAL_SPEC.md` both have **35**.
- `CONTEXT.md` §2.1/§2.5 attribute CKD-EPI **2021** to CIRTACI. The CIRTACI fiche (Dec 2020) only says "formule de CKD-EPI" and links the SFNDT calculator. The 2021 race-free version is a **project choice**, to be cited as `CKD-EPI-2021`, not CIRTACI.

## 5. CIRTACI V2.4 thresholds vs code

Every number in the PDF, compared with `rules.json` / engine / `CANONICAL_SPEC.md`.

| CIRTACI V2.4 (section) | Code | Verdict |
|---|---|---|
| IRA-PC = creatinine ↑ ≥ 0.3 mg/dL (26.5 µmol/L) or ≥ 1.5× baseline **within 48–72 h after injection** (§II) | Not implemented | **Note:** the prompt's R2 uses generic KDIGO (48 h / 7 days). Proposal: KDIGO 48 h / 7 d for **pre-exam** detection; CIRTACI 48–72 h window for the **post-exam** check (R6). |
| Risk if eGFR < 30 (IV, IA 2nd pass); < 45 (IA 1st pass) (§IV) | R-REN-03, R-REN-04 | Match. **No ICU threshold in CIRTACI** (see decision D1). |
| Adult "> 18 ans" CKD-EPI; child revised Schwartz (§V) | `age >= 18` → CKD-EPI 2021 | Match at the boundary in practice; version is a project choice (§4). |
| Screen: known renal disease (IRA, IRC, surgery, proteinuria), associated (lupus), HTN, diabetes (§VI.1) | R-REN-01 | Match (lupus etc. folded into `pathologie_renale_connue`). |
| Emergency: exam after creatinine *if clinical condition allows*; otherwise hydrate after the exam if advanced renal failure (§VI.2) | R-REN-09 (A) | Content matches; tier is the fast-path issue (D2). |
| Validity 3 months stable / 7 days hospitalised or acute (§VI) | R-REN-02: > 90 d / > 7 d | Match (3 months ≈ 90 d). |
| No formal contraindication; benefit/risk; consider alternative imaging (§VII) | R-REN-03 is *Avertissement* | Match. |
| Hydration 7–15 mL/kg NaCl 0.9 % or NaHCO₃ 1.4 %, before/during/after; adapt in HF, eGFR < 15, overload; oral not recommended (§VII.1) | `compute_hydration_range_ml`, R-REN-05 | Match. Split and "oral not recommended" not displayed yet. |
| Myeloma: no systematic hydration; correct hypercalcaemia; no risk without renal failure (§VII.2) | R-REN-06 | Match. |
| Low/iso-osmolar; ALADA; IA 1st pass: g I / abs eGFR < 1.1 or mL / rel eGFR < 3 at 350 (§VII.3) | R-PRO-01, R-PAR-03, R-REN-04 | Match. |
| **No drug premedication has shown efficacy** (§VII.4) | Not shown | Gap → add to prevention plan (R4). |
| Delay 4 h if eGFR **> 30**; 48 h if **< 30**; 48 h if dialysis (§VII.5) | R-DEL-01: ≥ 30 → 4 h | Match; exact value 30 unspecified in CIRTACI (engine: 4 h). **Bug:** if eGFR is **unknown** and the patient is not on dialysis, R-DEL-01 never fires (`rules_engine.cpp:458`), even 1 h after an injection. |
| Metformin stopped 48 h only if IA 1st pass, IV/IA 2nd pass with eGFR < 30, or AKI; no stop for other diabetes drugs (§VII.6) | R-MED-01/02 | Match. |
| NSAIDs contraindicated in CKD stage IV–V regardless of contrast; may be suspended (§VII.6) | R-MED-03 also fires on AKI | **Extension beyond CIRTACI** (AKI trigger). Reasonable but must be sourced separately or removed. |
| ACEi/ARB: no stop except hypovolaemia (§VII.6) | R-MED-04 | Match. |
| Diuretics: individualised (§VII.6) | R-MED-05 fires on eGFR < 30 or hypovolaemia | Trigger is an **engineering choice**, not CIRTACI text. Keep as Information, label as such. |
| HD: no contraindication, no extra session even if AKI; PD with diuresis: IV hydration may be proposed, contact nephrologist (§VII.7) | R-REN-07, R-REN-08 | Match. |
| Gadolinium: no creatinine needed; same-day order free (abdominal CT first) (§VIII) | Not modelled | Out of scope, consistent with `CONTEXT.md` §2.5. |

## 6. Pre-check of the vignettes (expected verdicts vs current engine and CIRTACI)

Only the disagreements and risks are listed. The other cases already map to existing rules.

| Case | Finding |
|---|---|
| Q1–Q10 | Patient data come from `CONTRAST-QUEST.pptx`, **not in the repo**. I can only use the prompt table until it is added. |
| Q7 (seafood allergy) | Needs the CIRTACI *Allergie* fiche (not in repo) to cite. Currently no rule; the case passes with no alert. |
| Q9 (pregnancy) | No pregnancy field or rule. The prompt wording "injection after 12 weeks" is **not in any repo source** → `[À VÉRIFIER]`; I will not encode it without a source. |
| Q10 / R1 (ICU 45) | CIRTACI has no ICU rule; ESUR 2018 (per the prompt) does. Both are Tier 1 → decision D1. Verdict of Q10 unchanged (eGFR 80). |
| N2 (Code AVC, CKD, eGFR 22 "last month") | A stroke patient is acute/hospitalised → the 7-day validity applies → **R-REN-02 will also fire** (result expired). The expected table does not list it. I think the engine is right; please confirm. |
| N1 / N7 | Fast path currently forces a written rationale (R-REN-09 → R-TUN-03), so "0 mandatory fields" fails today (D2). |
| Q8b | Premedication is not modelled, so the block stays (correct). Note: R-ALL-01 *is* overridable under `urgence_vitale` — intentional per spec, but the slide must say so. |
| N8 | Schwartz ≈ 91.27 ✓. Weight-adapted volume: R-PAR-03 fires Information; no paediatric mL/kg rule exists to compute it. |

## 7. Decisions I need from you

| # | Question | My recommendation |
|---|---|---|
| D1 | ICU threshold 45 for IV (ESUR 2018) — not in CIRTACI | Adopt as **Information** only ("seuil ESUR 45 en réanimation"), after I verify the ESUR text. CIRTACI drives the warnings. |
| D2 | Fast path vs R-REN-09 *Avertissement* | When `urgence_vitale` and no known renal disease: R-REN-09 becomes **Information** + auto post-exam creatinine task. Known renal disease keeps the *Avertissement*. |
| D3 | Rule externalisation | Thresholds + provenance in JSON, triggers stay in C++. **No expression interpreter.** |
| D4 | Kinetic eGFR (Chen 2013) | Ship only if I can verify the formula and a worked example from the paper; otherwise defer to OPEN_QUESTIONS. |
| D5 | R-MED-03 AKI trigger, R-MED-05 trigger | Keep, but label "extension projet" with its own rationale, not as CIRTACI text. |
| D6 | Deck length | 25 main slides for 20 min is ~48 s each — too dense. Recommend **~19 main slides**: merge Titre+Plan, merge 6+7 (IRA definition + mechanisms), merge 19+20 (innovations + traçabilité), merge 23+24 (perspectives + conclusion). Outline section titles unchanged. |
| D7 | Missing files | Please add `CONTRAST-QUEST.pptx`, `Recap_Imagerie_X_1.pdf`, and if possible the CIRTACI *Allergie* fiche to `refs/`. |

## 8. Ordered plan and effort

Effort: S ≈ < half a day, M ≈ about a day, L ≈ 2 days.

| Order | Item | Effort | Notes |
|---|---|---|---|
| 1 | R8 provenance fields in `rules.json` + schema test + fired rules/versions in report | S | Foundation for every later rule. Remove duplicated messages from `load_defaults()` only if tests stay green. |
| 2 | R1 eGFR bands, child test, EKFC info, D1 | S | Pure functions + tests. |
| 3 | R2 creatinine history (DB migration), KDIGO staging, "DFGe non fiable", kinetic eGFR (D4) | L | Biggest change: schema + Step 1 UI. |
| 4 | R-DEL-01 unknown-eGFR bug fix | S | Default to 4 h when eGFR unknown. |
| 5 | R5 fast path (D2) + post-exam task | S | Count mandatory fields in a test. |
| 6 | R3 risk-profile card + "Pourquoi ?" dialog | M | UI only, reads rule metadata. |
| 7 | R4 prevention plan + 72 h iodine ledger + FHIR `CarePlan` | M | Ledger needs a list of prior injections (volume × concentration, time). |
| 8 | R6 follow-up loop ("Suivi" list, CA-AKI label, CNPV/FHIR reuse) | M | |
| 9 | R7 low-kV advisor (Information + audit log) | S | Needs `Recap_Imagerie_X_1.pdf` for vocabulary. |
| 10 | AI labels "prototype, données synthétiques — non validé"; wire `ai_modules` C++ test into `ctest` | S | |
| 11 | Phase 2 vignettes (JSON + runner, VALIDATION_REPORT) | M | Blocked on D7 for Q1–Q10 data. |
| 12 | Phase 3 headless capture mode | S | |
| 13 | Phase 4 deck (script, notes, visual QA) | L | Reference verification (DOIs, author lists, AHA 2026 wording) done here. |
| 14 | Phase 5 docs (`CONTEXT.md`, `CANONICAL_SPEC.md`, OPEN_QUESTIONS) | S | |

Git: the directory is **not a git repository**, so "small logical commits" needs a `git init` first. Should I do it?
