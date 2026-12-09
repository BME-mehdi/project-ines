#pragma once

#include <optional>
#include <string>
#include <vector>

#include "allergy_recommender.hpp"
#include "patient_digital_twin.hpp"

namespace ines::domain {

enum class Role { MEDECIN, TECHNICIEN, ADMIN };
enum class Sexe { MASCULIN, FEMININ };
enum class DialyseType {
    NONE,
    HEMODIALYSIS,
    PERITONEAL_WITH_DIURESIS,
    PERITONEAL_WITHOUT_DIURESIS
};
enum class FormuleEDFG { CKD_EPI_2021_ADULTE, SCHWARTZ_2009_PEDIATRIQUE };
enum class VoieAdministration {
    INTRAVEINEUSE,
    INTRA_ARTERIELLE_2E_PASSAGE,
    INTRA_ARTERIELLE_1ER_PASSAGE
};
enum class TypeExamen {
    CTP,
    TSA_CTA,
    CTA_ART,
    CTA_VEN,
    BRAIN_CT,
    BRAIN_DEATH,
    AUTRE_CT
};
enum class StatutExamen {
    BROUILLON,
    A_VERIFIER,
    BLOQUE,
    A_VALIDER,
    VALIDE,
    INJECTE,
    ARCHIVE,
    ANNULE
};
enum class NiveauAlerte { INFORMATION, AVERTISSEMENT, BLOQUANTE };
enum class OverridablePolicy { NO, ACKNOWLEDGE, VITAL_EMERGENCY_ONLY, NA };

struct Utilisateur {
    std::string id;
    std::string nom;
    std::string login;
    std::string mot_de_passe_hash;
    Role role = Role::MEDECIN;
    bool actif = true;
};

struct BilanRenal {
    std::string id;
    std::string date_dosage_iso; // YYYY-MM-DD (empty if missing)
    int age_jours = 0;
    std::optional<double> creatinine_umol_l;
    std::optional<double> edfg_relatif; // mL/min/1.73 m^2
    std::optional<double> edfg_absolu;  // mL/min
    FormuleEDFG formule = FormuleEDFG::CKD_EPI_2021_ADULTE;
    bool contexte_aigu_ou_hospitalise = false;
};

/// One dated serum creatinine result (history used for KDIGO detection).
struct MesureCreatinine {
    std::string date_heure_iso; // YYYY-MM-DDTHH:MM (or YYYY-MM-DD)
    double creatinine_umol_l = 0.0;
};

/// A previous iodinated injection, used for the 72 h cumulative iodine ledger.
struct InjectionAnterieure {
    std::string libelle;          // e.g. "Angioscanner TSA"
    double heures_avant = 0.0;    // hours before the planned exam
    double volume_ml = 0.0;
    double concentration_mg_i_ml = 350.0;
    bool meme_seance = false; // same session (e.g. TSA CTA + CTP chain): counts in the ledger, not in the delay
};

struct Allergie {
    std::string id;
    bool hypersensibilite_iode_documentee = false;
    std::string culprit_product_id;
    std::string culprit_molecule;
    int grade_ring_messmer = 1; // 1..4
    ines::ai::ReactionType reaction_type = ines::ai::ReactionType::IGE_ALLERGIC;
    std::string reaction_description;
    std::vector<std::string> skin_negative_ids;
    std::vector<std::string> skin_positive_ids;
    bool allergie_fruits_de_mer_ou_iode = false; // "allergie à l'iode" / seafood: not an ICM allergy
};

struct DossierMedical {
    std::string id;
    bool consentement_patient_ou_tuteur = false;
    std::string justification_soin_urgent;
    bool hypertension = false;
    bool diabete = false;
    bool myelome = false;
    bool pathologie_renale_connue = false; // IRC, chirurgie, protéinurie, lupus
    bool insuffisance_renale_aigue = false;
    bool hypovolemie_ou_deshydratation = false;
    bool insuffisance_cardiaque = false;
    bool risque_surcharge_hydrosodee = false;
    bool insuffisance_hepatique = false;
    DialyseType dialyse = DialyseType::NONE;
    bool metformine = false;
    bool ains = false;
    bool iec_ara2 = false;
    bool diuretiques = false;
    std::optional<double> heures_depuis_derniere_injection_iodee;
    bool reanimation = false;  // ICU patient (ESUR 2018 threshold 45, Information only)
    bool grossesse = false;
    std::vector<MesureCreatinine> historique_creatinine;
    std::vector<InjectionAnterieure> injections_72h;
    BilanRenal bilan_renal;
    Allergie allergie;
};

struct Patient {
    std::string id;
    std::string identifiant_patient; // IPP / National Health ID
    std::string nom_complet;
    int age_ans = 58;
    Sexe sexe = Sexe::MASCULIN;
    double poids_kg = 72.0;
    std::optional<double> taille_cm = 175.0;
    DossierMedical dossier;
};

struct LotProduit {
    std::string id;
    std::string numero_lot;
    std::string date_peremption_iso; // YYYY-MM-DD
    bool en_stock = true;
};

struct ProduitContraste {
    std::string id;
    std::string nom;
    std::string molecule;
    std::string epitope_group; // GROUP_A, GROUP_B
    double concentration_mg_i_ml = 350.0;
    double osmolalite_mosm_kg = 780.0;
    std::string osmolalite_classe = "LOW"; // LOW, ISO, HIGH
    int volume_flacon_ml = 50;
    std::string code_pct;
    bool en_stock_tunisie = true;
    LotProduit lot;
};

struct Protocole {
    std::string id;
    TypeExamen type_examen = TypeExamen::CTP;
    std::string nom;
    std::string source_reference;
    VoieAdministration voie = VoieAdministration::INTRAVEINEUSE;
    double volume_ml = 50.0;
    double volume_min_ml = 35.0;
    double volume_max_ml = 50.0;
    double debit_ml_s = 5.0;
    double debit_min_ml_s = 5.0;
    double debit_max_ml_s = 10.0;
    double concentration_min_mg_i_ml = 350.0;
    int calibre_g = 16;
    int calibre_recommande_g = 16;
    double relais_saline_ml = 40.0;
    double duree_acquisition_s = 40.0;
    bool injecteur_automatique = true;
    // Brain-death Fiche 21 hemodynamic criteria
    std::optional<double> pam_mmhg;
    std::optional<double> diurese_ml_h;
    std::optional<double> pvc_mmhg;
    std::optional<double> heures_depuis_diag_me;
};

struct RegleClinique {
    std::string code;
    std::string domaine;
    std::string description;
    NiveauAlerte niveau = NiveauAlerte::INFORMATION;
    OverridablePolicy overridable = OverridablePolicy::NA;
    std::string source;
    std::string message_fr;
    // Provenance (R8)
    std::string source_key;     // key in data/references.json
    std::string section;
    std::string evidence_level; // as given by the guideline, empty if none
    std::string rationale_fr;
    std::string version;
    std::string last_reviewed;  // YYYY-MM-DD
};

struct EvaluationRegle {
    std::string id;
    std::string regle_code;
    std::string domaine;
    NiveauAlerte niveau = NiveauAlerte::INFORMATION;
    OverridablePolicy overridable = OverridablePolicy::NA;
    std::string cds_indicator; // "info", "warning", "critical"
    std::string source;
    std::string message_fr;
    std::string source_key;
    std::string version;
    bool acquittee = false;
    std::string motif_acquittement;
    bool derogation = false;
    std::string acteur_acquittement_id;
    std::string date_acquittement_iso;
};

struct Injection {
    std::string id;
    std::string heure_debut_iso;
    double volume_reel_ml = 0.0;
    double debit_reel_ml_s = 0.0;
    double relais_saline_reel_ml = 0.0;
    int calibre_reel_g = 16;
    double hydratation_ml_kg = 0.0;
    std::string produit_id;
    std::string numero_lot;
    bool surveillance_30min_effectuee = false;
    bool incident_survenu = false;
    int grade_ring_messmer_incident = 0; // 0 = none, 1..4
    std::string incidents_description;
    std::vector<ines::ai::TacSample> tac_samples;
    ines::ai::InjectorTelemetry injector_telemetry;
    std::optional<ines::ai::TwinSurveillanceReport> twin_report;
};

/// Post-contrast creatinine follow-up (R6).
struct SuiviRenal {
    bool programme = false;
    std::string echeance_iso; // due date of the control creatinine
    std::optional<double> creatinine_controle_umol_l;
    double heures_apres_injection = 0.0;
    std::string date_controle_iso;
};

struct Examen {
    std::string id;
    std::string date_prevue_iso;
    TypeExamen type = TypeExamen::CTP;
    StatutExamen statut = StatutExamen::BROUILLON;
    bool urgence_vitale = false;
    std::string medecin_prescripteur_id;
    std::string medecin_prescripteur_nom;
    std::string date_signature_iso;
    std::string workflow_step = "VERIFICATION"; // VERIFICATION or TRACABILITE
    Patient patient;
    std::optional<ProduitContraste> produit;
    Protocole protocole;
    std::vector<EvaluationRegle> evaluations;
    std::optional<Injection> injection;
    std::string signature_sha256;
    SuiviRenal suivi;
    bool conseil_bas_kv_accepte = false; // low-kV advice discussed and accepted (R7)
};

struct AuditLog {
    long long seq_id = 0;
    std::string id;
    std::string horodatage_iso;
    std::string utilisateur_id;
    std::string utilisateur_nom;
    std::string action;
    std::string type_objet;
    std::string id_objet;
    std::string details;
    std::string prev_hash;
    std::string entry_hash;
};

inline std::string libelle(Role r) {
    switch (r) {
        case Role::MEDECIN: return "Médecin";
        case Role::TECHNICIEN: return "Manipulateur";
        case Role::ADMIN: return "Administrateur";
    }
    return "Médecin";
}

inline std::string to_string(Role r) {
    switch (r) {
        case Role::MEDECIN: return "MEDECIN";
        case Role::TECHNICIEN: return "TECHNICIEN";
        case Role::ADMIN: return "ADMIN";
    }
    return "MEDECIN";
}

inline std::string to_string(TypeExamen t) {
    switch (t) {
        case TypeExamen::CTP: return "CTP";
        case TypeExamen::TSA_CTA: return "TSA_CTA";
        case TypeExamen::CTA_ART: return "CTA_ART";
        case TypeExamen::CTA_VEN: return "CTA_VEN";
        case TypeExamen::BRAIN_CT: return "BRAIN_CT";
        case TypeExamen::BRAIN_DEATH: return "BRAIN_DEATH";
        case TypeExamen::AUTRE_CT: return "AUTRE_CT";
    }
    return "CTP";
}

inline std::string to_string(StatutExamen s) {
    switch (s) {
        case StatutExamen::BROUILLON: return "BROUILLON";
        case StatutExamen::A_VERIFIER: return "A_VERIFIER";
        case StatutExamen::BLOQUE: return "BLOQUE";
        case StatutExamen::A_VALIDER: return "A_VALIDER";
        case StatutExamen::VALIDE: return "VALIDE";
        case StatutExamen::INJECTE: return "INJECTE";
        case StatutExamen::ARCHIVE: return "ARCHIVE";
        case StatutExamen::ANNULE: return "ANNULE";
    }
    return "BROUILLON";
}

inline std::string libelle(TypeExamen t) {
    switch (t) {
        case TypeExamen::CTP: return "Scanner perfusion (CTP)";
        case TypeExamen::TSA_CTA: return "Angioscanner TSA";
        case TypeExamen::CTA_ART: return "Angio-TDM artériel";
        case TypeExamen::CTA_VEN: return "Angio-TDM veineux";
        case TypeExamen::BRAIN_CT: return "TDM cérébrale injectée";
        case TypeExamen::BRAIN_DEATH: return "Mort encéphalique";
        case TypeExamen::AUTRE_CT: return "Autre TDM";
    }
    return "TDM";
}

// User-facing French label (badges, PDF). to_string() stays the storage/FHIR code.
inline std::string libelle(StatutExamen s) {
    switch (s) {
        case StatutExamen::BROUILLON: return "Brouillon";
        case StatutExamen::A_VERIFIER: return "À vérifier";
        case StatutExamen::BLOQUE: return "Bloqué";
        case StatutExamen::A_VALIDER: return "À signer";
        case StatutExamen::VALIDE: return "Signé";
        case StatutExamen::INJECTE: return "Injecté";
        case StatutExamen::ARCHIVE: return "Archivé";
        case StatutExamen::ANNULE: return "Annulé";
    }
    return "Brouillon";
}

inline std::string to_string(NiveauAlerte n) {
    switch (n) {
        case NiveauAlerte::INFORMATION: return "INFORMATION";
        case NiveauAlerte::AVERTISSEMENT: return "AVERTISSEMENT";
        case NiveauAlerte::BLOQUANTE: return "BLOQUANTE";
    }
    return "INFORMATION";
}

inline std::string to_string(VoieAdministration v) {
    switch (v) {
        case VoieAdministration::INTRAVEINEUSE: return "INTRAVEINEUSE";
        case VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE: return "INTRA_ARTERIELLE_2E_PASSAGE";
        case VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE: return "INTRA_ARTERIELLE_1ER_PASSAGE";
    }
    return "INTRAVEINEUSE";
}

} // namespace ines::domain
