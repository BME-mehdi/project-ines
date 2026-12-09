#pragma once

#include <QMainWindow>

#include <array>
#include <string>
#include <vector>

#include "core/domain/types.hpp"
#include "core/rules/rules_engine.hpp"
#include "core/storage/database.hpp"

class QComboBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QListWidget;
class QFrame;

namespace ines::ui {

class Step1PatientWidget;
class Step2ProductWidget;
class Step3ProtocolWidget;
class Step4VerificationWidget;
class Step5TraceabilityWidget;

/**
 * @brief Main 5-step clinical workflow window for INES Contrast CDSS.
 *
 * Orchestrates patient selection, RBAC enforcement (MEDECIN / TECHNICIEN / ADMIN),
 * live 35-rule CDSS re-evaluation, electronic SHA-256 validation, post-injection
 * traceability (R-TRA-01..03), CDS Hooks / FHIR R4 export, and AdminPanelWidget access.
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    /**
     * @brief Headless capture (--capture): loads a prepared exam and saves one PNG per step,
     * an acknowledged-override view and a "Pourquoi ?" dialog to @p outdir. Synthetic data only.
     */
    bool capture_screens(const ines::domain::Examen& examen, const QString& outdir, const QString& prefix);

    /** @brief Constructs the clinical workflow window for an authenticated user. */
    explicit MainWindow(ines::storage::Database& db,
                        const ines::domain::Utilisateur& user,
                        const std::string& data_dir,
                        QWidget* parent = nullptr);

    /** @brief Returns true if the window closed due to user logout (triggers re-login). */
    bool is_logout_requested() const noexcept { return logout_requested_; }

signals:
    /** @brief Emitted when the operator clicks Déconnexion. */
    void logout_requested();

private slots:
    void on_patient_combo_changed(int index);
    void on_new_exam_clicked();
    void on_step_selected(int step_index);
    void on_prev_step_clicked();
    void on_next_step_clicked();

    void on_patient_changed();
    void on_product_selected(const std::string& product_id);
    void on_request_switch_to_mri();
    void on_protocol_changed();
    void on_evaluations_updated();
    void on_back_to_protocol_requested();
    void on_validate_and_sign_requested();
    void on_save_traceability_requested();
    void on_save_followup_requested();
    void on_low_kv_acceptance_changed(bool accepted);

    void on_export_cds_hooks_clicked();
    void on_export_fhir_r4_clicked();
    void on_open_admin_clicked();
    void on_logout_clicked();

private:
    void setup_ui();
    void setup_home_page();
    void show_home();
    void show_workflow();
    void open_examen(const std::string& examen_id);
    void start_new_request();
    int natural_step() const;
    void refresh_decision_panel();
    void reload_patient_combo(const std::string& select_patient_id = "");
    void load_patient_or_new(const std::string& patient_id);
    void start_fresh_exam_for_patient(const ines::domain::Patient& patient);
    void load_examen_into_ui();
    void sync_from_inputs();
    void persist_current_patient_if_editable();
    void reevaluate_rules();
    void apply_rbac_and_status();
    void refresh_pending_followups();
    void update_stepper_styles(int active_step);
    std::string today_iso_date() const;
    std::string now_iso_utc() const;

    ines::storage::Database& db_;
    ines::domain::Utilisateur user_;
    std::string data_dir_;

    ines::rules::RulesEngine rules_engine_;
    std::vector<ines::domain::Protocole> protocols_;
    std::vector<ines::domain::ProduitContraste> products_;
    std::vector<ines::domain::Patient> patients_;
    ines::domain::Examen examen_;

    bool syncing_ui_ = false;
    bool logout_requested_ = false;
    int current_step_ = 0;
    bool verification_seen_ = false;  // highlights appear once step 4 has been opened for this exam

    // Top bar
    QLabel* user_badge_ = nullptr;
    QPushButton* home_btn_ = nullptr;
    QLabel* patient_label_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QWidget* home_page_ = nullptr;
    QWidget* workflow_page_ = nullptr;
    QLabel* home_title_ = nullptr;
    QLabel* home_empty_ = nullptr;
    QTableWidget* home_table_ = nullptr;
    QFrame* decision_panel_ = nullptr;
    QLabel* decision_verdict_ = nullptr;
    QListWidget* decision_list_ = nullptr;
    QPushButton* home_open_btn_ = nullptr;
    QPushButton* home_primary_btn_ = nullptr;
    QComboBox* patient_combo_ = nullptr;
    QPushButton* new_exam_btn_ = nullptr;
    QLabel* status_badge_ = nullptr;
    QPushButton* export_cds_btn_ = nullptr;
    QPushButton* export_fhir_btn_ = nullptr;
    QPushButton* admin_btn_ = nullptr;
    QPushButton* logout_btn_ = nullptr;

    // Stepper & stack
    std::array<QPushButton*, 5> step_buttons_{};
    QStackedWidget* stack_ = nullptr;
    QPushButton* prev_btn_ = nullptr;
    QPushButton* next_btn_ = nullptr;

    Step1PatientWidget* step1_ = nullptr;
    Step2ProductWidget* step2_ = nullptr;
    Step3ProtocolWidget* step3_ = nullptr;
    Step4VerificationWidget* step4_ = nullptr;
    Step5TraceabilityWidget* step5_ = nullptr;
};

} // namespace ines::ui
