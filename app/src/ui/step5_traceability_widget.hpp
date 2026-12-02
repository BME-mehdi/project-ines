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

class TacChartWidget;

/**
 * @brief Step 5 clinical workflow widget: post-injection traceability (R-TRA-01..03),
 *        Patient Digital Twin CT time-attenuation surveillance, and PDF / FHIR R4 / CNPV exports.
 */
class Step5TraceabilityWidget : public QWidget {
    Q_OBJECT

public:
    explicit Step5TraceabilityWidget(QWidget* parent = nullptr);

    /**
     * @brief Loads an examination into the traceability form and initializes the Digital Twin view.
     */
    void load_examen(const ines::domain::Examen& examen);

    /**
     * @brief Returns the current Injection record populated from all UI controls and Twin results.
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
    void on_simulate_nominal();
    void on_simulate_extravasation();
    void on_simulate_obstruction();
    void on_simulate_low_co();
    void on_simulate_timing_mismatch();
    void on_import_csv();
    void on_analyze_twin();
    void on_save_clicked();
    void on_export_pdf();
    void on_export_fhir();
    void on_export_cnpv();

private:
    enum class SimScenario {
        Nominal,
        Extravasation,
        Obstruction,
        LowCardiacOutput,
        TimingMismatch
    };

    void setup_ui();
    ines::ai::PatientTwinInput build_twin_patient_input() const;
    ines::ai::PlannedProtocolInput build_twin_protocol_input() const;
    ines::ai::InjectorTelemetry current_telemetry() const;
    ines::domain::Examen build_examen_snapshot() const;

    void refresh_expected_curve();
    void run_simulation(SimScenario scenario);
    void update_twin_banner(const std::optional<ines::ai::TwinSurveillanceReport>& report);
    void update_rtra_status();
    void refresh_renal_plan();

    ines::domain::Examen examen_{};
    std::string injection_id_;
    std::string produit_id_;
    std::vector<ines::ai::TacSample> tac_samples_;
    std::optional<ines::ai::TwinExpectedProfile> expected_profile_;
    std::optional<ines::ai::TwinSurveillanceReport> twin_report_;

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

    // Digital Twin telemetry & controls
    QDoubleSpinBox* achieved_flow_spin_ = nullptr;
    QDoubleSpinBox* peak_pressure_spin_ = nullptr;
    QCheckBox* pressure_limit_check_ = nullptr;
    QLabel* samples_count_label_ = nullptr;
    TacChartWidget* tac_chart_ = nullptr;
    QFrame* diagnostic_banner_ = nullptr;
    QLabel* diagnostic_title_label_ = nullptr;
    QLabel* diagnostic_metrics_label_ = nullptr;
    QLabel* diagnostic_actions_label_ = nullptr;

    // Action buttons
    QPushButton* save_btn_ = nullptr;
    QPushButton* export_pdf_btn_ = nullptr;
    QPushButton* export_fhir_btn_ = nullptr;
    QPushButton* export_cnpv_btn_ = nullptr;
};

} // namespace ines::ui
