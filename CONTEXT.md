# CONTEXT.md — Iodinated Contrast Media (ICM) Management Decision-Support App (Cerebral CT)

> **Course project:** *Biophysique des systèmes d'imagerie ionisante* (Tunisia).  
> **Preliminary report author:** Hidayet Allah Yaakoubi (28 Oct 2026).  
> **Status:** **Canonical / Post-Audit Baseline (27 Nov 2026)** — all conflicts (`C1–C10` and `§4.3` gaps) resolved per the **Source-of-Truth Hierarchy (§0)**, Deliverable 2 completed, and specifications aligned with **HL7 v2 / FHIR R4 / CDS Hooks / IHE CAM** and **Tunisian Law**.  
> **Companion specs:** [DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md](file:///home/mehdi/Documents/project-ines/DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md) · [CANONICAL_SPEC.md](file:///home/mehdi/Documents/project-ines/CANONICAL_SPEC.md) · [ai_modules](file:///home/mehdi/Documents/project-ines/ai_modules)

---

## 0. Authoritative Source-of-Truth Hierarchy (Conflict Resolution Rule)

Whenever project documents conflict, precedence is strictly enforced in descending order:

| Tier | Authority / Source | Scope Governed |
|---|---|---|
| **Tier 1 (Highest)** | **Tunisian Law & Regulatory Authorities** (`Loi 2004-63` / INPDP, `Décret-loi 2023-17` / ANCS, `Loi 91-63`, `Décret 93-1155`, `Loi 2000-83` / ANCE-TunTrust, `CNPV` / `ANMPS (ex-DPM)` / `ANCSEP` / `PCT`) **+ SFR-CIRTACI Guidelines** (*Rein et produits de contraste V2.4*, Dec 2020 SFNDT-validated; *Produits de contraste et Allergie : Hypersensibilité de type immédiat*) **+ ESUR v10.0 / KDIGO 2012** | Data privacy, therapeutic/emergency processing basis, minor safeguards, sovereign hosting, pharmacovigilance/lot traceability, clinician legal responsibility, renal risk thresholds, hydration, drug holds (metformin/NSAIDs/ACEi), allergy & 30-min surveillance rules. |
| **Tier 2** | **Course Professor / Dr DKHIL** *(explicitly authoritative for this assignment)* | Assignment deliverables, CT = IV route vs. conventional angiography = IA route, primary exam protocols (**CTP:** `50 mL @ 5–10 mL/s`, `≥ 350 mg I/mL`; **TSA CTA:** `80 mL @ 3 mL/s`, `≥ 350 mg I/mL`). |
| **Tier 3** | **Neuro Imaging Protocol Fiches** (`Neurologie-33-44.pdf`, Fiches 17–21 cerebral CT, SFNR) | Catheter gauges (`16 G` CTP, `18 G` CTA, `20 G` routine brain CT), acquisition timing (`40 s` continuous Fiche 20), bolus tracking (`C5 / 140 HU` arterial, `C2 / 120 HU` venous), brain-death CTA weight dosing (`2 mL/kg`) & hemodynamic criteria. *(Fiches 22–23 cover lumbar/cervical spine CT and are out of cerebral CT scope.)* |
| **Tier 4 (Lowest)** | **Preliminary Report (28 Oct 2026) & 10-Slide Deck** | System architecture (5 modules, 3 layers, externalised rules engine, tiered alerts). **Overridden** wherever clinical bounds, risk factors, or mock-up values conflicted with Tiers 1–3. |

---

## 1. Core Problem & Objective

### Problem
Managing iodinated contrast media (ICM) in cerebral CT is **critical, repetitive and error-prone**. Before each exam the team must:
- check patient history (allergies, renal function, medications, consent/emergency status);
- choose a suitable low-/iso-osmolar contrast product (`≥ 350 mg I/mL`, valid expiry);
- calculate and enter an injection protocol (volume, flow rate, catheter gauge, optional saline chaser);
- check overall coherence before injection via tiered safety rules;
- trace what was actually done (product, lot, actual volume, incidents / CNPV pharmacovigilance).

### Central question
How to design an interoperable tool (HL7/FHIR) compliant with Tunisian law that helps the team **prepare, verify and trace** ICM use in cerebral CT, **without replacing clinical judgment** and **without slowing the workflow**?

### Deliverables requested by the professor
| # | Deliverable | Status |
|---|---|---|
| 1 | Integrate the professor's / Dr DKHIL's administration-route and injection-protocol information (§2.3) into the solution design | **✅ Resolved & integrated into canonical spec** (CTP + TSA CTA presets, IV route locked for CT; see §2.3, §4.2) |
| 2 | **Bibliographic search**: mobile apps, software, digital platforms and CDSS for ICM management | **✅ Completed** — see [DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md](file:///home/mehdi/Documents/project-ines/DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md) |

### Definition of "done" (success criteria)
- Fewer pre-injection verification omissions.
- Standardised protocols (CTP & TSA CTA) within the department.
- Automatic production of an audit-ready, Tunisian-compliant trace (plus CNPV ADR draft if an incident occurs).
- Fits the workflow without significantly increasing preparation time.

---

## 2. System, Clinical & Legal Context (Canonical)

### 2.1 Guided 5-Step Modular App (FHIR R4 Aligned + AI Modules)
Flow mirrors the real department workflow: **Patient → Produit → Protocole → Vérification → Traçabilité**, sharing a **common FHIR-aligned data core**.

**Guiding principle:** the app *structures* information, *calculates* derived parameters (CKD-EPI 2021 / Revised Schwartz eGFR, iodine dose, injection duration, safety bounds), and *flags* inconsistencies. **The clinician validates; decisions are guided and traced.**

| Module | Role | Primary FHIR R4 Resources |
|---|---|---|
| **1. Patient** | Collects age, **sex** (required for adult CKD-EPI), weight, **height** (required if `< 18 y` or `IA_1ST_PASS`), consent / emergency care basis (`Loi 2004-63`), allergy history (Ring & Messmer / EAACI), serum creatinine & date → eGFR, comorbidities, medications | `Patient`, `Consent`, `AllergyIntolerance`, `Observation`, `Condition`, `MedicationStatement` |
| **2. Produit** | Catalogue of Tunisian-registered low-/iso-osmolar ICMs (PCT/ANMPS: *Omnipaque*, *Mediscan* [iohexol], *Visipaque*, *Iopamiron*, *Xenetix*, *Iomeron*, *Ultravist*), concentration (`mg I/mL`), osmolality, expiry; integrates ML `AllergyRecommender` | `Medication`, optional `MedicationKnowledge` *(FMM 0)* (`ATC V08AB`) |
| **3. Protocole** | Preset selector (**CTP** & **TSA CTA** primary; Fiches 17–21 secondary), locked to **IV** for CT; auto-computes iodine dose (`g`) and duration (`s`); validates catheter compatibility | `ServiceRequest`, `MedicationRequest`, `PlanDefinition`, `ActivityDefinition` |
| **4. Vérification** | **Core of the solution.** Externalised 44-rule engine crossing Patient + Product + Protocol → **CDS Hooks**-aligned tiered alerts: *Bloquante* (`critical`) / *Avertissement* (`warning`) / *Information* (`info`) | **CDS Hooks** (`patient-view`, `order-select`, `order-sign`), `DetectedIssue` |
| **5. Traçabilité** | Records validated execution (product, lot, actual volume, flow, catheter, 30-min surveillance, incidents, override rationale), exports signed report + **CNPV** ADR draft | `MedicationAdministration`, `ImagingStudy`, `Observation`, `AdverseEvent`, `AuditEvent`, `Provenance` |

### 2.2 Three-Layer Architecture (Aligned with Tiers 1–3)
Each layer builds on the previous; an incomplete Layer 1 is flagged before any injection:
1. **Layer 1 — Patient medical record:** identity/consent (or emergency care basis), allergies, medications, renal function (CKD-EPI 2021 / Schwartz), hemodynamic state.
2. **Layer 2 — Clinical need:** exam preset (**CTP** or **TSA CTA**), IV route, injection parameters, ALADA dose optimisation, acquisition window.
3. **Layer 3 — Verification & traceability:** externalised 44-rule engine, tiered alerts, signed exportable report (`Loi 2000-83`), and CNPV pharmacovigilance export.

**Canonical Mock-Up Example (corrected from Slides 4, 7, 9):**
- *Step 1 Patient:* `72 kg`, `58 ans`, **Sexe : Masculin** (required for CKD-EPI 2021), `175 cm`, no allergy, creatinine `100 µmol/L` (`1.131 mg/dL`) → **CKD-EPI 2021 eGFR = `75.24 mL/min/1.73 m²`**, dosage 5 days old = valid, metformin continued (`eGFR ≥ 30`), normovolemic, no heart failure, consent obtained.
- *Step 3 Protocole (CTP canonical preset):* **`50 mL`**, **`5.0 mL/s`**, **`17.5 g` iodine** (`350 mg I/mL`), **`10 s`** PDC injection (+ optional **`40 mL` saline `@ 5.0 mL/s` = `8 s`**), catheter **`16 G`**, dynamic acquisition **`40 s`** (Fiche 20) or **`60–70 s`** (extended stroke/LVO).
- *Step 4 Vérification:* Blocking alert (`BLOQUANTE`) disables *"Valider et tracer"* (e.g., documented ICM allergy to same molecule, CTP flow `< 5.0` or `> 10.0 mL/s`, catheter `18 G` at `7.0 mL/s`); warnings (`AVERTISSEMENT`) require clinician confirmation + rationale. *(Note: `6.0 mL/s` is VALID for CTP.)*

### 2.3 Canonical Administration Routes & Cerebral CT Protocols (Tier 2 + Tier 3)
- **Administration routes (Dr DKHIL):**
  - **CT (TDM):** strictly **intravenous (IV)** (`SNOMED CT 47625008`).
  - **Conventional angiography:** **intra-arterial (IA)** — out of CT scope; `IA 1st-pass / 2nd-pass` rules remain in the externalised rules engine strictly for optional angiography mode.

| Preset | Source | Route | Adult Volume (Default / Band) | Adult Flow Rate | Contrast | Catheter | Notes / Acquisition |
|---|---|---|---|---|---|---|---|
| **a. Angioscanner des TSA** *(Primary)* | Dr DKHIL + Fiches 18/19 | **IV** | **`80 mL`** (`60–80 mL` ALADA) | **`3.0 mL/s`** (`3.0–4.0`) | **`≥ 350 mg I/mL`** | **`18 G`** (`20 G` warning) | Optional `30–40 mL` saline chaser; aortic-arch bolus tracking (`100–150 HU` advisory). |
| **b. Scanner de perfusion cérébrale (CTP)** *(Primary)* | Dr DKHIL + Fiche 20 | **IV** | **`50 mL`** (`35–50 mL` ALADA) | **`5.0–10.0 mL/s`** (default `5.0`) | **`≥ 350 mg I/mL`** | **`16 G`** (`18 G` warning if `≤ 5 mL/s`; blocking if `> 5 mL/s`) | Optional `40 mL` saline chaser; continuous scan **`40 s`** (Fiche 20) or **`60–70 s`** (extended stroke/LVO); maps: `CBV, CBF, MTT, TTP/Tmax`. |
| **c. Scanner cérébral sans/avec injection** *(Secondary)* | Fiche 17 | **IV** | `50–80 mL` (default `60 mL`) | `2.0–3.0 mL/s` *(engineering default)* | `≥ 350 mg I/mL` | `20 G` | Repeat spiral after a few minutes. |
| **d. Angioscanner cérébral artériel** *(Secondary)* | Fiche 18 | **IV** | `80 mL` *(60–80 local)* | `3.0 mL/s` (`3.0–4.0`) | `≥ 350 mg I/mL` | `18 G` | Bolus tracking C5, `10 s` delay, `140 HU`. |
| **e. Angioscanner cérébral veineux** *(Secondary)* | Fiche 19 | **IV** | `80 mL` *(60–80 local)* | `3.0 mL/s` (`3.0–4.0`) | `≥ 350 mg I/mL` | `18 G` | Bolus tracking C2, `25 s` delay, `120 HU`. |
| **f. Angioscanner mort encéphalique** *(Secondary)* | Fiche 21 (SFNR) | **IV** | **`2 mL/kg`** (weight-based) | `3.0 mL/s` (auto injector) | `≥ 350 mg I/mL` | Antecubital IV | Requires `PAM > 65 mmHg`, diuresis `> 100 mL/h`, `PVC 6–8 mmHg`, `≥ 6 h` post clinical diagnosis. |

### 2.4 Clinical Theory & Risk Logic (Aligned with Tier 1 — CIRTACI)
- **CTP principle:** iodinated bolus + repeated dynamic acquisition → parametric maps (`CBV, CBF, MTT, TTP / Tmax`).
- **No formal renal contraindication:** per **SFR-CIRTACI V2.4** (and ACR–NKF 2020 consensus), severe renal failure is **NOT** an absolute contraindication to IV iodinated contrast; it requires benefit/risk validation, alternative imaging review, and parenteral hydration (`7–15 mL/kg`) where not on chronic hemodialysis.
- **True independent risk factors (CIRTACI V2.4):** pre-existing CKD, known/suspected AKI, marked dehydration (plus 1st-pass IA high dose, multiple injections within 48–72 h, interventional CV procedures). **Diabetes, age, and metformin are NOT independent risk factors.**
- **Hypersensitivity (SFR-CIRTACI *Allergie* + Lerondeau et al.):** immediate reactions (`< 1 h`) classified per **EAACI** and **Ring & Messmer** Grades 1–4. Identical culprit molecule / positive skin test is **Bloquante**; prophylactic premedication cannot replace molecule eviction / allergology skin tests. **30-min post-injection surveillance** with emergency kit is mandatory.

### 2.5 Reference: SFR-CIRTACI V2.4 "Rein et produits de contraste" (Dec 2020, SFNDT-validated)
- **KDIGO 2012 IRA-PC definition:** creatinine rise `≥ 0.3 mg/dL (26.5 µmol/L)` or `≥ 1.5×` baseline within `48–72 h`.
- **eGFR risk thresholds:** Venous & 2nd-pass IA = **`< 30 mL/min/1.73 m²`**; 1st-pass IA = **`< 45 mL/min/1.73 m²`**.
- **eGFR equations:** Adults (`≥ 18 y`) → **CKD-EPI 2021 (race-free, LOINC `98979-8`)**; Children (`< 18 y`) → **Revised Schwartz 2009 (LOINC `50384-7`)**; Absolute eGFR via Mosteller BSA.
- **Screening & validity:** Screen known renal disease, lupus/associated renal risk, hypertension, diabetes. In **emergency**, obtain creatinine/eGFR if clinical urgency allows; otherwise proceed and plan post-exam hydration / metformin check if advanced renal failure is discovered. Validity: **3 months** (stable) or **7 days** (hospitalised / acute illness).
- **Hydration:** Parenteral **NaCl 0.9 % or NaHCO₃ 1.4 % (`7–15 mL/kg`)**; adapt in heart failure, CKD stage 5 (`eGFR < 15`), or fluid-overload risk. Excluded for chronic hemodialysis / anuric peritoneal dialysis. Oral hydration no longer recommended. Myeloma without renal failure = not at risk (correct hypercalcemia).
- **Dose & product:** Low-/iso-osmolar only; ALADA. ESUR ratios (`g I / abs eGFR < 1.1` or `vol / rel eGFR < 3` at `350 mg I/mL`) apply **only to 1st-pass IA**, not IV CT.
- **Inter-injection delays:** `eGFR ≥ 30` (non-dialysis) → **`4 h`**; `eGFR < 30` or dialysis → **`48 h`** (warning with override for sequential acute stroke CTA + CTP).
- **Medications:** Metformin stopped 48 h on exam day *only* if 1st-pass IA, IV/2nd-pass IA with `eGFR < 30`, or AKI (continue if `eGFR ≥ 30` IV). NSAIDs contraindicated in CKD IV/V; suspend per benefit/risk. ACEi/ARB continued unless hypovolemic. Diuretics individualised.
- **Dialysis:** Haemodialysis = no contraindication, no routine IV hydration or extra dialysis session; peritoneal dialysis with residual diuresis = consider IV hydration (nephrologist).
- **Gadolinium (same-day MRI):** Allowed in any order (CT before MRI only for abdominal CT).

### 2.6 Tunisian Legal, Clinical & HL7/FHIR Interoperability Context
*(Detailed regulatory & technical tables in [DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md](file:///home/mehdi/Documents/project-ines/DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md))*
- **Loi organique n° 2004-63 (INPDP):** Health data = sensitive (**Art. 62–65**); **Art. 62(4°)** permits therapeutic care processing under medical secrecy; **Art. 28** protects minors; **Art. 50–52** governs cross-border transfer (adequacy + INPDP authorization — prototype hosts locally in Tunisia to avoid transfer complexity); **20-year** retention guidance per INPDP guides.
- **Décret-loi n° 2023-17 (ANCS):** Security audits and domestic **G-Cloud / N-Cloud** hosting for public/critical health systems, paired with TLS 1.3 / AES-256 / RBAC / immutable audit logs.
- **CIMS / DMI / Telemedicine (`Décret 2022-318`, `Arrêté 13 juin 2024`):** Support national health ID + CIM-10 coding for **CIMS DMI / Sehatouna** integration; telemedicine approvals apply if remote tele-expertise is enabled.
- **Medical Ethics & Electronic Signature (`Loi 91-63`, `Décret 93-1155`, `Loi 2000-83`):** Clinician-in-the-loop non-substitution; logged override justification (`R-TUN-03`); SHA-256 hash chaining in prototype and **ANCE / TunTrust** PKI readiness in production.
- **Pharmacovigilance & SaMD (`CNPV` Chalbi Belkahia Loi 84-84, `ANMPS` Loi 2023-2 ex-DPM, `ANCSEP`, `PCT`, `LNCM`):** Mandatory batch/lot tracking (`R-TRA-03`) and **CNPV** ADR draft generation (`R-TRA-02`). Scoped as an **academic research prototype** requiring formal **ANMPS** SaMD evaluation prior to clinical deployment.
- **Interoperability Standards:** Hybrid **HL7 v2** (`ADT`, `ORM`/`OMG`, `ORU`) + **HL7 FHIR R4 + CDS Hooks** (`patient-view`, `order-select`, `order-sign`) + **IHE CAM (`TID 11001` Planned / `TID 11020` Performed SR)** mapped via a dedicated **IHE CAM-to-FHIR adapter** to `MedicationAdministration` + `ImagingStudy`.

---

## 3. Hard Constraints & Non-Negotiables

- **Clinician decides.** App assists; never substitutes clinical judgment (`Décret 93-1155`); every warning override requires clinician identity + rationale (`R-TUN-03`).
- **Must not lengthen workflow** (emergency care/stroke rules avoid non-vital delays).
- **Tiered alerts (CDS Hooks mapped):** *Bloquante* (`critical`) prevents validation; *Avertissement* (`warning`) requires clinician confirmation; *Information* (`info`) is advisory.
- **Route (Dr DKHIL):** CT = **IV**; IA = conventional angiography only.
- **Authoritative protocols:** **TSA CTA `80 mL @ 3.0–4.0 mL/s`** (`18 G`), **CTP `50 mL @ 5.0–10.0 mL/s`** (`16 G`), both **`≥ 350 mg I/mL`**.
- **Renal & allergy logic:** **SFR-CIRTACI V2.4** + **SFR-CIRTACI Immediate Hypersensitivity**.
- **Externalised rules engine:** 44-rule table (`CANONICAL_SPEC.md §4`) stored outside UI code for auditability.
- **Tunisian legal & data rules:** `Loi 2004-63` consent/therapeutic/emergency handling, sovereign Tunisian hosting (`Décret-loi 2023-17`), `CNPV` ADR export, no real patient data in prototypes.

---

## 4. Current State & Resolution of Former Contradictions

### 4.1 Progress
| Item | State |
|---|---|
| Problem statement, guiding principle, 5-module design, 3-layer architecture | ✅ Done |
| **Bibliographic search (Deliverable 2)** + Tunisian legal & FHIR/HL7 architecture | ✅ Done ([DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md](file:///home/mehdi/Documents/project-ines/DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md)) |
| **Resolution of all contradictions (C1–C10 & §4.3) + externalised rule spec (now 44 rules)** | ✅ Done ([CANONICAL_SPEC.md](file:///home/mehdi/Documents/project-ines/CANONICAL_SPEC.md)) |
| **AI Modules (ML Allergy Recommender + Patient Digital Twin CT Surveillance)** | ⛔ **Retirés le 2026-12-09 (non validés : modèle entraîné sur données synthétiques, simulation pédagogique).** Les alternatives d'allergie restent, en règles déterministes ([allergy_recommender.hpp](file:///home/mehdi/Documents/project-ines/ai_modules/cpp/include/allergy_recommender.hpp)). Code d'origine : tag git `pre-ai-removal`. |
| Final presentation (renal pivot) | ✅ `presentation/Presentation_PCI_IRA.pptx`, built by `presentation/build_deck.js`; preliminary report PDF not re-exported |
| Full C++20 / Qt 6 Desktop App (`app/`) | ✅ Built; 44 rules, 44/44 ctest pass, 19/19 vignettes (`docs/VALIDATION_REPORT.md`) |

### 4.2 Contradictions Resolution Log (All Resolved by Source Hierarchy)
| # | Topic | Former Conflict | Canonical Resolution & Winning Tier |
|---|---|---|---|
| **C1** | CTP injection volume | Report/Deck `35–50 mL` (`40 mL`) vs. Dr DKHIL & Fiche 20 `50 mL` | **Tier 2/3 wins:** Default **`50 mL`** (`17.5 g I` @ 350); `35–49 mL` ALADA *Information* band; `< 35` or `> 50` *Bloquante* (pediatric `< 18 y` weight-adapted). |
| **C2** | CTP flow rate | Report/Deck `4–5 mL/s` (`6 mL/s` blocked) vs. Dr DKHIL & Fiche 20 `5–10 mL/s` | **Tier 2/3 wins:** Valid range **`5.0–10.0 mL/s`** (default `5.0`). **`6.0 mL/s` is VALID.** |
| **C3** | Catheter gauge | Report/Deck `≥ 18 G` vs. Fiche 20 `16 G` (Fiches 18/19 `18 G`) | **Tier 3 wins:** **`16 G`** for CTP (`18 G` warning if `≤ 5 mL/s`, blocking if `> 5 mL/s`); **`18 G`** for TSA/CTA; **`20 G`** for Fiche 17 Brain CT. |
| **C4** | CTP acquisition time | Report/Deck `60–70 s` vs. Fiche 20 `40 s` continuous | **Tier 3 baseline + configurable option:** `40 s` (Fiche 20) OR `60–70 s` (extended stroke/LVO); decoupled from injection duration. |
| **C5** | Perfusion maps | Report `Tmax` vs. Fiche 20 `TTP` | Unified display: `CBV, CBF, MTT, TTP / Tmax`. |
| **C6** | Saline chaser | Report/Deck `35–50 mL` vs. omitted by Dr DKHIL / Fiche 20 | **Optional/toggleable** (`0 mL` or `20–50 mL`, default `40 mL` at matching flow); marked non-mandatory in Fiche 20. |
| **C7** | Contraindications / risk factors | Report §3.2 (`severe CKD = contraindication`; `diabetes/age/metformin = risks`) vs. CIRTACI V2.4 | **Tier 1 wins:** Renal failure is *Avertissement* (no formal contraindication); diabetes/age/metformin are NOT independent risk factors. |
| **C8** | TSA CTA details | Dr DKHIL `80 mL @ 3 mL/s` vs. no dedicated TSA fiche | **Tier 2 + Fiches 18/19:** `80 mL` (`60–80`), `3.0–4.0 mL/s`, `≥ 350 mg I/mL`, `18 G`; aortic-arch bolus tracking (`100–150 HU` advisory). |
| **C9** | Scope | Report/Deck CTP-only vs. Professor CTP + TSA CTA | **Tier 2 wins:** **CTP + TSA CTA** primary presets; Neuro Fiches 17–21 secondary presets (`Fiches 22–23` spine out of scope). |
| **C10** | Route naming | CIRTACI `venous / 2nd-pass / 1st-pass` vs. Professor `IV / IA` | **Tier 1 + Tier 2 reconciled:** CT presets locked to **IV** (`< 30` threshold); IA modes kept in rules engine strictly for angiography. |
| **§4.3** | Allergy, HF, eGFR formula, CIRTACI version | Missing allergy source; missing HF hydration rule; Slide 4 formula/sex; V2.4 currency | **Resolved:** CIRTACI *Allergie* + Lerondeau et al. adopted; CIRTACI §VII.1/§VII.7 HF & dialysis rules added; Slide 4 verified (`75.24`) with **CKD-EPI 2021 + Male**; CIRTACI V2.4 confirmed current. |

---

## 5. Remaining Local Confirmations & Implementation Parameters

1. **Dr DKHIL local confirmation (`CANONICAL_SPEC.md §6`):** Confirm dual-head saline chaser usage (`30–40 mL`) and exact aortic-arch bolus-tracking HU threshold (`100–150 HU`) for TSA CTA.
2. **Hospital ICM stock list:** Confirm which PCT-supplied `≥ 350 mg I/mL` brands (*Omnipaque 350*, *Mediscan 350*, *Iomeron 350/400*, *Xenetix 350*, *Iopamiron 370*, *Ultravist 370*) are stocked in the target department.
3. **Final course deliverable format:** Confirm deadline and deliverable bundle (live C++20/Qt6 demo + updated report + updated slides).

---

## 6. Actionable Next Steps

1. **Clinician review** of the vignette expected verdicts and of the open items in `presentation/OPEN_QUESTIONS.md` (the app is built; see §7).
2. **Run Automated Scenario Tests** (`ctest`) covering clinical rules, Tunisian legal gates, FHIR R4 / CNPV exports, and AI module edge cases.
3. **Apply Errata to Report & Slides** (`CANONICAL_SPEC.md §5`) and send the 2-question confirmation note (`CANONICAL_SPEC.md §6`) to Dr DKHIL.

---

## 7. Renal-risk pivot (2026-12-02)

The project's clinical focus is now post-contrast acute kidney injury (IRA-PC / PC-AKI), within the same cerebral CT scope. Audit: `docs/AUDIT_RENAL_PIVOT.md`; validation: `docs/VALIDATION_REPORT.md`; deck: `presentation/Presentation_PCI_IRA.pptx`.

| Feature | Rules / module | Source key |
|---|---|---|
| AKI-in-progress detection from creatinine history (KDIGO) | `R-REN-12` | `KDIGO-KHWAJA-2012` |
| Kinetic eGFR, information only | renal module | `CHEN-KGFR-2013`, `CHEN-2019` |
| Code AVC fast path (no added mandatory field) | `R-REN-11`, `R-REN-09` v2 | `CIRTACI-REIN-2.4` §VI.2 |
| Prevention plan + 48–72 h follow-up loop (CA-AKI, causality not established) | `R-REN-14`, `R-REN-15` | `CIRTACI-REIN-2.4`, `ACR-NKF-2020` |
| 72 h iodine ledger; same-session acquisitions excluded from the delay rule | `R-DOS-01`, `R-DEL-01` v2 | `CIRTACI-REIN-2.4` §III, §VII.5 |
| Low-kV advisory (displayed and acceptance audited; never changes the protocol) | `R-DOS-02` | `LOWKV-2011`, `LOWKV-2017` |
| ICU with eGFR 30–44 | `R-REN-13` | `ESUR-PCAKI-1` |
| Rule provenance ("Pourquoi ?") | UI | `app/data/references.json` |

Terminology: IRA-PC / PC-AKI is the umbrella term; CA-AKI vs CI-AKI follows ACR–NKF 2020. Diabetes, age and metformin are shown as screening items, not independent risk factors (CIRTACI V2.4 §III). No renal risk score is computed.

**Project choice, not a guideline requirement:** CIRTACI V2.4 §V cites "CKD-EPI" without a version; the app uses CKD-EPI 2021 (race-free, `CKD-EPI-2021`). EKFC is not implemented.

New references (all verified unless noted in `presentation/OPEN_QUESTIONS.md`): Khwaja 2012 (KDIGO summary, doi:10.1159/000339789), Davenport 2020 (ACR–NKF, doi:10.1148/radiol.2019192094), van der Molen 2018 parts 1–2 (ESUR, doi:10.1007/s00330-017-5246-5, 10.1007/s00330-017-5247-4), Inker 2021 (doi:10.1056/NEJMoa2102953), Chen 2013 (doi:10.1681/ASN.2012070653), Chen & Chiaramonte 2019 (doi:10.1016/j.xkme.2019.06.002), James 2022 (doi:10.1001/jama.2022.13382), Park 2023 (doi:10.23876/j.krcp.22.148), Yuan 2023 (doi:10.1161/CIRCOUTCOMES.122.009235), Nakaura 2011, Taguchi 2017, Schabelman 2010, Webb 2005; vendor documentation for Guerbet Contrast&Care and Bayer Certegra P3T.

---

## Appendix — Source Index
| File | Content | Role / Tier |
|---|---|---|
| `CIRTACI Fiche Rein_2020_2_4_0.pdf` | SFR-CIRTACI "Rein et produits de contraste" V2.4, Dec 2020 | **Tier 1** |
| Professor's message (Dr DKHIL) | Routes (`IV`/`IA`) and TSA/CTP protocols; deliverables 1 & 2 | **Tier 2** |
| `Neurologie-33-44.pdf` | Neuro imaging fiches 17–21 (cerebral CT), pp. 273–280 | **Tier 3** |
| `Développement_d_une_application_d_aide_à_la_gestion_des_produits_de_contraste_en_scanner_de_perfusion_cérébrale-1.pdf` | Preliminary report, 28 Oct 2026 | **Tier 4** |
| `Application-daide-à-la-gestion-des-produits-de-contraste-en-CTP.pptx` | 10-slide deck, 3-layer architecture + mock-ups | **Tier 4** |
| [DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md](file:///home/mehdi/Documents/project-ines/DELIVERABLE_2_BIBLIO_TUNISIA_FHIR.md) | Bibliographic search, Tunisian legal matrix, HL7/FHIR/IHE mapping | Deliverable 2 + Architecture |
| [CANONICAL_SPEC.md](file:///home/mehdi/Documents/project-ines/CANONICAL_SPEC.md) | Contradiction resolution, canonical presets, equations, 44-rule table | Implementation Spec |
| [ai_modules](file:///home/mehdi/Documents/project-ines/ai_modules) | Règles d'allergie croisée (C++20 + tests) ; types de données de l'ancien jumeau numérique (lecture des anciens dossiers) | Modules (IA retirée 2026-12) |
