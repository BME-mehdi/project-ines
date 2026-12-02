#include "ui/step2_product_widget.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QColor>
#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ines::ui {

namespace {

ines::ai::ExamType map_exam_type(ines::domain::TypeExamen type) {
    switch (type) {
        case ines::domain::TypeExamen::CTP:
            return ines::ai::ExamType::CTP;
        case ines::domain::TypeExamen::TSA_CTA:
            return ines::ai::ExamType::TSA_CTA;
        case ines::domain::TypeExamen::CTA_ART:
        case ines::domain::TypeExamen::CTA_VEN:
        case ines::domain::TypeExamen::BRAIN_CT:
        case ines::domain::TypeExamen::BRAIN_DEATH:
        case ines::domain::TypeExamen::AUTRE_CT:
            return ines::ai::ExamType::AUTRE_CT;
    }
    return ines::ai::ExamType::AUTRE_CT;
}

QString exam_label_fr(ines::domain::TypeExamen type) {
    switch (type) {
        case ines::domain::TypeExamen::CTP: return QStringLiteral("Scanner perfusion (CTP)");
        case ines::domain::TypeExamen::TSA_CTA: return QStringLiteral("Angioscanner TSA");
        case ines::domain::TypeExamen::CTA_ART: return QStringLiteral("Angio-TDM artériel");
        case ines::domain::TypeExamen::CTA_VEN: return QStringLiteral("Angio-TDM veineux");
        case ines::domain::TypeExamen::BRAIN_CT: return QStringLiteral("TDM cérébrale injectée");
        case ines::domain::TypeExamen::BRAIN_DEATH: return QStringLiteral("Mort encéphalique");
        case ines::domain::TypeExamen::AUTRE_CT: return QStringLiteral("Autre TDM");
    }
    return QStringLiteral("TDM");
}

QString reaction_label_fr(ines::ai::ReactionType rt) {
    switch (rt) {
        case ines::ai::ReactionType::IGE_ALLERGIC: return QStringLiteral("IgE-médiée");
        case ines::ai::ReactionType::NON_ALLERGIC_CHEMOTOXIC: return QStringLiteral("Chémotoxique non allergique");
        case ines::ai::ReactionType::UNKNOWN: return QStringLiteral("Indéterminée");
    }
    return QStringLiteral("IgE-médiée");
}

QString epitope_badge_label(ines::ai::EpitopeGroup g) {
    switch (g) {
        case ines::ai::EpitopeGroup::GROUP_A: return QStringLiteral("Groupe A");
        case ines::ai::EpitopeGroup::GROUP_B: return QStringLiteral("Groupe B");
        case ines::ai::EpitopeGroup::NON_IODINATED: return QStringLiteral("Non iodé");
    }
    return QStringLiteral("Non iodé");
}

bool is_guardrail_blocked(const std::string& status) {
    return status == "BLOQUE_MEME_MOLECULE" ||
           status == "BLOQUE_TEST_CUTANE_POSITIF" ||
           status == "RUPTURE_STOCK_PCT";
}

QString guardrail_badge_style(const std::string& status) {
    if (is_guardrail_blocked(status)) {
        return QStringLiteral(
            "background-color: #fef3f2; color: #b42318; border: 1px solid #fecdca; "
            "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: 700;");
    }
    if (status == "NON_CONFORME_PROTOCOLE_350" ||
        status == "AVERTISSEMENT_ANAPHYLAXIE_GRADE_3_4" ||
        status == "URGENCE_VITALE_DEROGATION_ALLERGIE" ||
        status == "OPTION_NON_IODEE_NON_VASCULAIRE") {
        return QStringLiteral(
            "background-color: #fffaeb; color: #b54708; border: 1px solid #fedf89; "
            "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: 700;");
    }
    if (status == "VALIDE_TEST_CUTANE_NEGATIF" ||
        status == "ALTERNATIVE_NON_IODEE_RECOMMANDEE") {
        return QStringLiteral(
            "background-color: #ecfdf3; color: #027a48; border: 1px solid #abefc6; "
            "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: 700;");
    }
    return QStringLiteral(
        "background-color: #eff8ff; color: #175cd3; border: 1px solid #b2ddff; "
        "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: 700;");
}

bool is_product_in_stock(const ines::domain::ProduitContraste& p) {
    return p.en_stock_tunisie && p.lot.en_stock;
}

bool is_product_expired(const ines::domain::ProduitContraste& p) {
    const QDate exp = QDate::fromString(
        QString::fromStdString(p.lot.date_peremption_iso).left(10), Qt::ISODate);
    return exp.isValid() && exp < QDate::currentDate();
}

} // namespace

Step2ProductWidget::Step2ProductWidget(QWidget* parent) : QWidget(parent) {
    setup_ui();
}

void Step2ProductWidget::setup_ui() {
    auto* main_layout = new QVBoxLayout(this);
    main_layout->setContentsMargins(12, 12, 12, 12);
    main_layout->setSpacing(10);

    // Top bar: filter + selected product pill
    auto* top_bar = new QHBoxLayout();
    top_bar->setSpacing(12);

    filter_chk_ = new QCheckBox(
        QStringLiteral("Filtrer : ≥ 350 mg I/mL && basse/iso-osmolalité"),
        this);
    filter_chk_->setStyleSheet(QStringLiteral("font-weight: 600; color: #1e3a56;"));

    selected_summary_label_ = new QLabel(QStringLiteral("Produit sélectionné : Aucun"), this);
    selected_summary_label_->setStyleSheet(QStringLiteral(
        "background-color: #eef4fb; color: #0f2942; border: 1px solid #c6daf0; "
        "border-radius: 6px; padding: 6px 12px; font-weight: 600;"));

    top_bar->addWidget(filter_chk_);
    top_bar->addStretch(1);
    top_bar->addWidget(selected_summary_label_);
    main_layout->addLayout(top_bar);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);

    // Product catalog table
    table_ = new QTableWidget(0, 8, splitter);
    table_->setHorizontalHeaderLabels({
        QStringLiteral("Nom commercial"),
        QStringLiteral("Molécule"),
        QStringLiteral("Groupe épitope"),
        QStringLiteral("Concentration"),
        QStringLiteral("Osmolalité"),
        QStringLiteral("N° Lot"),
        QStringLiteral("Péremption"),
        QStringLiteral("Statut stock PCT")
    });
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(7, QHeaderView::ResizeToContents);
    table_->setStyleSheet(QStringLiteral(
        "QTableWidget { background-color: #ffffff; border: 1px solid #d4dfec; border-radius: 8px; "
        "gridline-color: #edf2f7; font-size: 12px; }"
        "QHeaderView::section { background-color: #f3f7fc; color: #0f2942; font-weight: 700; "
        "border: none; border-bottom: 1px solid #d4dfec; padding: 6px 8px; }"
        "QTableWidget::item:selected { background-color: #dbeafe; color: #0f2942; }"));
    splitter->addWidget(table_);

    // ML Allergy Assistant panel (visible only when hypersensibilite_iode_documentee == true)
    ai_panel_ = new QFrame(splitter);
    ai_panel_->setStyleSheet(QStringLiteral(
        "QFrame#aiPanel { background-color: #f8fbff; border: 1px solid #b8d3f2; border-radius: 8px; }"));
    ai_panel_->setObjectName(QStringLiteral("aiPanel"));

    auto* ai_root = new QVBoxLayout(ai_panel_);
    ai_root->setContentsMargins(12, 10, 12, 10);
    ai_root->setSpacing(8);

    auto* ai_header_row = new QHBoxLayout();
    auto* ai_title = new QLabel(
        QStringLiteral("Assistant IA · Alternatives en cas d'allergie"),
        ai_panel_);
    ai_title->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; color: #175cd3;"));
    ai_context_label_ = new QLabel(ai_panel_);
    ai_context_label_->setStyleSheet(QStringLiteral("font-size: 12px; color: #344054;"));
    ai_header_row->addWidget(ai_title);
    ai_header_row->addStretch(1);
    ai_header_row->addWidget(ai_context_label_);
    ai_root->addLayout(ai_header_row);

    ai_status_label_ = new QLabel(ai_panel_);
    ai_status_label_->setWordWrap(true);
    ai_status_label_->setStyleSheet(QStringLiteral(
        "background-color: #fffaeb; color: #b54708; border: 1px solid #fedf89; "
        "border-radius: 6px; padding: 6px 10px; font-size: 12px;"));
    ai_status_label_->hide();
    ai_root->addWidget(ai_status_label_);

    auto* cards_scroll = new QScrollArea(ai_panel_);
    cards_scroll->setWidgetResizable(true);
    cards_scroll->setFrameShape(QFrame::NoFrame);
    cards_scroll->setMinimumHeight(180);

    auto* cards_container = new QWidget(cards_scroll);
    ai_cards_layout_ = new QVBoxLayout(cards_container);
    ai_cards_layout_->setContentsMargins(0, 0, 4, 0);
    ai_cards_layout_->setSpacing(8);
    cards_scroll->setWidget(cards_container);
    ai_root->addWidget(cards_scroll, 1);

    auto* disclaimer = new QLabel(
        QStringLiteral(
            "<b>Prototype, données synthétiques — non validé.</b> Avertissement CIRTACI / ESUR : L'assistant ML classe les alternatives à titre d'aide "
            "à la décision selon les clusters d'épitopes (Lerondeau et al.) et l'anamnèse saisie. "
            "Il ne remplace ni le jugement du radiologue sénior ni le bilan allergologique par tests cutanés. "
            "En cas d'antécédent Grade 3–4, le chariot d'urgence doit être prêt avant toute injection."),
        ai_panel_);
    disclaimer->setWordWrap(true);
    disclaimer->setStyleSheet(QStringLiteral(
        "background-color: #eef4fb; color: #334e68; border-left: 3px solid #1967d2; "
        "padding: 6px 10px; font-size: 11px; border-radius: 4px;"));
    ai_root->addWidget(disclaimer);

    ai_panel_->hide();
    splitter->addWidget(ai_panel_);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 3);

    main_layout->addWidget(splitter, 1);

    connect(filter_chk_, &QCheckBox::toggled, this, [this](bool) {
        apply_filter();
    });

    connect(table_, &QTableWidget::itemSelectionChanged, this, [this]() {
        if (read_only_) {
            sync_table_selection();
            return;
        }
        const int row = table_->currentRow();
        if (row < 0) {
            return;
        }
        const auto* item = table_->item(row, 0);
        if (!item) {
            return;
        }
        const std::string id = item->data(Qt::UserRole).toString().toStdString();
        if (id != selected_product_id_) {
            selected_product_id_ = id;
            update_selected_summary();
            emit product_selected(selected_product_id_);
        }
    });
}

void Step2ProductWidget::set_products(const std::vector<ines::domain::ProduitContraste>& products) {
    products_ = products;
    rebuild_table();
    apply_filter();
    sync_table_selection();
    update_selected_summary();
    refresh_ai_panel();
}

void Step2ProductWidget::set_context(const ines::domain::Patient& patient,
                                     ines::domain::TypeExamen exam_type,
                                     bool vital_emergency) {
    patient_ = patient;
    exam_type_ = exam_type;
    vital_emergency_ = vital_emergency;

    const bool has_allergy = patient_.dossier.allergie.hypersensibilite_iode_documentee;
    ai_panel_->setVisible(has_allergy);

    rebuild_table();
    apply_filter();
    sync_table_selection();
    refresh_ai_panel();
}

void Step2ProductWidget::select_product_id(const std::string& product_id) {
    selected_product_id_ = product_id;

    // Ensure target row is visible if currently hidden by filter
    if (!product_id.empty()) {
        const QString target = QString::fromStdString(product_id);
        for (int r = 0; r < table_->rowCount(); ++r) {
            const auto* item = table_->item(r, 0);
            if (item && item->data(Qt::UserRole).toString() == target && table_->isRowHidden(r)) {
                const QSignalBlocker blocker(filter_chk_);
                filter_chk_->setChecked(false);
                apply_filter();
                break;
            }
        }
    }

    sync_table_selection();
    update_selected_summary();
}

std::optional<ines::domain::ProduitContraste> Step2ProductWidget::selected_product() const {
    if (selected_product_id_.empty()) {
        return std::nullopt;
    }
    for (const auto& prod : products_) {
        if (prod.id == selected_product_id_) {
            return prod;
        }
    }
    return std::nullopt;
}

void Step2ProductWidget::set_read_only(bool ro) {
    read_only_ = ro;
    filter_chk_->setEnabled(!ro);
    for (auto* btn : ai_select_buttons_) {
        if (btn) {
            const bool can_click = btn->property("canSelect").toBool();
            btn->setEnabled(!ro && can_click);
        }
    }
}

void Step2ProductWidget::rebuild_table() {
    const QSignalBlocker blocker(table_);
    table_->setRowCount(static_cast<int>(products_.size()));

    const auto& allergy = patient_.dossier.allergie;
    const bool check_allergy = allergy.hypersensibilite_iode_documentee;
    const bool needs_350 =
        (exam_type_ == ines::domain::TypeExamen::CTP || exam_type_ == ines::domain::TypeExamen::TSA_CTA);

    for (int r = 0; r < static_cast<int>(products_.size()); ++r) {
        const auto& p = products_[static_cast<std::size_t>(r)];
        const bool in_stock = is_product_in_stock(p);
        const bool expired = is_product_expired(p);
        const bool is_culprit = check_allergy &&
            ((!allergy.culprit_product_id.empty() && p.id == allergy.culprit_product_id) ||
             (!allergy.culprit_molecule.empty() && p.molecule == allergy.culprit_molecule));

        auto* nom_item = new QTableWidgetItem(QString::fromStdString(p.nom));
        nom_item->setData(Qt::UserRole, QString::fromStdString(p.id));
        auto* mol_item = new QTableWidgetItem(QString::fromStdString(p.molecule));
        auto* grp_item = new QTableWidgetItem(QString::fromStdString(p.epitope_group));
        auto* conc_item = new QTableWidgetItem(
            QStringLiteral("%1 mg I/mL").arg(p.concentration_mg_i_ml, 0, 'f', 0));
        auto* osm_item = new QTableWidgetItem(
            QStringLiteral("%1 mOsm/kg (%2)")
                .arg(p.osmolalite_mosm_kg, 0, 'f', 0)
                .arg(QString::fromStdString(p.osmolalite_classe)));
        auto* lot_item = new QTableWidgetItem(QString::fromStdString(p.lot.numero_lot));
        auto* exp_item = new QTableWidgetItem(
            expired ? QStringLiteral("%1 (PÉRIMÉ)").arg(QString::fromStdString(p.lot.date_peremption_iso))
                    : QString::fromStdString(p.lot.date_peremption_iso));
        auto* stock_item = new QTableWidgetItem(
            in_stock ? QStringLiteral("En stock PCT") : QStringLiteral("Rupture stock"));

        if (!in_stock || expired || is_culprit) {
            const QColor warn_bg(254, 243, 242);
            const QColor warn_fg(180, 35, 24);
            for (auto* it : {nom_item, mol_item, grp_item, conc_item, osm_item, lot_item, exp_item, stock_item}) {
                it->setBackground(warn_bg);
            }
            stock_item->setForeground(warn_fg);
            if (expired) {
                exp_item->setForeground(warn_fg);
            }
        } else if (needs_350 && p.concentration_mg_i_ml < 350.0) {
            conc_item->setForeground(QColor(181, 71, 8));
        } else {
            stock_item->setForeground(QColor(2, 122, 72));
        }

        table_->setItem(r, 0, nom_item);
        table_->setItem(r, 1, mol_item);
        table_->setItem(r, 2, grp_item);
        table_->setItem(r, 3, conc_item);
        table_->setItem(r, 4, osm_item);
        table_->setItem(r, 5, lot_item);
        table_->setItem(r, 6, exp_item);
        table_->setItem(r, 7, stock_item);
    }
}

void Step2ProductWidget::apply_filter() {
    const bool filter_on = filter_chk_->isChecked();
    for (int r = 0; r < table_->rowCount(); ++r) {
        if (!filter_on) {
            table_->setRowHidden(r, false);
            continue;
        }
        const auto& p = products_[static_cast<std::size_t>(r)];
        const bool high_conc = p.concentration_mg_i_ml >= 350.0;
        const bool low_or_iso = (p.osmolalite_classe == "LOW" || p.osmolalite_classe == "ISO");
        table_->setRowHidden(r, !(high_conc && low_or_iso));
    }
}

void Step2ProductWidget::sync_table_selection() {
    const QSignalBlocker blocker(table_);
    if (selected_product_id_.empty()) {
        table_->clearSelection();
        return;
    }
    const QString target = QString::fromStdString(selected_product_id_);
    for (int r = 0; r < table_->rowCount(); ++r) {
        const auto* item = table_->item(r, 0);
        if (item && item->data(Qt::UserRole).toString() == target) {
            table_->selectRow(r);
            return;
        }
    }
    table_->clearSelection();
}

void Step2ProductWidget::update_selected_summary() {
    const auto prod = selected_product();
    if (!prod.has_value()) {
        selected_summary_label_->setText(QStringLiteral("Produit sélectionné : Aucun"));
        return;
    }
    selected_summary_label_->setText(
        QStringLiteral("Produit sélectionné : %1 (%2 · %3 mg I/mL · Lot %4)")
            .arg(QString::fromStdString(prod->nom),
                 QString::fromStdString(prod->molecule))
            .arg(prod->concentration_mg_i_ml, 0, 'f', 0)
            .arg(QString::fromStdString(prod->lot.numero_lot)));
}

std::vector<ines::ai::ContrastProduct> Step2ProductWidget::build_ai_catalog() const {
    auto catalog = ines::ai::AllergyRecommender::default_catalog();
    for (const auto& p : products_) {
        auto it = std::find_if(catalog.begin(), catalog.end(), [&](const auto& c) {
            return c.id == p.id;
        });
        const ines::ai::EpitopeGroup group =
            (p.epitope_group == "GROUP_B") ? ines::ai::EpitopeGroup::GROUP_B
                                           : ines::ai::EpitopeGroup::GROUP_A;
        const bool is_dimer = (p.osmolalite_classe == "ISO" || p.molecule == "iodixanol");
        const bool in_stock = is_product_in_stock(p) && !is_product_expired(p);

        if (it != catalog.end()) {
            it->brand_name = p.nom;
            it->molecule = p.molecule;
            it->epitope_group = group;
            it->is_dimer = is_dimer;
            it->concentration_mg_ml = static_cast<int>(std::lround(p.concentration_mg_i_ml));
            it->osmolality_mosm_kg = static_cast<int>(std::lround(p.osmolalite_mosm_kg));
            it->in_stock_tunisia_pct = in_stock;
            it->is_iodinated = true;
        } else {
            catalog.push_back({
                p.id,
                p.nom,
                p.molecule,
                group,
                is_dimer,
                static_cast<int>(std::lround(p.concentration_mg_i_ml)),
                static_cast<int>(std::lround(p.osmolalite_mosm_kg)),
                in_stock,
                true
            });
        }
    }
    return catalog;
}

void Step2ProductWidget::clear_ai_cards() {
    ai_select_buttons_.clear();
    while (QLayoutItem* item = ai_cards_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
}

void Step2ProductWidget::refresh_ai_panel() {
    clear_ai_cards();
    ai_status_label_->hide();

    const auto& allergy = patient_.dossier.allergie;
    if (!allergy.hypersensibilite_iode_documentee) {
        return;
    }

    const int grade = std::clamp(allergy.grade_ring_messmer, 1, 4);
    ai_context_label_->setText(
        QStringLiteral("Incriminé : %1 · Grade %2 · %3 · %4%5")
            .arg(QString::fromStdString(
                allergy.culprit_product_id.empty() ? "Non précisé" : allergy.culprit_product_id))
            .arg(grade)
            .arg(reaction_label_fr(allergy.reaction_type))
            .arg(exam_label_fr(exam_type_))
            .arg(vital_emergency_ ? QStringLiteral(" · URGENCE VITALE") : QString()));

    const auto catalog = build_ai_catalog();
    std::string culprit_id = allergy.culprit_product_id;
    if (culprit_id.empty() && !allergy.culprit_molecule.empty()) {
        for (const auto& c : catalog) {
            if (c.is_iodinated && c.molecule == allergy.culprit_molecule) {
                culprit_id = c.id;
                break;
            }
        }
    }

    if (culprit_id.empty()) {
        ai_status_label_->setText(QStringLiteral(
            "Veuillez sélectionner le produit incriminé à l'Étape 1 pour afficher les alternatives classées par l'assistant IA."));
        ai_status_label_->show();
        return;
    }

    try {
        ines::ai::AllergyRecommender recommender(
            ines::ai::AllergyRecommender::kDefaultWeights, catalog);

        const auto recs = recommender.recommend(
            culprit_id,
            grade,
            allergy.reaction_type,
            map_exam_type(exam_type_),
            vital_emergency_,
            allergy.skin_negative_ids,
            allergy.skin_positive_ids);

        int rank = 1;
        for (const auto& rec : recs) {
            auto* card = new QFrame(ai_panel_);
            card->setStyleSheet(QStringLiteral(
                "QFrame { background-color: #ffffff; border: 1px solid #d5e0ec; border-radius: 6px; }"));
            auto* card_layout = new QVBoxLayout(card);
            card_layout->setContentsMargins(10, 8, 10, 8);
            card_layout->setSpacing(4);

            auto* top = new QHBoxLayout();
            top->setSpacing(8);

            QString spec_txt;
            if (rec.concentration_mg_ml > 0) {
                spec_txt = QStringLiteral("%1 · %2 · %3 mg I/mL · %4 mOsm/kg")
                               .arg(QString::fromStdString(rec.molecule),
                                    epitope_badge_label(rec.epitope_group))
                               .arg(rec.concentration_mg_ml)
                               .arg(rec.osmolality_mosm_kg);
            } else {
                spec_txt = QStringLiteral("Imagerie sans produit de contraste iodé");
            }

            auto* name_lbl = new QLabel(
                QStringLiteral("#%1  %2  (%3)")
                    .arg(rank++)
                    .arg(QString::fromStdString(rec.brand_name), spec_txt),
                card);
            name_lbl->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 12px; color: #0f2942;"));

            auto* score_lbl = new QLabel(
                QStringLiteral("Score : %1 %").arg(rec.final_score * 100.0, 0, 'f', 0),
                card);
            score_lbl->setToolTip(
                QStringLiteral("Score ML brut : %1 · Score effectif : %2")
                    .arg(rec.ml_raw_score, 0, 'f', 3)
                    .arg(rec.final_score, 0, 'f', 3));
            score_lbl->setStyleSheet(QStringLiteral(
                "background-color: #f2f4f7; color: #1d2939; border-radius: 8px; "
                "padding: 2px 8px; font-weight: 700; font-size: 11px;"));

            auto* status_lbl = new QLabel(QString::fromStdString(rec.guardrail_status), card);
            status_lbl->setStyleSheet(guardrail_badge_style(rec.guardrail_status));

            const bool is_mri = (rec.id == "MRI_TOF_ASL");
            const bool is_ncct = (rec.id == "NCCT_PLAIN");
            const bool exists_in_products = std::any_of(
                products_.begin(), products_.end(),
                [&](const auto& p) { return p.id == rec.id; });
            const bool can_select =
                is_mri || (!is_ncct && exists_in_products && !is_guardrail_blocked(rec.guardrail_status));

            auto* select_btn = new QPushButton(
                is_mri ? QStringLiteral("Sélectionner (IRM)") : QStringLiteral("Sélectionner"),
                card);
            select_btn->setProperty("canSelect", can_select);
            select_btn->setEnabled(!read_only_ && can_select);
            select_btn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: #1967d2; color: #ffffff; border: none; "
                "border-radius: 5px; padding: 4px 12px; font-size: 11px; font-weight: 600; }"
                "QPushButton:hover { background-color: #1557b0; }"
                "QPushButton:disabled { background-color: #d0d5dd; color: #667085; }"));
            if (is_ncct) {
                select_btn->setToolTip(QStringLiteral("TDM sans injection : aucun produit iodé à sélectionner."));
            }

            const std::string rec_id = rec.id;
            connect(select_btn, &QPushButton::clicked, this, [this, is_mri, rec_id]() {
                if (read_only_) {
                    return;
                }
                if (is_mri) {
                    emit request_switch_to_mri();
                } else {
                    select_product_id(rec_id);
                    emit product_selected(rec_id);
                }
            });
            ai_select_buttons_.push_back(select_btn);

            top->addWidget(name_lbl, 1);
            top->addWidget(score_lbl);
            top->addWidget(status_lbl);
            top->addWidget(select_btn);

            auto* rationale_lbl = new QLabel(QString::fromStdString(rec.rationale), card);
            rationale_lbl->setWordWrap(true);
            rationale_lbl->setStyleSheet(QStringLiteral("font-size: 11px; color: #475467;"));

            card_layout->addLayout(top);
            card_layout->addWidget(rationale_lbl);
            ai_cards_layout_->addWidget(card);
        }

        ai_cards_layout_->addStretch(1);
    } catch (const std::exception& ex) {
        ai_status_label_->setText(
            QStringLiteral("Impossible de générer les recommandations IA : %1")
                .arg(QString::fromUtf8(ex.what())));
        ai_status_label_->show();
    }
}

} // namespace ines::ui
