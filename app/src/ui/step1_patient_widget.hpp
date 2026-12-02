#pragma once

#include <QWidget>

#include <string>

#include "core/domain/types.hpp"

class QCheckBox;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;

namespace ines::ui {

/**
 * @brief Step 1 clinical intake widget capturing patient identity, renal function,
 *        comorbidities, concomitant nephrotoxic medications, and documented ICM allergy.
 */
class Step1PatientWidget : public QWidget {
    Q_OBJECT

public:
    /**
     * @brief Constructs the Step 1 patient intake form.
     */
    explicit Step1PatientWidget(QWidget* parent = nullptr);

    /**
     * @brief Populates all form controls from @p p without emitting redundant change signals.
     */
    void load_patient(const ines::domain::Patient& p);

    /**
     * @brief Builds and returns a Patient struct with live CKD-EPI / Schwartz calculations applied.
     */
    ines::domain::Patient current_patient() const;

    /**
     * @brief Sets the vital emergency (AVC / thrombectomy) state.
     */
    void set_vital_emergency(bool urgent);

    /**
     * @brief Returns true when vital emergency mode is active.
     */
    bool is_vital_emergency() const;

    /**
     * @brief Switches the form between editable and read-only inspection modes.
     */
    void set_read_only(bool ro);

    /** @brief Route of the planned exam (only IA 1st pass changes the risk threshold). */
    void set_route(ines::domain::VoieAdministration voie);

signals:
    /**
     * @brief Emitted whenever any patient, renal, comorbidity, medication, or allergy field changes.
     */
    void patient_changed();

private:
    void setup_ui();
    void populate_allergy_catalog();
    void update_renal_display();
    void update_enabled_states();
    void notify_changed();
    void update_risk_profile();
    ines::domain::Patient build_patient_snapshot() const;

    std::string patient_id_ = "PAT_NEW";
    std::string dossier_id_ = "DOS_NEW";
    std::string bilan_id_ = "BIL_NEW";
    std::string allergie_id_ = "ALL_NEW";
    bool loading_ = false;
    bool read_only_ = false;
    ines::domain::VoieAdministration route_ = ines::domain::VoieAdministration::INTRAVEINEUSE;

    // Identity & anthropometry
    QLineEdit* ipp_edit_ = nullptr;
    QLineEdit* name_edit_ = nullptr;
    QSpinBox* age_spin_ = nullptr;
    QComboBox* sexe_combo_ = nullptr;
    QDoubleSpinBox* weight_spin_ = nullptr;
    QCheckBox* height_known_chk_ = nullptr;
    QDoubleSpinBox* height_spin_ = nullptr;

    // Consent & vital emergency
    QCheckBox* consent_chk_ = nullptr;
    QCheckBox* vital_emergency_chk_ = nullptr;
    QLineEdit* urgent_justif_edit_ = nullptr;

    // Renal lab work & live eGFR
    QCheckBox* creat_known_chk_ = nullptr;
    QDoubleSpinBox* creat_spin_ = nullptr;
    QDateEdit* dosage_date_edit_ = nullptr;
    QSpinBox* age_jours_spin_ = nullptr;
    QCheckBox* acute_context_chk_ = nullptr;
    QLabel* formula_label_ = nullptr;
    QLabel* egfr_rel_label_ = nullptr;
    QLabel* egfr_abs_label_ = nullptr;
    QLabel* renal_validity_badge_ = nullptr;
    QLabel* egfr_band_label_ = nullptr;
    QTableWidget* creat_history_table_ = nullptr;
    QTableWidget* prior_injections_table_ = nullptr;
    QVBoxLayout* risk_profile_layout_ = nullptr;
    QWidget* risk_profile_box_ = nullptr;
    QCheckBox* icu_chk_ = nullptr;
    QCheckBox* pregnancy_chk_ = nullptr;
    QCheckBox* seafood_chk_ = nullptr;

    // Comorbidities
    QCheckBox* hta_chk_ = nullptr;
    QCheckBox* diabete_chk_ = nullptr;
    QCheckBox* myelome_chk_ = nullptr;
    QCheckBox* renal_path_chk_ = nullptr;
    QCheckBox* aki_chk_ = nullptr;
    QCheckBox* dehydration_chk_ = nullptr;
    QCheckBox* heart_failure_chk_ = nullptr;
    QCheckBox* overload_chk_ = nullptr;
    QCheckBox* hepatic_chk_ = nullptr;
    QComboBox* dialysis_combo_ = nullptr;

    // Medications & prior injection
    QCheckBox* metformine_chk_ = nullptr;
    QCheckBox* ains_chk_ = nullptr;
    QCheckBox* iec_ara2_chk_ = nullptr;
    QCheckBox* diuretiques_chk_ = nullptr;
    QCheckBox* recent_icm_chk_ = nullptr;
    QDoubleSpinBox* hours_since_icm_spin_ = nullptr;

    // Documented ICM allergy
    QCheckBox* allergy_chk_ = nullptr;
    QWidget* allergy_details_box_ = nullptr;
    QComboBox* culprit_product_combo_ = nullptr;
    QComboBox* grade_combo_ = nullptr;
    QComboBox* reaction_type_combo_ = nullptr;
    QLineEdit* reaction_desc_edit_ = nullptr;
    QListWidget* skin_neg_list_ = nullptr;
    QListWidget* skin_pos_list_ = nullptr;
};

} // namespace ines::ui
