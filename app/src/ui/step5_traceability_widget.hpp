#pragma once

#include <QWidget>

#include <optional>
#include <string>
#include <vector>

#include "core/domain/types.hpp"
#include "patient_digital_twin.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace ines::ui {


/**
 * @brief Step 5 clinical workflow widget: post-injection traceability (R-TRA-01..03),
 *        and PDF / FHIR R4 / CNPV exports.
 */
class Step5TraceabilityWidget : public QWidget {
    Q_OBJECT

public:
    explicit Step5TraceabilityWidget(QWidget* parent = nullptr);

    /**
     * @brief Loads an examination into the traceability form.
     */
    void load_examen(const ines::domain::Examen& examen);

    /**
     * @brief Returns the current Injection record populated from the UI controls (legacy twin fields kept as loaded).
     */
    ines::domain::Injection current_injection() const;

    /** @brief Post-contrast creatinine follow-up as currently entered (R6). */
    ines::domain::SuiviRenal current_suivi() const;

    /** @brief True if the clinician ticked "low-kV advice discussed and accepted" (R7). */
    bool low_kv_accepted() const;

    /** @brief Pending follow-up creatinines across exams ("Suivi" list). */
    void set_pending_followups(const QStringList& lines);

signals:
    /**
     * @brief Emitted when the clinician clicks "Enregistrer Traçabilité".
     */
    void save_traceability_requested();
    void save_followup_requested();
    void low_kv_acceptance_changed(bool accepted);

private slots:
    void on_lot_or_volume_changed();
    void on_incident_toggled(bool checked);
    void on_save_clicked();
    void on_export_pdf();
    void on_export_fhir();
    void on_export_cnpv();

private:
    void setup_ui();
    ines::domain::Examen build_examen_snapshot() const;

    void update_rtra_status();
    void refresh_renal_plan();

    ines::domain::Examen examen_{};
    std::string injection_id_;
    std::string produit_id_;
    ines::domain::Injection legacy_twin_{};  // twin fields of a loaded pre-2026-12 record, re-saved as is

    // Header & validation banner
    QLabel* exam_summary_label_ = nullptr;
    QLabel* renal_plan_label_ = nullptr;
    QCheckBox* low_kv_accept_check_ = nullptr;
    QDoubleSpinBox* suivi_creat_spin_ = nullptr;
    QDoubleSpinBox* suivi_hours_spin_ = nullptr;
    QLabel* suivi_result_label_ = nullptr;
    QPushButton* suivi_save_btn_ = nullptr;
    QListWidget* pending_followups_list_ = nullptr;
    QLabel* rtra_status_label_ = nullptr;

    // Actual administration inputs
    QLineEdit* heure_debut_edit_ = nullptr;
    QLineEdit* numero_lot_edit_ = nullptr;
    QDoubleSpinBox* volume_reel_spin_ = nullptr;
    QDoubleSpinBox* debit_reel_spin_ = nullptr;
    QDoubleSpinBox* relais_saline_reel_spin_ = nullptr;
    QSpinBox* calibre_reel_spin_ = nullptr;
    QDoubleSpinBox* hydratation_spin_ = nullptr;
    QCheckBox* surveillance_30min_check_ = nullptr;
    QCheckBox* incident_survenu_check_ = nullptr;
    QComboBox* grade_ring_messmer_combo_ = nullptr;
    QPlainTextEdit* incidents_desc_edit_ = nullptr;

    // Action buttons
    QPushButton* save_btn_ = nullptr;
    QPushButton* export_pdf_btn_ = nullptr;
    QPushButton* export_fhir_btn_ = nullptr;
    QPushButton* export_cnpv_btn_ = nullptr;
};

} // namespace ines::ui
