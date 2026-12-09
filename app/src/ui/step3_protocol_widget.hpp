#pragma once

#include <QWidget>

#include <optional>
#include <vector>

#include "core/domain/types.hpp"
#include "core/workflow/alert_targets.hpp"
#include "core/workflow/propositions.hpp"

#include <map>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QPushButton;

namespace ines::ui {

/**
 * @brief Step 3 widget for configuring cerebral CT injection protocols and Fiche 21 criteria.
 *
 * Supports canonical presets (CTP, TSA_CTA, CTA_ART, CTA_VEN, BRAIN_CT, BRAIN_DEATH),
 * intravenous route only (CT),
 * Brain-Death SFNR Fiche 21 hemodynamic parameters, and live clinical summary calculations.
 */
class Step3ProtocolWidget : public QWidget {
    Q_OBJECT

public:
    explicit Step3ProtocolWidget(QWidget* parent = nullptr);

    /** @brief Replaces the list of available protocol presets shown in the preset selector. */
    void set_available_protocols(const std::vector<ines::domain::Protocole>& protocols);

    /**
     * @brief Loads an examination protocol along with patient and contrast product context.
     * @param proto Protocol parameters to display in the form.
     * @param patient Patient context used for weight-based dosing and hydration estimates.
     * @param product Selected contrast product used for live iodine load calculation.
     */
    void load_examen_protocol(const ines::domain::Protocole& proto,
                              const ines::domain::Patient& patient,
                              const std::optional<ines::domain::ProduitContraste>& product);

    /** @brief Returns the protocol configuration currently edited in the UI. */
    ines::domain::Protocole current_protocol() const;

    /** @brief Enables or disables all editable controls in the widget. */
    void set_read_only(bool ro);
    void apply_fix(const ines::workflow::Proposition& f);

    /// Outlines the fields step-4 alerts point at (red = Bloquante, yellow = Avertissement to maintain) and
    /// lists every point to check, including those on steps 1-2, in a banner. Empty map clears everything.
    void set_alert_highlights(const std::map<ines::workflow::Cible, ines::workflow::Surlignage>& h,
                              const std::vector<std::pair<int, ines::workflow::Surlignage>>& points,
                              const std::vector<ines::workflow::Proposition>& fixes = {});

signals:
    /** @brief Emitted whenever the user modifies any protocol parameter. */
    void protocol_changed();
    void go_to_step_requested(int step_index);

private slots:
    void on_preset_changed(int index);
    void on_parameter_modified();

private:
    void setup_ui();
    void populate_preset_combo(ines::domain::TypeExamen selected_type);
    void apply_protocol_to_controls(const ines::domain::Protocole& proto);
    ines::domain::Protocole find_preset(ines::domain::TypeExamen type) const;
    void update_brain_death_visibility();
    void update_duration_helpers_visibility();
    void update_preset_reference_banner();
    void update_summary_banner();

    std::vector<ines::domain::Protocole> available_protocols_;
    ines::domain::Protocole current_proto_;
    ines::domain::Patient patient_;
    std::optional<ines::domain::ProduitContraste> product_;
    bool read_only_ = false;
    bool updating_ui_ = false;

    QComboBox* preset_combo_ = nullptr;
    QLabel* reference_label_ = nullptr;
    QLabel* alert_banner_ = nullptr;
    QWidget* fix_bar_ = nullptr;


    QDoubleSpinBox* volume_spin_ = nullptr;
    QDoubleSpinBox* debit_spin_ = nullptr;
    QDoubleSpinBox* relais_saline_spin_ = nullptr;
    QComboBox* calibre_combo_ = nullptr;
    QDoubleSpinBox* duree_acq_spin_ = nullptr;
    QWidget* ctp_duration_helper_widget_ = nullptr;
    QPushButton* ctp_40s_btn_ = nullptr;
    QPushButton* ctp_65s_btn_ = nullptr;

    QGroupBox* brain_death_group_ = nullptr;
    QCheckBox* pam_enabled_cb_ = nullptr;
    QDoubleSpinBox* pam_spin_ = nullptr;
    QCheckBox* diurese_enabled_cb_ = nullptr;
    QDoubleSpinBox* diurese_spin_ = nullptr;
    QCheckBox* pvc_enabled_cb_ = nullptr;
    QDoubleSpinBox* pvc_spin_ = nullptr;
    QCheckBox* delai_me_enabled_cb_ = nullptr;
    QDoubleSpinBox* delai_me_spin_ = nullptr;
    QCheckBox* injecteur_auto_cb_ = nullptr;

    QLabel* iodine_summary_label_ = nullptr;
    QLabel* duration_summary_label_ = nullptr;
    QLabel* hydration_summary_label_ = nullptr;
};

} // namespace ines::ui
