#include "ui/step1_patient_widget.hpp"
#include "ui/ui_helpers.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <set>

#include "core/math/clinical_math.hpp"
#include "core/renal/renal_assessment.hpp"
#include "ui/provenance_dialog.hpp"

namespace ines::ui {

namespace {

QListWidgetItem* find_list_item_by_id(QListWidget* list, const std::string& id) {
    const QString target = QString::fromStdString(id);
    for (int i = 0; i < list->count(); ++i) {
        auto* item = list->item(i);
        if (item->data(Qt::UserRole).toString() == target) {
            return item;
        }
    }
    return nullptr;
}

void set_checked_ids(QListWidget* list, const std::vector<std::string>& ids) {
    const std::set<std::string> id_set(ids.begin(), ids.end());
    for (int i = 0; i < list->count(); ++i) {
        auto* item = list->item(i);
        const std::string item_id = item->data(Qt::UserRole).toString().toStdString();
        item->setCheckState(id_set.count(item_id) ? Qt::Checked : Qt::Unchecked);
    }
    for (const auto& id : ids) {
        if (!id.empty() && find_list_item_by_id(list, id) == nullptr) {
            auto* extra = new QListWidgetItem(QString::fromStdString(id), list);
            extra->setData(Qt::UserRole, QString::fromStdString(id));
            extra->setFlags(extra->flags() | Qt::ItemIsUserCheckable);
            extra->setCheckState(Qt::Checked);
        }
    }
}

std::vector<std::string> collect_checked_ids(const QListWidget* list) {
    std::vector<std::string> out;
    for (int i = 0; i < list->count(); ++i) {
        const auto* item = list->item(i);
        if (item->checkState() == Qt::Checked) {
            const std::string id = item->data(Qt::UserRole).toString().toStdString();
            if (!id.empty()) {
                out.push_back(id);
            }
        }
    }
    return out;
}

QTableWidget* make_editable_table(QWidget* parent, const QStringList& headers) {
    auto* table = new QTableWidget(0, headers.size(), parent);
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->setVisible(false);
    table->setMaximumHeight(130);
    return table;
}

QString cell_text(const QTableWidget* t, int r, int c) {
    const auto* item = t->item(r, c);
    return item ? item->text().trimmed() : QString();
}

double cell_double(const QTableWidget* t, int r, int c, double fallback) {
    bool ok = false;
    const double v = cell_text(t, r, c).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok ? v : fallback;
}

void append_row(QTableWidget* t, const QStringList& values) {
    const int r = t->rowCount();
    t->insertRow(r);
    for (int c = 0; c < values.size(); ++c) t->setItem(r, c, new QTableWidgetItem(values[c]));
}

QWidget* table_with_buttons(QWidget* parent, QTableWidget* table, const QStringList& new_row,
                            const std::function<void()>& on_change) {
    auto* box = new QWidget(parent);
    auto* v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->addWidget(table);
    auto* row = new QHBoxLayout();
    auto* add = new QPushButton(QStringLiteral("+ Ajouter"), box);
    auto* del = new QPushButton(QStringLiteral("− Supprimer la ligne"), box);
    row->addWidget(add);
    row->addWidget(del);
    row->addStretch();
    v->addLayout(row);
    QObject::connect(add, &QPushButton::clicked, box, [table, new_row, on_change]() {
        append_row(table, new_row);
        on_change();
    });
    QObject::connect(del, &QPushButton::clicked, box, [table, on_change]() {
        const int r = table->currentRow() >= 0 ? table->currentRow() : table->rowCount() - 1;
        if (r >= 0) table->removeRow(r);
        on_change();
    });
    QObject::connect(table, &QTableWidget::itemChanged, box, [on_change](QTableWidgetItem*) { on_change(); });
    return box;
}

} // namespace

Step1PatientWidget::Step1PatientWidget(QWidget* parent) : QWidget(parent) {
    setup_ui();
    populate_allergy_catalog();
    update_enabled_states();
    update_renal_display();
}

void Step1PatientWidget::setup_ui() {
    auto* outer_layout = new QVBoxLayout(this);
    outer_layout->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer_layout->addWidget(scroll);

    auto* content = new QWidget(scroll);
    scroll->setWidget(content);

    content->setStyleSheet(QStringLiteral(
        "QGroupBox { font-weight: 700; font-size: 13px; color: #0f2942; "
        "border: 1px solid #d4dfec; border-radius: 8px; margin-top: 10px; padding-top: 12px; "
        "background-color: #ffffff; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; }"
        "QLabel#metricValue { font-size: 15px; font-weight: 700; color: #0f2942; }"
        "QLabel#metricTitle { font-size: 11px; color: #546e87; }"
        "QCheckBox#vitalUrgency { font-weight: 700; color: #b42318; font-size: 13px; }"));

    auto* main_layout = new QVBoxLayout(content);
    main_layout->setContentsMargins(12, 12, 12, 16);
    main_layout->setSpacing(12);

    // 1. Consent & Vital Emergency Banner
    auto* legal_group = new QGroupBox(QStringLiteral("Cadre réglementaire && Urgence vitale"), content);
    auto* legal_layout = new QGridLayout(legal_group);
    legal_layout->setSpacing(10);

    consent_chk_ = new QCheckBox(
        QStringLiteral("Consentement éclairé patient ou tuteur recueilli (Loi tunisienne n° 2004-63)"),
        legal_group);
    vital_emergency_chk_ = new QCheckBox(
        QStringLiteral("Code AVC / urgence vitale (alerte thrombolyse-thrombectomie)"),
        legal_group);
    vital_emergency_chk_->setObjectName(QStringLiteral("vitalUrgency"));

    urgent_justif_edit_ = new QLineEdit(legal_group);
    urgent_justif_edit_->setPlaceholderText(
        QStringLiteral("Justification du soin urgent si consentement impossible ou dérogation urgence vitale..."));

    legal_layout->addWidget(consent_chk_, 0, 0);
    legal_layout->addWidget(vital_emergency_chk_, 0, 1);
    legal_layout->addWidget(new QLabel(QStringLiteral("Justification soin urgent :"), legal_group), 1, 0);
    legal_layout->addWidget(urgent_justif_edit_, 1, 1);
    main_layout->addWidget(legal_group);

    // 2. Identity & Anthropometry
    auto* id_group = new QGroupBox(QStringLiteral("Identité du patient && Anthropométrie"), content);
    auto* id_grid = new QGridLayout(id_group);
    id_grid->setSpacing(10);

    ipp_edit_ = new QLineEdit(id_group);
    ipp_edit_->setPlaceholderText(QStringLiteral("IPP-TN-2026-XXXX"));

    name_edit_ = new QLineEdit(id_group);
    name_edit_->setPlaceholderText(QStringLiteral("Nom et prénom"));

    age_spin_ = new QSpinBox(id_group);
    age_spin_->setRange(-1, 120);
    age_spin_->setSpecialValueText(QStringLiteral("À saisir"));  // -1 = not entered (no fake default)
    age_spin_->setValue(-1);
    age_spin_->setSuffix(QStringLiteral(" ans"));

    sexe_combo_ = new QComboBox(id_group);
    sexe_combo_->addItem(QStringLiteral("Masculin (M)"), static_cast<int>(ines::domain::Sexe::MASCULIN));
    sexe_combo_->addItem(QStringLiteral("Féminin (F)"), static_cast<int>(ines::domain::Sexe::FEMININ));

    weight_spin_ = new QDoubleSpinBox(id_group);
    weight_spin_->setRange(0.0, 350.0);
    weight_spin_->setDecimals(1);
    weight_spin_->setSpecialValueText(QStringLiteral("À saisir"));  // 0 = not entered
    weight_spin_->setValue(0.0);
    weight_spin_->setSuffix(QStringLiteral(" kg"));

    height_known_chk_ = new QCheckBox(QStringLiteral("Taille renseignée :"), id_group);
    height_known_chk_->setChecked(true);
    height_spin_ = new QDoubleSpinBox(id_group);
    height_spin_->setRange(30.0, 250.0);
    height_spin_->setDecimals(1);
    height_spin_->setValue(175.0);
    height_spin_->setSuffix(QStringLiteral(" cm"));

    auto* height_row = new QHBoxLayout();
    height_row->setContentsMargins(0, 0, 0, 0);
    height_row->addWidget(height_known_chk_);
    height_row->addWidget(height_spin_, 1);

    id_grid->addWidget(new QLabel(QStringLiteral("IPP / ID National :"), id_group), 0, 0);
    id_grid->addWidget(ipp_edit_, 0, 1);
    id_grid->addWidget(new QLabel(QStringLiteral("Nom complet :"), id_group), 0, 2);
    id_grid->addWidget(name_edit_, 0, 3);

    id_grid->addWidget(new QLabel(QStringLiteral("Âge :"), id_group), 1, 0);
    id_grid->addWidget(age_spin_, 1, 1);
    id_grid->addWidget(new QLabel(QStringLiteral("Sexe biologique :"), id_group), 1, 2);
    id_grid->addWidget(sexe_combo_, 1, 3);

    id_grid->addWidget(new QLabel(QStringLiteral("Poids :"), id_group), 2, 0);
    id_grid->addWidget(weight_spin_, 2, 1);
    id_grid->addWidget(new QLabel(QStringLiteral("Taille :"), id_group), 2, 2);
    id_grid->addLayout(height_row, 2, 3);
    main_layout->addWidget(id_group);

    // 3. Renal function & live CKD-EPI 2021 / Revised Schwartz
    auto* renal_group = new QGroupBox(QStringLiteral("Bilan rénal && Calcul automatique du DFGe"), content);
    auto* renal_vbox = new QVBoxLayout(renal_group);
    renal_vbox->setSpacing(10);

    auto* renal_grid = new QGridLayout();
    renal_grid->setSpacing(10);

    creat_known_chk_ = new QCheckBox(QStringLiteral("Créatininémie disponible :"), renal_group);
    creat_known_chk_->setChecked(true);
    creat_spin_ = new QDoubleSpinBox(renal_group);
    creat_spin_->setRange(10.0, 2000.0);
    creat_spin_->setDecimals(1);
    creat_spin_->setValue(85.0);
    creat_spin_->setSuffix(QStringLiteral(" µmol/L"));

    dosage_date_edit_ = new QDateEdit(today(), renal_group);
    dosage_date_edit_->setCalendarPopup(true);
    dosage_date_edit_->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));

    age_jours_spin_ = new QSpinBox(renal_group);
    age_jours_spin_->setRange(0, 3650);
    age_jours_spin_->setValue(0);
    age_jours_spin_->setSuffix(QStringLiteral(" j"));

    acute_context_chk_ = new QCheckBox(
        QStringLiteral("Contexte aigu / hospitalisé (validité ≤ 7 j au lieu de ≤ 90 j)"),
        renal_group);

    renal_grid->addWidget(creat_known_chk_, 0, 0);
    renal_grid->addWidget(creat_spin_, 0, 1);
    renal_grid->addWidget(new QLabel(QStringLiteral("Date du dosage :"), renal_group), 0, 2);
    renal_grid->addWidget(dosage_date_edit_, 0, 3);
    renal_grid->addWidget(new QLabel(QStringLiteral("Ancienneté (jours) :"), renal_group), 1, 0);
    renal_grid->addWidget(age_jours_spin_, 1, 1);
    renal_grid->addWidget(acute_context_chk_, 1, 2, 1, 2);
    renal_vbox->addLayout(renal_grid);

    auto* egfr_bar = new QFrame(renal_group);
    egfr_bar->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #f3f7fc; border: 1px solid #d5e2f0; border-radius: 6px; }"));
    auto* egfr_grid = new QGridLayout(egfr_bar);
    egfr_grid->setContentsMargins(12, 10, 12, 10);
    egfr_grid->setSpacing(8);

    auto* f_title = new QLabel(QStringLiteral("Formule appliquée"), egfr_bar);
    f_title->setObjectName(QStringLiteral("metricTitle"));
    formula_label_ = new QLabel(egfr_bar);
    formula_label_->setObjectName(QStringLiteral("metricValue"));

    auto* rel_title = new QLabel(QStringLiteral("DFGe relatif"), egfr_bar);
    rel_title->setObjectName(QStringLiteral("metricTitle"));
    egfr_rel_label_ = new QLabel(egfr_bar);
    egfr_rel_label_->setObjectName(QStringLiteral("metricValue"));

    auto* abs_title = new QLabel(QStringLiteral("DFGe absolu (Mosteller)"), egfr_bar);
    abs_title->setObjectName(QStringLiteral("metricTitle"));
    egfr_abs_label_ = new QLabel(egfr_bar);
    egfr_abs_label_->setObjectName(QStringLiteral("metricValue"));

    auto* val_title = new QLabel(QStringLiteral("Validité du bilan"), egfr_bar);
    val_title->setObjectName(QStringLiteral("metricTitle"));
    renal_validity_badge_ = new QLabel(egfr_bar);
    renal_validity_badge_->setAlignment(Qt::AlignCenter);

    egfr_grid->addWidget(f_title, 0, 0);
    egfr_grid->addWidget(rel_title, 0, 1);
    egfr_grid->addWidget(abs_title, 0, 2);
    egfr_grid->addWidget(val_title, 0, 3);
    egfr_grid->addWidget(formula_label_, 1, 0);
    egfr_grid->addWidget(egfr_rel_label_, 1, 1);
    egfr_grid->addWidget(egfr_abs_label_, 1, 2);
    egfr_grid->addWidget(renal_validity_badge_, 1, 3);

    renal_vbox->addWidget(egfr_bar);

    egfr_band_label_ = new QLabel(renal_group);
    egfr_band_label_->setObjectName(QStringLiteral("egfrBandLabel"));
    egfr_band_label_->setWordWrap(true);
    egfr_band_label_->setTextFormat(Qt::RichText);
    renal_vbox->addWidget(egfr_band_label_);

    renal_vbox->addWidget(new QLabel(
        QStringLiteral("Historique de créatinine (≥ 2 valeurs datées → détection d'IRA en cours, KDIGO 2012) :"),
        renal_group));
    creat_history_table_ = make_editable_table(
        renal_group, {QStringLiteral("Date-heure (AAAA-MM-JJTHH:MM)"), QStringLiteral("Créatinine (µmol/L)")});
    renal_vbox->addWidget(table_with_buttons(
        renal_group, creat_history_table_,
        {QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm")), QStringLiteral("80")},
        [this]() { update_renal_display(); notify_changed(); }));
    main_layout->addWidget(renal_group);

    risk_profile_box_ = new QGroupBox(QStringLiteral("Profil de risque rénal (IRA post-contraste)"), content);
    risk_profile_box_->setObjectName(QStringLiteral("riskProfileBox"));
    risk_profile_layout_ = new QVBoxLayout(risk_profile_box_);
    risk_profile_layout_->setSpacing(4);
    main_layout->addWidget(risk_profile_box_);

    // 4. Comorbidities & Medications side-by-side
    auto* risk_row = new QHBoxLayout();
    risk_row->setSpacing(12);

    auto* comorb_group = new QGroupBox(QStringLiteral("Terrain && Comorbidités"), content);
    auto* comorb_grid = new QGridLayout(comorb_group);
    comorb_grid->setSpacing(8);

    hta_chk_ = new QCheckBox(QStringLiteral("HTA"), comorb_group);
    diabete_chk_ = new QCheckBox(QStringLiteral("Diabète"), comorb_group);
    myelome_chk_ = new QCheckBox(QStringLiteral("Myélome"), comorb_group);
    renal_path_chk_ = new QCheckBox(QStringLiteral("Pathologie rénale connue (IRC, protéinurie…)"), comorb_group);
    aki_chk_ = new QCheckBox(QStringLiteral("IRA suspectée / évolutive"), comorb_group);
    dehydration_chk_ = new QCheckBox(QStringLiteral("Déshydratation / Hypovolémie"), comorb_group);
    heart_failure_chk_ = new QCheckBox(QStringLiteral("Insuffisance cardiaque"), comorb_group);
    overload_chk_ = new QCheckBox(QStringLiteral("Risque surcharge hydrosodée"), comorb_group);
    hepatic_chk_ = new QCheckBox(QStringLiteral("Insuffisance hépatique"), comorb_group);
    icu_chk_ = new QCheckBox(QStringLiteral("Patient de réanimation"), comorb_group);
    pregnancy_chk_ = new QCheckBox(QStringLiteral("Grossesse"), comorb_group);

    dialysis_combo_ = new QComboBox(comorb_group);
    dialysis_combo_->addItem(QStringLiteral("Aucune dialyse"), static_cast<int>(ines::domain::DialyseType::NONE));
    dialysis_combo_->addItem(QStringLiteral("Hémodialyse"), static_cast<int>(ines::domain::DialyseType::HEMODIALYSIS));
    dialysis_combo_->addItem(QStringLiteral("Dialyse péritonéale avec diurèse"),
                             static_cast<int>(ines::domain::DialyseType::PERITONEAL_WITH_DIURESIS));
    dialysis_combo_->addItem(QStringLiteral("Dialyse péritonéale sans diurèse (anurique)"),
                             static_cast<int>(ines::domain::DialyseType::PERITONEAL_WITHOUT_DIURESIS));

    comorb_grid->addWidget(hta_chk_, 0, 0);
    comorb_grid->addWidget(diabete_chk_, 0, 1);
    comorb_grid->addWidget(myelome_chk_, 1, 0);
    comorb_grid->addWidget(aki_chk_, 1, 1);
    comorb_grid->addWidget(renal_path_chk_, 2, 0, 1, 2);
    comorb_grid->addWidget(dehydration_chk_, 3, 0);
    comorb_grid->addWidget(heart_failure_chk_, 3, 1);
    comorb_grid->addWidget(overload_chk_, 4, 0);
    comorb_grid->addWidget(hepatic_chk_, 4, 1);
    comorb_grid->addWidget(icu_chk_, 5, 0);
    comorb_grid->addWidget(pregnancy_chk_, 5, 1);
    comorb_grid->addWidget(new QLabel(QStringLiteral("Statut dialyse :"), comorb_group), 6, 0);
    comorb_grid->addWidget(dialysis_combo_, 6, 1);

    auto* med_group = new QGroupBox(QStringLiteral("Traitements && Exposition iodée récente"), content);
    auto* med_layout = new QVBoxLayout(med_group);
    med_layout->setSpacing(8);

    metformine_chk_ = new QCheckBox(QStringLiteral("Metformine"), med_group);
    ains_chk_ = new QCheckBox(QStringLiteral("AINS"), med_group);
    iec_ara2_chk_ = new QCheckBox(QStringLiteral("IEC / ARA2"), med_group);
    diuretiques_chk_ = new QCheckBox(QStringLiteral("Diurétiques"), med_group);

    recent_icm_chk_ = new QCheckBox(QStringLiteral("Injection iodée récente renseignée"), med_group);
    hours_since_icm_spin_ = new QDoubleSpinBox(med_group);
    hours_since_icm_spin_->setRange(0.0, 720.0);
    hours_since_icm_spin_->setDecimals(1);
    hours_since_icm_spin_->setValue(24.0);
    hours_since_icm_spin_->setSuffix(QStringLiteral(" h"));

    auto* icm_row = new QHBoxLayout();
    icm_row->addWidget(recent_icm_chk_);
    icm_row->addWidget(hours_since_icm_spin_);

    med_layout->addWidget(metformine_chk_);
    med_layout->addWidget(ains_chk_);
    med_layout->addWidget(iec_ara2_chk_);
    med_layout->addWidget(diuretiques_chk_);
    med_layout->addSpacing(6);
    med_layout->addLayout(icm_row);
    med_layout->addWidget(new QLabel(QStringLiteral("Injections iodées des 72 dernières heures (cumul d'iode) :"),
                                     med_group));
    prior_injections_table_ = make_editable_table(
        med_group, {QStringLiteral("Examen"), QStringLiteral("Heures avant"), QStringLiteral("Volume (mL)"),
                    QStringLiteral("mg I/mL"), QStringLiteral("Même séance (oui/non)")});
    med_layout->addWidget(table_with_buttons(
        med_group, prior_injections_table_,
        {QStringLiteral("Angioscanner TSA"), QStringLiteral("0"), QStringLiteral("80"), QStringLiteral("350"),
         QStringLiteral("oui")},
        [this]() { notify_changed(); }));
    med_layout->addStretch(1);

    risk_row->addWidget(comorb_group, 3);
    risk_row->addWidget(med_group, 2);
    main_layout->addLayout(risk_row);

    // 5. Documented ICM Allergy Section
    auto* allergy_group = new QGroupBox(QStringLiteral("Hypersensibilité documentée aux PCI (CIRTACI / EAACI)"), content);
    auto* allergy_vbox = new QVBoxLayout(allergy_group);
    allergy_vbox->setSpacing(10);

    allergy_chk_ = new QCheckBox(
        QStringLiteral("Hypersensibilité documentée à un produit de contraste iodé"),
        allergy_group);
    allergy_vbox->addWidget(allergy_chk_);
    seafood_chk_ = new QCheckBox(
        QStringLiteral("Allergie déclarée aux fruits de mer / « allergie à l'iode » (n'est pas une allergie aux PCI)"),
        allergy_group);
    allergy_vbox->addWidget(seafood_chk_);

    allergy_details_box_ = new QWidget(allergy_group);
    auto* details_grid = new QGridLayout(allergy_details_box_);
    details_grid->setContentsMargins(0, 4, 0, 0);
    details_grid->setSpacing(10);

    culprit_product_combo_ = new QComboBox(allergy_details_box_);

    grade_combo_ = new QComboBox(allergy_details_box_);
    grade_combo_->addItem(QStringLiteral("Grade 1 — Signes cutanéo-muqueux (urticaire, prurit)"), 1);
    grade_combo_->addItem(QStringLiteral("Grade 2 — Atteinte multiviscérale modérée"), 2);
    grade_combo_->addItem(QStringLiteral("Grade 3 — Réaction sévère / choc / bronchospasme"), 3);
    grade_combo_->addItem(QStringLiteral("Grade 4 — Arrêt cardio-respiratoire"), 4);

    reaction_type_combo_ = new QComboBox(allergy_details_box_);
    reaction_type_combo_->addItem(QStringLiteral("Allergique IgE-médiée (EAACI)"),
                                  static_cast<int>(ines::ai::ReactionType::IGE_ALLERGIC));
    reaction_type_combo_->addItem(QStringLiteral("Non allergique / Chémotoxique"),
                                  static_cast<int>(ines::ai::ReactionType::NON_ALLERGIC_CHEMOTOXIC));
    reaction_type_combo_->addItem(QStringLiteral("Mécanisme indéterminé"),
                                  static_cast<int>(ines::ai::ReactionType::UNKNOWN));

    reaction_desc_edit_ = new QLineEdit(allergy_details_box_);
    reaction_desc_edit_->setPlaceholderText(QStringLiteral("Description clinique de la réaction antérieure..."));

    skin_neg_list_ = new QListWidget(allergy_details_box_);
    skin_neg_list_->setMaximumHeight(120);
    skin_pos_list_ = new QListWidget(allergy_details_box_);
    skin_pos_list_->setMaximumHeight(120);

    details_grid->addWidget(new QLabel(QStringLiteral("Produit incriminé :"), allergy_details_box_), 0, 0);
    details_grid->addWidget(culprit_product_combo_, 0, 1);
    details_grid->addWidget(new QLabel(QStringLiteral("Grade Ring & Messmer :"), allergy_details_box_), 0, 2);
    details_grid->addWidget(grade_combo_, 0, 3);

    details_grid->addWidget(new QLabel(QStringLiteral("Type de réaction (EAACI) :"), allergy_details_box_), 1, 0);
    details_grid->addWidget(reaction_type_combo_, 1, 1);
    details_grid->addWidget(new QLabel(QStringLiteral("Description :"), allergy_details_box_), 1, 2);
    details_grid->addWidget(reaction_desc_edit_, 1, 3);

    details_grid->addWidget(new QLabel(QStringLiteral("Tests cutanés NÉGATIFS (tolérés) :"), allergy_details_box_), 2, 0, 1, 2);
    details_grid->addWidget(new QLabel(QStringLiteral("Tests cutanés POSITIFS (contre-indiqués) :"), allergy_details_box_), 2, 2, 1, 2);
    details_grid->addWidget(skin_neg_list_, 3, 0, 1, 2);
    details_grid->addWidget(skin_pos_list_, 3, 2, 1, 2);

    allergy_vbox->addWidget(allergy_details_box_);
    main_layout->addWidget(allergy_group);

    // Connections
    auto connect_notify = [this]() { notify_changed(); };

    connect(ipp_edit_, &QLineEdit::textChanged, this, connect_notify);
    connect(name_edit_, &QLineEdit::textChanged, this, connect_notify);
    connect(urgent_justif_edit_, &QLineEdit::textChanged, this, connect_notify);
    connect(reaction_desc_edit_, &QLineEdit::textChanged, this, connect_notify);

    connect(age_spin_, &QSpinBox::valueChanged, this, [this](int) {
        update_renal_display();
        notify_changed();
    });
    connect(sexe_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
        update_renal_display();
        notify_changed();
    });
    connect(weight_spin_, &QDoubleSpinBox::valueChanged, this, [this](double) {
        update_renal_display();
        notify_changed();
    });
    connect(height_known_chk_, &QCheckBox::toggled, this, [this](bool) {
        update_enabled_states();
        update_renal_display();
        notify_changed();
    });
    connect(height_spin_, &QDoubleSpinBox::valueChanged, this, [this](double) {
        update_renal_display();
        notify_changed();
    });

    connect(creat_known_chk_, &QCheckBox::toggled, this, [this](bool) {
        update_enabled_states();
        update_renal_display();
        notify_changed();
    });
    connect(creat_spin_, &QDoubleSpinBox::valueChanged, this, [this](double) {
        update_renal_display();
        notify_changed();
    });
    connect(dosage_date_edit_, &QDateEdit::dateChanged, this, [this](const QDate& d) {
        const QSignalBlocker blocker(age_jours_spin_);
        const int days = static_cast<int>(std::max<qint64>(0, d.daysTo(today())));
        age_jours_spin_->setValue(days);
        update_renal_display();
        notify_changed();
    });
    connect(age_jours_spin_, &QSpinBox::valueChanged, this, [this](int days) {
        const QSignalBlocker blocker(dosage_date_edit_);
        dosage_date_edit_->setDate(today().addDays(-days));
        update_renal_display();
        notify_changed();
    });
    connect(acute_context_chk_, &QCheckBox::toggled, this, [this](bool) {
        update_renal_display();
        notify_changed();
    });

    connect(consent_chk_, &QCheckBox::toggled, this, connect_notify);
    connect(vital_emergency_chk_, &QCheckBox::toggled, this, connect_notify);

    for (auto* chk : {hta_chk_, diabete_chk_, myelome_chk_, renal_path_chk_, aki_chk_,
                      dehydration_chk_, heart_failure_chk_, overload_chk_, hepatic_chk_,
                      metformine_chk_, ains_chk_, iec_ara2_chk_, diuretiques_chk_,
                      icu_chk_, pregnancy_chk_, seafood_chk_}) {
        connect(chk, &QCheckBox::toggled, this, connect_notify);
    }
    connect(dialysis_combo_, &QComboBox::currentIndexChanged, this, [this](int) { notify_changed(); });

    connect(recent_icm_chk_, &QCheckBox::toggled, this, [this](bool) {
        update_enabled_states();
        notify_changed();
    });
    connect(hours_since_icm_spin_, &QDoubleSpinBox::valueChanged, this, [this](double) {
        notify_changed();
    });

    connect(allergy_chk_, &QCheckBox::toggled, this, [this](bool) {
        update_enabled_states();
        notify_changed();
    });
    connect(culprit_product_combo_, &QComboBox::currentIndexChanged, this, [this](int) { notify_changed(); });
    connect(grade_combo_, &QComboBox::currentIndexChanged, this, [this](int) { notify_changed(); });
    connect(reaction_type_combo_, &QComboBox::currentIndexChanged, this, [this](int) { notify_changed(); });
    connect(skin_neg_list_, &QListWidget::itemChanged, this, [this](QListWidgetItem*) { notify_changed(); });
    connect(skin_pos_list_, &QListWidget::itemChanged, this, [this](QListWidgetItem*) { notify_changed(); });
}

void Step1PatientWidget::populate_allergy_catalog() {
    const QSignalBlocker b1(culprit_product_combo_);
    const QSignalBlocker b2(skin_neg_list_);
    const QSignalBlocker b3(skin_pos_list_);

    culprit_product_combo_->clear();
    skin_neg_list_->clear();
    skin_pos_list_->clear();

    const auto catalog = ines::ai::AllergyRecommender::default_catalog();
    for (const auto& prod : catalog) {
        if (!prod.is_iodinated) {
            continue;
        }
        const QString label = QStringLiteral("%1 (%2 · %3 mg I/mL)")
                                  .arg(QString::fromStdString(prod.brand_name),
                                       QString::fromStdString(prod.molecule))
                                  .arg(prod.concentration_mg_ml);
        culprit_product_combo_->addItem(label, QString::fromStdString(prod.id));
        const int idx = culprit_product_combo_->count() - 1;
        culprit_product_combo_->setItemData(idx, QString::fromStdString(prod.molecule), Qt::UserRole + 1);

        auto* neg_item = new QListWidgetItem(label, skin_neg_list_);
        neg_item->setData(Qt::UserRole, QString::fromStdString(prod.id));
        neg_item->setFlags(neg_item->flags() | Qt::ItemIsUserCheckable);
        neg_item->setCheckState(Qt::Unchecked);

        auto* pos_item = new QListWidgetItem(label, skin_pos_list_);
        pos_item->setData(Qt::UserRole, QString::fromStdString(prod.id));
        pos_item->setFlags(pos_item->flags() | Qt::ItemIsUserCheckable);
        pos_item->setCheckState(Qt::Unchecked);
    }
}

void Step1PatientWidget::load_patient(const ines::domain::Patient& p) {
    loading_ = true;

    patient_id_ = p.id.empty() ? "PAT_NEW" : p.id;
    dossier_id_ = p.dossier.id.empty() ? "DOS_NEW" : p.dossier.id;
    bilan_id_ = p.dossier.bilan_renal.id.empty() ? "BIL_NEW" : p.dossier.bilan_renal.id;
    allergie_id_ = p.dossier.allergie.id.empty() ? "ALL_NEW" : p.dossier.allergie.id;

    {
        const QSignalBlocker b(ipp_edit_);
        ipp_edit_->setText(QString::fromStdString(p.identifiant_patient));
    }
    {
        const QSignalBlocker b(name_edit_);
        name_edit_->setText(QString::fromStdString(p.nom_complet));
    }
    {
        const QSignalBlocker b(age_spin_);
        age_spin_->setValue(std::clamp(p.age_ans, -1, 120));
    }
    {
        const QSignalBlocker b(sexe_combo_);
        const int idx = sexe_combo_->findData(static_cast<int>(p.sexe));
        sexe_combo_->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    {
        const QSignalBlocker b(weight_spin_);
        weight_spin_->setValue(std::clamp(p.poids_kg, 0.0, 350.0));
    }
    {
        const QSignalBlocker b1(height_known_chk_);
        const QSignalBlocker b2(height_spin_);
        height_known_chk_->setChecked(p.taille_cm.has_value());
        if (p.taille_cm.has_value()) {
            height_spin_->setValue(std::clamp(*p.taille_cm, 30.0, 250.0));
        }
    }

    {
        const QSignalBlocker b1(consent_chk_);
        const QSignalBlocker b2(urgent_justif_edit_);
        consent_chk_->setChecked(p.dossier.consentement_patient_ou_tuteur);
        urgent_justif_edit_->setText(QString::fromStdString(p.dossier.justification_soin_urgent));
    }

    // Renal
    {
        const QSignalBlocker b1(creat_known_chk_);
        const QSignalBlocker b2(creat_spin_);
        const QSignalBlocker b3(dosage_date_edit_);
        const QSignalBlocker b4(age_jours_spin_);
        const QSignalBlocker b5(acute_context_chk_);

        const auto& br = p.dossier.bilan_renal;
        creat_known_chk_->setChecked(br.creatinine_umol_l.has_value());
        if (br.creatinine_umol_l.has_value()) {
            creat_spin_->setValue(std::clamp(*br.creatinine_umol_l, 10.0, 2000.0));
        }
        acute_context_chk_->setChecked(br.contexte_aigu_ou_hospitalise);

        const QDate parsed_date = QDate::fromString(
            QString::fromStdString(br.date_dosage_iso).left(10), Qt::ISODate);
        if (parsed_date.isValid()) {
            dosage_date_edit_->setDate(parsed_date);
            const qint64 diff = parsed_date.daysTo(today());
            age_jours_spin_->setValue(diff > 0 ? static_cast<int>(diff) : std::max(0, br.age_jours));
        } else {
            const int age_d = std::max(0, br.age_jours);
            age_jours_spin_->setValue(age_d);
            dosage_date_edit_->setDate(today().addDays(-age_d));
        }
    }

    // Comorbidities & medications
    {
        const QSignalBlocker b1(hta_chk_);
        const QSignalBlocker b2(diabete_chk_);
        const QSignalBlocker b3(myelome_chk_);
        const QSignalBlocker b4(renal_path_chk_);
        const QSignalBlocker b5(aki_chk_);
        const QSignalBlocker b6(dehydration_chk_);
        const QSignalBlocker b7(heart_failure_chk_);
        const QSignalBlocker b8(overload_chk_);
        const QSignalBlocker b9(hepatic_chk_);
        const QSignalBlocker b10(dialysis_combo_);

        hta_chk_->setChecked(p.dossier.hypertension);
        diabete_chk_->setChecked(p.dossier.diabete);
        myelome_chk_->setChecked(p.dossier.myelome);
        renal_path_chk_->setChecked(p.dossier.pathologie_renale_connue);
        aki_chk_->setChecked(p.dossier.insuffisance_renale_aigue);
        dehydration_chk_->setChecked(p.dossier.hypovolemie_ou_deshydratation);
        heart_failure_chk_->setChecked(p.dossier.insuffisance_cardiaque);
        overload_chk_->setChecked(p.dossier.risque_surcharge_hydrosodee);
        hepatic_chk_->setChecked(p.dossier.insuffisance_hepatique);
        const QSignalBlocker b11(icu_chk_);
        const QSignalBlocker b12(pregnancy_chk_);
        icu_chk_->setChecked(p.dossier.reanimation);
        pregnancy_chk_->setChecked(p.dossier.grossesse);
        const QSignalBlocker b13(creat_history_table_);
        const QSignalBlocker b14(prior_injections_table_);
        creat_history_table_->setRowCount(0);
        for (const auto& m : p.dossier.historique_creatinine) {
            append_row(creat_history_table_, {QString::fromStdString(m.date_heure_iso),
                                              QString::number(m.creatinine_umol_l, 'f', 0)});
        }
        prior_injections_table_->setRowCount(0);
        for (const auto& inj : p.dossier.injections_72h) {
            append_row(prior_injections_table_,
                       {QString::fromStdString(inj.libelle), QString::number(inj.heures_avant, 'g', 4),
                        QString::number(inj.volume_ml, 'g', 4), QString::number(inj.concentration_mg_i_ml, 'g', 4),
                        inj.meme_seance ? QStringLiteral("oui") : QStringLiteral("non")});
        }
        const int d_idx = dialysis_combo_->findData(static_cast<int>(p.dossier.dialyse));
        dialysis_combo_->setCurrentIndex(d_idx >= 0 ? d_idx : 0);
    }

    {
        const QSignalBlocker b1(metformine_chk_);
        const QSignalBlocker b2(ains_chk_);
        const QSignalBlocker b3(iec_ara2_chk_);
        const QSignalBlocker b4(diuretiques_chk_);
        const QSignalBlocker b5(recent_icm_chk_);
        const QSignalBlocker b6(hours_since_icm_spin_);

        metformine_chk_->setChecked(p.dossier.metformine);
        ains_chk_->setChecked(p.dossier.ains);
        iec_ara2_chk_->setChecked(p.dossier.iec_ara2);
        diuretiques_chk_->setChecked(p.dossier.diuretiques);
        recent_icm_chk_->setChecked(p.dossier.heures_depuis_derniere_injection_iodee.has_value());
        if (p.dossier.heures_depuis_derniere_injection_iodee.has_value()) {
            hours_since_icm_spin_->setValue(
                std::clamp(*p.dossier.heures_depuis_derniere_injection_iodee, 0.0, 720.0));
        }
    }

    // Allergy
    {
        const QSignalBlocker b1(allergy_chk_);
        const QSignalBlocker b2(culprit_product_combo_);
        const QSignalBlocker b3(grade_combo_);
        const QSignalBlocker b4(reaction_type_combo_);
        const QSignalBlocker b5(reaction_desc_edit_);
        const QSignalBlocker b6(skin_neg_list_);
        const QSignalBlocker b7(skin_pos_list_);

        const auto& al = p.dossier.allergie;
        allergy_chk_->setChecked(al.hypersensibilite_iode_documentee);
        const QSignalBlocker b8(seafood_chk_);
        seafood_chk_->setChecked(al.allergie_fruits_de_mer_ou_iode);

        if (!al.culprit_product_id.empty()) {
            int idx = culprit_product_combo_->findData(QString::fromStdString(al.culprit_product_id));
            if (idx < 0) {
                const QString extra_label = al.culprit_molecule.empty()
                    ? QString::fromStdString(al.culprit_product_id)
                    : QStringLiteral("%1 (%2)").arg(
                          QString::fromStdString(al.culprit_product_id),
                          QString::fromStdString(al.culprit_molecule));
                culprit_product_combo_->addItem(extra_label, QString::fromStdString(al.culprit_product_id));
                idx = culprit_product_combo_->count() - 1;
                culprit_product_combo_->setItemData(idx, QString::fromStdString(al.culprit_molecule), Qt::UserRole + 1);
            }
            culprit_product_combo_->setCurrentIndex(idx);
        }

        const int g_idx = grade_combo_->findData(std::clamp(al.grade_ring_messmer, 1, 4));
        grade_combo_->setCurrentIndex(g_idx >= 0 ? g_idx : 0);

        const int rt_idx = reaction_type_combo_->findData(static_cast<int>(al.reaction_type));
        reaction_type_combo_->setCurrentIndex(rt_idx >= 0 ? rt_idx : 0);

        reaction_desc_edit_->setText(QString::fromStdString(al.reaction_description));

        set_checked_ids(skin_neg_list_, al.skin_negative_ids);
        set_checked_ids(skin_pos_list_, al.skin_positive_ids);
    }

    loading_ = false;
    update_enabled_states();
    update_renal_display();
}

ines::domain::Patient Step1PatientWidget::build_patient_snapshot() const {
    ines::domain::Patient p;
    p.id = patient_id_;
    p.identifiant_patient = ipp_edit_->text().trimmed().toStdString();
    p.nom_complet = name_edit_->text().trimmed().toStdString();
    p.age_ans = age_spin_->value();
    p.sexe = static_cast<ines::domain::Sexe>(sexe_combo_->currentData().toInt());
    p.poids_kg = weight_spin_->value();
    if (height_known_chk_->isChecked()) {
        p.taille_cm = height_spin_->value();
    } else {
        p.taille_cm.reset();
    }

    p.dossier.id = dossier_id_;
    p.dossier.consentement_patient_ou_tuteur = consent_chk_->isChecked();
    p.dossier.justification_soin_urgent = urgent_justif_edit_->text().trimmed().toStdString();

    p.dossier.hypertension = hta_chk_->isChecked();
    p.dossier.diabete = diabete_chk_->isChecked();
    p.dossier.myelome = myelome_chk_->isChecked();
    p.dossier.pathologie_renale_connue = renal_path_chk_->isChecked();
    p.dossier.insuffisance_renale_aigue = aki_chk_->isChecked();
    p.dossier.hypovolemie_ou_deshydratation = dehydration_chk_->isChecked();
    p.dossier.insuffisance_cardiaque = heart_failure_chk_->isChecked();
    p.dossier.risque_surcharge_hydrosodee = overload_chk_->isChecked();
    p.dossier.insuffisance_hepatique = hepatic_chk_->isChecked();
    p.dossier.dialyse = static_cast<ines::domain::DialyseType>(dialysis_combo_->currentData().toInt());
    p.dossier.reanimation = icu_chk_->isChecked();
    p.dossier.grossesse = pregnancy_chk_->isChecked();
    for (int r = 0; r < creat_history_table_->rowCount(); ++r) {
        const double v = cell_double(creat_history_table_, r, 1, 0.0);
        const QString dt = cell_text(creat_history_table_, r, 0);
        if (v > 0.0 && !dt.isEmpty()) p.dossier.historique_creatinine.push_back({dt.toStdString(), v});
    }
    for (int r = 0; r < prior_injections_table_->rowCount(); ++r) {
        const double vol = cell_double(prior_injections_table_, r, 2, 0.0);
        if (vol <= 0.0) continue;
        p.dossier.injections_72h.push_back({cell_text(prior_injections_table_, r, 0).toStdString(),
                                            cell_double(prior_injections_table_, r, 1, 0.0), vol,
                                            cell_double(prior_injections_table_, r, 3, 350.0),
                                            cell_text(prior_injections_table_, r, 4).toLower().startsWith('o')});
    }

    p.dossier.metformine = metformine_chk_->isChecked();
    p.dossier.ains = ains_chk_->isChecked();
    p.dossier.iec_ara2 = iec_ara2_chk_->isChecked();
    p.dossier.diuretiques = diuretiques_chk_->isChecked();
    if (recent_icm_chk_->isChecked()) {
        p.dossier.heures_depuis_derniere_injection_iodee = hours_since_icm_spin_->value();
    } else {
        p.dossier.heures_depuis_derniere_injection_iodee.reset();
    }

    auto& br = p.dossier.bilan_renal;
    br.id = bilan_id_;
    br.contexte_aigu_ou_hospitalise = acute_context_chk_->isChecked();
    if (creat_known_chk_->isChecked()) {
        br.creatinine_umol_l = creat_spin_->value();
        br.date_dosage_iso = dosage_date_edit_->date().toString(Qt::ISODate).toStdString();
        br.age_jours = age_jours_spin_->value();
    } else {
        br.creatinine_umol_l.reset();
        br.date_dosage_iso.clear();
        br.age_jours = 0;
    }

    auto& al = p.dossier.allergie;
    al.id = allergie_id_;
    al.hypersensibilite_iode_documentee = allergy_chk_->isChecked();
    al.culprit_product_id = culprit_product_combo_->currentData(Qt::UserRole).toString().toStdString();
    al.culprit_molecule = culprit_product_combo_->currentData(Qt::UserRole + 1).toString().toStdString();
    al.grade_ring_messmer = std::clamp(grade_combo_->currentData().toInt(), 1, 4);
    al.reaction_type = static_cast<ines::ai::ReactionType>(reaction_type_combo_->currentData().toInt());
    al.reaction_description = reaction_desc_edit_->text().trimmed().toStdString();
    al.skin_negative_ids = collect_checked_ids(skin_neg_list_);
    al.skin_positive_ids = collect_checked_ids(skin_pos_list_);
    al.allergie_fruits_de_mer_ou_iode = seafood_chk_->isChecked();

    ines::math::update_patient_renal_calculations(p);
    return p;
}

ines::domain::Patient Step1PatientWidget::current_patient() const {
    return build_patient_snapshot();
}

void Step1PatientWidget::set_vital_emergency(bool urgent) {
    const QSignalBlocker blocker(vital_emergency_chk_);
    vital_emergency_chk_->setChecked(urgent);
}

bool Step1PatientWidget::is_vital_emergency() const {
    return vital_emergency_chk_->isChecked();
}

void Step1PatientWidget::set_read_only(bool ro) {
    read_only_ = ro;
    update_enabled_states();
}

void Step1PatientWidget::update_enabled_states() {
    const bool editable = !read_only_;

    ipp_edit_->setReadOnly(read_only_);
    name_edit_->setReadOnly(read_only_);
    age_spin_->setReadOnly(read_only_);
    sexe_combo_->setEnabled(editable);
    weight_spin_->setReadOnly(read_only_);
    height_known_chk_->setEnabled(editable);
    height_spin_->setReadOnly(read_only_);
    height_spin_->setEnabled(height_known_chk_->isChecked());

    consent_chk_->setEnabled(editable);
    vital_emergency_chk_->setEnabled(editable);
    urgent_justif_edit_->setReadOnly(read_only_);

    creat_known_chk_->setEnabled(editable);
    const bool has_creat = creat_known_chk_->isChecked();
    creat_spin_->setReadOnly(read_only_);
    creat_spin_->setEnabled(has_creat);
    dosage_date_edit_->setReadOnly(read_only_);
    dosage_date_edit_->setEnabled(editable && has_creat);
    age_jours_spin_->setReadOnly(read_only_);
    age_jours_spin_->setEnabled(has_creat);
    acute_context_chk_->setEnabled(editable);

    for (auto* chk : {hta_chk_, diabete_chk_, myelome_chk_, renal_path_chk_, aki_chk_,
                      dehydration_chk_, heart_failure_chk_, overload_chk_, hepatic_chk_,
                      metformine_chk_, ains_chk_, iec_ara2_chk_, diuretiques_chk_,
                      recent_icm_chk_, allergy_chk_, icu_chk_, pregnancy_chk_, seafood_chk_}) {
        chk->setEnabled(editable);
    }
    creat_history_table_->setEnabled(editable);
    prior_injections_table_->setEnabled(editable);
    dialysis_combo_->setEnabled(editable);
    hours_since_icm_spin_->setReadOnly(read_only_);
    hours_since_icm_spin_->setEnabled(recent_icm_chk_->isChecked());

    const bool has_allergy = allergy_chk_->isChecked();
    allergy_details_box_->setVisible(has_allergy);
    culprit_product_combo_->setEnabled(editable && has_allergy);
    grade_combo_->setEnabled(editable && has_allergy);
    reaction_type_combo_->setEnabled(editable && has_allergy);
    reaction_desc_edit_->setReadOnly(read_only_);
    skin_neg_list_->setEnabled(editable && has_allergy);
    skin_pos_list_->setEnabled(editable && has_allergy);
}

void Step1PatientWidget::update_renal_display() {
    const auto p = build_patient_snapshot();
    const auto& br = p.dossier.bilan_renal;

    {
        ines::domain::Examen ex;
        ex.patient = p;
        ex.urgence_vitale = vital_emergency_chk_->isChecked();
        ex.protocole.voie = route_;
        const auto band = ines::renal::bande_dfg(ines::renal::dfg_relatif(ex), p.dossier.dialyse);
        const auto kdigo = ines::renal::evaluer_kdigo_historique(p.dossier.historique_creatinine);
        QString html = QStringLiteral("<b>Bande :</b> %1").arg(QString::fromStdString(ines::renal::libelle_bande(band)).toHtmlEscaped());
        if (band == ines::renal::BandeDFG::DE_30_A_44) {
            html += QStringLiteral(" — aucune action en IV, sauf réanimation (ESUR, information)");
        }
        if (kdigo.ira) {
            html += QStringLiteral(
                "<br><span style='color:#b42318;font-weight:700'>IRA en cours (KDIGO stade %1 : %2 ; ×%3, +%4 µmol/L) — "
                "DFGe NON FIABLE, créatinine non stable.</span>")
                        .arg(kdigo.stade)
                        .arg(QString::fromStdString(kdigo.critere).toHtmlEscaped())
                        .arg(kdigo.ratio, 0, 'f', 2)
                        .arg(kdigo.delta_umol_l, 0, 'f', 0);
            if (const auto k = ines::renal::dfg_cinetique_historique(ex)) {
                html += QStringLiteral(
                            "<br><span style='color:#1d4ed8'>DFG cinétique (Chen 2013, information) : ≈ %1 mL/min "
                            "— hypothèse : hausse max 0,5 L/kg (Chen &amp; Chiaramonte 2019).</span>")
                            .arg(*k, 0, 'f', 0);
            }
        }
        egfr_band_label_->setText(html);
    }
    update_risk_profile();

    if (br.formule == ines::domain::FormuleEDFG::SCHWARTZ_2009_PEDIATRIQUE) {
        formula_label_->setText(QStringLiteral("Schwartz révisée 2009 (< 18 ans)"));
    } else {
        formula_label_->setText(QStringLiteral("CKD-EPI 2021 sans race (≥ 18 ans)"));
    }

    if (br.edfg_relatif.has_value()) {
        egfr_rel_label_->setText(
            QStringLiteral("%1 mL/min/1,73 m²").arg(*br.edfg_relatif, 0, 'f', 1));
    } else if (!br.creatinine_umol_l.has_value()) {
        egfr_rel_label_->setText(QStringLiteral("Créatininémie manquante"));
    } else {
        egfr_rel_label_->setText(QStringLiteral("Taille requise (< 18 ans)"));
    }

    if (br.edfg_absolu.has_value()) {
        egfr_abs_label_->setText(QStringLiteral("%1 mL/min").arg(*br.edfg_absolu, 0, 'f', 1));
    } else {
        egfr_abs_label_->setText(QStringLiteral("—"));
    }

    if (!br.creatinine_umol_l.has_value()) {
        renal_validity_badge_->setText(QStringLiteral("Bilan non renseigné"));
        renal_validity_badge_->setStyleSheet(QStringLiteral(
            "background-color: #eef2f6; color: #475467; border: 1px solid #d0d5dd; "
            "border-radius: 10px; padding: 4px 10px; font-weight: 700; font-size: 12px;"));
        return;
    }

    const int limit_days = br.contexte_aigu_ou_hospitalise ? 7 : 90;
    const QString mode_txt = br.contexte_aigu_ou_hospitalise
        ? QStringLiteral("aigu ≤ 7 j")
        : QStringLiteral("stable ≤ 90 j");
    const bool valid = br.age_jours <= limit_days;

    if (valid) {
        renal_validity_badge_->setText(
            QStringLiteral("VALIDE · %1 j (%2)").arg(br.age_jours).arg(mode_txt));
        renal_validity_badge_->setStyleSheet(QStringLiteral(
            "background-color: #ecfdf3; color: #027a48; border: 1px solid #abefc6; "
            "border-radius: 10px; padding: 4px 10px; font-weight: 700; font-size: 12px;"));
    } else {
        renal_validity_badge_->setText(
            QStringLiteral("PÉRIMÉ · %1 j (%2)").arg(br.age_jours).arg(mode_txt));
        renal_validity_badge_->setStyleSheet(QStringLiteral(
            "background-color: #fef3f2; color: #b42318; border: 1px solid #fecdca; "
            "border-radius: 10px; padding: 4px 10px; font-weight: 700; font-size: 12px;"));
    }
}

void Step1PatientWidget::notify_changed() {
    if (!loading_) {
        update_risk_profile();
        emit patient_changed();
    }
}

void Step1PatientWidget::set_route(ines::domain::VoieAdministration voie) {
    route_ = voie;
    update_risk_profile();
}

void Step1PatientWidget::update_risk_profile() {
    if (risk_profile_layout_ == nullptr) return;
    while (auto* item = risk_profile_layout_->takeAt(0)) {
        if (auto* w = item->widget()) {
            w->hide(); // deleteLater() keeps painting until the event loop runs
            w->deleteLater();
        }
        delete item;
    }
    ines::domain::Examen ex;
    ex.patient = build_patient_snapshot();
    ex.urgence_vitale = vital_emergency_chk_->isChecked();
    ex.protocole.voie = route_;

    auto add_line = [this](const ines::renal::FacteurRisque& f) {
        auto* row = new QWidget(risk_profile_box_);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(4, 0, 4, 0);
        const QString mark = f.independant ? (f.present ? QStringLiteral("☑") : QStringLiteral("☐"))
                                           : (f.present ? QStringLiteral("●") : QStringLiteral("○"));
        auto* label = new QLabel(QStringLiteral("%1  %2").arg(mark, QString::fromStdString(f.libelle)), row);
        QString style = QStringLiteral("font-size: 12.5px; border: none; ");
        if (!f.independant) style += QStringLiteral("color: #94a3b8;");
        else if (f.present) style += QStringLiteral("color: #b42318; font-weight: 700;");
        else style += QStringLiteral("color: #334155;");
        label->setStyleSheet(style);
        auto* why = new QPushButton(QStringLiteral("Pourquoi ?"), row);
        why->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: 1px solid #cbd5e1; border-radius: 9px; "
            "padding: 1px 8px; color: #1e3a5f; font-size: 11px; }"));
        const QString title = QString::fromStdString(f.libelle);
        const QString expl = QString::fromStdString(f.explication);
        const std::string key = f.source_key;
        connect(why, &QPushButton::clicked, this, [this, title, expl, key]() {
            make_source_provenance_dialog(this, title, expl, key)->open();
        });
        h->addWidget(label, 1);
        h->addWidget(why);
        risk_profile_layout_->addWidget(row);
    };

    const auto facteurs = ines::renal::profil_risque(ex);
    auto* t1 = new QLabel(QStringLiteral("<b>Facteurs de risque d'IRA-PC</b> (CIRTACI V2.4)"), risk_profile_box_);
    risk_profile_layout_->addWidget(t1);
    for (const auto& f : facteurs) if (f.independant) add_line(f);
    auto* t2 = new QLabel(QStringLiteral("<b style='color:#64748b'>Évalués mais non facteurs indépendants</b> "
                                         "<span style='color:#94a3b8'>(questions de dépistage)</span>"),
                          risk_profile_box_);
    risk_profile_layout_->addWidget(t2);
    for (const auto& f : facteurs) if (!f.independant) add_line(f);
}

} // namespace ines::ui
