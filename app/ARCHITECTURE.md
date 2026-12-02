# Architecture Guide — Application d'aide à la gestion des produits de contraste (TDM cérébrale)

> **Conception :** Architecture modulaire C++20 / Qt 6, moteur de règles externalisé (35 règles), persistance locale SQLite + chaîne SHA-256 (`Loi 2004-63` / `Décret-loi 2023-17`), exports **HL7 FHIR R4 / CDS Hooks / CNPV**, et deux modules d'aide décisionnelle IA (`AllergyRecommender` & `PatientDigitalTwin`).

---

## 1. Parcours Clinique en 5 Étapes (Flux du Service)

```text
[1. Patient] ──▶ [2. Produit] ──▶ [3. Protocole] ──▶ [4. Vérification] ──▶ [5. Traçabilité]
  • CKD-EPI 2021   • Stock PCT      • CTP / TSA CTA    • 35 règles JSON      • Lot & Volume réel
  • Schwartz <18   • ≥350 mgI/mL    • Fiches 17–21     • CDS Hooks Cards     • Jumeau Numérique CT
  • Loi 2004-63    • IA Allergie    • Calcul g I / s   • Acquittement motif  • PDF / FHIR / CNPV
```

---

## 2. Organisation des Dossiers (`app/` & `ai_modules/`)

| Dossier / Fichier | Rôle (1 phrase) |
|---|---|
| `app/data/rules.json` | Table externalisée des **35 règles** (`R-TUN-*`, `R-DAT-*`, `R-ALL-*`, `R-PRO-*`, `R-PAR-*`, `R-REN-*`, `R-DEL-*`, `R-MED-*`, `R-TRA-*`) modifiables sans recompiler. |
| `app/data/protocols.json` | Préréglages TDM cérébrale : **CTP** (`50 mL @ 5–10 mL/s`, `16 G`), **TSA CTA** (`80 mL @ 3–4 mL/s`, `18 G`), et Fiches Neuro `17–21`. |
| `app/data/products_tunisia.json` | Catalogue PCI tunisien (PCT/ANMPS : *Omnipaque*, *Mediscan*, *Iomeron*, *Iopamiron*, *Ultravist*, *Visipaque*, *Xenetix*). |
| `app/src/core/domain/types.hpp` | Modèle métier unique (`Patient`, `DossierMedical`, `ProduitContraste`, `Protocole`, `Examen`, `EvaluationRegle`, `Injection`, `AuditLog`). |
| `app/src/core/math/clinical_math.*` | Équations **CKD-EPI 2021** (adulte), **Schwartz révisé** (enfant), **BSA Mosteller**, dose d'iode (`g`), durée (`s`), hydratation (`7–15 mL/kg`). |
| `app/src/core/rules/rules_engine.*` | Évalue les 35 règles et bloque la signature (`StatutExamen::BLOQUE` / `A_VALIDER`) tant qu'un blocage ou un avertissement non acquitté subsiste. |
| `app/src/core/storage/database.*` | Persistance SQLite locale (12 tables), authentification SHA-256 salée (`MEDECIN` / `TECHNICIEN` / `ADMIN`) et journal d'audit chaîné SHA-256. |
| `app/src/core/interop/fhir_exporter.*` | Export **Bundle HL7 FHIR R4**, cartes **CDS Hooks**, et fiche pré-remplie **CNPV** (pharmacovigilance tunisienne). |
| `ai_modules/cpp/include/allergy_recommender.hpp` | **IA Allergie :** régression logistique L2 (entraînée sur clusters de Lerondeau et al.) + garde-fous CIRTACI (bloque même molécule ex. *Omnipaque ↔ Mediscan*, propose *Xenetix* Groupe B ou IRM sans iode en Grade 3–4). |
| `ai_modules/cpp/include/patient_digital_twin.hpp` | **Jumeau Numérique CT :** simule la courbe artérielle attendue `HU(t)` selon débit cardiaque/IDR et détecte *extravasation*, *obstruction*, *bas débit* (`40 s` tronqué → `60–70 s`) ou *décalage timing*. |
| `app/src/ui/*` | Interface Qt 6 en 5 étapes + graphique `QPainter` `HU(t)` (`tac_chart_widget.*`) + console Admin/Audit + export PDF. |
| `app/tests/test_core_suite.cpp` | 20 tests GoogleTest couvrant formules, scénarios cliniques, SQLite/tamper-check, FHIR/CNPV et les 2 modules IA. |

---

## 3. Rôles & Conformité Réglementaire (Tunisie)

- **`MEDECIN` (`dr.dkhil` / `Radiologie2026!`) :** Parcours complet, acquittement motivé (`Décret 93-1155` via `R-TUN-03`), signature électronique SHA-256 (`Loi 2000-83` / `ANCE-TunTrust` en production).
- **`TECHNICIEN` (`tech.radio` / `Manip2026!`) :** Consultation des étapes 1–4 ; saisie à l'étape 5 du lot (`R-TRA-03`), des paramètres réels, de la surveillance 30 min (`R-TRA-01`) et du Jumeau Numérique CT.
- **`ADMIN` (`admin.sih` / `Admin2026!`) :** Gestion utilisateurs/produits/lots et vérification de l'intégrité du journal d'audit (`verify_audit_chain()`).
- **Hébergement & Vie privée :** Base SQLite locale sans cloud étranger (`Loi 2004-63` INPDP, `Décret-loi 2023-17` ANCS) ; dérogation urgence vitale AVC (`Art. 62(4°)`).

---

## 4. Compilation & Lancement

```bash
cd /home/mehdi/Documents/project-ines/app
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
./build/ines_contrast_app
```
