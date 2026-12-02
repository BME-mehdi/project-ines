#pragma once

#include <QWidget>

#include <optional>
#include <string>
#include <vector>

#include "allergy_recommender.hpp"
#include "core/domain/types.hpp"

class QCheckBox;
class QFrame;
class QLabel;
class QPushButton;
class QTableWidget;
class QVBoxLayout;

namespace ines::ui {

/**
 * @brief Step 2 contrast product selector with PCT Tunisia stock table,
 *        concentration/osmolality filtering, and the ML Allergy Recommender assistant.
 */
class Step2ProductWidget : public QWidget {
    Q_OBJECT

public:
    /**
     * @brief Constructs the Step 2 product selection widget.
     */
    explicit Step2ProductWidget(QWidget* parent = nullptr);

    /**
     * @brief Loads the contrast product catalog displayed in the PCT table and ML recommender.
     */
    void set_products(const std::vector<ines::domain::ProduitContraste>& products);

    /**
     * @brief Updates clinical context (patient allergy profile, exam type, vital emergency)
     *        and refreshes the AI allergy recommendations panel.
     */
    void set_context(const ines::domain::Patient& patient,
                     ines::domain::TypeExamen exam_type,
                     bool vital_emergency);

    /**
     * @brief Programmatically selects the product matching @p product_id without emitting product_selected().
     */
    void select_product_id(const std::string& product_id);

    /**
     * @brief Returns the currently selected contrast product, if any.
     */
    std::optional<ines::domain::ProduitContraste> selected_product() const;

    /**
     * @brief Switches the product selector and AI action buttons between editable and read-only modes.
     */
    void set_read_only(bool ro);

signals:
    /**
     * @brief Emitted when the user selects a contrast product from the table or AI panel.
     */
    void product_selected(const std::string& product_id);

    /**
     * @brief Emitted when the user selects the non-iodinated MRI alternative in the AI panel.
     */
    void request_switch_to_mri();

private:
    void setup_ui();
    void rebuild_table();
    void apply_filter();
    void sync_table_selection();
    void update_selected_summary();
    void refresh_ai_panel();
    void clear_ai_cards();
    std::vector<ines::ai::ContrastProduct> build_ai_catalog() const;

    std::vector<ines::domain::ProduitContraste> products_;
    std::string selected_product_id_;
    ines::domain::Patient patient_;
    ines::domain::TypeExamen exam_type_ = ines::domain::TypeExamen::CTP;
    bool vital_emergency_ = false;
    bool read_only_ = false;

    QCheckBox* filter_chk_ = nullptr;
    QLabel* selected_summary_label_ = nullptr;
    QTableWidget* table_ = nullptr;

    QFrame* ai_panel_ = nullptr;
    QLabel* ai_context_label_ = nullptr;
    QLabel* ai_status_label_ = nullptr;
    QVBoxLayout* ai_cards_layout_ = nullptr;
    std::vector<QPushButton*> ai_select_buttons_;
};

} // namespace ines::ui
