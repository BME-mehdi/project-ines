#include "step5_traceability_widget.hpp"
#include "tac_chart_widget.hpp"
#include "ui_helpers.hpp"

#include "core/interop/fhir_exporter.hpp"
#include "core/renal/renal_assessment.hpp"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPrinter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTextDocument>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ines::ui {

namespace {

QString twin_diagnosis_title_fr(ines::ai::InjectionDiagnosis diag) {
    switch (diag) {
        case ines::ai::InjectionDiagnosis::NOMINAL_INJECTION:
            return QStringLiteral("Injection nominale conforme au jumeau numérique");
        case ines::ai::InjectionDiagnosis::EXTRAVASATION_SUSPECTED:
            return QStringLiteral("ALERTE CRITIQUE : Suspicion d'extravasation");
        case ines::ai::InjectionDiagnosis::PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION:
            return QStringLiteral("Délivrance partielle ou obstruction de ligne");
        case ines::ai::InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS:
            return QStringLiteral("Bas débit cardiaque ou stase veineuse détectée");
        case ines::ai::InjectionDiagnosis::SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH:
            return QStringLiteral("Décalage de timing / suivi de bolus");
    }
    return QStringLiteral("Analyse Jumeau Numérique");
}

QString exam_type_label_fr(ines::domain::TypeExamen type) {
    switch (type) {
        case ines::domain::TypeExamen::CTP: return QStringLiteral("TDM de perfusion cérébrale (CTP)");
        case ines::domain::TypeExamen::TSA_CTA: return QStringLiteral("Angioscanner des TSA et polygone de Willis");
        case ines::domain::TypeExamen::CTA_ART: return QStringLiteral("Angioscanner artériel");
        case ines::domain::TypeExamen::CTA_VEN: return QStringLiteral("Angioscanner veineux cérébral");
        case ines::domain::TypeExamen::BRAIN_CT: return QStringLiteral("TDM cérébral injecté");
        case ines::domain::TypeExamen::BRAIN_DEATH: return QStringLiteral("Angioscanner de mort encéphalique (Fiche 21)");
        case ines::domain::TypeExamen::AUTRE_CT: return QStringLiteral("Autre scanner injecté");
    }
    return QStringLiteral("Scanner injecté");
}

QString niveau_alerte_fr(ines::domain::NiveauAlerte n) {
    switch (n) {
        case ines::domain::NiveauAlerte::INFORMATION: return QStringLiteral("INFO");
        case ines::domain::NiveauAlerte::AVERTISSEMENT: return QStringLiteral("AVERTISSEMENT");
        case ines::domain::NiveauAlerte::BLOQUANTE: return QStringLiteral("BLOQUANTE");
    }
    return QStringLiteral("INFO");
}

} // namespace

Step5TraceabilityWidget::Step5TraceabilityWidget(QWidget* parent)
    : QWidget(parent) {
    setup_ui();
    load_examen(ines::domain::Examen{});
}

void Step5TraceabilityWidget::setup_ui() {
    auto* root_layout = new QVBoxLayout(this);
    root_layout->setContentsMargins(0, 0, 0, 0);
    root_layout->setSpacing(8);

    // Top summary header
    auto* header_frame = new QFrame(this);
    header_frame->setStyleSheet(
        QStringLiteral("QFrame { background: #F1F5F9; border: 1px solid #CBD5E1; border-radius: 6px; padding: 8px; }"));
    auto* header_layout = new QHBoxLayout(header_frame);
    header_layout->setContentsMargins(10, 6, 10, 6);

    exam_summary_label_ = new QLabel(header_frame);
    exam_summary_label_->setStyleSheet(QStringLiteral("QLabel { font-weight: 600; color: #0F172A; border: none; }"));
    exam_summary_label_->setWordWrap(true);

    rtra_status_label_ = new QLabel(header_frame);
    rtra_status_label_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    rtra_status_label_->setStyleSheet(QStringLiteral("QLabel { font-weight: 600; border: none; }"));

    header_layout->addWidget(exam_summary_label_, 1);
    header_layout->addWidget(rtra_status_label_);
    root_layout->addWidget(header_frame);

    // Scrollable main content
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* content = new QWidget(scroll);
    auto* content_layout = new QVBoxLayout(content);
    content_layout->setContentsMargins(2, 2, 6, 6);
    content_layout->setSpacing(12);

    // 0. Renal prevention plan + post-contrast follow-up (R4, R6, R7)
    auto* renal_group = new QGroupBox(
        QStringLiteral("0. Plan de prévention de l'IRA post-contraste && suivi (proposition — validation clinicien)"),
        content);
    renal_group->setObjectName(QStringLiteral("renalPlanGroup"));
    auto* renal_layout = new QVBoxLayout(renal_group);
    renal_plan_label_ = new QLabel(renal_group);
    renal_plan_label_->setWordWrap(true);
    renal_plan_label_->setTextFormat(Qt::RichText);
    renal_layout->addWidget(renal_plan_label_);
    low_kv_accept_check_ = new QCheckBox(
        QStringLiteral("Conseil basse tension discuté avec le radiologue/physicien et retenu (tracé)"), renal_group);
    renal_layout->addWidget(low_kv_accept_check_);

    auto* suivi_row = new QHBoxLayout();
    suivi_creat_spin_ = new QDoubleSpinBox(renal_group);
    suivi_creat_spin_->setRange(0.0, 2000.0);
    suivi_creat_spin_->setDecimals(0);
    suivi_creat_spin_->setSpecialValueText(QStringLiteral("Non renseignée"));
    suivi_creat_spin_->setSuffix(QStringLiteral(" µmol/L"));
    suivi_hours_spin_ = new QDoubleSpinBox(renal_group);
    suivi_hours_spin_->setRange(0.0, 240.0);
    suivi_hours_spin_->setDecimals(0);
    suivi_hours_spin_->setValue(48.0);
    suivi_hours_spin_->setSuffix(QStringLiteral(" h après l'injection"));
    suivi_save_btn_ = new QPushButton(QStringLiteral("Enregistrer la créatinine de contrôle"), renal_group);
    suivi_row->addWidget(new QLabel(QStringLiteral("Créatinine de contrôle :"), renal_group));
    suivi_row->addWidget(suivi_creat_spin_);
    suivi_row->addWidget(suivi_hours_spin_);
    suivi_row->addWidget(suivi_save_btn_);
    suivi_row->addStretch();
    renal_layout->addLayout(suivi_row);
    suivi_result_label_ = new QLabel(renal_group);
    suivi_result_label_->setWordWrap(true);
    suivi_result_label_->setTextFormat(Qt::RichText);
    renal_layout->addWidget(suivi_result_label_);

    renal_layout->addWidget(new QLabel(QStringLiteral("<b>Suivi</b> — créatinines de contrôle en attente :"), renal_group));
    pending_followups_list_ = new QListWidget(renal_group);
    pending_followups_list_->setMaximumHeight(90);
    renal_layout->addWidget(pending_followups_list_);
    content_layout->addWidget(renal_group);

    connect(suivi_save_btn_, &QPushButton::clicked, this, &Step5TraceabilityWidget::save_followup_requested);
    connect(low_kv_accept_check_, &QCheckBox::toggled, this, &Step5TraceabilityWidget::low_kv_acceptance_changed);

    // 1. Administration & Traceability Group
    auto* admin_group = new QGroupBox(
        QStringLiteral("1. Traçabilité de l'administration && pharmacovigilance (R-TRA-01 .. R-TRA-03)"), content);
    auto* admin_grid = new QGridLayout(admin_group);
    admin_grid->setHorizontalSpacing(14);
    admin_grid->setVerticalSpacing(8);

    heure_debut_edit_ = new QLineEdit(admin_group);
    heure_debut_edit_->setPlaceholderText(QStringLiteral("YYYY-MM-DDTHH:MM:SS"));

    numero_lot_edit_ = new QLineEdit(admin_group);
    numero_lot_edit_->setPlaceholderText(QStringLiteral("N° de lot obligatoire (R-TRA-03)"));

    volume_reel_spin_ = new QDoubleSpinBox(admin_group);
    volume_reel_spin_->setRange(0.0, 500.0);
    volume_reel_spin_->setDecimals(1);
    volume_reel_spin_->setSingleStep(5.0);
    volume_reel_spin_->setSuffix(QStringLiteral(" mL"));

    debit_reel_spin_ = new QDoubleSpinBox(admin_group);
    debit_reel_spin_->setRange(0.0, 20.0);
    debit_reel_spin_->setDecimals(1);
    debit_reel_spin_->setSingleStep(0.5);
    debit_reel_spin_->setSuffix(QStringLiteral(" mL/s"));

    relais_saline_reel_spin_ = new QDoubleSpinBox(admin_group);
    relais_saline_reel_spin_->setRange(0.0, 200.0);
    relais_saline_reel_spin_->setDecimals(1);
    relais_saline_reel_spin_->setSingleStep(5.0);
    relais_saline_reel_spin_->setSuffix(QStringLiteral(" mL"));

    calibre_reel_spin_ = new QSpinBox(admin_group);
    calibre_reel_spin_->setRange(12, 26);
    calibre_reel_spin_->setSingleStep(2);
    calibre_reel_spin_->setSuffix(QStringLiteral(" G"));

    hydratation_spin_ = new QDoubleSpinBox(admin_group);
    hydratation_spin_->setRange(0.0, 50.0);
    hydratation_spin_->setDecimals(1);
    hydratation_spin_->setSingleStep(1.0);
    hydratation_spin_->setSuffix(QStringLiteral(" mL/kg"));

    admin_grid->addWidget(new QLabel(QStringLiteral("N° Lot * (R-TRA-03) :"), admin_group), 0, 0);
    admin_grid->addWidget(numero_lot_edit_, 0, 1);
    admin_grid->addWidget(new QLabel(QStringLiteral("Heure début (ISO) :"), admin_group), 0, 2);
    admin_grid->addWidget(heure_debut_edit_, 0, 3);

    admin_grid->addWidget(new QLabel(QStringLiteral("Volume réel * :"), admin_group), 1, 0);
    admin_grid->addWidget(volume_reel_spin_, 1, 1);
    admin_grid->addWidget(new QLabel(QStringLiteral("Débit réel :"), admin_group), 1, 2);
    admin_grid->addWidget(debit_reel_spin_, 1, 3);

    admin_grid->addWidget(new QLabel(QStringLiteral("Relais NaCl réel :"), admin_group), 2, 0);
    admin_grid->addWidget(relais_saline_reel_spin_, 2, 1);
    admin_grid->addWidget(new QLabel(QStringLiteral("Calibre cathéter réel :"), admin_group), 2, 2);
    admin_grid->addWidget(calibre_reel_spin_, 2, 3);

    admin_grid->addWidget(new QLabel(QStringLiteral("Hydratation péri-procédurale :"), admin_group), 3, 0);
    admin_grid->addWidget(hydratation_spin_, 3, 1);

    surveillance_30min_check_ = new QCheckBox(
        QStringLiteral("Surveillance clinique de 30 minutes post-injection effectuée (R-TRA-01 / CIRTACI)"),
        admin_group);
    surveillance_30min_check_->setStyleSheet(QStringLiteral("QCheckBox { font-weight: 600; color: #1E293B; }"));
    admin_grid->addWidget(surveillance_30min_check_, 4, 0, 1, 4);

    incident_survenu_check_ = new QCheckBox(
        QStringLiteral("Incident / effet indésirable survenu (déclenche alerte pharmacovigilance CNPV - R-TRA-02)"),
        admin_group);
    admin_grid->addWidget(incident_survenu_check_, 5, 0, 1, 2);

    grade_ring_messmer_combo_ = new QComboBox(admin_group);
    grade_ring_messmer_combo_->addItem(QStringLiteral("0 - Aucun"), 0);
    grade_ring_messmer_combo_->addItem(QStringLiteral("Grade I - Signes cutanéo-muqueux"), 1);
    grade_ring_messmer_combo_->addItem(QStringLiteral("Grade II - Atteinte multiviscérale modérée"), 2);
    grade_ring_messmer_combo_->addItem(QStringLiteral("Grade III - Bronchospasme / choc"), 3);
    grade_ring_messmer_combo_->addItem(QStringLiteral("Grade IV - Arrêt cardio-respiratoire"), 4);

    admin_grid->addWidget(new QLabel(QStringLiteral("Grade Ring & Messmer (0-4) :"), admin_group), 5, 2);
    admin_grid->addWidget(grade_ring_messmer_combo_, 5, 3);

    incidents_desc_edit_ = new QPlainTextEdit(admin_group);
    incidents_desc_edit_->setMaximumHeight(72);
    incidents_desc_edit_->setPlaceholderText(
        QStringLiteral("Description de l'incident (extravasation, réaction d'hypersensibilité, conduite tenue...)"));
    admin_grid->addWidget(new QLabel(QStringLiteral("Observations / Incidents :"), admin_group), 6, 0, Qt::AlignTop);
    admin_grid->addWidget(incidents_desc_edit_, 6, 1, 1, 3);

    content_layout->addWidget(admin_group);

    // 2. Digital Twin Surveillance CT Group
    auto* twin_group = new QGroupBox(
        QStringLiteral("2. Jumeau Numérique · Surveillance CT — simulation pédagogique, non validée"), content);
    auto* twin_layout = new QVBoxLayout(twin_group);
    twin_layout->setSpacing(10);

    // Injector telemetry row
    auto* telemetry_layout = new QHBoxLayout();
    telemetry_layout->setSpacing(12);

    achieved_flow_spin_ = new QDoubleSpinBox(twin_group);
    achieved_flow_spin_->setRange(0.0, 20.0);
    achieved_flow_spin_->setDecimals(1);
    achieved_flow_spin_->setSingleStep(0.5);
    achieved_flow_spin_->setSpecialValueText(QStringLiteral("Non renseigné"));
    achieved_flow_spin_->setSuffix(QStringLiteral(" mL/s"));

    peak_pressure_spin_ = new QDoubleSpinBox(twin_group);
    peak_pressure_spin_->setRange(0.0, 450.0);
    peak_pressure_spin_->setDecimals(0);
    peak_pressure_spin_->setSingleStep(10.0);
    peak_pressure_spin_->setSpecialValueText(QStringLiteral("Non renseigné"));
    peak_pressure_spin_->setSuffix(QStringLiteral(" PSI"));

    pressure_limit_check_ = new QCheckBox(QStringLiteral("Limite de pression injecteur déclenchée"), twin_group);

    samples_count_label_ = new QLabel(QStringLiteral("Échantillons TAC : 0"), twin_group);
    samples_count_label_->setStyleSheet(QStringLiteral("QLabel { color: #475569; font-weight: 600; }"));

    telemetry_layout->addWidget(new QLabel(QStringLiteral("Débit atteint :"), twin_group));
    telemetry_layout->addWidget(achieved_flow_spin_);
    telemetry_layout->addWidget(new QLabel(QStringLiteral("Pression pic :"), twin_group));
    telemetry_layout->addWidget(peak_pressure_spin_);
    telemetry_layout->addWidget(pressure_limit_check_);
    telemetry_layout->addStretch(1);
    telemetry_layout->addWidget(samples_count_label_);
    twin_layout->addLayout(telemetry_layout);

    // Simulation + CSV + Analyze buttons row
    auto* sim_layout = new QHBoxLayout();
    sim_layout->setSpacing(6);

    auto* sim_nominal_btn = new QPushButton(QStringLiteral("Simuler Nominal"), twin_group);
    auto* sim_extrav_btn = new QPushButton(QStringLiteral("Extravasation"), twin_group);
    auto* sim_obstruct_btn = new QPushButton(QStringLiteral("Obstruction"), twin_group);
    auto* sim_low_co_btn = new QPushButton(QStringLiteral("Bas Débit Cardiaque"), twin_group);
    auto* sim_timing_btn = new QPushButton(QStringLiteral("Décalage Timing"), twin_group);
    auto* import_csv_btn = new QPushButton(QStringLiteral("Importer CSV (t,HU)"), twin_group);
    auto* analyze_btn = new QPushButton(QStringLiteral("Analyser la courbe CT"), twin_group);
    analyze_btn->setStyleSheet(
        QStringLiteral("QPushButton { background: #1D4ED8; color: white; font-weight: 600; padding: 6px 12px; border-radius: 4px; }"
                       "QPushButton:hover { background: #1E40AF; }"));

    sim_layout->addWidget(sim_nominal_btn);
    sim_layout->addWidget(sim_extrav_btn);
    sim_layout->addWidget(sim_obstruct_btn);
    sim_layout->addWidget(sim_low_co_btn);
    sim_layout->addWidget(sim_timing_btn);
    sim_layout->addStretch(1);
    sim_layout->addWidget(import_csv_btn);
    sim_layout->addWidget(analyze_btn);
    twin_layout->addLayout(sim_layout);

    // Custom QPainter TAC chart
    tac_chart_ = new TacChartWidget(twin_group);
    twin_layout->addWidget(tac_chart_);

    // Diagnostic banner & recommended clinical actions
    diagnostic_banner_ = new QFrame(twin_group);
    diagnostic_banner_->setFrameShape(QFrame::StyledPanel);
    diagnostic_banner_->setStyleSheet(
        QStringLiteral("QFrame { background: #F8FAFC; border: 1px solid #CBD5E1; border-radius: 6px; padding: 8px; }"));
    auto* diag_layout = new QVBoxLayout(diagnostic_banner_);
    diag_layout->setContentsMargins(10, 8, 10, 8);
    diag_layout->setSpacing(4);

    diagnostic_title_label_ = new QLabel(
        QStringLiteral("En attente d'analyse de la courbe d'atténuation artérielle."), diagnostic_banner_);
    diagnostic_title_label_->setStyleSheet(QStringLiteral("QLabel { font-size: 13px; font-weight: 700; color: #334155; border: none; }"));
    diagnostic_title_label_->setWordWrap(true);

    diagnostic_metrics_label_ = new QLabel(diagnostic_banner_);
    diagnostic_metrics_label_->setStyleSheet(QStringLiteral("QLabel { font-size: 12px; color: #475569; border: none; }"));
    diagnostic_metrics_label_->setWordWrap(true);

    diagnostic_actions_label_ = new QLabel(diagnostic_banner_);
    diagnostic_actions_label_->setStyleSheet(QStringLiteral("QLabel { font-size: 12px; color: #1E293B; border: none; }"));
    diagnostic_actions_label_->setWordWrap(true);

    diag_layout->addWidget(diagnostic_title_label_);
    diag_layout->addWidget(diagnostic_metrics_label_);
    diag_layout->addWidget(diagnostic_actions_label_);
    twin_layout->addWidget(diagnostic_banner_);

    content_layout->addWidget(twin_group);
    scroll->setWidget(content);
    root_layout->addWidget(scroll, 1);

    // Bottom action bar
    auto* actions_bar = new QHBoxLayout();
    actions_bar->setContentsMargins(4, 4, 4, 4);
    actions_bar->setSpacing(8);

    save_btn_ = new QPushButton(QStringLiteral("Enregistrer Traçabilité"), this);
    save_btn_->setStyleSheet(
        QStringLiteral("QPushButton { background: #15803D; color: white; font-weight: 600; padding: 7px 14px; border-radius: 4px; }"
                       "QPushButton:hover { background: #166534; }"));

    export_pdf_btn_ = new QPushButton(QStringLiteral("Exporter PDF (Traçabilité)"), this);
    export_fhir_btn_ = new QPushButton(QStringLiteral("Exporter FHIR R4 (.json)"), this);
    export_cnpv_btn_ = new QPushButton(QStringLiteral("Exporter Fiche CNPV (.txt)"), this);

    actions_bar->addWidget(save_btn_);
    actions_bar->addStretch(1);
    actions_bar->addWidget(export_pdf_btn_);
    actions_bar->addWidget(export_fhir_btn_);
    actions_bar->addWidget(export_cnpv_btn_);
    root_layout->addLayout(actions_bar);

    // Connections
    connect(numero_lot_edit_, &QLineEdit::textChanged, this, &Step5TraceabilityWidget::on_lot_or_volume_changed);
    connect(volume_reel_spin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &Step5TraceabilityWidget::on_lot_or_volume_changed);
    connect(incident_survenu_check_, &QCheckBox::toggled, this, &Step5TraceabilityWidget::on_incident_toggled);

    connect(sim_nominal_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_simulate_nominal);
    connect(sim_extrav_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_simulate_extravasation);
    connect(sim_obstruct_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_simulate_obstruction);
    connect(sim_low_co_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_simulate_low_co);
    connect(sim_timing_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_simulate_timing_mismatch);
    connect(import_csv_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_import_csv);
    connect(analyze_btn, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_analyze_twin);

    connect(save_btn_, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_save_clicked);
    connect(export_pdf_btn_, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_export_pdf);
    connect(export_fhir_btn_, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_export_fhir);
    connect(export_cnpv_btn_, &QPushButton::clicked, this, &Step5TraceabilityWidget::on_export_cnpv);
}

void Step5TraceabilityWidget::load_examen(const ines::domain::Examen& examen) {
    examen_ = examen;
    {
        const QSignalBlocker b1(suivi_creat_spin_);
        const QSignalBlocker b2(suivi_hours_spin_);
        const QSignalBlocker b3(low_kv_accept_check_);
        suivi_creat_spin_->setValue(examen_.suivi.creatinine_controle_umol_l.value_or(0.0));
        suivi_hours_spin_->setValue(examen_.suivi.heures_apres_injection > 0.0 ? examen_.suivi.heures_apres_injection
                                                                                : 48.0);
        low_kv_accept_check_->setChecked(examen_.conseil_bas_kv_accepte);
    }
    refresh_renal_plan();

    const QString patient_name = examen_.patient.nom_complet.empty()
                                     ? QStringLiteral("Patient non renseigné")
                                     : QString::fromStdString(examen_.patient.nom_complet);
    const QString ipp = examen_.patient.identifiant_patient.empty()
                            ? QStringLiteral("—")
                            : QString::fromStdString(examen_.patient.identifiant_patient);
    const QString prod_name = examen_.produit.has_value()
                                  ? QString::fromStdString(examen_.produit->nom)
                                  : QStringLiteral("Produit non sélectionné");
    exam_summary_label_->setText(
        QStringLiteral("%1 (IPP : %2)  |  %3  |  Produit : %4")
            .arg(patient_name, ipp, exam_type_label_fr(examen_.type), prod_name));

    produit_id_ = examen_.produit.has_value() ? examen_.produit->id : std::string{};

    if (examen_.injection.has_value()) {
        const auto& inj = *examen_.injection;
        injection_id_ = inj.id.empty()
                            ? (examen_.id.empty() ? "inj-1" : ("inj-" + examen_.id))
                            : inj.id;
        if (inj.produit_id.size() > 0) {
            produit_id_ = inj.produit_id;
        }
        heure_debut_edit_->setText(
            inj.heure_debut_iso.empty()
                ? QDateTime::currentDateTime().toString(Qt::ISODate)
                : QString::fromStdString(inj.heure_debut_iso));

        const std::string prefill_lot =
            !inj.numero_lot.empty()
                ? inj.numero_lot
                : (examen_.produit.has_value() ? examen_.produit->lot.numero_lot : std::string{});
        numero_lot_edit_->setText(QString::fromStdString(prefill_lot));

        volume_reel_spin_->setValue(inj.volume_reel_ml > 0.0 ? inj.volume_reel_ml : examen_.protocole.volume_ml);
        debit_reel_spin_->setValue(inj.debit_reel_ml_s > 0.0 ? inj.debit_reel_ml_s : examen_.protocole.debit_ml_s);
        relais_saline_reel_spin_->setValue(inj.relais_saline_reel_ml);
        calibre_reel_spin_->setValue(inj.calibre_reel_g > 0 ? inj.calibre_reel_g : examen_.protocole.calibre_g);
        hydratation_spin_->setValue(inj.hydratation_ml_kg);
        surveillance_30min_check_->setChecked(inj.surveillance_30min_effectuee);
        incident_survenu_check_->setChecked(inj.incident_survenu);

        const int grade_idx = grade_ring_messmer_combo_->findData(std::clamp(inj.grade_ring_messmer_incident, 0, 4));
        grade_ring_messmer_combo_->setCurrentIndex(grade_idx >= 0 ? grade_idx : 0);
        incidents_desc_edit_->setPlainText(QString::fromStdString(inj.incidents_description));

        achieved_flow_spin_->setValue(inj.injector_telemetry.achieved_flow_ml_s.value_or(0.0));
        peak_pressure_spin_->setValue(inj.injector_telemetry.peak_pressure_psi.value_or(0.0));
        pressure_limit_check_->setChecked(inj.injector_telemetry.pressure_limit_triggered);

        tac_samples_ = inj.tac_samples;
        twin_report_ = inj.twin_report;
    } else {
        injection_id_ = examen_.id.empty() ? "inj-1" : ("inj-" + examen_.id);
        heure_debut_edit_->setText(QDateTime::currentDateTime().toString(Qt::ISODate));
        numero_lot_edit_->setText(
            examen_.produit.has_value()
                ? QString::fromStdString(examen_.produit->lot.numero_lot)
                : QString{});

        volume_reel_spin_->setValue(examen_.protocole.volume_ml);
        debit_reel_spin_->setValue(examen_.protocole.debit_ml_s);
        relais_saline_reel_spin_->setValue(examen_.protocole.relais_saline_ml);
        calibre_reel_spin_->setValue(examen_.protocole.calibre_g > 0 ? examen_.protocole.calibre_g : 18);
        hydratation_spin_->setValue(0.0);
        surveillance_30min_check_->setChecked(false);
        incident_survenu_check_->setChecked(false);
        grade_ring_messmer_combo_->setCurrentIndex(0);
        incidents_desc_edit_->clear();

        achieved_flow_spin_->setValue(0.0);
        peak_pressure_spin_->setValue(0.0);
        pressure_limit_check_->setChecked(false);

        tac_samples_.clear();
        twin_report_.reset();
    }

    on_incident_toggled(incident_survenu_check_->isChecked());
    update_rtra_status();
    samples_count_label_->setText(
        QStringLiteral("Échantillons TAC : %1").arg(static_cast<int>(tac_samples_.size())));

    refresh_expected_curve();
    update_twin_banner(twin_report_);
}

ines::domain::Injection Step5TraceabilityWidget::current_injection() const {
    ines::domain::Injection inj;
    inj.id = injection_id_;
    inj.heure_debut_iso = heure_debut_edit_->text().trimmed().toStdString();
    inj.volume_reel_ml = volume_reel_spin_->value();
    inj.debit_reel_ml_s = debit_reel_spin_->value();
    inj.relais_saline_reel_ml = relais_saline_reel_spin_->value();
    inj.calibre_reel_g = calibre_reel_spin_->value();
    inj.hydratation_ml_kg = hydratation_spin_->value();
    inj.produit_id = produit_id_;
    inj.numero_lot = numero_lot_edit_->text().trimmed().toStdString();
    inj.surveillance_30min_effectuee = surveillance_30min_check_->isChecked();
    inj.incident_survenu = incident_survenu_check_->isChecked();
    inj.grade_ring_messmer_incident =
        inj.incident_survenu ? grade_ring_messmer_combo_->currentData().toInt() : 0;
    inj.incidents_description = incidents_desc_edit_->toPlainText().trimmed().toStdString();
    inj.tac_samples = tac_samples_;
    inj.injector_telemetry = current_telemetry();
    inj.twin_report = twin_report_;
    return inj;
}

ines::ai::PatientTwinInput Step5TraceabilityWidget::build_twin_patient_input() const {
    const double weight = examen_.patient.poids_kg > 0.0 ? examen_.patient.poids_kg : 72.0;
    const double height =
        (examen_.patient.taille_cm.has_value() && *examen_.patient.taille_cm > 0.0)
            ? *examen_.patient.taille_cm
            : 170.0;
    const char sex = (examen_.patient.sexe == ines::domain::Sexe::MASCULIN) ? 'M' : 'F';
    const auto hemo = examen_.patient.dossier.insuffisance_cardiaque
                          ? ines::ai::HemodynamicState::HEART_FAILURE_LOW_CO
                          : ines::ai::HemodynamicState::NORMAL;
    return ines::ai::PatientTwinInput{
        static_cast<double>(std::max(0, examen_.patient.age_ans)),
        sex,
        weight,
        height,
        hemo,
        42.0
    };
}

ines::ai::PlannedProtocolInput Step5TraceabilityWidget::build_twin_protocol_input() const {
    std::string exam_type = "AUTRE_CT";
    if (examen_.type == ines::domain::TypeExamen::CTP) {
        exam_type = "CTP";
    } else if (examen_.type == ines::domain::TypeExamen::TSA_CTA) {
        exam_type = "TSA_CTA";
    }

    const double vol = examen_.protocole.volume_ml > 0.0
                           ? examen_.protocole.volume_ml
                           : (volume_reel_spin_->value() > 0.0 ? volume_reel_spin_->value() : 50.0);
    const double flow = examen_.protocole.debit_ml_s > 0.0
                            ? examen_.protocole.debit_ml_s
                            : (debit_reel_spin_->value() > 0.0 ? debit_reel_spin_->value() : 4.5);
    const double conc =
        (examen_.produit.has_value() && examen_.produit->concentration_mg_i_ml > 0.0)
            ? examen_.produit->concentration_mg_i_ml
            : (examen_.protocole.concentration_min_mg_i_ml > 0.0
                   ? examen_.protocole.concentration_min_mg_i_ml
                   : 350.0);
    const double chaser = std::max(0.0, examen_.protocole.relais_saline_ml);
    const int gauge = examen_.protocole.calibre_g > 0 ? examen_.protocole.calibre_g : 18;
    const double window_s =
        examen_.protocole.duree_acquisition_s > 0.0 ? examen_.protocole.duree_acquisition_s : 40.0;

    return ines::ai::PlannedProtocolInput{exam_type, vol, flow, conc, chaser, gauge, window_s};
}

ines::ai::InjectorTelemetry Step5TraceabilityWidget::current_telemetry() const {
    ines::ai::InjectorTelemetry tel;
    if (achieved_flow_spin_->value() > 0.0) {
        tel.achieved_flow_ml_s = achieved_flow_spin_->value();
    }
    if (peak_pressure_spin_->value() > 0.0) {
        tel.peak_pressure_psi = peak_pressure_spin_->value();
    }
    tel.pressure_limit_triggered = pressure_limit_check_->isChecked();
    return tel;
}

ines::domain::Examen Step5TraceabilityWidget::build_examen_snapshot() const {
    ines::domain::Examen snap = examen_;
    snap.workflow_step = "TRACABILITE";
    snap.injection = current_injection();
    snap.suivi = current_suivi();
    snap.conseil_bas_kv_accepte = low_kv_accepted();
    return snap;
}

void Step5TraceabilityWidget::refresh_expected_curve() {
    try {
        const auto p_in = build_twin_patient_input();
        const auto proto_in = build_twin_protocol_input();
        expected_profile_ = ines::ai::PatientDigitalTwin::build_curve(p_in, proto_in, 1.0);
        tac_chart_->set_curves(*expected_profile_, tac_samples_, twin_report_);
    } catch (const std::exception&) {
        expected_profile_.reset();
        tac_chart_->clear();
    }
}

void Step5TraceabilityWidget::run_simulation(SimScenario scenario) {
    try {
        const auto p_in = build_twin_patient_input();
        const auto proto_in = build_twin_protocol_input();
        const auto exp = ines::ai::PatientDigitalTwin::build_curve(p_in, proto_in, 1.0);
        expected_profile_ = exp;

        const double dt = 2.0;
        const double baseline = p_in.baseline_arterial_hu;
        std::vector<ines::ai::TacSample> sim;
        for (double t = 0.0; t <= proto_in.acquisition_window_s + 1e-6; t += dt) {
            const double exp_hu = ines::ai::PatientDigitalTwin::interp_expected(exp, t);
            const double delta = std::max(0.0, exp_hu - baseline);
            double hu = baseline;

            switch (scenario) {
                case SimScenario::Nominal: {
                    const double jitter = std::sin(t * 0.65) * 3.0;
                    hu = std::max(25.0, exp_hu + jitter);
                    break;
                }
                case SimScenario::Extravasation: {
                    hu = baseline + 0.06 * delta + std::cos(t * 0.5) * 2.0;
                    break;
                }
                case SimScenario::Obstruction: {
                    hu = baseline + 0.52 * delta;
                    break;
                }
                case SimScenario::LowCardiacOutput: {
                    const double t_shift = exp.expected_bat_s + (t - (exp.expected_bat_s + 7.5)) / 1.65;
                    const double shifted_exp = ines::ai::PatientDigitalTwin::interp_expected(exp, t_shift);
                    hu = baseline + 0.76 * std::max(0.0, shifted_exp - baseline);
                    break;
                }
                case SimScenario::TimingMismatch: {
                    const double early_exp = ines::ai::PatientDigitalTwin::interp_expected(exp, t + 9.0);
                    hu = early_exp;
                    break;
                }
            }
            sim.push_back(ines::ai::TacSample{t, hu});
        }

        // Set coherent injector telemetry for the simulated scenario
        switch (scenario) {
            case SimScenario::Nominal:
                achieved_flow_spin_->setValue(proto_in.flow_rate_ml_s);
                peak_pressure_spin_->setValue(185.0);
                pressure_limit_check_->setChecked(false);
                break;
            case SimScenario::Extravasation:
                achieved_flow_spin_->setValue(std::max(0.5, proto_in.flow_rate_ml_s * 0.55));
                peak_pressure_spin_->setValue(310.0);
                pressure_limit_check_->setChecked(true);
                break;
            case SimScenario::Obstruction:
                achieved_flow_spin_->setValue(std::max(0.5, proto_in.flow_rate_ml_s * 0.70));
                peak_pressure_spin_->setValue(285.0);
                pressure_limit_check_->setChecked(false);
                break;
            case SimScenario::LowCardiacOutput:
                achieved_flow_spin_->setValue(proto_in.flow_rate_ml_s);
                peak_pressure_spin_->setValue(195.0);
                pressure_limit_check_->setChecked(false);
                break;
            case SimScenario::TimingMismatch:
                achieved_flow_spin_->setValue(proto_in.flow_rate_ml_s);
                peak_pressure_spin_->setValue(190.0);
                pressure_limit_check_->setChecked(false);
                break;
        }

        tac_samples_ = std::move(sim);
        samples_count_label_->setText(
            QStringLiteral("Échantillons TAC : %1").arg(static_cast<int>(tac_samples_.size())));
        on_analyze_twin();
    } catch (const std::exception& ex) {
        QMessageBox::warning(
            this,
            QStringLiteral("Simulation Jumeau Numérique"),
            QString::fromUtf8(ex.what()));
    }
}

void Step5TraceabilityWidget::update_twin_banner(
    const std::optional<ines::ai::TwinSurveillanceReport>& report) {

    if (!report.has_value()) {
        diagnostic_banner_->setStyleSheet(
            QStringLiteral("QFrame { background: #F8FAFC; border: 1px solid #CBD5E1; border-radius: 6px; padding: 8px; }"));
        diagnostic_title_label_->setStyleSheet(
            QStringLiteral("QLabel { font-size: 13px; font-weight: 700; color: #334155; border: none; }"));
        diagnostic_title_label_->setText(
            QStringLiteral("En attente d'analyse de la courbe d'atténuation artérielle."));
        diagnostic_metrics_label_->clear();
        diagnostic_actions_label_->clear();
        return;
    }

    const auto& r = *report;
    QString bg = QStringLiteral("#F0FDF4");
    QString border = QStringLiteral("#16A34A");
    QString title_color = QStringLiteral("#166534");
    if (r.severity == "CRITICAL") {
        bg = QStringLiteral("#FEF2F2");
        border = QStringLiteral("#DC2626");
        title_color = QStringLiteral("#991B1B");
    } else if (r.severity == "WARNING") {
        bg = QStringLiteral("#FFFBEB");
        border = QStringLiteral("#D97706");
        title_color = QStringLiteral("#92400E");
    }

    diagnostic_banner_->setStyleSheet(
        QStringLiteral("QFrame { background: %1; border: 2px solid %2; border-radius: 6px; padding: 8px; }")
            .arg(bg, border));
    diagnostic_title_label_->setStyleSheet(
        QStringLiteral("QLabel { font-size: 13px; font-weight: 700; color: %1; border: none; }")
            .arg(title_color));

    diagnostic_title_label_->setText(
        QStringLiteral("[%1] %2  —  Confiance : %3 %")
            .arg(QString::fromStdString(r.severity),
                 twin_diagnosis_title_fr(r.diagnosis),
                 QString::number(r.confidence * 100.0, 'f', 0)));

    const QString bat_obs_str =
        r.observed_bat_s.has_value()
            ? QStringLiteral("%1 s").arg(QString::number(*r.observed_bat_s, 'f', 1))
            : QStringLiteral("Non atteint");
    const QString bat_delay_str =
        r.observed_bat_s.has_value()
            ? QStringLiteral("%1%2 s")
                  .arg(r.bat_delay_s >= 0.0 ? QStringLiteral("+") : QStringLiteral(""))
                  .arg(QString::number(r.bat_delay_s, 'f', 1))
            : QStringLiteral("N/A");

    diagnostic_metrics_label_->setText(
        QStringLiteral("Pic ΔHU : %1 % (%2 / %3 UH)  |  AUC : %4 %  |  BAT obs. : %5 (ΔBAT %6)  |  TTP : %7 s  |  FWHM ×%8  |  RMSE : %9 UH%10")
            .arg(QString::number(r.peak_ratio * 100.0, 'f', 0))
            .arg(QString::number(r.observed_delta_hu_peak, 'f', 0))
            .arg(QString::number(r.expected.expected_delta_hu_peak, 'f', 0))
            .arg(QString::number(r.auc_ratio * 100.0, 'f', 0))
            .arg(bat_obs_str)
            .arg(bat_delay_str)
            .arg(QString::number(r.observed_ttp_s, 'f', 1))
            .arg(QString::number(r.fwhm_ratio, 'f', 2))
            .arg(QString::number(r.rmse_hu, 'f', 1))
            .arg(r.truncated_at_end ? QStringLiteral("  |  Courbe tronquée") : QStringLiteral("")));

    QStringList action_lines;
    for (const auto& act : r.recommended_actions) {
        action_lines.append(QStringLiteral("• ") + QString::fromStdString(act));
    }
    diagnostic_actions_label_->setText(action_lines.join(QStringLiteral("\n")));
}

void Step5TraceabilityWidget::update_rtra_status() {
    const bool lot_ok = !numero_lot_edit_->text().trimmed().isEmpty();
    const bool vol_ok = volume_reel_spin_->value() > 0.0;

    if (lot_ok && vol_ok) {
        numero_lot_edit_->setStyleSheet(QString{});
        rtra_status_label_->setStyleSheet(QStringLiteral("QLabel { color: #15803D; font-weight: 700; border: none; }"));
        rtra_status_label_->setText(QStringLiteral("✓ R-TRA-03 conforme"));
    } else {
        if (!lot_ok) {
            numero_lot_edit_->setStyleSheet(QStringLiteral("QLineEdit { border: 1.5px solid #DC2626; background: #FEF2F2; }"));
        } else {
            numero_lot_edit_->setStyleSheet(QString{});
        }
        rtra_status_label_->setStyleSheet(QStringLiteral("QLabel { color: #DC2626; font-weight: 700; border: none; }"));
        rtra_status_label_->setText(QStringLiteral("⚠ R-TRA-03 : Lot et volume réel requis"));
    }
}

void Step5TraceabilityWidget::on_lot_or_volume_changed() {
    update_rtra_status();
}

void Step5TraceabilityWidget::on_incident_toggled(bool checked) {
    grade_ring_messmer_combo_->setEnabled(checked);
    if (!checked) {
        grade_ring_messmer_combo_->setCurrentIndex(0);
    } else if (grade_ring_messmer_combo_->currentIndex() == 0) {
        grade_ring_messmer_combo_->setCurrentIndex(1);
    }
}

void Step5TraceabilityWidget::on_simulate_nominal() {
    run_simulation(SimScenario::Nominal);
}

void Step5TraceabilityWidget::on_simulate_extravasation() {
    run_simulation(SimScenario::Extravasation);
}

void Step5TraceabilityWidget::on_simulate_obstruction() {
    run_simulation(SimScenario::Obstruction);
}

void Step5TraceabilityWidget::on_simulate_low_co() {
    run_simulation(SimScenario::LowCardiacOutput);
}

void Step5TraceabilityWidget::on_simulate_timing_mismatch() {
    run_simulation(SimScenario::TimingMismatch);
}

void Step5TraceabilityWidget::on_import_csv() {
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Importer courbe TAC (temps_s, HU)"),
        QString{},
        QStringLiteral("Fichiers CSV (*.csv *.txt);;Tous les fichiers (*)"));
    if (path.isEmpty()) {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(
            this,
            QStringLiteral("Erreur d'importation"),
            QStringLiteral("Impossible d'ouvrir le fichier : %1").arg(path));
        return;
    }

    std::vector<ines::ai::TacSample> loaded;
    QTextStream in(&file);
    const QRegularExpression sep_re(QStringLiteral("[,;\\t ]+"));

    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QStringList parts = line.split(sep_re, Qt::SkipEmptyParts);
        if (parts.size() < 2) {
            continue;
        }
        bool ok_t = false;
        bool ok_hu = false;
        const double t = parts[0].toDouble(&ok_t);
        const double hu = parts[1].toDouble(&ok_hu);
        if (ok_t && ok_hu && std::isfinite(t) && std::isfinite(hu)) {
            loaded.push_back(ines::ai::TacSample{t, hu});
        }
    }

    if (loaded.size() < 4) {
        QMessageBox::warning(
            this,
            QStringLiteral("CSV invalide"),
            QStringLiteral("Au moins 4 paires numériques valides (temps_s, HU) sont requises."));
        return;
    }

    std::stable_sort(loaded.begin(), loaded.end(), [](const auto& a, const auto& b) {
        return a.time_s < b.time_s;
    });
    tac_samples_ = std::move(loaded);
    samples_count_label_->setText(
        QStringLiteral("Échantillons TAC : %1").arg(static_cast<int>(tac_samples_.size())));
    on_analyze_twin();
}

void Step5TraceabilityWidget::on_analyze_twin() {
    if (tac_samples_.size() < 4) {
        QMessageBox::information(
            this,
            QStringLiteral("Données insuffisantes"),
            QStringLiteral("Importez un CSV (t,HU) d'au moins 4 points ou utilisez un bouton de simulation rapide."));
        return;
    }

    try {
        const auto p_in = build_twin_patient_input();
        const auto proto_in = build_twin_protocol_input();
        const auto tel = current_telemetry();
        auto rep = ines::ai::PatientDigitalTwin::diagnose(p_in, proto_in, tac_samples_, tel);
        expected_profile_ = rep.expected;
        twin_report_ = rep;
        tac_chart_->set_curves(rep.expected, tac_samples_, twin_report_);
        update_twin_banner(twin_report_);
    } catch (const std::exception& ex) {
        QMessageBox::warning(
            this,
            QStringLiteral("Erreur Jumeau Numérique"),
            QString::fromUtf8(ex.what()));
    }
}

void Step5TraceabilityWidget::on_save_clicked() {
    update_rtra_status();
    if (numero_lot_edit_->text().trimmed().isEmpty()) {
        numero_lot_edit_->setFocus();
    }
    emit save_traceability_requested();
}

ines::domain::SuiviRenal Step5TraceabilityWidget::current_suivi() const {
    ines::domain::SuiviRenal s = examen_.suivi;
    if (suivi_creat_spin_->value() > 0.0) {
        s.creatinine_controle_umol_l = suivi_creat_spin_->value();
        s.heures_apres_injection = suivi_hours_spin_->value();
    } else {
        s.creatinine_controle_umol_l.reset();
    }
    return s;
}

bool Step5TraceabilityWidget::low_kv_accepted() const {
    return low_kv_accept_check_->isChecked();
}

void Step5TraceabilityWidget::set_pending_followups(const QStringList& lines) {
    pending_followups_list_->clear();
    if (lines.isEmpty()) {
        pending_followups_list_->addItem(QStringLiteral("Aucun contrôle en attente."));
        return;
    }
    pending_followups_list_->addItems(lines);
}

void Step5TraceabilityWidget::refresh_renal_plan() {
    const auto plan = ines::renal::plan_prevention(examen_);
    QString html = QStringLiteral("<ul style='margin:0'>");
    for (const auto& l : plan.lignes) {
        html += QStringLiteral("<li>%1 <span style='color:#64748b'>[%2]</span></li>")
                    .arg(QString::fromStdString(l.texte).toHtmlEscaped(),
                         QString::fromStdString(l.source_key).toHtmlEscaped());
    }
    html += QStringLiteral("</ul>");
    renal_plan_label_->setText(html);
    low_kv_accept_check_->setVisible(plan.conseil_bas_kv);

    const auto& base = examen_.patient.dossier.bilan_renal.creatinine_umol_l;
    if (!examen_.suivi.creatinine_controle_umol_l.has_value()) {
        suivi_result_label_->setText(plan.suivi_creatinine
                                         ? QStringLiteral("<b style='color:#b45309'>Contrôle à 48–72 h à programmer.</b>")
                                         : QString());
    } else if (!base.has_value()) {
        suivi_result_label_->setText(QStringLiteral(
            "Pas de créatinine pré-examen : la comparaison KDIGO est impossible (valeur de référence manquante)."));
    } else {
        const auto r = ines::renal::evaluer_suivi_post_contraste(*base, *examen_.suivi.creatinine_controle_umol_l,
                                                                 examen_.suivi.heures_apres_injection);
        suivi_result_label_->setText(
            r.ira ? QStringLiteral("<b style='color:#b42318'>IRA associée au produit de contraste (CA-AKI), stade %1 — "
                                   "causalité non établie (×%2, +%3 µmol/L).</b>")
                        .arg(r.stade)
                        .arg(r.ratio, 0, 'f', 2)
                        .arg(r.delta_umol_l, 0, 'f', 0)
                  : QStringLiteral("<b style='color:#027a48'>Pas d'IRA post-contraste (×%1, +%2 µmol/L).</b>")
                        .arg(r.ratio, 0, 'f', 2)
                        .arg(r.delta_umol_l, 0, 'f', 0));
    }
}

void Step5TraceabilityWidget::on_export_pdf() {
    const ines::domain::Examen snap = build_examen_snapshot();
    const QString default_name =
        QStringLiteral("rapport_tracabilite_%1.pdf")
            .arg(snap.id.empty() ? QStringLiteral("examen") : QString::fromStdString(snap.id));

    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Exporter le rapport PDF de traçabilité"),
        default_name,
        QStringLiteral("Documents PDF (*.pdf)"));
    if (path.isEmpty()) {
        return;
    }

    const QString final_path = path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)
                                   ? path
                                   : (path + QStringLiteral(".pdf"));

    // Render chart snapshot as embedded PNG for crisp hospital PDF report
    QString chart_img_html;
    if (expected_profile_.has_value()) {
        const QPixmap pix = tac_chart_->grab();
        QByteArray png_bytes;
        QBuffer buf(&png_bytes);
        buf.open(QIODevice::WriteOnly);
        pix.save(&buf, "PNG");
        chart_img_html = QStringLiteral(
            "<p style='text-align:center;'><img src='data:image/png;base64,%1' width='620'/></p>")
            .arg(QString::fromLatin1(png_bytes.toBase64()));
    }

    auto esc = [](const std::string& s) -> QString {
        return QString::fromStdString(s).toHtmlEscaped();
    };

    const auto& pat = snap.patient;
    const auto& inj = *snap.injection;
    const QString edfg_str =
        pat.dossier.bilan_renal.edfg_relatif.has_value()
            ? QStringLiteral("%1 mL/min/1,73 m²")
                  .arg(QString::number(*pat.dossier.bilan_renal.edfg_relatif, 'f', 1))
            : QStringLiteral("Non disponible");

    QString rules_rows;
    if (snap.evaluations.empty()) {
        rules_rows = QStringLiteral("<tr><td colspan='4'>Aucune alerte clinique enregistrée.</td></tr>");
    } else {
        for (const auto& ev : snap.evaluations) {
            const QString ack = ev.acquittee
                                    ? (ev.derogation ? QStringLiteral("Dérogation") : QStringLiteral("Acquittée"))
                                    : QStringLiteral("Active");
            rules_rows += QStringLiteral(
                "<tr><td>%1</td><td>%2</td><td>%3</td><td>%4 %5</td></tr>")
                .arg(esc(ev.regle_code + (ev.version.empty() ? "" : " v" + ev.version) +
                         (ev.source_key.empty() ? "" : " [" + ev.source_key + "]")),
                     niveau_alerte_fr(ev.niveau),
                     esc(ev.message_fr),
                     ack,
                     ev.motif_acquittement.empty() ? QString{} : QStringLiteral("(%1)").arg(esc(ev.motif_acquittement)));
        }
    }

    QString plan_html = QStringLiteral("<h2>Plan de prévention de l'IRA post-contraste (proposition)</h2><ul>");
    for (const auto& l : ines::renal::plan_prevention(snap).lignes) {
        plan_html += QStringLiteral("<li>%1 [%2]</li>").arg(esc(l.texte), esc(l.source_key));
    }
    plan_html += QStringLiteral("</ul>");
    if (snap.suivi.creatinine_controle_umol_l.has_value()) {
        plan_html += QStringLiteral("<p><b>Créatinine de contrôle :</b> %1 µmol/L à %2 h</p>")
                         .arg(QString::number(*snap.suivi.creatinine_controle_umol_l, 'f', 0),
                              QString::number(snap.suivi.heures_apres_injection, 'f', 0));
    }
    if (snap.conseil_bas_kv_accepte) {
        plan_html += QStringLiteral("<p>Conseil basse tension discuté et retenu par le clinicien.</p>");
    }

    QString twin_html;
    if (inj.twin_report.has_value()) {
        const auto& r = *inj.twin_report;
        QString actions_html;
        for (const auto& a : r.recommended_actions) {
            actions_html += QStringLiteral("<li>%1</li>").arg(esc(a));
        }
        twin_html = QStringLiteral(
            "<h2>5. Surveillance CT — Jumeau Numérique (PatientDigitalTwin)</h2>"
            "<p><b>Diagnostic :</b> [%1] %2 (Confiance : %3 %)</p>"
            "<p><b>Métriques :</b> Pic ΔHU = %4 % (%5 / %6 UH) · AUC = %7 % · ΔBAT = %8 s · FWHM ×%9 · RMSE = %10 UH</p>"
            "<ul>%11</ul>%12")
            .arg(QString::fromStdString(r.severity).toHtmlEscaped(),
                 twin_diagnosis_title_fr(r.diagnosis).toHtmlEscaped(),
                 QString::number(r.confidence * 100.0, 'f', 0),
                 QString::number(r.peak_ratio * 100.0, 'f', 0),
                 QString::number(r.observed_delta_hu_peak, 'f', 0),
                 QString::number(r.expected.expected_delta_hu_peak, 'f', 0),
                 QString::number(r.auc_ratio * 100.0, 'f', 0),
                 QString::number(r.bat_delay_s, 'f', 1),
                 QString::number(r.fwhm_ratio, 'f', 2),
                 QString::number(r.rmse_hu, 'f', 1),
                 actions_html,
                 chart_img_html);
    } else {
        twin_html = QStringLiteral("<h2>5. Surveillance CT — Jumeau Numérique</h2><p>Analyse TAC non exécutée.</p>%1")
                        .arg(chart_img_html);
    }

    const QString html = QStringLiteral(
        "<html><head><style>"
        "body { font-family: 'Liberation Sans', 'DejaVu Sans', Arial, sans-serif; font-size: 9.5pt; color: #0F172A; }"
        "h1 { font-size: 14pt; color: #1E3A8A; border-bottom: 2px solid #1E3A8A; padding-bottom: 4px; }"
        "h2 { font-size: 11pt; color: #1E40AF; margin-top: 12px; margin-bottom: 4px; }"
        "table { width: 100%; border-collapse: collapse; margin-top: 4px; }"
        "th, td { border: 1px solid #CBD5E1; padding: 4px 6px; text-align: left; font-size: 8.8pt; }"
        "th { background-color: #F1F5F9; font-weight: bold; }"
        ".meta { color: #475569; font-size: 8.5pt; }"
        "</style></head><body>"
        "<h1>INES-CDSS · Fiche Hospitalière de Traçabilité &amp; Surveillance CT</h1>"
        "<p class='meta'>Édité le %1  |  Examen : %2  |  Statut : %3  |  Urgence vitale : %4</p>"
        "<h2>1. Identification Patient</h2>"
        "<table>"
        "<tr><th>IPP / Identifiant</th><td>%5</td><th>Nom complet</th><td>%6</td></tr>"
        "<tr><th>Âge / Sexe</th><td>%7 ans / %8</td><th>Poids / Taille</th><td>%9 kg / %10 cm</td></tr>"
        "<tr><th>eDFG relatif</th><td>%11</td><th>Hypersensibilité iode</th><td>%12</td></tr>"
        "</table>"
        "<h2>2. Produit de Contraste &amp; Protocole</h2>"
        "<table>"
        "<tr><th>Type d'examen</th><td>%13</td><th>Produit / Molécule</th><td>%14</td></tr>"
        "<tr><th>N° de lot (R-TRA-03)</th><td><b>%15</b></td><th>Péremption</th><td>%16</td></tr>"
        "<tr><th>Protocole prévu</th><td colspan='3'>%17 mL à %18 mL/s · Relais NaCl %19 mL · Calibre %20 G</td></tr>"
        "</table>"
        "<h2>3. Règles Cliniques &amp; Décisions (CIRTACI / ESUR)</h2>"
        "<table><tr><th>Code</th><th>Niveau</th><th>Message</th><th>Statut</th></tr>%21</table>"
        "<h2>4. Traçabilité Réelle de l'Injection</h2>"
        "<table>"
        "<tr><th>Heure début</th><td>%22</td><th>Volume réel / Débit réel</th><td>%23 mL à %24 mL/s</td></tr>"
        "<tr><th>Relais NaCl réel / Calibre</th><td>%25 mL / %26 G</td><th>Hydratation</th><td>%27 mL/kg</td></tr>"
        "<tr><th>Surveillance 30 min (R-TRA-01)</th><td>%28</td><th>Incident / Ring &amp; Messmer</th><td>%29</td></tr>"
        "<tr><th>Observations</th><td colspan='3'>%30</td></tr>"
        "</table>"
        "%31"
        "<p class='meta'>Jumeau numérique : simulation pédagogique non validée cliniquement.</p>"
        "<p class='meta' style='margin-top:14px;'>Prescripteur : %32  |  Signature SHA-256 : %33</p>"
        "</body></html>")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("dd/MM/yyyy HH:mm")),
             esc(snap.id.empty() ? "NON_ATTRIBUE" : snap.id),
             QString::fromStdString(ines::domain::to_string(snap.statut)),
             snap.urgence_vitale ? QStringLiteral("OUI") : QStringLiteral("Non"),
             esc(pat.identifiant_patient),
             esc(pat.nom_complet),
             QString::number(pat.age_ans),
             pat.sexe == ines::domain::Sexe::MASCULIN ? QStringLiteral("M") : QStringLiteral("F"),
             QString::number(pat.poids_kg, 'f', 1),
             pat.taille_cm.has_value() ? QString::number(*pat.taille_cm, 'f', 0) : QStringLiteral("—"),
             edfg_str.toHtmlEscaped(),
             pat.dossier.allergie.hypersensibilite_iode_documentee ? QStringLiteral("OUI") : QStringLiteral("Non"),
             exam_type_label_fr(snap.type).toHtmlEscaped(),
             snap.produit.has_value()
                 ? QStringLiteral("%1 (%2, %3 mg I/mL)")
                       .arg(esc(snap.produit->nom),
                            esc(snap.produit->molecule),
                            QString::number(snap.produit->concentration_mg_i_ml, 'f', 0))
                 : QStringLiteral("Non renseigné"),
             esc(inj.numero_lot),
             snap.produit.has_value() ? esc(snap.produit->lot.date_peremption_iso) : QStringLiteral("—"),
             QString::number(snap.protocole.volume_ml, 'f', 1),
             QString::number(snap.protocole.debit_ml_s, 'f', 1),
             QString::number(snap.protocole.relais_saline_ml, 'f', 1),
             QString::number(snap.protocole.calibre_g),
             rules_rows,
             esc(inj.heure_debut_iso),
             QString::number(inj.volume_reel_ml, 'f', 1),
             QString::number(inj.debit_reel_ml_s, 'f', 1),
             QString::number(inj.relais_saline_reel_ml, 'f', 1),
             QString::number(inj.calibre_reel_g),
             QString::number(inj.hydratation_ml_kg, 'f', 1),
             inj.surveillance_30min_effectuee ? QStringLiteral("Effectuée") : QStringLiteral("Non confirmée"),
             inj.incident_survenu
                 ? QStringLiteral("OUI (Grade %1)").arg(inj.grade_ring_messmer_incident)
                 : QStringLiteral("Aucun"),
             inj.incidents_description.empty() ? QStringLiteral("RAS") : esc(inj.incidents_description),
             plan_html + twin_html,
             snap.medecin_prescripteur_nom.empty() ? QStringLiteral("—") : esc(snap.medecin_prescripteur_nom),
             snap.signature_sha256.empty() ? QStringLiteral("Non signé") : esc(snap.signature_sha256));

    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(final_path);

    QTextDocument doc;
    doc.setHtml(html);
    doc.print(&printer);

    QMessageBox::information(
        this,
        QStringLiteral("Export PDF réussi"),
        QStringLiteral("Rapport PDF de traçabilité enregistré :\n%1").arg(final_path));
}

void Step5TraceabilityWidget::on_export_fhir() {
    const ines::domain::Examen snap = build_examen_snapshot();
    const QString id = snap.id.empty() ? QStringLiteral("examen") : QString::fromStdString(snap.id);
    save_exported_text(
        this,
        QStringLiteral("Exporter Bundle HL7 FHIR R4"),
        QStringLiteral("fhir_r4_bundle_%1.json").arg(id),
        QStringLiteral("JSON FHIR R4 (*.json)"),
        QStringLiteral(".json"),
        QStringLiteral("Export FHIR R4 réussi"),
        ines::interop::export_fhir_r4_bundle_json(snap));
}

void Step5TraceabilityWidget::on_export_cnpv() {
    const ines::domain::Examen snap = build_examen_snapshot();
    const QString id = snap.id.empty() ? QStringLiteral("examen") : QString::fromStdString(snap.id);
    save_exported_text(
        this,
        QStringLiteral("Exporter Fiche de Pharmacovigilance CNPV"),
        QStringLiteral("fiche_cnpv_%1.txt").arg(id),
        QStringLiteral("Fichier texte (*.txt)"),
        QStringLiteral(".txt"),
        QStringLiteral("Export CNPV réussi"),
        ines::interop::export_cnpv_adr_draft_text(snap));
}

} // namespace ines::ui
