#include "ui/admin_panel_widget.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUuid>
#include <QVBoxLayout>

namespace ines::ui {

namespace {

QString qstr(const std::string& s) {
    return QString::fromStdString(s);
}

QString overridable_to_qstr(ines::domain::OverridablePolicy policy) {
    switch (policy) {
        case ines::domain::OverridablePolicy::NO:
            return QStringLiteral("Non");
        case ines::domain::OverridablePolicy::ACKNOWLEDGE:
            return QStringLiteral("Acquittement");
        case ines::domain::OverridablePolicy::VITAL_EMERGENCY_ONLY:
            return QStringLiteral("Urgence vitale uniquement");
        case ines::domain::OverridablePolicy::NA:
            return QStringLiteral("N/A");
    }
    return QStringLiteral("N/A");
}

QString shorten_hash(const std::string& hex) {
    if (hex.size() <= 16) {
        return qstr(hex);
    }
    return qstr(hex.substr(0, 12) + "..." + hex.substr(hex.size() - 6));
}

QTableWidgetItem* make_ro_item(const QString& text) {
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

void configure_readonly_table(QTableWidget* table) {
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->setVisible(false);
}

} // namespace

AdminPanelWidget::AdminPanelWidget(ines::storage::Database& db,
                                   const ines::rules::RulesEngine& engine,
                                   const std::vector<ines::domain::Protocole>& protocols,
                                   const ines::domain::Utilisateur& actor,
                                   QWidget* parent)
    : QDialog(parent),
      db_(db),
      engine_(engine),
      protocols_(protocols),
      actor_(actor),
      is_admin_(actor.role == ines::domain::Role::ADMIN && actor.actif) {
    setWindowTitle(QStringLiteral("INES — Administration, Règles CDSS & Journal d'Audit SHA-256"));
    resize(1120, 740);
    setup_ui();
    refresh_users_table();
    refresh_products_table();
    populate_rules_and_protocols();
    refresh_audit_table();
}

void AdminPanelWidget::setup_ui() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    auto* header_row = new QHBoxLayout();
    auto* title_lbl = new QLabel(
        QStringLiteral("Administration Système & Audit Cryptographique"), this);
    title_lbl->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700; color: #0F2942;"));
    header_row->addWidget(title_lbl);
    header_row->addStretch();

    auto* actor_lbl = new QLabel(
        QStringLiteral("Opérateur : %1 (%2)%3")
            .arg(qstr(actor_.nom),
                 qstr(ines::domain::libelle(actor_.role)),
                 is_admin_ ? QString() : QStringLiteral(" — Lecture seule")),
        this);
    actor_lbl->setStyleSheet(
        is_admin_
            ? QStringLiteral("background: #E0F2FE; color: #0369A1; padding: 4px 10px; border-radius: 10px; font-weight: 600;")
            : QStringLiteral("background: #FEF3C7; color: #92400E; padding: 4px 10px; border-radius: 10px; font-weight: 600;"));
    header_row->addWidget(actor_lbl);
    root->addLayout(header_row);

    tabs_ = new QTabWidget(this);
    tabs_->addTab(build_users_tab(), QStringLiteral("Utilisateurs"));
    tabs_->addTab(build_products_tab(), QStringLiteral("Produits && Lots PCT"));
    tabs_->addTab(build_rules_protocols_tab(), QStringLiteral("Règles (44) && Protocoles"));
    tabs_->addTab(build_audit_tab(), QStringLiteral("Journal d'Audit SHA-256"));
    root->addWidget(tabs_, 1);

    auto* footer = new QHBoxLayout();
    footer->addStretch();
    auto* close_btn = new QPushButton(QStringLiteral("Fermer"), this);
    close_btn->setMinimumWidth(110);
    connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(close_btn);
    root->addLayout(footer);
}

QWidget* AdminPanelWidget::build_users_tab() {
    auto* page = new QWidget(this);
    auto* layout = new QHBoxLayout(page);
    layout->setSpacing(12);

    users_table_ = new QTableWidget(page);
    users_table_->setColumnCount(5);
    users_table_->setHorizontalHeaderLabels(
        {QStringLiteral("ID"), QStringLiteral("Nom complet"),
         QStringLiteral("Login"), QStringLiteral("Rôle"), QStringLiteral("Statut")});
    configure_readonly_table(users_table_);
    users_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    connect(users_table_, &QTableWidget::itemSelectionChanged,
            this, &AdminPanelWidget::on_user_row_selected);
    layout->addWidget(users_table_, 3);

    auto* form_group = new QGroupBox(QStringLiteral("Créer / Modifier un compte"), page);
    auto* form_vbox = new QVBoxLayout(form_group);
    auto* form = new QFormLayout();

    user_id_edit_ = new QLineEdit(form_group);
    user_id_edit_->setPlaceholderText(QStringLiteral("Auto si vide (ex. USR_004)"));
    user_nom_edit_ = new QLineEdit(form_group);
    user_nom_edit_->setPlaceholderText(QStringLiteral("Dr. ..."));
    user_login_edit_ = new QLineEdit(form_group);
    user_login_edit_->setPlaceholderText(QStringLiteral("identifiant"));
    user_password_edit_ = new QLineEdit(form_group);
    user_password_edit_->setEchoMode(QLineEdit::Password);
    user_password_edit_->setPlaceholderText(QStringLiteral("Obligatoire si nouveau compte"));

    user_role_combo_ = new QComboBox(form_group);
    user_role_combo_->addItem(QStringLiteral("MEDECIN"),
                              static_cast<int>(ines::domain::Role::MEDECIN));
    user_role_combo_->addItem(QStringLiteral("TECHNICIEN"),
                              static_cast<int>(ines::domain::Role::TECHNICIEN));
    user_role_combo_->addItem(QStringLiteral("ADMIN"),
                              static_cast<int>(ines::domain::Role::ADMIN));

    user_active_check_ = new QCheckBox(QStringLiteral("Compte actif"), form_group);
    user_active_check_->setChecked(true);

    form->addRow(QStringLiteral("ID utilisateur :"), user_id_edit_);
    form->addRow(QStringLiteral("Nom complet :"), user_nom_edit_);
    form->addRow(QStringLiteral("Login :"), user_login_edit_);
    form->addRow(QStringLiteral("Mot de passe :"), user_password_edit_);
    form->addRow(QStringLiteral("Rôle RBAC :"), user_role_combo_);
    form->addRow(QStringLiteral("État :"), user_active_check_);
    form_vbox->addLayout(form);

    auto* btn_row = new QHBoxLayout();
    save_user_btn_ = new QPushButton(QStringLiteral("Enregistrer utilisateur"), form_group);
    save_user_btn_->setStyleSheet(QStringLiteral("background: #0284C7; color: white; font-weight: 600; padding: 6px 12px;"));
    clear_user_btn_ = new QPushButton(QStringLiteral("Nouveau"), form_group);
    connect(save_user_btn_, &QPushButton::clicked, this, &AdminPanelWidget::on_save_user_clicked);
    connect(clear_user_btn_, &QPushButton::clicked, this, &AdminPanelWidget::on_clear_user_form_clicked);
    btn_row->addWidget(clear_user_btn_);
    btn_row->addWidget(save_user_btn_);
    form_vbox->addLayout(btn_row);
    form_vbox->addStretch();

    if (!is_admin_) {
        user_id_edit_->setEnabled(false);
        user_nom_edit_->setEnabled(false);
        user_login_edit_->setEnabled(false);
        user_password_edit_->setEnabled(false);
        user_role_combo_->setEnabled(false);
        user_active_check_->setEnabled(false);
        save_user_btn_->setEnabled(false);
        clear_user_btn_->setEnabled(false);
    }

    layout->addWidget(form_group, 2);
    return page;
}

QWidget* AdminPanelWidget::build_products_tab() {
    auto* page = new QWidget(this);
    auto* layout = new QHBoxLayout(page);
    layout->setSpacing(12);

    products_table_ = new QTableWidget(page);
    products_table_->setColumnCount(10);
    products_table_->setHorizontalHeaderLabels(
        {QStringLiteral("ID"), QStringLiteral("Nom"), QStringLiteral("Molécule"),
         QStringLiteral("Épitope"), QStringLiteral("mg I/mL"), QStringLiteral("mOsm/kg"),
         QStringLiteral("Code PCT"), QStringLiteral("Stock TN"),
         QStringLiteral("N° Lot"), QStringLiteral("Péremption")});
    configure_readonly_table(products_table_);
    products_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    products_table_->horizontalHeader()->setStretchLastSection(true);
    connect(products_table_, &QTableWidget::itemSelectionChanged,
            this, &AdminPanelWidget::on_product_row_selected);
    layout->addWidget(products_table_, 3);

    auto* form_group = new QGroupBox(QStringLiteral("Ajouter / Mettre à jour un produit && lot PCT"), page);
    auto* form_vbox = new QVBoxLayout(form_group);
    auto* form = new QFormLayout();

    prod_id_edit_ = new QLineEdit(form_group);
    prod_id_edit_->setPlaceholderText(QStringLiteral("ex. IOPAMIDOL_370"));
    prod_nom_edit_ = new QLineEdit(form_group);
    prod_nom_edit_->setPlaceholderText(QStringLiteral("Nom commercial"));
    prod_molecule_edit_ = new QLineEdit(form_group);
    prod_molecule_edit_->setPlaceholderText(QStringLiteral("ex. iopamidol"));

    prod_epitope_combo_ = new QComboBox(form_group);
    prod_epitope_combo_->addItems({QStringLiteral("GROUP_A"), QStringLiteral("GROUP_B")});

    prod_conc_spin_ = new QDoubleSpinBox(form_group);
    prod_conc_spin_->setRange(100.0, 450.0);
    prod_conc_spin_->setValue(350.0);
    prod_conc_spin_->setSuffix(QStringLiteral(" mg I/mL"));

    prod_osmo_spin_ = new QDoubleSpinBox(form_group);
    prod_osmo_spin_->setRange(200.0, 2200.0);
    prod_osmo_spin_->setValue(780.0);
    prod_osmo_spin_->setSuffix(QStringLiteral(" mOsm/kg"));

    prod_osmo_class_combo_ = new QComboBox(form_group);
    prod_osmo_class_combo_->addItems({QStringLiteral("LOW"), QStringLiteral("ISO"), QStringLiteral("HIGH")});

    prod_volume_spin_ = new QSpinBox(form_group);
    prod_volume_spin_->setRange(10, 500);
    prod_volume_spin_->setValue(50);
    prod_volume_spin_->setSuffix(QStringLiteral(" mL"));

    prod_pct_edit_ = new QLineEdit(form_group);
    prod_pct_edit_->setPlaceholderText(QStringLiteral("Code Pharmacie Centrale de Tunisie"));

    prod_stock_tn_check_ = new QCheckBox(QStringLiteral("Disponible en stock Tunisie"), form_group);
    prod_stock_tn_check_->setChecked(true);

    lot_numero_edit_ = new QLineEdit(form_group);
    lot_numero_edit_->setPlaceholderText(QStringLiteral("ex. TN-2026-001"));

    lot_expiry_edit_ = new QDateEdit(QDate::currentDate().addYears(1), form_group);
    lot_expiry_edit_->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    lot_expiry_edit_->setCalendarPopup(true);

    lot_stock_check_ = new QCheckBox(QStringLiteral("Lot en stock"), form_group);
    lot_stock_check_->setChecked(true);

    form->addRow(QStringLiteral("ID produit :"), prod_id_edit_);
    form->addRow(QStringLiteral("Nom :"), prod_nom_edit_);
    form->addRow(QStringLiteral("Molécule (DCI) :"), prod_molecule_edit_);
    form->addRow(QStringLiteral("Groupe épitope :"), prod_epitope_combo_);
    form->addRow(QStringLiteral("Concentration :"), prod_conc_spin_);
    form->addRow(QStringLiteral("Osmolalité :"), prod_osmo_spin_);
    form->addRow(QStringLiteral("Classe osmolalité :"), prod_osmo_class_combo_);
    form->addRow(QStringLiteral("Volume flacon :"), prod_volume_spin_);
    form->addRow(QStringLiteral("Code PCT :"), prod_pct_edit_);
    form->addRow(QStringLiteral("Catalogue TN :"), prod_stock_tn_check_);
    form->addRow(QStringLiteral("Numéro de lot :"), lot_numero_edit_);
    form->addRow(QStringLiteral("Date péremption :"), lot_expiry_edit_);
    form->addRow(QStringLiteral("État du lot :"), lot_stock_check_);
    form_vbox->addLayout(form);

    auto* btn_row = new QHBoxLayout();
    save_prod_btn_ = new QPushButton(QStringLiteral("Enregistrer produit && lot"), form_group);
    save_prod_btn_->setStyleSheet(QStringLiteral("background: #0284C7; color: white; font-weight: 600; padding: 6px 12px;"));
    clear_prod_btn_ = new QPushButton(QStringLiteral("Nouveau"), form_group);
    connect(save_prod_btn_, &QPushButton::clicked, this, &AdminPanelWidget::on_save_product_clicked);
    connect(clear_prod_btn_, &QPushButton::clicked, this, &AdminPanelWidget::on_clear_product_form_clicked);
    btn_row->addWidget(clear_prod_btn_);
    btn_row->addWidget(save_prod_btn_);
    form_vbox->addLayout(btn_row);
    form_vbox->addStretch();

    if (!is_admin_) {
        prod_id_edit_->setEnabled(false);
        prod_nom_edit_->setEnabled(false);
        prod_molecule_edit_->setEnabled(false);
        prod_epitope_combo_->setEnabled(false);
        prod_conc_spin_->setEnabled(false);
        prod_osmo_spin_->setEnabled(false);
        prod_osmo_class_combo_->setEnabled(false);
        prod_volume_spin_->setEnabled(false);
        prod_pct_edit_->setEnabled(false);
        prod_stock_tn_check_->setEnabled(false);
        lot_numero_edit_->setEnabled(false);
        lot_expiry_edit_->setEnabled(false);
        lot_stock_check_->setEnabled(false);
        save_prod_btn_->setEnabled(false);
        clear_prod_btn_->setEnabled(false);
    }

    layout->addWidget(form_group, 2);
    return page;
}

QWidget* AdminPanelWidget::build_rules_protocols_tab() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);

    auto* splitter = new QSplitter(Qt::Vertical, page);

    auto* rules_box = new QGroupBox(QStringLiteral("Moteur de Règles Cliniques CDSS"), splitter);
    auto* rules_vbox = new QVBoxLayout(rules_box);
    rules_count_label_ = new QLabel(rules_box);
    rules_count_label_->setStyleSheet(QStringLiteral("font-weight: 600; color: #0F2942;"));
    rules_vbox->addWidget(rules_count_label_);

    rules_table_ = new QTableWidget(rules_box);
    rules_table_->setColumnCount(6);
    rules_table_->setHorizontalHeaderLabels(
        {QStringLiteral("Code"), QStringLiteral("Domaine"), QStringLiteral("Niveau"),
         QStringLiteral("Dérogation"), QStringLiteral("Source"), QStringLiteral("Message clinique (FR)")});
    configure_readonly_table(rules_table_);
    rules_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    rules_table_->horizontalHeader()->setStretchLastSection(true);
    rules_vbox->addWidget(rules_table_);

    auto* prot_box = new QGroupBox(QStringLiteral("Protocoles Cérébraux Canoniques"), splitter);
    auto* prot_vbox = new QVBoxLayout(prot_box);
    protocols_table_ = new QTableWidget(prot_box);
    protocols_table_->setColumnCount(9);
    protocols_table_->setHorizontalHeaderLabels(
        {QStringLiteral("ID"), QStringLiteral("Type"), QStringLiteral("Nom"),
         QStringLiteral("Voie"), QStringLiteral("Volume (mL)"), QStringLiteral("Débit (mL/s)"),
         QStringLiteral("Conc. min"), QStringLiteral("Calibre / Salin"), QStringLiteral("Référence")});
    configure_readonly_table(protocols_table_);
    protocols_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    protocols_table_->horizontalHeader()->setStretchLastSection(true);
    prot_vbox->addWidget(protocols_table_);

    splitter->addWidget(rules_box);
    splitter->addWidget(prot_box);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    layout->addWidget(splitter);
    return page;
}

QWidget* AdminPanelWidget::build_audit_tab() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(10);

    auto* top_bar = new QHBoxLayout();
    audit_integrity_badge_ = new QLabel(page);
    audit_integrity_badge_->setMinimumHeight(32);
    top_bar->addWidget(audit_integrity_badge_, 1);

    refresh_audit_btn_ = new QPushButton(QStringLiteral("Rafraîchir && Vérifier chaîne SHA-256"), page);
    connect(refresh_audit_btn_, &QPushButton::clicked,
            this, &AdminPanelWidget::on_refresh_audit_clicked);
    top_bar->addWidget(refresh_audit_btn_);
    layout->addLayout(top_bar);

    audit_table_ = new QTableWidget(page);
    audit_table_->setColumnCount(9);
    audit_table_->setHorizontalHeaderLabels(
        {QStringLiteral("Seq"), QStringLiteral("Horodatage UTC"), QStringLiteral("Utilisateur"),
         QStringLiteral("Action"), QStringLiteral("Objet"), QStringLiteral("ID Objet"),
         QStringLiteral("Détails"), QStringLiteral("Prev Hash"), QStringLiteral("Entry Hash")});
    configure_readonly_table(audit_table_);
    audit_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    audit_table_->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(audit_table_, 1);

    return page;
}

void AdminPanelWidget::refresh_users_table() {
    cached_users_ = db_.list_users();
    users_table_->setRowCount(static_cast<int>(cached_users_.size()));

    for (int i = 0; i < static_cast<int>(cached_users_.size()); ++i) {
        const auto& u = cached_users_[static_cast<std::size_t>(i)];
        users_table_->setItem(i, 0, make_ro_item(qstr(u.id)));
        users_table_->setItem(i, 1, make_ro_item(qstr(u.nom)));
        users_table_->setItem(i, 2, make_ro_item(qstr(u.login)));
        users_table_->setItem(i, 3, make_ro_item(qstr(ines::domain::libelle(u.role))));
        users_table_->setItem(i, 4, make_ro_item(u.actif ? QStringLiteral("Actif") : QStringLiteral("Inactif")));
    }
}

void AdminPanelWidget::on_user_row_selected() {
    const auto ranges = users_table_->selectedRanges();
    if (ranges.isEmpty()) {
        return;
    }
    const int row = ranges.first().topRow();
    if (row < 0 || row >= static_cast<int>(cached_users_.size())) {
        return;
    }
    const auto& u = cached_users_[static_cast<std::size_t>(row)];
    user_id_edit_->setText(qstr(u.id));
    user_nom_edit_->setText(qstr(u.nom));
    user_login_edit_->setText(qstr(u.login));
    user_password_edit_->clear();
    user_password_edit_->setPlaceholderText(QStringLiteral("Laisser vide pour conserver l'actuel"));
    const int role_idx = user_role_combo_->findData(static_cast<int>(u.role));
    if (role_idx >= 0) {
        user_role_combo_->setCurrentIndex(role_idx);
    }
    user_active_check_->setChecked(u.actif);
}

void AdminPanelWidget::on_clear_user_form_clicked() {
    users_table_->clearSelection();
    user_id_edit_->clear();
    user_nom_edit_->clear();
    user_login_edit_->clear();
    user_password_edit_->clear();
    user_password_edit_->setPlaceholderText(QStringLiteral("Obligatoire si nouveau compte"));
    user_role_combo_->setCurrentIndex(0);
    user_active_check_->setChecked(true);
}

void AdminPanelWidget::on_save_user_clicked() {
    if (!is_admin_) {
        QMessageBox::warning(this, QStringLiteral("Accès refusé"),
                             QStringLiteral("Seul un administrateur peut modifier les comptes utilisateurs."));
        return;
    }

    const QString nom = user_nom_edit_->text().trimmed();
    const QString login = user_login_edit_->text().trimmed();
    if (nom.isEmpty() || login.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Champs requis"),
                             QStringLiteral("Le nom complet et le login sont obligatoires."));
        return;
    }

    QString uid = user_id_edit_->text().trimmed();
    const bool is_new = uid.isEmpty();
    if (is_new) {
        uid = QStringLiteral("USR_") +
              QUuid::createUuid().toString(QUuid::WithoutBraces).left(8).toUpper();
    }

    const QString raw_pwd = user_password_edit_->text();
    bool exists = false;
    for (const auto& existing : cached_users_) {
        if (existing.id == uid.toStdString()) {
            exists = true;
            break;
        }
    }
    if (!exists && raw_pwd.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Mot de passe requis"),
                             QStringLiteral("Veuillez saisir un mot de passe pour le nouveau compte."));
        return;
    }

    if (!raw_pwd.isEmpty()) {
        if (const auto problem = ines::storage::password_policy_error(raw_pwd.toStdString(), login.toStdString())) {
            QMessageBox::warning(this, QStringLiteral("Mot de passe trop faible"), QString::fromStdString(*problem));
            return;
        }
    }

    ines::domain::Utilisateur u;
    u.id = uid.toStdString();
    u.nom = nom.toStdString();
    u.login = login.toStdString();
    u.role = static_cast<ines::domain::Role>(user_role_combo_->currentData().toInt());
    u.actif = user_active_check_->isChecked();

    if (!db_.upsert_user(u, raw_pwd.toStdString(), actor_.id, actor_.nom)) {
        QMessageBox::critical(this, QStringLiteral("Erreur SQLite"),
                              QStringLiteral("Impossible d'enregistrer l'utilisateur : identifiant déjà utilisé, ou ce changement "
                                             "laisserait le service sans administrateur actif."));
        return;
    }

    refresh_users_table();
    refresh_audit_table();
    on_clear_user_form_clicked();
    QMessageBox::information(this, QStringLiteral("Utilisateur enregistré"),
                             QStringLiteral("Le compte %1 (%2) a été enregistré et tracé dans l'audit.")
                                 .arg(nom, uid));
}

void AdminPanelWidget::refresh_products_table() {
    cached_products_ = db_.list_products();
    products_table_->setRowCount(static_cast<int>(cached_products_.size()));

    for (int i = 0; i < static_cast<int>(cached_products_.size()); ++i) {
        const auto& p = cached_products_[static_cast<std::size_t>(i)];
        products_table_->setItem(i, 0, make_ro_item(qstr(p.id)));
        products_table_->setItem(i, 1, make_ro_item(qstr(p.nom)));
        products_table_->setItem(i, 2, make_ro_item(qstr(p.molecule)));
        products_table_->setItem(i, 3, make_ro_item(qstr(p.epitope_group)));
        products_table_->setItem(i, 4, make_ro_item(QString::number(p.concentration_mg_i_ml, 'f', 0)));
        products_table_->setItem(i, 5, make_ro_item(QString::number(p.osmolalite_mosm_kg, 'f', 0)));
        products_table_->setItem(i, 6, make_ro_item(qstr(p.code_pct)));
        products_table_->setItem(i, 7, make_ro_item(p.en_stock_tunisie ? QStringLiteral("Oui") : QStringLiteral("Non")));
        products_table_->setItem(i, 8, make_ro_item(qstr(p.lot.numero_lot)));
        products_table_->setItem(i, 9, make_ro_item(qstr(p.lot.date_peremption_iso)));
    }
}

void AdminPanelWidget::on_product_row_selected() {
    const auto ranges = products_table_->selectedRanges();
    if (ranges.isEmpty()) {
        return;
    }
    const int row = ranges.first().topRow();
    if (row < 0 || row >= static_cast<int>(cached_products_.size())) {
        return;
    }
    const auto& p = cached_products_[static_cast<std::size_t>(row)];
    prod_id_edit_->setText(qstr(p.id));
    prod_nom_edit_->setText(qstr(p.nom));
    prod_molecule_edit_->setText(qstr(p.molecule));
    prod_epitope_combo_->setCurrentText(qstr(p.epitope_group));
    prod_conc_spin_->setValue(p.concentration_mg_i_ml);
    prod_osmo_spin_->setValue(p.osmolalite_mosm_kg);
    prod_osmo_class_combo_->setCurrentText(qstr(p.osmolalite_classe));
    prod_volume_spin_->setValue(p.volume_flacon_ml);
    prod_pct_edit_->setText(qstr(p.code_pct));
    prod_stock_tn_check_->setChecked(p.en_stock_tunisie);
    lot_numero_edit_->setText(qstr(p.lot.numero_lot));
    const QDate exp = QDate::fromString(qstr(p.lot.date_peremption_iso), Qt::ISODate);
    lot_expiry_edit_->setDate(exp.isValid() ? exp : QDate::currentDate().addYears(1));
    lot_stock_check_->setChecked(p.lot.en_stock);
}

void AdminPanelWidget::on_clear_product_form_clicked() {
    products_table_->clearSelection();
    prod_id_edit_->clear();
    prod_nom_edit_->clear();
    prod_molecule_edit_->clear();
    prod_epitope_combo_->setCurrentIndex(0);
    prod_conc_spin_->setValue(350.0);
    prod_osmo_spin_->setValue(780.0);
    prod_osmo_class_combo_->setCurrentIndex(0);
    prod_volume_spin_->setValue(50);
    prod_pct_edit_->clear();
    prod_stock_tn_check_->setChecked(true);
    lot_numero_edit_->clear();
    lot_expiry_edit_->setDate(QDate::currentDate().addYears(1));
    lot_stock_check_->setChecked(true);
}

void AdminPanelWidget::on_save_product_clicked() {
    if (!is_admin_) {
        QMessageBox::warning(this, QStringLiteral("Accès refusé"),
                             QStringLiteral("Seul un administrateur peut modifier le catalogue PCT."));
        return;
    }

    const QString nom = prod_nom_edit_->text().trimmed();
    const QString molecule = prod_molecule_edit_->text().trimmed();
    if (nom.isEmpty() || molecule.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Champs requis"),
                             QStringLiteral("Le nom du produit et la molécule (DCI) sont obligatoires."));
        return;
    }

    QString pid = prod_id_edit_->text().trimmed().toUpper();
    if (pid.isEmpty()) {
        pid = QStringLiteral("PROD_") +
              QUuid::createUuid().toString(QUuid::WithoutBraces).left(8).toUpper();
    }

    ines::domain::ProduitContraste prod;
    prod.id = pid.toStdString();
    prod.nom = nom.toStdString();
    prod.molecule = molecule.toStdString();
    prod.epitope_group = prod_epitope_combo_->currentText().toStdString();
    prod.concentration_mg_i_ml = prod_conc_spin_->value();
    prod.osmolalite_mosm_kg = prod_osmo_spin_->value();
    prod.osmolalite_classe = prod_osmo_class_combo_->currentText().toStdString();
    prod.volume_flacon_ml = prod_volume_spin_->value();
    prod.code_pct = prod_pct_edit_->text().trimmed().toStdString();
    prod.en_stock_tunisie = prod_stock_tn_check_->isChecked();

    prod.lot.id = "LOT_" + prod.id;
    prod.lot.numero_lot = lot_numero_edit_->text().trimmed().toStdString();
    prod.lot.date_peremption_iso = lot_expiry_edit_->date().toString(Qt::ISODate).toStdString();
    prod.lot.en_stock = lot_stock_check_->isChecked();

    if (!db_.save_product(prod, actor_.id, actor_.nom)) {
        QMessageBox::critical(this, QStringLiteral("Erreur SQLite"),
                              QStringLiteral("Impossible d'enregistrer le produit de contraste."));
        return;
    }

    refresh_products_table();
    refresh_audit_table();
    QMessageBox::information(this, QStringLiteral("Produit enregistré"),
                             QStringLiteral("Le produit %1 (Lot %2) a été enregistré.")
                                 .arg(nom, qstr(prod.lot.numero_lot)));
}

void AdminPanelWidget::populate_rules_and_protocols() {
    const auto& rules = engine_.rule_definitions();
    rules_count_label_->setText(
        QStringLiteral("%1 règles cliniques actives chargées (ESUR / CIRTACI V2.4 / SFNR / CNPV / Loi 2004-63)")
            .arg(rules.size()));

    rules_table_->setRowCount(static_cast<int>(rules.size()));
    for (int i = 0; i < static_cast<int>(rules.size()); ++i) {
        const auto& r = rules[static_cast<std::size_t>(i)];
        rules_table_->setItem(i, 0, make_ro_item(qstr(r.code)));
        rules_table_->setItem(i, 1, make_ro_item(qstr(r.domaine)));
        auto* lvl_item = make_ro_item(qstr(ines::domain::to_string(r.niveau)));
        if (r.niveau == ines::domain::NiveauAlerte::BLOQUANTE) {
            lvl_item->setForeground(QColor("#B91C1C"));
        } else if (r.niveau == ines::domain::NiveauAlerte::AVERTISSEMENT) {
            lvl_item->setForeground(QColor("#B45309"));
        } else {
            lvl_item->setForeground(QColor("#0369A1"));
        }
        rules_table_->setItem(i, 2, lvl_item);
        rules_table_->setItem(i, 3, make_ro_item(overridable_to_qstr(r.overridable)));
        rules_table_->setItem(i, 4, make_ro_item(qstr(r.source)));
        rules_table_->setItem(i, 5, make_ro_item(qstr(r.message_fr)));
    }

    protocols_table_->setRowCount(static_cast<int>(protocols_.size()));
    for (int i = 0; i < static_cast<int>(protocols_.size()); ++i) {
        const auto& pr = protocols_[static_cast<std::size_t>(i)];
        protocols_table_->setItem(i, 0, make_ro_item(qstr(pr.id)));
        protocols_table_->setItem(i, 1, make_ro_item(qstr(ines::domain::to_string(pr.type_examen))));
        protocols_table_->setItem(i, 2, make_ro_item(qstr(pr.nom)));
        protocols_table_->setItem(i, 3, make_ro_item(qstr(ines::domain::to_string(pr.voie))));
        protocols_table_->setItem(
            i, 4,
            make_ro_item(QStringLiteral("%1 (%2–%3)")
                             .arg(pr.volume_ml, 0, 'f', 0)
                             .arg(pr.volume_min_ml, 0, 'f', 0)
                             .arg(pr.volume_max_ml, 0, 'f', 0)));
        protocols_table_->setItem(
            i, 5,
            make_ro_item(QStringLiteral("%1 (%2–%3)")
                             .arg(pr.debit_ml_s, 0, 'f', 1)
                             .arg(pr.debit_min_ml_s, 0, 'f', 1)
                             .arg(pr.debit_max_ml_s, 0, 'f', 1)));
        protocols_table_->setItem(
            i, 6, make_ro_item(QStringLiteral("%1 mg I/mL").arg(pr.concentration_min_mg_i_ml, 0, 'f', 0)));
        protocols_table_->setItem(
            i, 7,
            make_ro_item(QStringLiteral("%1G / %2 mL")
                             .arg(pr.calibre_g)
                             .arg(pr.relais_saline_ml, 0, 'f', 0)));
        protocols_table_->setItem(i, 8, make_ro_item(qstr(pr.source_reference)));
    }
}

void AdminPanelWidget::refresh_audit_table() {
    const auto logs = db_.list_audit_logs();
    const bool intact = db_.verify_audit_chain();

    if (intact) {
        audit_integrity_badge_->setText(
            QStringLiteral("✓ Chaîne d'audit SHA-256 INTÈGRE — %1 entrées vérifiées sans altération")
                .arg(logs.size()));
        audit_integrity_badge_->setStyleSheet(
            QStringLiteral("background: #DCFCE7; color: #166534; border: 1px solid #86EFAC; "
                           "padding: 6px 12px; border-radius: 6px; font-weight: 700;"));
    } else {
        audit_integrity_badge_->setText(
            QStringLiteral("✕ ALERTE SÉCURITÉ : Rupture d'intégrité détectée dans la chaîne SHA-256 (%1 entrées) !")
                .arg(logs.size()));
        audit_integrity_badge_->setStyleSheet(
            QStringLiteral("background: #FEE2E2; color: #991B1B; border: 1px solid #FCA5A5; "
                           "padding: 6px 12px; border-radius: 6px; font-weight: 700;"));
    }

    audit_table_->setRowCount(static_cast<int>(logs.size()));
    for (int i = 0; i < static_cast<int>(logs.size()); ++i) {
        // Show newest first for clinical readability while preserving seq_id
        const auto& entry = logs[logs.size() - 1 - static_cast<std::size_t>(i)];
        audit_table_->setItem(i, 0, make_ro_item(QString::number(entry.seq_id)));
        audit_table_->setItem(i, 1, make_ro_item(qstr(entry.horodatage_iso)));
        audit_table_->setItem(i, 2, make_ro_item(qstr(entry.utilisateur_nom)));
        audit_table_->setItem(i, 3, make_ro_item(qstr(entry.action)));
        audit_table_->setItem(i, 4, make_ro_item(qstr(entry.type_objet)));
        audit_table_->setItem(i, 5, make_ro_item(qstr(entry.id_objet)));
        audit_table_->setItem(i, 6, make_ro_item(qstr(entry.details)));

        auto* prev_item = make_ro_item(shorten_hash(entry.prev_hash));
        prev_item->setToolTip(qstr(entry.prev_hash));
        audit_table_->setItem(i, 7, prev_item);

        auto* hash_item = make_ro_item(shorten_hash(entry.entry_hash));
        hash_item->setToolTip(qstr(entry.entry_hash));
        audit_table_->setItem(i, 8, hash_item);
    }
}

void AdminPanelWidget::on_refresh_audit_clicked() {
    refresh_audit_table();
}

} // namespace ines::ui
