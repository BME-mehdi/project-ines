#pragma once

#include <QDialog>

#include <vector>

#include "core/domain/types.hpp"
#include "core/rules/rules_engine.hpp"
#include "core/storage/database.hpp"

class QCheckBox;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;

namespace ines::ui {

/**
 * @brief Administration, clinical rules/protocols catalog, and SHA-256 audit log dialog.
 *
 * Provides 4 tabs:
 *  1. Utilisateurs (view and create/update accounts for ADMIN actors)
 *  2. Produits & Lots PCT (view and add/update contrast agents & lots for ADMIN actors)
 *  3. Règles (35) & Protocoles (read-only clinical rules & cerebral CT presets catalog)
 *  4. Journal d'Audit SHA-256 (chronological tamper-evident log + live chain verification)
 */
class AdminPanelWidget : public QDialog {
    Q_OBJECT

public:
    /** @brief Constructs the administration and audit dialog. */
    explicit AdminPanelWidget(ines::storage::Database& db,
                              const ines::rules::RulesEngine& engine,
                              const std::vector<ines::domain::Protocole>& protocols,
                              const ines::domain::Utilisateur& actor,
                              QWidget* parent = nullptr);

private slots:
    void on_user_row_selected();
    void on_save_user_clicked();
    void on_clear_user_form_clicked();

    void on_product_row_selected();
    void on_save_product_clicked();
    void on_clear_product_form_clicked();

    void on_refresh_audit_clicked();

private:
    void setup_ui();
    QWidget* build_users_tab();
    QWidget* build_products_tab();
    QWidget* build_rules_protocols_tab();
    QWidget* build_audit_tab();

    void refresh_users_table();
    void refresh_products_table();
    void populate_rules_and_protocols();
    void refresh_audit_table();

    ines::storage::Database& db_;
    const ines::rules::RulesEngine& engine_;
    std::vector<ines::domain::Protocole> protocols_;
    ines::domain::Utilisateur actor_;
    bool is_admin_ = false;

    std::vector<ines::domain::Utilisateur> cached_users_;
    std::vector<ines::domain::ProduitContraste> cached_products_;

    QTabWidget* tabs_ = nullptr;

    // Tab 1: Users
    QTableWidget* users_table_ = nullptr;
    QLineEdit* user_id_edit_ = nullptr;
    QLineEdit* user_nom_edit_ = nullptr;
    QLineEdit* user_login_edit_ = nullptr;
    QLineEdit* user_password_edit_ = nullptr;
    QComboBox* user_role_combo_ = nullptr;
    QCheckBox* user_active_check_ = nullptr;
    QPushButton* save_user_btn_ = nullptr;
    QPushButton* clear_user_btn_ = nullptr;

    // Tab 2: Products & PCT lots
    QTableWidget* products_table_ = nullptr;
    QLineEdit* prod_id_edit_ = nullptr;
    QLineEdit* prod_nom_edit_ = nullptr;
    QLineEdit* prod_molecule_edit_ = nullptr;
    QComboBox* prod_epitope_combo_ = nullptr;
    QDoubleSpinBox* prod_conc_spin_ = nullptr;
    QDoubleSpinBox* prod_osmo_spin_ = nullptr;
    QComboBox* prod_osmo_class_combo_ = nullptr;
    QSpinBox* prod_volume_spin_ = nullptr;
    QLineEdit* prod_pct_edit_ = nullptr;
    QCheckBox* prod_stock_tn_check_ = nullptr;
    QLineEdit* lot_numero_edit_ = nullptr;
    QDateEdit* lot_expiry_edit_ = nullptr;
    QCheckBox* lot_stock_check_ = nullptr;
    QPushButton* save_prod_btn_ = nullptr;
    QPushButton* clear_prod_btn_ = nullptr;

    // Tab 3: Rules & Protocols
    QLabel* rules_count_label_ = nullptr;
    QTableWidget* rules_table_ = nullptr;
    QTableWidget* protocols_table_ = nullptr;

    // Tab 4: Audit SHA-256
    QLabel* audit_integrity_badge_ = nullptr;
    QTableWidget* audit_table_ = nullptr;
    QPushButton* refresh_audit_btn_ = nullptr;
};

} // namespace ines::ui
