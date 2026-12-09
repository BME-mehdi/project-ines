#include "step3_protocol_widget.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QStringList>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "core/math/clinical_math.hpp"

namespace ines::ui {
namespace {

using ines::domain::DialyseType;
using ines::domain::NiveauAlerte;
using ines::domain::Protocole;
using ines::domain::TypeExamen;
using ines::domain::VoieAdministration;

QString preset_display_label(TypeExamen type, const std::string& nom) {
    const QString code = QString::fromStdString(ines::domain::to_string(type));
    if (nom.empty()) {
        return code;
    }
    return QStringLiteral("%1 — %2").arg(code, QString::fromStdString(nom));
}

std::optional<double> compute_patient_egfr(const ines::domain::Patient& patient) {
    const auto& bilan = patient.dossier.bilan_renal;
    if (bilan.edfg_relatif.has_value()) {
        return bilan.edfg_relatif;
    }
    if (!bilan.creatinine_umol_l.has_value() || *bilan.creatinine_umol_l <= 0.0) {
        return std::nullopt;
    }
    if (patient.age_ans < 0) {
        return std::nullopt;
    }
    if (patient.age_ans < 18 &&
        (!patient.taille_cm.has_value() || *patient.taille_cm <= 0.0)) {
        return std::nullopt;
    }
    return ines::math::compute_relative_egfr(
        *bilan.creatinine_umol_l, patient.age_ans, patient.sexe, patient.taille_cm);
}

std::optional<double> compute_patient_egfr_abs(const ines::domain::Patient& patient,
                                               const std::optional<double>& egfr_rel) {
    const auto& bilan = patient.dossier.bilan_renal;
    if (bilan.edfg_absolu.has_value()) {
        return bilan.edfg_absolu;
    }
    if (egfr_rel.has_value() && patient.poids_kg > 0.0 &&
        patient.taille_cm.has_value() && *patient.taille_cm > 0.0) {
        return ines::math::compute_absolute_egfr(*egfr_rel, patient.poids_kg, *patient.taille_cm);
    }
    return std::nullopt;
}

bool is_hydration_indicated(const ines::domain::Patient& patient,
                            VoieAdministration route,
                            const std::optional<double>& egfr_rel) {
    const auto& dossier = patient.dossier;
    const bool hd_or_anuric =
        (dossier.dialyse == DialyseType::HEMODIALYSIS ||
         dossier.dialyse == DialyseType::PERITONEAL_WITHOUT_DIURESIS);
    if (hd_or_anuric) {
        return false;
    }
    const bool suspected_aki = dossier.insuffisance_renale_aigue;
    if (!egfr_rel.has_value() && !suspected_aki) {
        return false;
    }
    if (route == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE) {
        return suspected_aki || (egfr_rel.has_value() && *egfr_rel < 45.0);
    }
    return suspected_aki || (egfr_rel.has_value() && *egfr_rel < 30.0);
}

void set_combo_by_int_data(QComboBox* combo, int target_value) {
    for (int i = 0; i < combo->count(); ++i) {
        if (combo->itemData(i).toInt() == target_value) {
            combo->setCurrentIndex(i);
            return;
        }
    }
}

} // namespace

Step3ProtocolWidget::Step3ProtocolWidget(QWidget* parent)
    : QWidget(parent) {
    available_protocols_ = ines::math::default_protocols();
    current_proto_ = ines::math::preset_for_type(TypeExamen::CTP);
    setup_ui();
    populate_preset_combo(current_proto_.type_examen);
    apply_protocol_to_controls(current_proto_);
}

void Step3ProtocolWidget::setup_ui() {
    auto* root_layout = new QVBoxLayout(this);
    root_layout->setContentsMargins(12, 12, 12, 12);
    root_layout->setSpacing(12);

    auto* title_label = new QLabel(
        QStringLiteral("Étape 3 — Paramétrage du protocole d'injection & voie d'administration"),
        this);
    title_label->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #0F172A;"));
    root_layout->addWidget(title_label);

    alert_banner_ = new QLabel(this);
    alert_banner_->setWordWrap(true);
    alert_banner_->setTextFormat(Qt::RichText);
    alert_banner_->hide();
    root_layout->addWidget(alert_banner_);
    fix_bar_ = new QWidget(this);  // one button per proposed fix, rebuilt with the banner
    new QHBoxLayout(fix_bar_);
    fix_bar_->layout()->setContentsMargins(0, 0, 0, 0);
    fix_bar_->hide();
    root_layout->addWidget(fix_bar_);

    // Preset & route group
    auto* preset_group = new QGroupBox(QStringLiteral("Sélection du protocole et voie d'administration"), this);
    auto* preset_layout = new QFormLayout(preset_group);
    preset_layout->setSpacing(8);

    preset_combo_ = new QComboBox(preset_group);
    preset_layout->addRow(QStringLiteral("Protocole prédéfini :"), preset_combo_);

    reference_label_ = new QLabel(preset_group);
    reference_label_->setWordWrap(true);
    reference_label_->setStyleSheet(
        QStringLiteral("color: #334155; background: #F8FAFC; border: 1px solid #CBD5E1; "
                       "border-radius: 6px; padding: 6px 10px; font-size: 12px;"));
    preset_layout->addRow(QStringLiteral("Bornes cliniques :"), reference_label_);

    // Scanner = voie intraveineuse uniquement (la voie artérielle relève de l'angiographie, hors périmètre).
    preset_layout->addRow(QStringLiteral("Voie d'administration :"),
                          new QLabel(QStringLiteral("Intraveineuse (IV)"), preset_group));

    root_layout->addWidget(preset_group);

    // Injection parameters group
    auto* params_group = new QGroupBox(QStringLiteral("Paramètres d'injection"), this);
    auto* params_grid = new QGridLayout(params_group);
    params_grid->setSpacing(10);

    volume_spin_ = new QDoubleSpinBox(params_group);
    volume_spin_->setRange(0.0, 300.0);
    volume_spin_->setDecimals(1);
    volume_spin_->setSingleStep(5.0);
    volume_spin_->setSuffix(QStringLiteral(" mL"));

    debit_spin_ = new QDoubleSpinBox(params_group);
    debit_spin_->setRange(0.5, 15.0);
    debit_spin_->setDecimals(1);
    debit_spin_->setSingleStep(0.5);
    debit_spin_->setSuffix(QStringLiteral(" mL/s"));

    relais_saline_spin_ = new QDoubleSpinBox(params_group);
    relais_saline_spin_->setRange(0.0, 50.0);
    relais_saline_spin_->setDecimals(1);
    relais_saline_spin_->setSingleStep(5.0);
    relais_saline_spin_->setSuffix(QStringLiteral(" mL"));

    calibre_combo_ = new QComboBox(params_group);
    calibre_combo_->addItem(QStringLiteral("16 G (Orange — haut débit CTP > 5 mL/s)"), 16);
    calibre_combo_->addItem(QStringLiteral("18 G (Vert — standard TSA / CTA / ME)"), 18);
    calibre_combo_->addItem(QStringLiteral("20 G (Rose — Brain CT / faible débit)"), 20);
    calibre_combo_->addItem(QStringLiteral("22 G (Bleu — pédiatrie / veine fine)"), 22);

    duree_acq_spin_ = new QDoubleSpinBox(params_group);
    duree_acq_spin_->setRange(0.0, 180.0);
    duree_acq_spin_->setDecimals(1);
    duree_acq_spin_->setSingleStep(5.0);
    duree_acq_spin_->setSuffix(QStringLiteral(" s"));

    ctp_duration_helper_widget_ = new QWidget(params_group);
    auto* helper_layout = new QHBoxLayout(ctp_duration_helper_widget_);
    helper_layout->setContentsMargins(0, 0, 0, 0);
    helper_layout->setSpacing(6);
    ctp_40s_btn_ = new QPushButton(QStringLiteral("40 s (Fiche 20)"), ctp_duration_helper_widget_);
    ctp_65s_btn_ = new QPushButton(QStringLiteral("65 s (Étendu 60–70 s)"), ctp_duration_helper_widget_);
    helper_layout->addWidget(ctp_40s_btn_);
    helper_layout->addWidget(ctp_65s_btn_);
    helper_layout->addStretch();

    params_grid->addWidget(new QLabel(QStringLiteral("Volume PDC :"), params_group), 0, 0);
    params_grid->addWidget(volume_spin_, 0, 1);
    params_grid->addWidget(new QLabel(QStringLiteral("Débit d'injection :"), params_group), 0, 2);
    params_grid->addWidget(debit_spin_, 0, 3);

    params_grid->addWidget(new QLabel(QStringLiteral("Relais sérum physiologique (0–50) :"), params_group), 1, 0);
    params_grid->addWidget(relais_saline_spin_, 1, 1);
    params_grid->addWidget(new QLabel(QStringLiteral("Calibre cathéter :"), params_group), 1, 2);
    params_grid->addWidget(calibre_combo_, 1, 3);

    params_grid->addWidget(new QLabel(QStringLiteral("Durée d'acquisition / délai :"), params_group), 2, 0);
    params_grid->addWidget(duree_acq_spin_, 2, 1);
    params_grid->addWidget(ctp_duration_helper_widget_, 2, 2, 1, 2);

    root_layout->addWidget(params_group);

    // Brain-Death Fiche 21 hemodynamic groupbox
    brain_death_group_ = new QGroupBox(
        QStringLiteral("Critères hémodynamiques et techniques — Mort encéphalique (Neuro Fiche 21 / SFNR)"),
        this);
    brain_death_group_->setStyleSheet(
        QStringLiteral("QGroupBox { font-weight: 600; border: 1px solid #94A3B8; border-radius: 6px; "
                       "margin-top: 8px; padding-top: 10px; background: #F8FAFC; } "
                       "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"));
    auto* bd_grid = new QGridLayout(brain_death_group_);
    bd_grid->setSpacing(8);

    pam_enabled_cb_ = new QCheckBox(QStringLiteral("PAM (cible > 65 mmHg) :"), brain_death_group_);
    pam_spin_ = new QDoubleSpinBox(brain_death_group_);
    pam_spin_->setRange(0.0, 250.0);
    pam_spin_->setDecimals(1);
    pam_spin_->setSuffix(QStringLiteral(" mmHg"));

    diurese_enabled_cb_ = new QCheckBox(QStringLiteral("Diurèse (cible > 100 mL/h) :"), brain_death_group_);
    diurese_spin_ = new QDoubleSpinBox(brain_death_group_);
    diurese_spin_->setRange(0.0, 1000.0);
    diurese_spin_->setDecimals(1);
    diurese_spin_->setSuffix(QStringLiteral(" mL/h"));

    pvc_enabled_cb_ = new QCheckBox(QStringLiteral("PVC (cible 6–8 mmHg) :"), brain_death_group_);
    pvc_spin_ = new QDoubleSpinBox(brain_death_group_);
    pvc_spin_->setRange(0.0, 40.0);
    pvc_spin_->setDecimals(1);
    pvc_spin_->setSuffix(QStringLiteral(" mmHg"));

    delai_me_enabled_cb_ = new QCheckBox(QStringLiteral("Délai diagnostic (cible ≥ 6 h) :"), brain_death_group_);
    delai_me_spin_ = new QDoubleSpinBox(brain_death_group_);
    delai_me_spin_->setRange(0.0, 240.0);
    delai_me_spin_->setDecimals(1);
    delai_me_spin_->setSuffix(QStringLiteral(" h"));

    injecteur_auto_cb_ = new QCheckBox(
        QStringLiteral("Injecteur automatique utilisé (obligatoire SFNR Fiche 21)"),
        brain_death_group_);
    injecteur_auto_cb_->setChecked(true);

    bd_grid->addWidget(pam_enabled_cb_, 0, 0);
    bd_grid->addWidget(pam_spin_, 0, 1);
    bd_grid->addWidget(diurese_enabled_cb_, 0, 2);
    bd_grid->addWidget(diurese_spin_, 0, 3);
    bd_grid->addWidget(pvc_enabled_cb_, 1, 0);
    bd_grid->addWidget(pvc_spin_, 1, 1);
    bd_grid->addWidget(delai_me_enabled_cb_, 1, 2);
    bd_grid->addWidget(delai_me_spin_, 1, 3);
    bd_grid->addWidget(injecteur_auto_cb_, 2, 0, 1, 4);

    root_layout->addWidget(brain_death_group_);

    // Live calculated summary banner
    auto* summary_frame = new QFrame(this);
    summary_frame->setFrameShape(QFrame::StyledPanel);
    summary_frame->setStyleSheet(
        QStringLiteral("QFrame { background: #EFF6FF; border: 1px solid #93C5FD; "
                       "border-radius: 8px; padding: 8px; }"));
    auto* summary_layout = new QVBoxLayout(summary_frame);
    summary_layout->setSpacing(6);

    auto* summary_title = new QLabel(QStringLiteral("Résumé clinique calculé en temps réel"), summary_frame);
    summary_title->setStyleSheet(QStringLiteral("font-weight: 700; color: #1E3A8A; border: none;"));
    summary_layout->addWidget(summary_title);

    iodine_summary_label_ = new QLabel(summary_frame);
    iodine_summary_label_->setWordWrap(true);
    iodine_summary_label_->setStyleSheet(QStringLiteral("color: #0F172A; border: none;"));
    summary_layout->addWidget(iodine_summary_label_);

    duration_summary_label_ = new QLabel(summary_frame);
    duration_summary_label_->setWordWrap(true);
    duration_summary_label_->setStyleSheet(QStringLiteral("color: #0F172A; border: none;"));
    summary_layout->addWidget(duration_summary_label_);

    hydration_summary_label_ = new QLabel(summary_frame);
    hydration_summary_label_->setWordWrap(true);
    hydration_summary_label_->setStyleSheet(QStringLiteral("color: #0F172A; border: none;"));
    summary_layout->addWidget(hydration_summary_label_);

    root_layout->addWidget(summary_frame);
    root_layout->addStretch();

    // Signal wiring
    connect(preset_combo_, &QComboBox::currentIndexChanged,
            this, &Step3ProtocolWidget::on_preset_changed);
    connect(volume_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(debit_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(relais_saline_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(calibre_combo_, &QComboBox::currentIndexChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(duree_acq_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);

    connect(ctp_40s_btn_, &QPushButton::clicked, this, [this]() {
        duree_acq_spin_->setValue(40.0);
    });
    connect(ctp_65s_btn_, &QPushButton::clicked, this, [this]() {
        duree_acq_spin_->setValue(65.0);
    });

    connect(pam_enabled_cb_, &QCheckBox::toggled, this, [this](bool checked) {
        pam_spin_->setEnabled(!read_only_ && checked);
        on_parameter_modified();
    });
    connect(diurese_enabled_cb_, &QCheckBox::toggled, this, [this](bool checked) {
        diurese_spin_->setEnabled(!read_only_ && checked);
        on_parameter_modified();
    });
    connect(pvc_enabled_cb_, &QCheckBox::toggled, this, [this](bool checked) {
        pvc_spin_->setEnabled(!read_only_ && checked);
        on_parameter_modified();
    });
    connect(delai_me_enabled_cb_, &QCheckBox::toggled, this, [this](bool checked) {
        delai_me_spin_->setEnabled(!read_only_ && checked);
        on_parameter_modified();
    });

    connect(pam_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(diurese_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(pvc_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(delai_me_spin_, &QDoubleSpinBox::valueChanged,
            this, &Step3ProtocolWidget::on_parameter_modified);
    connect(injecteur_auto_cb_, &QCheckBox::toggled,
            this, &Step3ProtocolWidget::on_parameter_modified);
}

void Step3ProtocolWidget::set_available_protocols(const std::vector<Protocole>& protocols) {
    available_protocols_ = protocols.empty() ? ines::math::default_protocols() : protocols;
    const TypeExamen active_type = static_cast<TypeExamen>(preset_combo_->currentData().toInt());
    populate_preset_combo(active_type);
    update_preset_reference_banner();
}

void Step3ProtocolWidget::load_examen_protocol(const Protocole& proto,
                                               const ines::domain::Patient& patient,
                                               const std::optional<ines::domain::ProduitContraste>& product) {
    patient_ = patient;
    product_ = product;
    current_proto_ = proto;

    if (current_proto_.type_examen == TypeExamen::BRAIN_DEATH &&
        current_proto_.volume_ml <= 0.0 &&
        patient_.poids_kg > 0.0) {
        current_proto_.volume_ml = 2.0 * patient_.poids_kg;
    }

    populate_preset_combo(current_proto_.type_examen);
    apply_protocol_to_controls(current_proto_);
}

Protocole Step3ProtocolWidget::current_protocol() const {
    Protocole proto = current_proto_;
    proto.type_examen = static_cast<TypeExamen>(preset_combo_->currentData().toInt());

    const Protocole ref = find_preset(proto.type_examen);
    if (proto.id.empty() || proto.id != ref.id) {
        proto.id = ref.id;
        proto.nom = ref.nom;
        proto.source_reference = ref.source_reference;
        proto.volume_min_ml = ref.volume_min_ml;
        proto.volume_max_ml = ref.volume_max_ml;
        proto.debit_min_ml_s = ref.debit_min_ml_s;
        proto.debit_max_ml_s = ref.debit_max_ml_s;
        proto.concentration_min_mg_i_ml = ref.concentration_min_mg_i_ml;
        proto.calibre_recommande_g = ref.calibre_recommande_g;
    }

    proto.voie = VoieAdministration::INTRAVEINEUSE;

    proto.volume_ml = volume_spin_->value();
    proto.debit_ml_s = debit_spin_->value();
    proto.relais_saline_ml = relais_saline_spin_->value();
    proto.calibre_g = calibre_combo_->currentData().toInt();
    proto.duree_acquisition_s = duree_acq_spin_->value();
    proto.injecteur_automatique = injecteur_auto_cb_->isChecked();

    if (proto.type_examen == TypeExamen::BRAIN_DEATH) {
        proto.pam_mmhg = pam_enabled_cb_->isChecked()
                             ? std::optional<double>(pam_spin_->value())
                             : std::nullopt;
        proto.diurese_ml_h = diurese_enabled_cb_->isChecked()
                                 ? std::optional<double>(diurese_spin_->value())
                                 : std::nullopt;
        proto.pvc_mmhg = pvc_enabled_cb_->isChecked()
                             ? std::optional<double>(pvc_spin_->value())
                             : std::nullopt;
        proto.heures_depuis_diag_me = delai_me_enabled_cb_->isChecked()
                                          ? std::optional<double>(delai_me_spin_->value())
                                          : std::nullopt;
    } else {
        proto.pam_mmhg.reset();
        proto.diurese_ml_h.reset();
        proto.pvc_mmhg.reset();
        proto.heures_depuis_diag_me.reset();
    }

    return proto;
}

void Step3ProtocolWidget::set_read_only(bool ro) {
    read_only_ = ro;
    preset_combo_->setEnabled(!ro);

    volume_spin_->setEnabled(!ro);
    debit_spin_->setEnabled(!ro);
    relais_saline_spin_->setEnabled(!ro);
    calibre_combo_->setEnabled(!ro);
    duree_acq_spin_->setEnabled(!ro);
    ctp_40s_btn_->setEnabled(!ro);
    ctp_65s_btn_->setEnabled(!ro);

    pam_enabled_cb_->setEnabled(!ro);
    pam_spin_->setEnabled(!ro && pam_enabled_cb_->isChecked());
    diurese_enabled_cb_->setEnabled(!ro);
    diurese_spin_->setEnabled(!ro && diurese_enabled_cb_->isChecked());
    pvc_enabled_cb_->setEnabled(!ro);
    pvc_spin_->setEnabled(!ro && pvc_enabled_cb_->isChecked());
    delai_me_enabled_cb_->setEnabled(!ro);
    delai_me_spin_->setEnabled(!ro && delai_me_enabled_cb_->isChecked());
    injecteur_auto_cb_->setEnabled(!ro);
}

void Step3ProtocolWidget::on_preset_changed(int /*index*/) {
    if (updating_ui_) {
        return;
    }
    const TypeExamen new_type = static_cast<TypeExamen>(preset_combo_->currentData().toInt());
    Protocole preset = find_preset(new_type);

    if (new_type == TypeExamen::BRAIN_DEATH && preset.volume_ml <= 0.0 && patient_.poids_kg > 0.0) {
        preset.volume_ml = 2.0 * patient_.poids_kg;
    }
    preset.voie = VoieAdministration::INTRAVEINEUSE;
    // Preserve any existing Fiche 21 measurements if switching back to BRAIN_DEATH
    preset.pam_mmhg = current_proto_.pam_mmhg;
    preset.diurese_ml_h = current_proto_.diurese_ml_h;
    preset.pvc_mmhg = current_proto_.pvc_mmhg;
    preset.heures_depuis_diag_me = current_proto_.heures_depuis_diag_me;

    current_proto_ = preset;
    apply_protocol_to_controls(current_proto_);
    emit protocol_changed();
}

void Step3ProtocolWidget::on_parameter_modified() {
    if (updating_ui_) {
        return;
    }
    current_proto_ = current_protocol();
    update_summary_banner();
    emit protocol_changed();
}

void Step3ProtocolWidget::populate_preset_combo(TypeExamen selected_type) {
    const QSignalBlocker blocker(preset_combo_);
    preset_combo_->clear();

    const std::vector<TypeExamen> canonical_order = {
        TypeExamen::CTP,
        TypeExamen::TSA_CTA,
        TypeExamen::CTA_ART,
        TypeExamen::CTA_VEN,
        TypeExamen::BRAIN_CT,
        TypeExamen::BRAIN_DEATH,
    };

    for (TypeExamen type : canonical_order) {
        const Protocole p = find_preset(type);
        preset_combo_->addItem(preset_display_label(type, p.nom), static_cast<int>(type));
    }

    const bool has_autre =
        (selected_type == TypeExamen::AUTRE_CT) ||
        std::any_of(available_protocols_.begin(), available_protocols_.end(),
                    [](const Protocole& p) { return p.type_examen == TypeExamen::AUTRE_CT; });
    if (has_autre) {
        const Protocole p = find_preset(TypeExamen::AUTRE_CT);
        preset_combo_->addItem(preset_display_label(TypeExamen::AUTRE_CT, p.nom),
                               static_cast<int>(TypeExamen::AUTRE_CT));
    }

    set_combo_by_int_data(preset_combo_, static_cast<int>(selected_type));
}

void Step3ProtocolWidget::apply_protocol_to_controls(const Protocole& proto) {
    updating_ui_ = true;
    {
        const QSignalBlocker b_preset(preset_combo_);
        const QSignalBlocker b_vol(volume_spin_);
        const QSignalBlocker b_deb(debit_spin_);
        const QSignalBlocker b_sal(relais_saline_spin_);
        const QSignalBlocker b_cal(calibre_combo_);
        const QSignalBlocker b_dur(duree_acq_spin_);
        const QSignalBlocker b_pam_cb(pam_enabled_cb_);
        const QSignalBlocker b_pam(pam_spin_);
        const QSignalBlocker b_diu_cb(diurese_enabled_cb_);
        const QSignalBlocker b_diu(diurese_spin_);
        const QSignalBlocker b_pvc_cb(pvc_enabled_cb_);
        const QSignalBlocker b_pvc(pvc_spin_);
        const QSignalBlocker b_del_cb(delai_me_enabled_cb_);
        const QSignalBlocker b_del(delai_me_spin_);
        const QSignalBlocker b_inj(injecteur_auto_cb_);

        set_combo_by_int_data(preset_combo_, static_cast<int>(proto.type_examen));

        volume_spin_->setValue(proto.volume_ml);
        debit_spin_->setValue(proto.debit_ml_s > 0.0 ? proto.debit_ml_s : 1.0);
        relais_saline_spin_->setValue(std::clamp(proto.relais_saline_ml, 0.0, 50.0));
        set_combo_by_int_data(calibre_combo_, proto.calibre_g);
        duree_acq_spin_->setValue(proto.duree_acquisition_s);
        injecteur_auto_cb_->setChecked(proto.injecteur_automatique);

        pam_enabled_cb_->setChecked(proto.pam_mmhg.has_value());
        pam_spin_->setValue(proto.pam_mmhg.value_or(70.0));
        pam_spin_->setEnabled(!read_only_ && proto.pam_mmhg.has_value());

        diurese_enabled_cb_->setChecked(proto.diurese_ml_h.has_value());
        diurese_spin_->setValue(proto.diurese_ml_h.value_or(120.0));
        diurese_spin_->setEnabled(!read_only_ && proto.diurese_ml_h.has_value());

        pvc_enabled_cb_->setChecked(proto.pvc_mmhg.has_value());
        pvc_spin_->setValue(proto.pvc_mmhg.value_or(7.0));
        pvc_spin_->setEnabled(!read_only_ && proto.pvc_mmhg.has_value());

        delai_me_enabled_cb_->setChecked(proto.heures_depuis_diag_me.has_value());
        delai_me_spin_->setValue(proto.heures_depuis_diag_me.value_or(6.0));
        delai_me_spin_->setEnabled(!read_only_ && proto.heures_depuis_diag_me.has_value());
    }
    updating_ui_ = false;

    update_brain_death_visibility();
    update_duration_helpers_visibility();
    update_preset_reference_banner();
    update_summary_banner();
}

Protocole Step3ProtocolWidget::find_preset(TypeExamen type) const {
    for (const auto& p : available_protocols_) {
        if (p.type_examen == type) {
            return p;
        }
    }
    return ines::math::preset_for_type(type);
}

void Step3ProtocolWidget::update_brain_death_visibility() {
    const TypeExamen type = static_cast<TypeExamen>(preset_combo_->currentData().toInt());
    brain_death_group_->setVisible(type == TypeExamen::BRAIN_DEATH);
}

void Step3ProtocolWidget::update_duration_helpers_visibility() {
    const TypeExamen type = static_cast<TypeExamen>(preset_combo_->currentData().toInt());
    ctp_duration_helper_widget_->setVisible(type == TypeExamen::CTP);
}

void Step3ProtocolWidget::update_preset_reference_banner() {
    const TypeExamen type = static_cast<TypeExamen>(preset_combo_->currentData().toInt());
    const Protocole ref = find_preset(type);
    const QString source = QString::fromStdString(ref.source_reference);

    if (type == TypeExamen::BRAIN_DEATH) {
        const double target_vol = patient_.poids_kg > 0.0 ? 2.0 * patient_.poids_kg : 0.0;
        reference_label_->setText(
            QStringLiteral("Référence : %1 | Dose pondérale 2,0 mL/kg (≈ %2 mL) | "
                           "Débit 3,0 mL/s | Cathéter %3 G | Dernière hélice ≥ 60 s")
                .arg(source)
                .arg(target_vol, 0, 'f', 1)
                .arg(ref.calibre_recommande_g));
        return;
    }

    reference_label_->setText(
        QStringLiteral("Référence : %1 | Volume : %2–%3 mL | Débit : %4–%5 mL/s | "
                       "Conc. min : ≥ %6 mg I/mL | Cathéter rec. : %7 G")
            .arg(source)
            .arg(ref.volume_min_ml, 0, 'f', 0)
            .arg(ref.volume_max_ml, 0, 'f', 0)
            .arg(ref.debit_min_ml_s, 0, 'f', 1)
            .arg(ref.debit_max_ml_s, 0, 'f', 1)
            .arg(ref.concentration_min_mg_i_ml, 0, 'f', 0)
            .arg(ref.calibre_recommande_g));
}

void Step3ProtocolWidget::update_summary_banner() {
    const double vol = volume_spin_->value();
    const double flow = debit_spin_->value();
    const double saline = relais_saline_spin_->value();
    const VoieAdministration route = VoieAdministration::INTRAVEINEUSE;

    // 1. Iodine dose (g)
    const std::optional<double> egfr_rel = compute_patient_egfr(patient_);
    const std::optional<double> egfr_abs = compute_patient_egfr_abs(patient_, egfr_rel);

    if (product_.has_value()) {
        const double dose_g = ines::math::compute_iodine_dose_g(vol, product_->concentration_mg_i_ml);
        QString iodine_txt = QStringLiteral("• Dose d'iode : <b>%1 g I</b> (%2 mL × %3 mg I/mL — %4)")
                                 .arg(dose_g, 0, 'f', 2)
                                 .arg(vol, 0, 'f', 1)
                                 .arg(product_->concentration_mg_i_ml, 0, 'f', 0)
                                 .arg(QString::fromStdString(product_->nom));
        if (route == VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE &&
            egfr_abs.has_value() && *egfr_abs > 0.0) {
            const double esur_ratio = dose_g / *egfr_abs;
            iodine_txt += QStringLiteral(" | Ratio ESUR (g I / DFG abs) : <b>%1</b> (seuil &lt; 1,1)")
                              .arg(esur_ratio, 0, 'f', 2);
        }
        iodine_summary_label_->setText(iodine_txt);
    } else {
        const double ref_dose_g = ines::math::compute_iodine_dose_g(vol, 350.0);
        iodine_summary_label_->setText(
            QStringLiteral("• Dose d'iode : <i>Aucun produit sélectionné</i> "
                           "(estimation à 350 mg I/mL : %1 g I)")
                .arg(ref_dose_g, 0, 'f', 2));
    }

    // 2. Injection duration: PDC + Saline
    const double pdc_dur_s = ines::math::compute_injection_duration_s(vol, flow);
    const double sal_dur_s = ines::math::compute_injection_duration_s(saline, flow);
    const double total_dur_s = pdc_dur_s + sal_dur_s;
    if (saline > 0.0) {
        duration_summary_label_->setText(
            QStringLiteral("• Durée d'injection : <b>PDC %1 s + Saline %2 s = Total %3 s</b> "
                           "(à %4 mL/s)")
                .arg(pdc_dur_s, 0, 'f', 1)
                .arg(sal_dur_s, 0, 'f', 1)
                .arg(total_dur_s, 0, 'f', 1)
                .arg(flow, 0, 'f', 1));
    } else {
        duration_summary_label_->setText(
            QStringLiteral("• Durée d'injection : <b>PDC %1 s + Saline 0,0 s = Total %1 s</b> "
                           "(sans relais NaCl 0,9 %)")
                .arg(pdc_dur_s, 0, 'f', 1));
    }

    // 3. CIRTACI IV Hydration 7-15 mL/kg if indicated
    const bool hydration = is_hydration_indicated(patient_, route, egfr_rel);
    if (hydration && patient_.poids_kg > 0.0) {
        const auto [h_min, h_max] = ines::math::compute_hydration_range_ml(patient_.poids_kg);
        const bool overload_risk =
            patient_.dossier.insuffisance_cardiaque ||
            patient_.dossier.risque_surcharge_hydrosodee ||
            (egfr_rel.has_value() && *egfr_rel < 15.0);
        QString hyd_txt = QStringLiteral(
            "• <span style=\"color:#B45309; font-weight:700;\">Hydratation IV indiquée (7–15 mL/kg) :</span> "
            "<b>%1 – %2 mL</b> (pour %3 kg — NaCl 0,9 % ou NaHCO₃ 1,4 %)")
                              .arg(h_min, 0, 'f', 0)
                              .arg(h_max, 0, 'f', 0)
                              .arg(patient_.poids_kg, 0, 'f', 1);
        if (overload_risk) {
            hyd_txt += QStringLiteral(" — <i>Adapter au risque de surcharge hydrosodée (IC / DFG &lt; 15)</i>");
        }
        hydration_summary_label_->setText(hyd_txt);
    } else if (hydration) {
        hydration_summary_label_->setText(
            QStringLiteral("• <span style=\"color:#B45309; font-weight:700;\">Hydratation IV indiquée (7–15 mL/kg)</span> "
                           "(renseigner le poids du patient pour calculer le volume en mL)."));
    } else if (patient_.dossier.dialyse == DialyseType::PERITONEAL_WITH_DIURESIS) {
        hydration_summary_label_->setText(
            QStringLiteral("• Hydratation IV : Dialyse péritonéale avec diurèse résiduelle — "
                           "envisager hydratation IV selon avis néphrologique."));
    } else if (patient_.dossier.hypovolemie_ou_deshydratation && patient_.poids_kg > 0.0) {
        const auto [h_min, h_max] = ines::math::compute_hydration_range_ml(patient_.poids_kg);
        hydration_summary_label_->setText(
            QStringLiteral("• Hydratation IV : Correction d'hypovolémie / déshydratation marquée "
                           "recommandée (réf. 7–15 mL/kg : %1 – %2 mL).")
                .arg(h_min, 0, 'f', 0)
                .arg(h_max, 0, 'f', 0));
    } else {
        hydration_summary_label_->setText(
            QStringLiteral("• Hydratation IV (7–15 mL/kg) : Non indiquée systématiquement selon CIRTACI V2.4."));
    }
}

void Step3ProtocolWidget::set_alert_highlights(
    const std::map<ines::workflow::Cible, ines::workflow::Surlignage>& h,
    const std::vector<std::pair<int, ines::workflow::Surlignage>>& points,
    const std::vector<ines::workflow::Proposition>& fixes) {
    using ines::workflow::Cible;
    const std::pair<Cible, QWidget*> fields[] = {
        {Cible::VOLUME, volume_spin_},       {Cible::DEBIT, debit_spin_},
        {Cible::CATHETER, calibre_combo_},   {Cible::RELAIS_SALINE, relais_saline_spin_},
        {Cible::CRITERES_ME, brain_death_group_},
    };
    for (const auto& [cible, w] : fields) {
        const auto it = h.find(cible);
        if (it == h.end()) {
            w->setStyleSheet(QString());
            w->setToolTip(QString());
            continue;
        }
        const bool bloq = it->second.niveau == NiveauAlerte::BLOQUANTE;
        w->setStyleSheet(QStringLiteral("%1 { border: 2px solid %2; background: %3; border-radius: 4px; }")
                             .arg(QString::fromLatin1(w->metaObject()->className()),
                                  bloq ? QStringLiteral("#B42318") : QStringLiteral("#D97706"),
                                  bloq ? QStringLiteral("#FEF3F2") : QStringLiteral("#FFFBEB")));
        w->setToolTip(QStringLiteral("%1 — %2").arg(QString::fromStdString(it->second.code),
                                                    QString::fromStdString(it->second.message)));
    }

    // Banner: every point to check, here or on another step (red first).
    static const char* const where[] = {"Étape 1 · Patient", "Étape 2 · Produit", "Ici",
                                        "Étape 4 · Vérification et signature", "Étape 5 · Injection et suivi"};
    QStringList lines;
    bool any_block = false;
    for (const auto& [etape, s] : points) {
        const bool bloq = s.niveau == NiveauAlerte::BLOQUANTE;
        any_block = any_block || bloq;
        lines << QStringLiteral("<span style='color:%1'>●</span> <b>%2</b> — %3 · %4")
                     .arg(bloq ? QStringLiteral("#B42318") : QStringLiteral("#D97706"),
                          QString::fromStdString(s.code),
                          QString::fromStdString(s.message.substr(0, s.message.find(". "))).toHtmlEscaped(),
                          (etape == 3 && !bloq) ? QStringLiteral("Étape 4 · à confirmer avec un motif")
                                                : QString::fromUtf8(where[etape]));
    }
    // Proposed fixes: the clinician clicks to apply; rules re-run through protocol_changed().
    auto* bar = static_cast<QHBoxLayout*>(fix_bar_->layout());
    while (QLayoutItem* item = bar->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();  // may be the button being clicked
        delete item;
    }
    if (!fixes.empty()) {
        auto* lbl = new QLabel(QStringLiteral("<b>Corrections proposées :</b>"), fix_bar_);
        bar->addWidget(lbl);
    }
    for (const auto& f : fixes) {
        auto* btn = new QPushButton(QString::fromStdString(f.texte), fix_bar_);
        btn->setToolTip(QStringLiteral("Répond à %1. Proposition : à valider par le médecin.").arg(QString::fromStdString(f.code)));
        btn->setStyleSheet(QStringLiteral("QPushButton { background: #ECFDF3; color: #05603A; border: 1px solid #6CE9A6; "
                                          "border-radius: 5px; padding: 5px 10px; font-weight: 600; }"
                                          "QPushButton:hover { background: #D1FADF; }"));
        btn->setEnabled(!read_only_);
        connect(btn, &QPushButton::clicked, this, [this, f]() { apply_fix(f); });
        bar->addWidget(btn);
    }
    bar->addStretch(1);
    fix_bar_->setVisible(!fixes.empty());

    alert_banner_->setVisible(!lines.isEmpty());
    alert_banner_->setText(QStringLiteral("<b>À vérifier</b> (en rouge : bloquant ; en jaune : avertissement à confirmer)<br>") +
                           lines.join(QStringLiteral("<br>")));
    alert_banner_->setStyleSheet(QStringLiteral("QLabel { background: %1; border: 1px solid %2; border-radius: 6px; padding: 8px; }")
                                     .arg(any_block ? QStringLiteral("#FEF3F2") : QStringLiteral("#FFFBEB"),
                                          any_block ? QStringLiteral("#FECDCA") : QStringLiteral("#FCD34D")));
}

void Step3ProtocolWidget::apply_fix(const ines::workflow::Proposition& f) {
    using ines::workflow::Action;
    if (read_only_) return;
    switch (f.action) {
        case Action::DEBIT: debit_spin_->setValue(f.valeur); break;
        case Action::VOLUME: volume_spin_->setValue(f.valeur); break;
        case Action::RELAIS_SALINE: relais_saline_spin_->setValue(f.valeur); break;
        case Action::CATHETER: set_combo_by_int_data(calibre_combo_, static_cast<int>(f.valeur)); break;
        case Action::ALLER_ETAPE: emit go_to_step_requested(static_cast<int>(f.valeur)); return;
    }
    on_parameter_modified();  // re-evaluates the rules, which refreshes highlights and proposals
}

} // namespace ines::ui
