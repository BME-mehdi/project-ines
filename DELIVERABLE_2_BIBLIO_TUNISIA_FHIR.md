# Deliverable 2 — Bibliographic Search, Tunisian Legal & Clinical Context, and HL7/FHIR Interoperability Architecture

> **Project:** Iodinated Contrast Media (ICM) Management Decision-Support Web/Desktop App for Cerebral CT  
> **Scope:** Professor's Deliverable 2 (Bibliographic Search) + Tunisian Clinical/Regulatory Alignment + HL7/FHIR/IHE Standards Architecture  
> **Date:** 27 November 2026 (Post-3-Agent Audit Revision)  
> **Reference baseline:** [CONTEXT.md](file:///home/mehdi/Documents/project-ines/CONTEXT.md) · [CANONICAL_SPEC.md](file:///home/mehdi/Documents/project-ines/CANONICAL_SPEC.md)

---

## 1. Bibliographic Search & State of the Art

### 1.1 Clinical Practice Guidelines & Evidence Base

| Guideline / Source | Issuing Body & Date | Key Clinical & Technical Takeaways | Relevance to Project |
|---|---|---|---|
| **Rein et produits de contraste (V2.4)** | SFR-CIRTACI & SFNDT (Dec 2020 / Jan 2021) | Adopts **IRA-PC** (post-contrast AKI) terminology; defines eGFR risk thresholds (`< 30 mL/min/1.73 m²` for IV & 2nd-pass IA; `< 45` for 1st-pass IA); CKD-EPI (adults) / Revised Schwartz (children); creatinine validity (3 months stable / 7 days acute); parenteral hydration `7–15 mL/kg`; metformin stop 48 h only if 1st-pass IA, IV with eGFR `< 30`, or AKI; inter-injection delays (`4 h` if eGFR `≥ 30`, `48 h` if `< 30` or dialysis). | **Primary renal rules baseline** for Modules 1 (*Patient*) & 4 (*Vérification*). |
| **Produits de contraste et Allergie : Hypersensibilité de type immédiat** | SFR-CIRTACI (`radiologie.fr`) | Covers immediate reactions within **1 hour** post-injection. Adopts **EAACI** classification: non-allergic (chemotoxic / non-specific histamine release) vs. IgE-mediated allergic; deprecates obsolete terms (*"allergoïde"*, *"anaphylactoïde"*). Uses **Ring & Messmer** severity grading (Grades 1–4). Mandates **30-min post-injection surveillance** with emergency resuscitation kit nearby and allergology skin testing at distance. | Closes the **allergy & adverse-event gap** for Modules 1, 4 & 5 and grounds our ML Allergy Recommender. |
| **Cross-Reactivity Clusters in ICM Hypersensitivity** | Lerondeau et al. / EAACI / ESUR allergy literature | Groups LOCM/IOCM by shared side-chain epitopes rather than monomer/dimer class: **Group A** (*N-(2,3-dihydroxypropyl) carbamoyl*: *iohexol*, *iomeprol*, *iopamidol*, *iopromide*, *iodixanol*) vs. **Group B** (*N-methyl-carbamoyl*: *iobitridol*). Switching Group A → Group B shows substantially lower cross-reactivity than intra-Group A switches. | Forms the chemical-epitope feature basis of `ai_modules` (`AllergyRecommender`). |
| **Guidelines on Contrast Agents (v10.0 & CMSC updates)** | ESUR Contrast Media Safety Committee (v10.0, March 2018 + *European Radiology* updates) | European benchmark for PC-AKI prevention, ESUR dose/eGFR ratios (`< 1.1` g I / abs eGFR for 1st-pass IA only), premedication limits, and contrast safety. | Underpins SFR-CIRTACI V2.4; confirms ESUR dose ratio applies **only to 1st-pass IA**, not IV cerebral CT. |
| **Use of Intravenous Iodinated Contrast Media in Patients With Kidney Disease** | ACR & National Kidney Foundation Consensus (Davenport et al., *Radiology* 2020; ACR Manual on Contrast Media) | Differentiates **CA-AKI** (coincidental/multifactorial) from true **CI-AKI**. Establishes that IV ICM carries negligible/non-existent CI-AKI risk at eGFR `≥ 30 mL/min/1.73 m²`. Highlights that outdated `< 60` "hard stops" cause **diagnostic delays** (e.g., stroke/vascular CT) without improving renal outcomes. | Justifies **tiered alerts** (non-blocking warnings with benefit/risk override for eGFR `< 30` in emergency stroke CTP). |
| **KDIGO AKI Clinical Practice Guideline** | KDIGO (2012) | Standard AKI threshold: serum creatinine rise `≥ 0.3 mg/dL (26.5 µmol/L)` or `≥ 1.5×` baseline within **48–72 h** post-exposure. | Defines post-injection surveillance window. |

#### Summary of Academic CDSS Literature Findings
Peer-reviewed evaluations of EHR-embedded Clinical Decision Support Systems (CDSS) for contrast-enhanced CT (including ACR–NKF *Radiology* 2020 consensus syntheses and multicenter propensity-matched inpatient/ED trials indexed in PubMed) demonstrate:
1. **Process-of-care improvements:** Context-aware alerts triggered at `eGFR < 30–45 mL/min/1.73 m²` or active AKI improve guideline adherence, rationalise IV volume expansion, and prompt targeted nephrology follow-up rather than ineffective prophylaxis.
2. **Preventing diagnostic delay ("creatinine phobia"):** Replacing blanket `< 60` hard stops with **tiered, severity-stratified alerts** prevents dangerous delays in emergency vascular/neuro CT.
3. **Closed-loop QA:** Combining structured order-entry checks with post-exposure audit-and-feedback loops reduces preventable protocol deviations.

---

### 1.2 Comparison Table of Existing Tools, Platforms & Apps

*(Every entry explicitly reports all four feature dimensions: **eGFR**, **Dose**, **Alerts**, **Traceability**.)*

| # | Name | Vendor / Author | Platform | Features (`eGFR` / `Dose` / `Alerts` / `Traceability`) | Evidence / Validation & Regulatory | Guideline Basis | Cost & Availability | Relevance to 5 Modules |
|---|---|---|---|---|---|---|---|---|
| 1 | **Radimetrics®** | Bayer | Enterprise web server; PACS/RIS/EHR, DICOM modalities & injectors | **eGFR:** Via EHR/RIS pull.<br>**Dose:** Enterprise radiation + contrast dose tracking & outlier benchmarks.<br>**Alerts:** Post-hoc outlier/dose alerts.<br>**Traceability:** Automated DICOM SR / HL7 capture, QA & billing. | Commercial medical informatics platform widely deployed globally; peer-reviewed QA studies. | Institutional benchmarks, DICOM/IHE standards. | Commercial enterprise license (quote-based; high cost). | **Modules 3 & 5** (reference for automated capture & QA; lacks pre-injection neuro-CT French rules UI). |
| 2 | **Certegra® Workstation** | Bayer | Point-of-care workstation coupled to MEDRAD Stellant / Centargo injectors | **eGFR:** Integrated on-board eGFR screening.<br>**Dose:** P3T® patient/weight-tailored dosing.<br>**Alerts:** Injector pressure/flow & renal alerts.<br>**Traceability:** Auto-populates RIS, PACS, dictation; feeds Radimetrics. | Commercial medical-device informatics workstation (CE/FDA-cleared ecosystem). | Vendor-validated P3T algorithms, ACR/ESUR. | Commercial (bundled with Bayer injectors). | **Modules 1, 3, 4 & 5** (injector-side dosing & RIS export, but hardware-locked). |
| 3 | **Contrast&Care®** | Guerbet | On-premise or SaaS (InterSystems IRIS for Health); HL7 & DICOM | **eGFR:** Captures eGFR & patient risk factors.<br>**Dose:** Protocol & injection parameter management.<br>**Alerts:** Pre-injection risk/protocol checks.<br>**Traceability:** Syncs Guerbet injectors, barcode lot/catheter scan, adverse event logging, multi-site dashboards. | Commercial medical informatics platform. | ESUR / institutional protocols, HL7/DICOM. | Commercial (quote / SaaS / bundled with Guerbet injector rental). | **All 5 modules** — closest commercial analogue, but vendor-locked to Guerbet hardware and lacking Tunisian CNPV / Dr DKHIL neuro-CT rules. |
| 4 | **NEXO® Contrast Management** | Bracco / ACIST | Server / web-based hospital network software | **eGFR:** None (relies on RIS/HIS).<br>**Dose:** Protocol library & multi-site sharing.<br>**Alerts:** Protocol/pressure variance review.<br>**Traceability:** Centralized archiving of injection data, replaces paper logbooks. | Commercial clinical informatics software. | Institutional protocols, DICOM. | Commercial (licensed/bundled with Bracco injectors). | **Modules 3 & 5** (multi-site protocol standardisation & digital logbook). |
| 5 | **ACR Select** | ACR / National Decision Support Co. | EHR/CPOE-embedded CDSS | **eGFR:** Checks order appropriateness.<br>**Dose:** None.<br>**Alerts:** Appropriateness score (1–9) distinguishing contrast vs. unenhanced CT.<br>**Traceability:** Order-entry AUC audit log. | Validated in US imaging appropriateness studies (Medicare AUC aligned). | ACR Appropriateness Criteria & ACR Contrast Manual. | Commercial EHR license. | **Module 4 (pre-exam)** — governs *which exam* to order, not injection parameters, lot tracking, or CIRTACI rules. |
| 6 | **ESR iGuide** | European Society of Radiology (ESR) & ACR | Web portal & EHR/CPOE-integrated CDSS | **eGFR:** Indirect clinical context.<br>**Dose:** None.<br>**Alerts:** European-adapted appropriateness scoring (1–9) for modality/contrast choice.<br>**Traceability:** Referral audit trail. | Validated across European hospital pilots (EuroSafe Imaging). | ESR referral guidelines / ACR methodology. | Institutional / ESR licensing. | **Module 4 (pre-exam)** — upstream appropriateness; does not cover injector protocols or traceability. |
| 7 | **iCT Contrast** | Independent radiology developers | Mobile app (iOS, offline) | **eGFR:** None.<br>**Dose:** Weight/BMI-based ICM volume & flow estimates (Brain, CTA, Chest, Abdomen).<br>**Alerts:** None.<br>**Traceability:** None. | Educational / clinical reference aid (not a certified medical device). | ACR & ESUR guidelines. | Paid / App Store. | **Module 3** (bedside dose math reference only). |
| 8 | **ContrastRx** | Mayo Clinic (Dr. Robert Maxwell) | Mobile app (iOS & Android) | **eGFR:** Built-in eGFR & pediatric dose calculators.<br>**Dose:** Pediatric & reaction-drug dosing.<br>**Alerts:** Acute reaction treatment regimens & steroid premedication guidance.<br>**Traceability:** None. | Authored by Mayo Clinic radiology faculty; educational reference. | ACR / Mayo Clinic institutional protocols. | Free / App Store & Google Play. | **Modules 1 & 4** (pediatric/eGFR reference & reaction management). |
| 9 | **ACR Guidance App** | American College of Radiology | Mobile app (iOS & Android) | **eGFR:** Reference thresholds only.<br>**Dose:** None.<br>**Alerts:** Interactive Contrast Reaction Cards & premedication algorithms.<br>**Traceability:** None. | Official medical society mobile publication. | ACR Manual on Contrast Media. | Free. | **Module 4** (reference for acute reaction management). |
| 10 | **Satmed-Health CT Contrast Calculator** | Satmed-Health | Free web calculator | **eGFR:** Integrated CKD-EPI + ACR/ESUR renal risk strata (`<30`, `30–44`, `45–59`, `≥60`).<br>**Dose:** Weight/LBW/BSA & mL/kg iodine load.<br>**Alerts:** Catheter gauge/flow & extravasation guidance.<br>**Traceability:** None. | Public educational web tool (non-CE/non-FDA). | ACR & ESUR guidelines. | Free / public web. | **Modules 1, 3 & 4** (closest free web calculator, lacks 5-step persistence & traceability). |
| 11 | **MDCT.net** | MDCT.net | Free web calculator | **eGFR:** None.<br>**Dose:** Weight-based contrast volume, iodine concentration & flow rate.<br>**Alerts:** None.<br>**Traceability:** None. | Public educational web tool. | General CT physics / protocols. | Free / public web. | **Module 3** (isolated dose calculation only). |
| 12 | **SFNDT / MDCalc / egfr.se / clairance-creatinine.fr** | SFNDT, MDCalc, Lund Univ. (`egfr.se`), French radiology portals | Free web & mobile calculators | **eGFR:** CKD-EPI (2009/2021), Revised Schwartz (pediatric), EKFC, absolute eGFR (`egfr.se`).<br>**Dose:** None (except CIRTACI TDM portals).<br>**Alerts:** None.<br>**Traceability:** None. | Peer-reviewed & nephrology-society validated equations. | KDIGO, SFNDT, SFR-CIRTACI. | Free / public web. | **Module 1** (authoritative formulas embedded in our Patient module). |

---

### 1.3 Gap Analysis: What Project Ines Adds

1. **Vendor-Agnostic & Accessible for Tunisian Hospitals:** Enterprise suites (*Radimetrics*, *Contrast&Care*, *NEXO*, *Certegra*) require costly commercial licenses and proprietary injectors. A lightweight local C++20/Qt or web + REST/FHIR application delivers standardised verification and traceability without hardware lock-in.
2. **Unified 5-Step Workflow + AI Safety Modules:** Mobile/web calculators (*MDCalc*, *Satmed-Health*, *iCT Contrast*, *ContrastRx*) solve isolated formulas without linking Patient → Product → Protocol → Rules Engine → Traceability, nor providing **allergy cluster substitution (`AllergyRecommender`)** or **CT scanner TAC surveillance (`PatientDigitalTwin`)**.
3. **Neuro-CT Protocol Specificity:** Commercial tools do not ship pre-configured with Dr DKHIL's & Neuro *fiches 17–21* cerebral CT presets (**CTP `50 mL @ 5–10 mL/s`** and **TSA CTA `80 mL @ 3–4 mL/s`**, `≥ 350 mg I/mL`).
4. **Externalised, Auditable Rules Engine (CIRTACI V2.4 + Allergy):** Separating the 35-rule table from application code allows medical committees to audit thresholds cleanly.
5. **Native Tunisian Legal & Pharmacovigilance Alignment:** Built-in **CNPV** adverse-event draft export, **PCT/ANMPS** product cataloguing, **Loi 2004-63** consent/emergency handling, **ANCS (`Décret-loi 2023-17`)** sovereign hosting readiness, and **HL7/FHIR** interoperability with **CIMS / DMI**.

---

## 2. Tunisian Clinical, Pharmaceutical & Regulatory Context

### 2.1 Tunisian ICM Market & Supply Context (Module 2 — *Produit*)

- **Centralised Procurement:** The **Pharmacie Centrale de Tunisie (PCT)** regulates import and hospital supply of iodinated contrast media across public university hospitals (CHUs) and private clinics.
- **Registered / Referenced Low- & Iso-Osmolar ICMs in Tunisia:**
  - **Omnipaque 350** (*iohexol*, Group A, LOCM, 780–844 mOsm/kg)
  - **Mediscan 300 / 350** (Laboratoires MédiS, Tunisia — *iohexol*, Group A, LOCM; **only `350 mg I/mL` meets CTP/TSA CTA**)
  - **Iomeron 350 / 400** (*iomeprol*, Group A, LOCM, 618–726 mOsm/kg)
  - **Iopamiron 370** (*iopamidol*, Group A, LOCM, 796 mOsm/kg)
  - **Ultravist 370** (*iopromide*, Group A, LOCM, 774 mOsm/kg)
  - **Xenetix 350** (*iobitridol*, **Group B**, LOCM, 915 mOsm/kg)
  - **Visipaque 320** (*iodixanol*, Group A, **iso-osmolar** 290 mOsm/kg — `< 350 mg I/mL`, ineligible for CTP/TSA CTA presets)
- **Operational Impact:** Periodic PCT supply tensions require stock-aware filtering (`in_stock_tunisia_pct`) and epitope-aware substitution (never blindly substituting *Omnipaque* ↔ *Mediscan*, as both are *iohexol*).

---

### 2.2 Tunisian Legal & Regulatory Compliance Matrix

| Legal / Institutional Pillar | Reference Text & Authority | Core Legal Requirements | Concrete Design Requirements for the App |
|---|---|---|---|
| **1. Personal & Health Data Protection** | **Loi organique n° 2004-63** (27 July 2004) — **INPDP** | Health data are sensitive (**Ch. V, Art. 62–65**). Express consent is generally required, **except** under **Art. 62(4°)** when processing is necessary for preventive/therapeutic care under medical secrecy (**Art. 63**), and **Art. 28** requires guardian consent + judicial/INPDP safeguards for minors (`< 18 y`). Processing requires prior declaration (**Art. 7**) or INPDP authorization (**Art. 15 / 63**). Data subjects hold access/rectification rights (**Art. 27–38**). Limited retention (**Art. 45 / 64**) with **20-year** medical-record retention (and minor extension) recommended by **INPDP practical guides**. Cross-border transfer (**Art. 50–52**) requires adequate protection + prior INPDP authorization. | • Capture therapeutic/informed consent, guardian consent (`< 18 y`), or *"Urgence vitale / AVC aigu"* bypass (`R-TUN-01/02`).<br>• **Architectural choice:** Host on-premise / in Tunisia to avoid cross-border Art. 50–52 friction.<br>• Implement 20-year archival & data-subject export/rectification workflows.<br>• Use synthetic data only in prototypes. |
| **2. Cybersecurity & Sovereign Hosting** | **Décret-loi n° 2023-17** (11 March 2023, repealing Law 2004-5) — **ANCS** | Applies primarily to public entities, Critical Infrastructure Operators (OIV), Essential Service Operators (OSE), and cloud providers; mandates periodic **security audits**, incident notification, and domestic hosting labels (**G-Cloud** for public CHUs, **N-Cloud** for national sovereign cloud). | • Engineering controls aligned with ANCS audit frameworks: TLS 1.3 in transit, AES-256 at rest, RBAC + MFA, immutable `AuditEvent` logs.<br>• Deployable on hospital on-premise servers or **G-Cloud / N-Cloud** Tunisian data centers. |
| **3. Digital Health, DMI & Telemedicine** | **CIMS**, **Sehatouna** portal, **Décret présidentiel n° 2022-318** (8 April 2022) & **Arrêté du 13 juin 2024** | CIMS deploys the **Dossier Médical Informatisé (DMI)** across public hospitals (e.g., CHU Sahloul), standardising CIM/ICD coding and Tunisia's unique national health ID. Décret 2022-318 & Arrêté 2024 govern telemedicine (tele-expertise / tele-imaging) with Ministry of Health + INPDP approval. | • Support Tunisia's national health ID alongside local hospital IPP.<br>• Expose FHIR R4 / HL7 v2 interfaces for **CIMS DMI**.<br>• Keep remote tele-expertise optional & flagged for Décret 2022-318 compliance if enabled. |
| **4. Medical Ethics & Non-Substitution** | **Loi n° 91-63** (29 July 1991) & **Code de déontologie médicale (Décret n° 93-1155**, 17 May 1993) | Enshrines *secret médical*, physician responsibility, and rigorous medical record keeping. | • **Clinician-in-the-loop:** every warning override requires clinician identity + written rationale (`R-TUN-03`). |
| **5. Electronic Signature & Legal Integrity** | **Loi n° 2000-83** (9 August 2000) — **ANCE / TunTrust** | Regulates electronic exchanges and e-signatures under **ANCE (*Agence Nationale de Certification Électronique*) / TunTrust** (e.g., *DigiGO*) PKI certificates. | • Prototype uses SHA-256 hash chaining for tamper-evident audit logs; production deployment integrates **ANCE / TunTrust** qualified certificates for legally binding sign-off. |
| **6. Pharmacovigilance, Materiovigilance & SaMD** | **CNPV** (*Centre National Chalbi Belkahia de Pharmacovigilance*, Loi 84-84), **ANMPS** (*Loi n° 2023-2*, replacing ex-DPM), **LNCM**, **ANCSEP** | **Mandatory ADR reporting:** clinicians and MA holders notify suspected drug reactions to the **CNPV**. **ANMPS (ex-DPM)** oversees drug/DM homologation and **LNCM/PCT** rely on batch/lot tracking for recalls; **ANCSEP** coordinates sanitary/materiovigilance controls. Software performing dose/eGFR calculation & clinical alerts constitutes **SaMD**. | • Module 5 mandates batch/lot capture (`R-TRA-03`) and auto-generates a **CNPV** ADR draft (`R-TRA-02`) on any incident.<br>• **Scope classification:** Current system is an **academic research prototype**; clinical deployment requires formal **ANMPS** SaMD evaluation. |

---

## 3. Interoperability Architecture: HL7 v2, HL7 FHIR R4, CDS Hooks & DICOM/IHE CAM

```
┌─────────────────────────────────────────────────────────────────────────┐
│  Hospital IT (SIH / CIMS DMI / RIS / LIS)                               │
│  • Legacy HL7 v2 (ADT, ORM/OMG, ORU)   • Modern HL7 FHIR R4 REST API    │
└───────────────────────────────┬─────────────────────────────────────────┘
                                │  CDS Hooks (patient-view / order-select / order-sign)
                                ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Project Ines — 5-Module ICM Decision-Support & Traceability Platform   │
│  [1. Patient] → [2. Produit] → [3. Protocole] → [4. Vérif] → [5. Trace] │
│        ▲                                                           │    │
│        │ FHIR R4 Resources + Externalised CIRTACI/DKHIL Rules      ▼    │
└────────┼───────────────────────────────────────────────────────────┼────┘
         │ DICOM Modality Worklist / IHE CAM Planned (TID 11001)     │
┌────────┴───────────────────────────────────────────────────────────▼────┐
│  CT Modality / Automated Injector / PACS                                │
│  • DICOM Supp. 164 (TID 11020 Performed Imaging Agent Admin SR)         │
│  • Dedicated IHE CAM-to-FHIR Adapter → MedicationAdministration + Study │
└─────────────────────────────────────────────────────────────────────────┘
```

### 3.1 Mapping the 5 App Modules to HL7 FHIR R4 Resources & Standards

| App Module | Primary FHIR R4 Resources | Standard Terminologies / Codes | HL7 v2 / DICOM / IHE Bridge |
|---|---|---|---|
| **1. Patient** | • `Patient` (demographics, national health ID / IPP)<br>• `Consent` (`Loi 2004-63` consent / Art. 28 guardian / Art. 62(4°) emergency basis)<br>• `AllergyIntolerance` (ICM hypersensitivity, Ring & Messmer / EAACI severity)<br>• `Observation` (creatinine, eGFR, weight, height)<br>• `Condition` (CKD, AKI, heart failure, myeloma, dehydration)<br>• `MedicationStatement` (metformin, NSAIDs, ACEi/ARB, diuretics) | • **LOINC:** `2160-0` (Serum/Plasma Creatinine; `38483-4` if whole blood), `98979-8` (Adult eGFR CKD-EPI 2021; `62238-1` legacy 2009), `50384-7` (Pediatric Revised Schwartz eGFR), `29463-7` (Weight), `8302-2` (Height)<br>• **CIM-10 / ICD-10** (CIMS coding)<br>• **SNOMED CT / ATC** for allergens & current meds | • **HL7 v2 `ADT^A04/A08`** for admission/demographics.<br>• **HL7 v2 `ORU^R01`** from LIS for creatinine results. |
| **2. Produit** | • `Medication` (`code`, `ingredient` mg I/mL, `batch.lotNumber`, `batch.expirationDate`)<br>• Optional `MedicationKnowledge` *(FHIR R4 FMM 0 Draft)* for osmolality/vial reference | • **ATC:** `V08AB` (water-soluble, nephrotropic LOCM; note WHO ATC also places iso-osmolar *iodixanol* under `V08AB09`)<br>• **PCT / ANMPS** Tunisian product code | • GS1 DataMatrix / barcode scan mapped to `Medication.batch.lotNumber`. |
| **3. Protocole** | • `ServiceRequest` (CT exam order: CTP vs. TSA CTA; route IV; urgency)<br>• `MedicationRequest` (planned ICM prescription linked to `MedicationAdministration.request`)<br>• `PlanDefinition` / `ActivityDefinition` (externalised Dr DKHIL & Neuro Fiches 17–21 templates) | • **LOINC / RadLex** CT procedure codes (e.g., CT Brain Perfusion / CT Angiography Head & Neck)<br>• **SNOMED CT** route `47625008` (Intravenous) | • **HL7 v2 `ORM^O01` / `OMG^O19`** from RIS.<br>• **IHE CAM** *Planned Imaging Agent Administration SR* (**DICOM `TID 11001`**, SOP `1.2.840.10008.5.1.4.1.1.88.74`). |
| **4. Vérification (Rules Engine)** | • **CDS Hooks** (`patient-view`, `order-select`, `order-sign`) returning **CDS Hooks cards**:<br>  - `indicator: "critical"` → **Bloquante**<br>  - `indicator: "warning"` → **Avertissement** (override rationale)<br>  - `indicator: "info"` → **Information**<br>• `DetectedIssue` (triggered rule IDs & clinician mitigation) | • Externalised 35 rules (`CANONICAL_SPEC.md §4`) mapped to **SFR-CIRTACI V2.4**, **CIRTACI Allergie**, **Dr DKHIL**, and **Tunisian Law** | • Stateless REST + CDS Hooks endpoint usable by **CIMS DMI** or hospital RIS. |
| **5. Traçabilité & Surveillance** | • `MedicationAdministration` (`request` → `MedicationRequest`, actual volume, flow rate, IV route, catheter gauge, lot number)<br>• `ImagingStudy` (DICOM `StudyInstanceUID`)<br>• `Observation` (Digital Twin CT TAC `HU(t)` surveillance metrics)<br>• `AdverseEvent` (incidents → feeds **CNPV** ADR draft)<br>• `DiagnosticReport` / `DocumentReference` + `AuditEvent` & `Provenance` | • **Ring & Messmer** / **MedDRA** for `AdverseEvent`<br>• **IHE CAM Performed SR** SOP `1.2.840.10008.5.1.4.1.1.88.75` (`TID 11020`) | • **Dedicated IHE CAM / DICOM Supp. 164 (`TID 11020`) adapter** → `MedicationAdministration` + `ImagingStudy`. *(Note: HL7's `DICOM-SR-to-FHIR IG` covers `TID 1500` Measurement Reports, not `TID 11020`; `TID 10021` is Nuclear Medicine Radiopharmaceutical Dose.)*<br>• **Loi 2000-83** (`ANCE / TunTrust` in production) signature on exported trace. |
