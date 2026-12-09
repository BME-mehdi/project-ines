#include "ui/main_window.hpp"
#include "ui/provenance_dialog.hpp"
#include "core/renal/renal_assessment.hpp"
#include <QDialog>
#include <QCoreApplication>
#include <QDir>
#include <QScrollBar>
#include <QScrollArea>

#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QHeaderView>
#include <QStackedWidget>
#include <QListWidget>
#include <QTableWidget>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <type_traits>

#include "core/interop/fhir_exporter.hpp"
#include "core/math/clinical_math.hpp"
#include "core/vignette/vignette.hpp"
#include "core/workflow/alert_targets.hpp"
#include "core/workflow/worklist.hpp"
#include "ui/admin_panel_widget.hpp"
#include "ui/step1_patient_widget.hpp"
#include "ui/step2_product_widget.hpp"
#include "ui/ui_helpers.hpp"
#include "ui/step3_protocol_widget.hpp"
#include "ui/step4_verification_widget.hpp"
#include "ui/step5_traceability_widget.hpp"

namespace ines::ui {

namespace {

QString qstr(const std::string& s) {
    return QString::fromStdString(s);
}

std::string short_uuid() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).left(8).toUpper().toStdString();
}

template <typename T>
std::optional<ines::domain::ProduitContraste> extract_optional_product(const T& val) {
    if constexpr (std::is_same_v<std::decay_t<T>, ines::domain::ProduitContraste>) {
        if (val.id.empty()) {
            return std::nullopt;
        }
        return val;
    } else {
        return val;
    }
}

template <typename T>
ines::domain::Injection extract_injection(const T& val) {
    if constexpr (std::is_same_v<std::decay_t<T>, ines::domain::Injection>) {
        return val;
    } else {
        return val.value_or(ines::domain::Injection{});
    }
}

bool is_blocking_unresolved(const ines::domain::Examen& examen,
                            const ines::domain::EvaluationRegle& ev) {
    if (ev.niveau != ines::domain::NiveauAlerte::BLOQUANTE) {
        return false;
    }
    if (ev.overridable != ines::domain::OverridablePolicy::VITAL_EMERGENCY_ONLY) {
        return true;
    }
    const bool overridden =
        examen.urgence_vitale && (ev.derogation || ev.acquittee) && !ev.motif_acquittement.empty();
    return !overridden;
}

QString status_badge_style(ines::domain::StatutExamen st) {
    switch (st) {
        case ines::domain::StatutExamen::BLOQUE:
            return QStringLiteral(
                "background: #FEE2E2; color: #991B1B; border: 1px solid #FCA5A5; "
                "padding: 5px 12px; border-radius: 12px; font-weight: 700;");
        case ines::domain::StatutExamen::A_VALIDER:
            return QStringLiteral(
                "background: #FEF3C7; color: #92400E; border: 1px solid #FCD34D; "
                "padding: 5px 12px; border-radius: 12px; font-weight: 700;");
        case ines::domain::StatutExamen::VALIDE:
            return QStringLiteral(
                "background: #DCFCE7; color: #166534; border: 1px solid #86EFAC; "
                "padding: 5px 12px; border-radius: 12px; font-weight: 700;");
        case ines::domain::StatutExamen::INJECTE:
            return QStringLiteral(
                "background: #DBEAFE; color: #1E40AF; border: 1px solid #93C5FD; "
                "padding: 5px 12px; border-radius: 12px; font-weight: 700;");
        default:
            return QStringLiteral(
                "background: #E2E8F0; color: #334155; border: 1px solid #CBD5E1; "
                "padding: 5px 12px; border-radius: 12px; font-weight: 700;");
    }
}

} // namespace

MainWindow::MainWindow(ines::storage::Database& db,
                       const ines::domain::Utilisateur& user,
                       const std::string& data_dir,
                       QWidget* parent)
    : QMainWindow(parent),
      db_(db),
      user_(user),
      data_dir_(data_dir) {
    setWindowTitle(QStringLiteral("INES Contrast CDSS — Aide à la Décision Produits de Contraste (Tunisie)"));
    resize(1340, 860);

    if (!data_dir_.empty()) {
        rules_engine_.load_from_json(data_dir_ + "/rules.json");
        protocols_ = ines::math::load_protocols_from_json(data_dir_ + "/protocols.json");
    } else {
        protocols_ = ines::math::default_protocols();
    }

    products_ = db_.list_products();
    patients_ = db_.list_patients();

    set_provenance_catalog(rules_engine_.rule_definitions(),
                           ines::rules::load_references(
                               (data_dir_.empty() ? std::string("data") : data_dir_) + "/references.json"));

    setup_ui();

    step2_->set_products(products_);
    step3_->set_available_protocols(protocols_);

    start_new_request();  // widgets need an exam loaded; the user starts on the role home screen
    show_home();
}

void MainWindow::setup_home_page() {
    using ines::domain::Role;
    home_page_ = new QWidget(pages_);
    auto* v = new QVBoxLayout(home_page_);
    v->setContentsMargins(4, 8, 4, 4);
    v->setSpacing(10);

    auto* head = new QHBoxLayout();
    home_title_ = new QLabel(home_page_);
    home_title_->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: #0F2942;"));
    head->addWidget(home_title_);
    head->addStretch();
    home_open_btn_ = new QPushButton(home_page_);
    home_primary_btn_ = new QPushButton(home_page_);
    home_primary_btn_->setStyleSheet(
        QStringLiteral("background: #0284C7; color: white; font-weight: 600; padding: 7px 18px; border-radius: 5px;"));
    head->addWidget(home_open_btn_);
    head->addWidget(home_primary_btn_);
    v->addLayout(head);

    home_table_ = new QTableWidget(0, 5, home_page_);
    home_table_->setHorizontalHeaderLabels({QStringLiteral("À faire"), QStringLiteral("Patient"),
                                            QStringLiteral("Examen"), QStringLiteral("Date prévue"),
                                            QStringLiteral("Statut")});
    home_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    home_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    home_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    home_table_->verticalHeader()->setVisible(false);
    home_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    v->addWidget(home_table_, 1);

    home_empty_ = new QLabel(home_page_);
    home_empty_->setAlignment(Qt::AlignCenter);
    home_empty_->setStyleSheet(QStringLiteral("color: #64748B; font-size: 16px; padding: 40px;"));
    v->addWidget(home_empty_, 1);

    const Role r = user_.role;
    home_title_->setText(r == Role::TECHNICIEN ? QStringLiteral("Injections à réaliser")
                         : r == Role::ADMIN    ? QStringLiteral("Tous les examens (consultation)")
                                               : QStringLiteral("Demandes du service"));
    home_empty_->setText(r == Role::TECHNICIEN ? QStringLiteral("Aucune prescription signée en attente d'injection.")
                                               : QStringLiteral("Aucun examen en cours."));
    home_open_btn_->setText(r == Role::TECHNICIEN ? QStringLiteral("Ouvrir l'injection")
                            : r == Role::ADMIN    ? QStringLiteral("Consulter")
                                                  : QStringLiteral("Ouvrir"));
    home_primary_btn_->setText(r == Role::ADMIN ? QStringLiteral("Administration et audit")
                                                : QStringLiteral("Nouvelle demande"));
    home_primary_btn_->setVisible(r != Role::TECHNICIEN);

    auto open_row = [this](int row) {
        if (row < 0) return;
        open_examen(home_table_->item(row, 0)->data(Qt::UserRole).toString().toStdString());
    };
    connect(home_table_, &QTableWidget::cellDoubleClicked, this, [open_row](int row, int) { open_row(row); });
    connect(home_open_btn_, &QPushButton::clicked, this, [this, open_row]() { open_row(home_table_->currentRow()); });
    connect(home_primary_btn_, &QPushButton::clicked, this, [this]() {
        if (user_.role == ines::domain::Role::ADMIN) on_open_admin_clicked();
        else start_new_request();
    });
    pages_->addWidget(home_page_);
}

void MainWindow::show_home() {
    const auto exams = db_.list_examens();
    const auto items = ines::workflow::worklist_for(user_.role, exams);
    home_table_->setRowCount(static_cast<int>(items.size()));
    std::string last_group;
    for (int r = 0; r < static_cast<int>(items.size()); ++r) {
        const auto& it = items[static_cast<std::size_t>(r)];
        const auto& ex = exams[it.index];
        auto* group = new QTableWidgetItem(it.groupe == last_group ? QString() : qstr(it.groupe));
        group->setData(Qt::UserRole, qstr(ex.id));
        last_group = it.groupe;
        home_table_->setItem(r, 0, group);
        home_table_->setItem(r, 1, new QTableWidgetItem(qstr(ex.patient.nom_complet)));
        home_table_->setItem(r, 2, new QTableWidgetItem(qstr(ines::domain::libelle(ex.type))));
        home_table_->setItem(r, 3, new QTableWidgetItem(ex.date_prevue_iso.empty() ? QStringLiteral("—") : qstr(ex.date_prevue_iso)));
        home_table_->setItem(r, 4, new QTableWidgetItem(qstr(ines::domain::libelle(ex.statut))));
    }
    if (!items.empty()) home_table_->selectRow(0);
    home_table_->setVisible(!items.empty());
    home_empty_->setVisible(items.empty());
    home_open_btn_->setEnabled(!items.empty());

    for (QWidget* w : std::initializer_list<QWidget*>{home_btn_, patient_label_, patient_combo_, new_exam_btn_, status_badge_})
        w->setVisible(false);
    pages_->setCurrentWidget(home_page_);
}

void MainWindow::show_workflow() {
    for (QWidget* w : std::initializer_list<QWidget*>{home_btn_, patient_label_, patient_combo_, status_badge_})
        w->setVisible(true);
    new_exam_btn_->setVisible(user_.role == ines::domain::Role::MEDECIN);
    pages_->setCurrentWidget(workflow_page_);
}

void MainWindow::start_new_request() {
    reload_patient_combo();
    syncing_ui_ = true;
    patient_combo_->setCurrentIndex(patient_combo_->count() - 1);  // "+ Nouveau patient"
    syncing_ui_ = false;
    load_patient_or_new("__NEW__");
    show_workflow();
}

void MainWindow::open_examen(const std::string& examen_id) {
    for (const auto& ex : db_.list_examens()) {
        if (ex.id != examen_id) continue;
        reload_patient_combo(ex.patient.id);
        examen_ = ex;
        if (examen_.protocole.id.empty()) {
            examen_.protocole = ines::math::preset_for_type(examen_.type);
        }
        load_examen_into_ui();
        show_workflow();
        on_step_selected(natural_step());
        return;
    }
}

void MainWindow::refresh_decision_panel() {
    using ines::domain::NiveauAlerte;
    // Step 1 is the widest form and shows its own DFGe band; give it the panel only on wide screens.
    decision_panel_->setVisible(current_step_ == 1 || current_step_ == 2 || (current_step_ == 0 && width() >= 1600));
    const auto& evals = examen_.evaluations;
    const std::string v = ines::vignette::verdict(evals);
    struct Look { const char* text; const char* fg; const char* bg; };
    const bool injecte = examen_.statut == ines::domain::StatutExamen::INJECTE;
    const bool signe = examen_.statut == ines::domain::StatutExamen::VALIDE || injecte;
    const Look look = injecte ? Look{"Injection tracée : suivi à l'étape 5", "#1E40AF", "#DBEAFE"}
                    : signe   ? Look{"Prescription signée : lot et volume à saisir à l'étape 5", "#1E40AF", "#DBEAFE"}
                    : v == "CONTRE_INDIQUE" ? Look{"Alerte bloquante : injection impossible en l'état", "#991B1B", "#FEE2E2"}
                    : v == "PRECAUTIONS"    ? Look{"Avertissement(s) : un motif sera demandé à la signature", "#92400E", "#FEF3C7"}
                                            : Look{"Aucune alerte bloquante ni avertissement", "#166534", "#DCFCE7"};
    decision_verdict_->setText(QString::fromUtf8(look.text));
    decision_verdict_->setStyleSheet(QStringLiteral("color: %1; background: %2; font-weight: 700; padding: 8px; border-radius: 6px;")
                                         .arg(QString::fromUtf8(look.fg), QString::fromUtf8(look.bg)));
    decision_list_->clear();
    for (NiveauAlerte level : {NiveauAlerte::BLOQUANTE, NiveauAlerte::AVERTISSEMENT, NiveauAlerte::INFORMATION}) {
        for (const auto& ev : evals) {
            if (ev.niveau != level) continue;
            std::string msg = ev.message_fr.substr(0, std::min(ev.message_fr.find(". "), ev.message_fr.find(" (")));  // gist; full text in tooltip
            if (msg.size() > 110) msg = msg.substr(0, 107) + "…";
            auto* item = new QListWidgetItem(QStringLiteral("%1 · %2").arg(qstr(ev.regle_code), qstr(msg)), decision_list_);
            item->setForeground(QColor(level == NiveauAlerte::BLOQUANTE ? "#B42318"
                                       : level == NiveauAlerte::AVERTISSEMENT ? "#B45309" : "#1D4ED8"));
            item->setToolTip(qstr(ev.message_fr));
        }
    }
}

// Technician goes to the injection; a signed exam opens on its signature; anything else starts at step 1.
int MainWindow::natural_step() const {
    const bool signed_ = examen_.statut == ines::domain::StatutExamen::VALIDE ||
                         examen_.statut == ines::domain::StatutExamen::INJECTE;
    if (!signed_) return 0;
    return user_.role == ines::domain::Role::TECHNICIEN ? 4 : 3;
}

void MainWindow::setup_ui() {
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(10);

    // Top bar
    auto* top_bar = new QFrame(central);
    top_bar->setObjectName(QStringLiteral("topBar"));
    top_bar->setStyleSheet(
        QStringLiteral("#topBar { background: #0F2942; border-radius: 8px; padding: 6px; }"));
    auto* top_layout = new QHBoxLayout(top_bar);
    top_layout->setContentsMargins(10, 6, 10, 6);
    top_layout->setSpacing(8);

    user_badge_ = new QLabel(
        QStringLiteral("%1 (%2)")
            .arg(qstr(user_.nom), qstr(ines::domain::libelle(user_.role))),
        top_bar);
    user_badge_->setStyleSheet(
        QStringLiteral("background: #1E3A5F; color: #F8FAFC; padding: 5px 10px; "
                       "border-radius: 10px; font-weight: 600;"));
    top_layout->addWidget(user_badge_);

    home_btn_ = new QPushButton(QStringLiteral("Accueil"), top_bar);
    connect(home_btn_, &QPushButton::clicked, this, &MainWindow::show_home);
    top_layout->addWidget(home_btn_);

    patient_label_ = new QLabel(QStringLiteral("Patient :"), top_bar);
    patient_label_->setStyleSheet(QStringLiteral("color: #E2E8F0; background: transparent; font-weight: 600;"));
    top_layout->addWidget(patient_label_);

    patient_combo_ = new QComboBox(top_bar);
    patient_combo_->setMinimumWidth(250);
    connect(patient_combo_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::on_patient_combo_changed);
    top_layout->addWidget(patient_combo_);

    new_exam_btn_ = new QPushButton(QStringLiteral("Nouvelle demande"), top_bar);
    new_exam_btn_->setToolTip(QStringLiteral("Créer une nouvelle demande d'examen injecté pour le patient sélectionné"));
    connect(new_exam_btn_, &QPushButton::clicked, this, &MainWindow::on_new_exam_clicked);
    top_layout->addWidget(new_exam_btn_);

    status_badge_ = new QLabel(QStringLiteral("Brouillon"), top_bar);
    top_layout->addWidget(status_badge_);

    top_layout->addStretch();

    export_cds_btn_ = new QPushButton(QStringLiteral("Exporter CDS Hooks (.json)"), top_bar);
    connect(export_cds_btn_, &QPushButton::clicked, this, &MainWindow::on_export_cds_hooks_clicked);
    top_layout->addWidget(export_cds_btn_);

    export_fhir_btn_ = new QPushButton(QStringLiteral("Exporter FHIR R4 (.json)"), top_bar);
    connect(export_fhir_btn_, &QPushButton::clicked, this, &MainWindow::on_export_fhir_r4_clicked);
    top_layout->addWidget(export_fhir_btn_);

    admin_btn_ = new QPushButton(QStringLiteral("Administration && Audit"), top_bar);
    connect(admin_btn_, &QPushButton::clicked, this, &MainWindow::on_open_admin_clicked);
    top_layout->addWidget(admin_btn_);

    logout_btn_ = new QPushButton(QStringLiteral("Déconnexion"), top_bar);
    logout_btn_->setStyleSheet(
        QStringLiteral("background: #B91C1C; color: white; font-weight: 600; padding: 5px 10px; border-radius: 5px;"));
    connect(logout_btn_, &QPushButton::clicked, this, &MainWindow::on_logout_clicked);
    top_layout->addWidget(logout_btn_);

    root->addWidget(top_bar);

    // Two pages under the top bar: the role home screen and the 5-step workflow.
    pages_ = new QStackedWidget(central);
    root->addWidget(pages_, 1);
    setup_home_page();
    workflow_page_ = new QWidget(pages_);
    auto* wf = new QVBoxLayout(workflow_page_);
    wf->setContentsMargins(0, 0, 0, 0);
    wf->setSpacing(10);
    pages_->addWidget(workflow_page_);

    // 5-step stepper bar
    auto* stepper_bar = new QHBoxLayout();
    stepper_bar->setSpacing(6);
    const std::array<QString, 5> step_titles = {
        QStringLiteral("1. Patient"),
        QStringLiteral("2. Produit"),
        QStringLiteral("3. Protocole"),
        QStringLiteral("4. Vérification et signature"),
        QStringLiteral("5. Injection et suivi")
    };

    for (int i = 0; i < 5; ++i) {
        auto* btn = new QPushButton(step_titles[static_cast<std::size_t>(i)], central);
        btn->setMinimumHeight(36);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { on_step_selected(i); });
        step_buttons_[static_cast<std::size_t>(i)] = btn;
        stepper_bar->addWidget(btn, 1);
    }
    wf->addLayout(stepper_bar);

    // Stacked workflow pages
    stack_ = new QStackedWidget(central);
    step1_ = new Step1PatientWidget(stack_);
    step2_ = new Step2ProductWidget(stack_);
    step3_ = new Step3ProtocolWidget(stack_);
    step4_ = new Step4VerificationWidget(stack_);
    step5_ = new Step5TraceabilityWidget(stack_);

    stack_->addWidget(step1_);
    stack_->addWidget(step2_);
    stack_->addWidget(step3_);
    stack_->addWidget(step4_);
    stack_->addWidget(step5_);
    // Live "Décision" panel beside steps 1–3: same rules as step 4, updated on every change.
    auto* body = new QHBoxLayout();
    body->setSpacing(10);
    body->addWidget(stack_, 1);
    decision_panel_ = new QFrame(central);
    decision_panel_->setObjectName(QStringLiteral("decisionPanel"));
    decision_panel_->setFixedWidth(290);
    decision_panel_->setStyleSheet(QStringLiteral(
        "#decisionPanel { background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 8px; }"));
    auto* dp = new QVBoxLayout(decision_panel_);
    dp->setContentsMargins(12, 12, 12, 12);
    dp->setSpacing(8);
    auto* dp_title = new QLabel(QStringLiteral("Décision"), decision_panel_);
    dp_title->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: 700; color: #0F2942;"));
    dp->addWidget(dp_title);
    decision_verdict_ = new QLabel(decision_panel_);
    decision_verdict_->setWordWrap(true);
    dp->addWidget(decision_verdict_);
    decision_list_ = new QListWidget(decision_panel_);
    decision_list_->setWordWrap(true);
    decision_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    decision_list_->setStyleSheet(QStringLiteral("QListWidget { border: none; } QListWidget::item { padding: 6px 2px; }"));
    connect(decision_list_, &QListWidget::itemClicked, this, [this]() { on_step_selected(3); });
    dp->addWidget(decision_list_, 1);
    auto* dp_note = new QLabel(QStringLiteral("Aide à la décision : le médecin décide et signe à l'étape 4."), decision_panel_);
    dp_note->setWordWrap(true);
    dp_note->setStyleSheet(QStringLiteral("color: #64748B; font-size: 12px;"));
    dp->addWidget(dp_note);
    auto* dp_go = new QPushButton(QStringLiteral("Voir le détail et signer →"), decision_panel_);
    connect(dp_go, &QPushButton::clicked, this, [this]() { on_step_selected(3); });
    dp->addWidget(dp_go);
    body->addWidget(decision_panel_);
    wf->addLayout(body, 1);

    // Bottom navigation bar
    auto* nav_bar = new QHBoxLayout();
    prev_btn_ = new QPushButton(QStringLiteral("← Retour"), central);
    next_btn_ = new QPushButton(QStringLiteral("Étape suivante →"), central);
    next_btn_->setStyleSheet(
        QStringLiteral("QPushButton { background: #0284C7; color: white; font-weight: 600; padding: 6px 16px; border-radius: 5px; }"
                       "QPushButton:disabled { background: #CBD5E1; color: #64748B; }"));
    connect(prev_btn_, &QPushButton::clicked, this, &MainWindow::on_prev_step_clicked);
    connect(next_btn_, &QPushButton::clicked, this, &MainWindow::on_next_step_clicked);
    nav_bar->addWidget(prev_btn_);
    nav_bar->addStretch();
    nav_bar->addWidget(next_btn_);
    wf->addLayout(nav_bar);

    setCentralWidget(central);

    // Wire step widget signals
    connect(step1_, &Step1PatientWidget::patient_changed,
            this, &MainWindow::on_patient_changed);
    connect(step2_, &Step2ProductWidget::product_selected,
            this, &MainWindow::on_product_selected);
    connect(step2_, &Step2ProductWidget::request_switch_to_mri,
            this, &MainWindow::on_request_switch_to_mri);
    connect(step3_, &Step3ProtocolWidget::protocol_changed,
            this, &MainWindow::on_protocol_changed);
    connect(step3_, &Step3ProtocolWidget::go_to_step_requested,
            this, &MainWindow::on_step_selected);
    connect(step4_, &Step4VerificationWidget::evaluations_updated,
            this, &MainWindow::on_evaluations_updated);
    connect(step4_, &Step4VerificationWidget::back_to_protocol_requested,
            this, &MainWindow::on_back_to_protocol_requested);
    connect(step4_, &Step4VerificationWidget::validate_and_sign_requested,
            this, &MainWindow::on_validate_and_sign_requested);
    connect(step5_, &Step5TraceabilityWidget::save_traceability_requested,
            this, &MainWindow::on_save_traceability_requested);
    connect(step5_, &Step5TraceabilityWidget::save_followup_requested,
            this, &MainWindow::on_save_followup_requested);
    connect(step5_, &Step5TraceabilityWidget::low_kv_acceptance_changed,
            this, &MainWindow::on_low_kv_acceptance_changed);
    refresh_pending_followups();

    update_stepper_styles(0);
}

void MainWindow::reload_patient_combo(const std::string& select_patient_id) {
    syncing_ui_ = true;
    patients_ = db_.list_patients();
    patient_combo_->clear();

    for (const auto& p : patients_) {
        const QString label = QStringLiteral("%1 — %2")
                                  .arg(qstr(p.nom_complet), qstr(p.identifiant_patient));
        patient_combo_->addItem(label, qstr(p.id));
    }
    patient_combo_->addItem(QStringLiteral("+ Nouveau patient"), QStringLiteral("__NEW__"));

    if (!select_patient_id.empty()) {
        const int idx = patient_combo_->findData(qstr(select_patient_id));
        if (idx >= 0) {
            patient_combo_->setCurrentIndex(idx);
        }
    }
    syncing_ui_ = false;
}

void MainWindow::on_patient_combo_changed(int index) {
    if (syncing_ui_ || index < 0) {
        return;
    }
    const std::string pid = patient_combo_->itemData(index).toString().toStdString();
    load_patient_or_new(pid);
}

void MainWindow::load_patient_or_new(const std::string& patient_id) {
    if (patient_id == "__NEW__" || patient_id.empty()) {
        ines::domain::Patient p;
        p.id = "PAT_" + short_uuid();
        p.identifiant_patient = "IPP-2026-" + short_uuid().substr(0, 4);
        p.nom_complet = "";
        p.age_ans = -1;  // "À saisir": R-DAT-01 (bloquante) until the real values are entered
        p.sexe = ines::domain::Sexe::MASCULIN;
        p.poids_kg = 0.0;
        p.taille_cm = std::nullopt;
        start_fresh_exam_for_patient(p);
        on_step_selected(0);
        return;
    }

    auto it = std::find_if(patients_.begin(), patients_.end(),
                           [&](const auto& p) { return p.id == patient_id; });
    if (it == patients_.end()) {
        return;
    }

    const auto exams = db_.list_examens();
    std::optional<ines::domain::Examen> latest_exam;
    for (auto rit = exams.rbegin(); rit != exams.rend(); ++rit) {
        if (rit->patient.id == patient_id) {
            latest_exam = *rit;
            break;
        }
    }

    if (latest_exam.has_value()) {
        examen_ = *latest_exam;
        if (examen_.protocole.id.empty()) {
            examen_.protocole = ines::math::preset_for_type(examen_.type);
        }
        load_examen_into_ui();
        on_step_selected(natural_step());
    } else {
        start_fresh_exam_for_patient(*it);
        on_step_selected(0);
    }
}

void MainWindow::start_fresh_exam_for_patient(const ines::domain::Patient& patient) {
    examen_ = ines::domain::Examen{};
    examen_.id = "EXA_" + short_uuid();
    examen_.date_prevue_iso = today_iso_date();
    examen_.type = ines::domain::TypeExamen::CTP;
    examen_.statut = ines::domain::StatutExamen::BROUILLON;
    examen_.workflow_step = "VERIFICATION";
    examen_.patient = patient;
    examen_.protocole = ines::math::preset_for_type(ines::domain::TypeExamen::CTP);
    load_examen_into_ui();
}

void MainWindow::on_new_exam_clicked() {
    if (user_.role != ines::domain::Role::MEDECIN) {
        return;
    }
    sync_from_inputs();
    persist_current_patient_if_editable();
    start_fresh_exam_for_patient(examen_.patient);
    on_step_selected(0);
}

void MainWindow::load_examen_into_ui() {
    verification_seen_ = false;
    syncing_ui_ = true;
    step1_->load_patient(examen_.patient);
    step1_->set_vital_emergency(examen_.urgence_vitale);
    step2_->set_context(examen_.patient, examen_.type, examen_.urgence_vitale);
    step2_->select_product_id(examen_.produit.has_value() ? examen_.produit->id : std::string{});
    step3_->load_examen_protocol(examen_.protocole, examen_.patient, examen_.produit);
    step5_->load_examen(examen_);
    syncing_ui_ = false;

    if (examen_.statut != ines::domain::StatutExamen::VALIDE &&
        examen_.statut != ines::domain::StatutExamen::INJECTE) {
        reevaluate_rules();
    } else {
        step4_->set_verification_state(examen_, examen_.evaluations, user_);
        apply_rbac_and_status();
    }
}

void MainWindow::sync_from_inputs() {
    examen_.patient = step1_->current_patient();
    examen_.urgence_vitale = step1_->is_vital_emergency();

    auto prod = extract_optional_product(step2_->selected_product());
    if (prod.has_value()) {
        examen_.produit = prod;
    }

    examen_.protocole = step3_->current_protocol();
    examen_.type = examen_.protocole.type_examen;
    step1_->set_route(examen_.protocole.voie);
}

void MainWindow::persist_current_patient_if_editable() {
    if (user_.role != ines::domain::Role::MEDECIN || !user_.actif) {
        return;
    }
    if (examen_.statut == ines::domain::StatutExamen::VALIDE ||
        examen_.statut == ines::domain::StatutExamen::INJECTE) {
        return;
    }
    if (examen_.patient.id.empty() || examen_.patient.nom_complet.empty()) {
        return;
    }

    const bool known = std::any_of(
        patients_.begin(), patients_.end(),
        [&](const auto& p) { return p.id == examen_.patient.id; });
    if (!known) {
        if (db_.save_patient(examen_.patient, user_.id, user_.nom)) {
            reload_patient_combo(examen_.patient.id);
        }
    }
}

void MainWindow::on_step_selected(int step_index) {
    if (step_index < 0 || step_index > 4) {
        return;
    }

    const bool step5_unlocked =
        (examen_.statut == ines::domain::StatutExamen::VALIDE ||
         examen_.statut == ines::domain::StatutExamen::INJECTE);
    if (step_index == 4 && !step5_unlocked) {
        QMessageBox::information(
            this, QStringLiteral("Étape verrouillée"),
            QStringLiteral("L'étape 5 (Traçabilité & Surveillance) est déverrouillée uniquement après validation médicale (VALIDE)."));
        return;
    }

    if (current_step_ == 0 && step_index > 0) {
        sync_from_inputs();
        persist_current_patient_if_editable();
    }

    if (step_index == 1) {
        sync_from_inputs();
        step2_->set_context(examen_.patient, examen_.type, examen_.urgence_vitale);
    } else if (step_index == 2) {
        sync_from_inputs();
        syncing_ui_ = true;
        step3_->load_examen_protocol(examen_.protocole, examen_.patient, examen_.produit);
        syncing_ui_ = false;
    } else if (step_index == 3) {
        sync_from_inputs();
        reevaluate_rules();
    } else if (step_index == 4) {
        step5_->load_examen(examen_);
    }

    const bool locked = examen_.statut == ines::domain::StatutExamen::VALIDE ||
                        examen_.statut == ines::domain::StatutExamen::INJECTE;
    if (step_index != current_step_ && user_.role == ines::domain::Role::MEDECIN && user_.actif && !locked &&
        !examen_.patient.nom_complet.empty()) {
        db_.save_examen(examen_, user_.id, user_.nom);  // draft visible on "Demandes du service"
    }

    if (step_index == 3) verification_seen_ = true;
    current_step_ = step_index;
    stack_->setCurrentIndex(step_index);
    update_stepper_styles(step_index);
    apply_rbac_and_status();
}

void MainWindow::on_prev_step_clicked() {
    if (current_step_ > 0) {
        on_step_selected(current_step_ - 1);
    }
}

void MainWindow::on_next_step_clicked() {
    if (current_step_ < 4) {
        on_step_selected(current_step_ + 1);
    }
}

void MainWindow::on_patient_changed() {
    if (syncing_ui_) {
        return;
    }
    examen_.patient = step1_->current_patient();
    examen_.urgence_vitale = step1_->is_vital_emergency();
    step2_->set_context(examen_.patient, examen_.type, examen_.urgence_vitale);
    reevaluate_rules();
}

void MainWindow::on_product_selected(const std::string& product_id) {
    if (syncing_ui_) {
        return;
    }
    auto it = std::find_if(products_.begin(), products_.end(),
                           [&](const auto& p) { return p.id == product_id; });
    if (it != products_.end()) {
        examen_.produit = *it;
    } else {
        examen_.produit = extract_optional_product(step2_->selected_product());
    }
    reevaluate_rules();
}

void MainWindow::on_request_switch_to_mri() {
    db_.append_audit(
        user_.id, user_.nom, "SWITCH_TO_MRI_RECOMMENDED", "EXAMEN", examen_.id,
        "Orientation vers IRM / alternative non iodée demandée suite à alerte allergie");
    QMessageBox::information(
        this, QStringLiteral("Orientation IRM recommandée"),
        QStringLiteral("Une substitution vers un examen IRM (ou scanner sans injection iodée) "
                       "a été enregistrée dans le journal d'audit pour ce dossier."));
}

void MainWindow::on_protocol_changed() {
    if (syncing_ui_) {
        return;
    }
    examen_.protocole = step3_->current_protocol();
    examen_.type = examen_.protocole.type_examen;
    step2_->set_context(examen_.patient, examen_.type, examen_.urgence_vitale);
    reevaluate_rules();
}

void MainWindow::on_evaluations_updated() {
    if (syncing_ui_) {
        return;
    }
    examen_.evaluations = step4_->current_evaluations();
    if (examen_.statut != ines::domain::StatutExamen::VALIDE &&
        examen_.statut != ines::domain::StatutExamen::INJECTE) {
        const bool blocked = std::any_of(
            examen_.evaluations.begin(), examen_.evaluations.end(),
            [&](const auto& ev) { return is_blocking_unresolved(examen_, ev); });
        if (blocked) {
            examen_.statut = ines::domain::StatutExamen::BLOQUE;
        } else if (examen_.produit.has_value() || !examen_.evaluations.empty()) {
            examen_.statut = ines::domain::StatutExamen::A_VALIDER;
        } else {
            examen_.statut = ines::domain::StatutExamen::BROUILLON;
        }
        apply_rbac_and_status();
    }
}

void MainWindow::on_back_to_protocol_requested() {
    on_step_selected(2);
}

void MainWindow::on_validate_and_sign_requested() {
    if (user_.role != ines::domain::Role::MEDECIN || !user_.actif) {
        QMessageBox::warning(
            this, QStringLiteral("Autorisation requise (Loi 2000-83)"),
            QStringLiteral("Seul un médecin actif (rôle MEDECIN) peut valider et signer électroniquement un examen."));
        return;
    }

    sync_from_inputs();
    examen_.evaluations = step4_->current_evaluations();
    examen_.evaluations = rules_engine_.evaluate(examen_, today_iso_date());

    if (!examen_.patient.id.empty() && !examen_.patient.nom_complet.empty()) {
        if (db_.save_patient(examen_.patient, user_.id, user_.nom)) {
            reload_patient_combo(examen_.patient.id);
        }
    }

    const std::string now_iso = now_iso_utc();
    const bool validated = ines::rules::RulesEngine::validate_examen(
        examen_, examen_.evaluations, user_, now_iso);

    if (!validated) {
        db_.save_examen(examen_, user_.id, user_.nom);
        step4_->set_verification_state(examen_, examen_.evaluations, user_);
        apply_rbac_and_status();

        const QString reason =
            (examen_.statut == ines::domain::StatutExamen::BLOQUE)
                ? QStringLiteral("Des règles BLOQUANTES non résolues empêchent la validation de l'examen.")
                : QStringLiteral("Pour chaque avertissement maintenu, cochez « Maintenir malgré l'alerte » et écrivez un motif avant de signer.");
        QMessageBox::warning(this, QStringLiteral("Validation impossible"), reason);
        return;
    }

    const std::string sig_payload =
        examen_.id + "|" + examen_.patient.id + "|" +
        (examen_.produit.has_value() ? examen_.produit->id : std::string("NONE")) + "|" +
        examen_.protocole.id + "|" + examen_.medecin_prescripteur_id + "|" +
        examen_.date_signature_iso + "|" + std::to_string(examen_.evaluations.size());
    examen_.signature_sha256 = ines::interop::compute_sha256_hex(sig_payload);
    examen_.workflow_step = "TRACABILITE";
    if (std::any_of(examen_.evaluations.begin(), examen_.evaluations.end(),
                    [](const auto& ev) { return ev.regle_code == "R-DOS-02"; })) {
        db_.append_audit(user_.id, user_.nom, "CONSEIL_BAS_KV_AFFICHE", "EXAMEN", examen_.id,
                         "R-DOS-02 affiché (information) ; protocole non modifié");
    }

    if (!db_.save_examen(examen_, user_.id, user_.nom)) {
        QMessageBox::critical(this, QStringLiteral("Erreur SQLite"),
                              QStringLiteral("Échec de l'enregistrement de la validation en base de données."));
        return;
    }

    step4_->set_verification_state(examen_, examen_.evaluations, user_);
    step5_->load_examen(examen_);
    apply_rbac_and_status();

    QMessageBox::information(
        this, QStringLiteral("Examen validé & signé"),
        QStringLiteral("Examen validé par %1.\nSignature SHA-256 : %2...\nL'étape 5 (Traçabilité) est maintenant déverrouillée.")
            .arg(qstr(user_.nom), qstr(examen_.signature_sha256.substr(0, 16))));
}

void MainWindow::on_save_traceability_requested() {
    if (user_.role != ines::domain::Role::MEDECIN &&
        user_.role != ines::domain::Role::TECHNICIEN) {
        QMessageBox::warning(
            this, QStringLiteral("Mode lecture seule"),
            QStringLiteral("Le rôle ADMIN ne peut pas enregistrer de traçabilité d'injection."));
        return;
    }

    if (examen_.statut != ines::domain::StatutExamen::VALIDE &&
        examen_.statut != ines::domain::StatutExamen::INJECTE) {
        QMessageBox::warning(
            this, QStringLiteral("Validation médicale requise"),
            QStringLiteral("L'examen doit être au statut VALIDE avant d'enregistrer la traçabilité d'injection."));
        return;
    }

    ines::domain::Injection inj = extract_injection(step5_->current_injection());
    if (inj.id.empty()) {
        inj.id = "INJ_" + examen_.id;
    }
    if (inj.produit_id.empty() && examen_.produit.has_value()) {
        inj.produit_id = examen_.produit->id;
    }
    if (inj.heure_debut_iso.empty()) {
        inj.heure_debut_iso = now_iso_utc();
    }

    examen_.workflow_step = "TRACABILITE";
    examen_.injection = inj;
    examen_.suivi = step5_->current_suivi();
    examen_.conseil_bas_kv_accepte = step5_->low_kv_accepted();
    if (ines::renal::plan_prevention(examen_).suivi_creatinine && !examen_.suivi.programme) {
        examen_.suivi.programme = true;
        examen_.suivi.echeance_iso =
            QDateTime::currentDateTime().addSecs(48 * 3600).toString(Qt::ISODate).toStdString();
    }

    const auto evals = rules_engine_.evaluate(examen_, today_iso_date());
    for (const auto& ev : evals) {
        if (ev.regle_code == "R-TRA-03") {
            QMessageBox::warning(this, QStringLiteral("Traçabilité incomplète (R-TRA-03)"),
                                 qstr(ev.message_fr));
            return;
        }
    }

    const bool has_incident = std::any_of(
        evals.begin(), evals.end(),
        [](const auto& ev) { return ev.regle_code == "R-TRA-02"; });

    examen_.evaluations = evals;
    examen_.statut = ines::domain::StatutExamen::INJECTE;

    if (!db_.save_examen(examen_, user_.id, user_.nom)) {
        QMessageBox::critical(this, QStringLiteral("Erreur SQLite"),
                              QStringLiteral("Impossible d'enregistrer la traçabilité dans la base."));
        return;
    }

    step5_->load_examen(examen_);
    apply_rbac_and_status();
    refresh_pending_followups();

    if (has_incident) {
        QMessageBox::warning(
            this, QStringLiteral("Traçabilité enregistrée — Alerte CNPV (R-TRA-02)"),
            QStringLiteral("Injection clôturée.\nUn incident a été signalé : pensez à exporter le bundle FHIR R4 / fiche CNPV."));
    } else {
        QMessageBox::information(
            this, QStringLiteral("Traçabilité enregistrée"),
            QStringLiteral("Données d'injection et surveillance enregistrées. Statut : Injecté."));
    }
}

void MainWindow::on_save_followup_requested() {
    if (examen_.statut != ines::domain::StatutExamen::INJECTE) {
        QMessageBox::warning(this, QStringLiteral("Suivi post-contraste"),
                             QStringLiteral("La créatinine de contrôle s'enregistre après la clôture de l'injection."));
        return;
    }
    examen_.suivi = step5_->current_suivi();
    examen_.suivi.programme = true;
    if (examen_.suivi.creatinine_controle_umol_l.has_value()) {
        examen_.suivi.date_controle_iso = now_iso_utc();
    }
    // Only add the follow-up rule; earlier acknowledgements and overrides stay as signed.
    for (const auto& ev : rules_engine_.evaluate(examen_, today_iso_date())) {
        const bool already = std::any_of(examen_.evaluations.begin(), examen_.evaluations.end(),
                                         [](const auto& e) { return e.regle_code == "R-REN-15"; });
        if (ev.regle_code == "R-REN-15" && !already) examen_.evaluations.push_back(ev);
    }
    if (!db_.save_examen(examen_, user_.id, user_.nom)) {
        QMessageBox::critical(this, QStringLiteral("Erreur SQLite"),
                              QStringLiteral("Impossible d'enregistrer le suivi."));
        return;
    }
    db_.append_audit(user_.id, user_.nom, "SUIVI_CREATININE", "EXAMEN", examen_.id,
                     examen_.suivi.creatinine_controle_umol_l
                         ? std::to_string(*examen_.suivi.creatinine_controle_umol_l) + " umol/L"
                         : std::string("non renseignée"));
    step5_->load_examen(examen_);
    refresh_pending_followups();
}

void MainWindow::on_low_kv_acceptance_changed(bool accepted) {
    if (syncing_ui_ || examen_.conseil_bas_kv_accepte == accepted) return;
    examen_.conseil_bas_kv_accepte = accepted;
    db_.append_audit(user_.id, user_.nom, accepted ? "CONSEIL_BAS_KV_ACCEPTE" : "CONSEIL_BAS_KV_RETIRE",
                     "EXAMEN", examen_.id, "R-DOS-02 ; décision du clinicien, protocole inchangé par l'application");
}

void MainWindow::refresh_pending_followups() {
    QStringList lines;
    for (const auto& ex : db_.list_examens()) {
        if (!ex.suivi.programme || ex.suivi.creatinine_controle_umol_l.has_value()) continue;
        lines << QStringLiteral("%1 — %2 — échéance %3")
                     .arg(qstr(ex.patient.nom_complet), qstr(ex.id), qstr(ex.suivi.echeance_iso.substr(0, 16)));
    }
    step5_->set_pending_followups(lines);
}

void MainWindow::reevaluate_rules() {
    if (examen_.statut == ines::domain::StatutExamen::VALIDE ||
        examen_.statut == ines::domain::StatutExamen::INJECTE) {
        step4_->set_verification_state(examen_, examen_.evaluations, user_);
        apply_rbac_and_status();
        return;
    }

    examen_.workflow_step = "VERIFICATION";  // editable again: not (or no longer) at the traceability stage
    examen_.evaluations = rules_engine_.evaluate(examen_, today_iso_date());

    const bool blocked = std::any_of(
        examen_.evaluations.begin(), examen_.evaluations.end(),
        [&](const auto& ev) { return is_blocking_unresolved(examen_, ev); });

    if (blocked) {
        examen_.statut = ines::domain::StatutExamen::BLOQUE;
    } else if (examen_.produit.has_value()) {
        examen_.statut = ines::domain::StatutExamen::A_VALIDER;
    } else {
        examen_.statut = ines::domain::StatutExamen::BROUILLON;
    }

    step4_->set_verification_state(examen_, examen_.evaluations, user_);
    apply_rbac_and_status();
}

void MainWindow::apply_rbac_and_status() {
    const bool is_medecin = (user_.role == ines::domain::Role::MEDECIN && user_.actif);
    const bool is_technician = (user_.role == ines::domain::Role::TECHNICIEN && user_.actif);
    const bool is_admin = (user_.role == ines::domain::Role::ADMIN && user_.actif);
    const bool is_locked = (examen_.statut == ines::domain::StatutExamen::VALIDE ||
                            examen_.statut == ines::domain::StatutExamen::INJECTE);

    const bool clinical_writable = is_medecin && !is_locked;
    step1_->set_read_only(!clinical_writable);
    step2_->set_read_only(!clinical_writable);
    step3_->set_read_only(!clinical_writable);

    const bool step5_unlocked = is_locked;
    step_buttons_[4]->setEnabled(step5_unlocked);
    step5_->setEnabled(step5_unlocked && (is_medecin || is_technician));

    new_exam_btn_->setEnabled(is_medecin);
    export_cds_btn_->setVisible(is_admin);  // clinicians export from step 5
    export_fhir_btn_->setVisible(is_admin);
    admin_btn_->setVisible(is_admin);
    admin_btn_->setToolTip(is_admin
                               ? QStringLiteral("Ouvrir la console d'administration et l'audit SHA-256")
                               : QStringLiteral("Accès réservé au rôle ADMIN"));

    status_badge_->setText(qstr(ines::domain::libelle(examen_.statut)));
    status_badge_->setStyleSheet(status_badge_style(examen_.statut));

    refresh_decision_panel();
    update_stepper_styles(current_step_);

    prev_btn_->setEnabled(current_step_ > 0);
    const bool can_advance = (current_step_ < 3) || (current_step_ == 3 && step5_unlocked);
    next_btn_->setEnabled(can_advance);
    static const std::array<const char*, 5> next_names = {
        "le produit", "le protocole", "la vérification", "l'injection et le suivi", ""};
    if (current_step_ == 3 && !step5_unlocked) {
        next_btn_->setText(QStringLiteral("Signer d'abord la prescription"));
    } else {
        next_btn_->setText(current_step_ < 4
            ? QStringLiteral("Continuer vers %1 →").arg(QString::fromUtf8(next_names[static_cast<std::size_t>(current_step_)]))
            : QStringLiteral("Dernière étape"));
    }
}

void MainWindow::update_stepper_styles(int active_step) {
    // After step 4 has been opened, outline the fields its alerts point at, and the steps that hold them.
    const bool locked = examen_.statut == ines::domain::StatutExamen::VALIDE ||
                        examen_.statut == ines::domain::StatutExamen::INJECTE;
    // Protocol fields are outlined live (their defaults are valid, so red means a value just entered is wrong).
    // Patient/product/signature points wait until step 4 has been opened, so a new request is not flooded.
    std::map<ines::workflow::Cible, ines::workflow::Surlignage> highlights;
    std::vector<std::pair<int, ines::workflow::Surlignage>> points;
    std::vector<ines::workflow::Proposition> fixes;
    if (!locked) {
        for (const auto& [c, s] : ines::workflow::surlignages(examen_.evaluations))
            if (verification_seen_ || ines::workflow::etape_de(c) == 2) highlights.emplace(c, s);
        for (const auto& pt : ines::workflow::points_a_verifier(examen_.evaluations))
            if (verification_seen_ || pt.first == 2) points.push_back(pt);
        for (const auto& f : ines::workflow::propositions(examen_, examen_.evaluations))
            if (verification_seen_ || f.action != ines::workflow::Action::ALLER_ETAPE) fixes.push_back(f);
    }
    step3_->set_alert_highlights(highlights, points, fixes);
    std::array<int, 3> step_level{};  // 0 none, 1 avertissement, 2 bloquante
    for (const auto& [cible, s] : highlights) {
        auto& lvl = step_level[static_cast<std::size_t>(ines::workflow::etape_de(cible))];
        lvl = std::max(lvl, s.niveau == ines::domain::NiveauAlerte::BLOQUANTE ? 2 : 1);
    }

    for (int i = 0; i < 5; ++i) {
        auto* btn = step_buttons_[static_cast<std::size_t>(i)];
        const int lvl = i < 3 ? step_level[static_cast<std::size_t>(i)] : 0;
        const QString border = lvl == 2 ? QStringLiteral("3px solid #B42318")
                             : lvl == 1 ? QStringLiteral("3px solid #D97706")
                                        : (i == active_step ? QStringLiteral("1px solid #0369A1") : QStringLiteral("1px solid #CBD5E1"));
        btn->setStyleSheet(i == active_step
            ? QStringLiteral("background: #0284C7; color: #FFFFFF; font-weight: 700; border-radius: 6px; border: %1;").arg(border)
            : QStringLiteral("background: #FFFFFF; color: #1E293B; font-weight: 600; border-radius: 6px; border: %1;").arg(border));
        btn->setToolTip(lvl == 2 ? QStringLiteral("Contient un point bloquant à corriger")
                      : lvl == 1 ? QStringLiteral("Contient un avertissement à vérifier") : QString());
    }
}

void MainWindow::on_export_cds_hooks_clicked() {
    sync_from_inputs();
    const auto evals = (examen_.statut == ines::domain::StatutExamen::VALIDE ||
                        examen_.statut == ines::domain::StatutExamen::INJECTE)
                           ? examen_.evaluations
                           : rules_engine_.evaluate(examen_, today_iso_date());

    const std::string json = ines::interop::export_cds_hooks_response_json(evals);
    const QString path = save_exported_text(
        this,
        QStringLiteral("Exporter CDS Hooks (.json)"),
        QStringLiteral("cds_hooks_%1.json").arg(qstr(examen_.id)),
        QStringLiteral("Fichiers JSON (*.json)"),
        QStringLiteral(".json"),
        QStringLiteral("Export CDS Hooks réussi"),
        json);
    if (!path.isEmpty()) {
        db_.append_audit(user_.id, user_.nom, "EXPORT_CDS_HOOKS", "EXAMEN", examen_.id,
                         "Fichier=" + path.toStdString());
    }
}

void MainWindow::on_export_fhir_r4_clicked() {
    sync_from_inputs();
    const auto logs = db_.list_audit_logs();
    const std::string json = ines::interop::export_fhir_r4_bundle_json(examen_, logs);

    const QString path = save_exported_text(
        this,
        QStringLiteral("Exporter Bundle HL7 FHIR R4 (.json)"),
        QStringLiteral("fhir_r4_bundle_%1.json").arg(qstr(examen_.id)),
        QStringLiteral("Fichiers JSON (*.json)"),
        QStringLiteral(".json"),
        QStringLiteral("Export FHIR R4 réussi"),
        json);
    if (!path.isEmpty()) {
        db_.append_audit(user_.id, user_.nom, "EXPORT_FHIR_R4", "EXAMEN", examen_.id,
                         "Fichier=" + path.toStdString());
    }
}

void MainWindow::on_open_admin_clicked() {
    if (user_.role != ines::domain::Role::ADMIN) {
        QMessageBox::warning(this, QStringLiteral("Accès refusé"),
                             QStringLiteral("La console d'administration est réservée au rôle ADMIN."));
        return;
    }

    AdminPanelWidget dlg(db_, rules_engine_, protocols_, user_, this);
    dlg.exec();

    // Refresh product catalog in case ADMIN added or updated products/lots
    products_ = db_.list_products();
    step2_->set_products(products_);
    if (examen_.produit.has_value()) {
        step2_->select_product_id(examen_.produit->id);
    }
}

void MainWindow::on_logout_clicked() {
    db_.append_audit(user_.id, user_.nom, "LOGOUT", "UTILISATEUR", user_.id,
                     "Déconnexion de session");
    logout_requested_ = true;
    emit logout_requested();
    close();
}

std::string MainWindow::today_iso_date() const {
    return today().toString(Qt::ISODate).toStdString();
}

std::string MainWindow::now_iso_utc() const {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
}

} // namespace ines::ui

namespace ines::ui {

namespace {

void scroll_to(QWidget* step, const char* object_name) {
    auto* target = step->findChild<QWidget*>(QString::fromLatin1(object_name));
    auto* scroll = step->findChild<QScrollArea*>();
    if (target != nullptr && scroll != nullptr) {
        scroll->ensureWidgetVisible(target, 0, 0);
        if (auto* bar = scroll->verticalScrollBar()) {
            bar->setValue(target->mapTo(scroll->widget(), QPoint(0, 0)).y() - 8);
        }
    }
}

} // namespace

bool MainWindow::capture_screens(const ines::domain::Examen& examen, const QString& outdir, const QString& prefix) {
    QDir().mkpath(outdir);
    bool ok = true;
    show_workflow();
    auto shoot = [&](QWidget* w, const QString& name) {
        QCoreApplication::processEvents();
        ok = w->grab().save(QDir(outdir).filePath(prefix + QStringLiteral("_") + name + QStringLiteral(".png"))) && ok;
    };
    auto show_step = [&](int i) {
        stack_->setCurrentIndex(i);
        if (i == 3) verification_seen_ = true;
        current_step_ = i;
        update_stepper_styles(i);
        apply_rbac_and_status();  // same nav labels/enablement as real navigation
        QCoreApplication::processEvents();
    };

    db_.save_patient(examen.patient, user_.id, user_.nom);
    patients_ = db_.list_patients();
    reload_patient_combo(examen.patient.id);
    examen_ = examen;
    load_examen_into_ui();
    sync_from_inputs();
    reevaluate_rules();

    show_step(0);
    shoot(this, QStringLiteral("1_patient"));
    scroll_to(step1_, "egfrBandLabel");
    shoot(this, QStringLiteral("1_patient_dfg"));
    scroll_to(step1_, "riskProfileBox");
    shoot(this, QStringLiteral("1_patient_profil_renal"));
    show_step(1);
    shoot(this, QStringLiteral("2_produit"));
    show_step(2);
    shoot(this, QStringLiteral("3_protocole"));
    show_step(3);
    shoot(this, QStringLiteral("4_verification"));
    // "Modifier le protocole": back on step 3 with step 4 seen, the fields to check are outlined.
    show_step(2);
    shoot(this, QStringLiteral("3_protocole_a_verifier"));
    // Same path as clicking each "Corrections proposées" button (protocol fixes only), then the result.
    for (int round = 0; round < 3; ++round) {
        for (const auto& f : ines::workflow::propositions(examen_, examen_.evaluations))
            if (f.action != ines::workflow::Action::ALLER_ETAPE) step3_->apply_fix(f);
        QCoreApplication::processEvents();
    }
    shoot(this, QStringLiteral("3_protocole_corrige"));
    show_step(3);

    // Override view: every Avertissement acknowledged with identity + rationale (synthetic).
    auto evals = examen_.evaluations;
    for (auto& ev : evals) {
        if (ev.niveau == ines::domain::NiveauAlerte::AVERTISSEMENT) {
            ev.acquittee = true;
            ev.motif_acquittement = examen_.urgence_vitale
                ? "Code AVC : bénéfice de l'imagerie > risque rénal ; hydratation et créatinine 48–72 h prescrites"
                : "Bénéfice/risque validé ; plan de prévention prescrit";
            ev.acteur_acquittement_id = user_.id;
        }
    }
    examen_.evaluations = evals;
    step4_->set_verification_state(examen_, evals, user_);
    shoot(this, QStringLiteral("4_verification_derogation"));

    const bool blocked = std::any_of(evals.begin(), evals.end(), [](const auto& ev) {
        return ev.niveau == ines::domain::NiveauAlerte::BLOQUANTE;
    });
    if (!blocked) {
        examen_.statut = ines::domain::StatutExamen::VALIDE;
        examen_.medecin_prescripteur_id = user_.id;
        examen_.medecin_prescripteur_nom = user_.nom;
        step5_->load_examen(examen_);
        apply_rbac_and_status();
        show_step(4);
        scroll_to(step5_, "renalPlanGroup");
        shoot(this, QStringLiteral("5_tracabilite"));
    }

    // Home screen with this exam saved (physician worklist).
    db_.save_examen(examen_, user_.id, user_.nom);
    show_home();
    shoot(this, QStringLiteral("0_accueil"));

    // "Pourquoi ?" for the most severe fired rule.
    std::string code = evals.empty() ? std::string("R-REN-03") : evals.front().regle_code;
    for (const auto& ev : evals) {
        if (ev.niveau == ines::domain::NiveauAlerte::BLOQUANTE) { code = ev.regle_code; break; }
        if (ev.niveau == ines::domain::NiveauAlerte::AVERTISSEMENT) code = ev.regle_code;
    }
    QDialog* dlg = make_rule_provenance_dialog(this, code);
    dlg->resize(640, 400);
    dlg->show();
    shoot(dlg, QStringLiteral("pourquoi_") + QString::fromStdString(code));
    dlg->close();
    return ok;
}

} // namespace ines::ui
