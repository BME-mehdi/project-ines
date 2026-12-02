#include "step4_verification_widget.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <numeric>

#include "core/rules/rules_engine.hpp"
#include "ui/provenance_dialog.hpp"

namespace ines::ui {
namespace {

using ines::domain::EvaluationRegle;
using ines::domain::Examen;
using ines::domain::NiveauAlerte;
using ines::domain::OverridablePolicy;
using ines::domain::Role;
using ines::domain::Utilisateur;

int severity_rank(NiveauAlerte niveau) {
    switch (niveau) {
        case NiveauAlerte::BLOQUANTE:     return 0;
        case NiveauAlerte::AVERTISSEMENT: return 1;
        case NiveauAlerte::INFORMATION:   return 2;
    }
    return 3;
}

QString cds_badge_text(NiveauAlerte niveau) {
    switch (niveau) {
        case NiveauAlerte::BLOQUANTE:     return QStringLiteral("BLOQUANTE · CRITICAL");
        case NiveauAlerte::AVERTISSEMENT: return QStringLiteral("AVERTISSEMENT · WARNING");
        case NiveauAlerte::INFORMATION:   return QStringLiteral("INFORMATION · INFO");
    }
    return QStringLiteral("INFO");
}

QString card_frame_style(NiveauAlerte niveau) {
    switch (niveau) {
        case NiveauAlerte::BLOQUANTE:
            return QStringLiteral(
                "QFrame#AlertCard { background-color: #FEF2F2; border: 1px solid #FECACA; "
                "border-left: 6px solid #DC2626; border-radius: 6px; }");
        case NiveauAlerte::AVERTISSEMENT:
            return QStringLiteral(
                "QFrame#AlertCard { background-color: #FFFBEB; border: 1px solid #FDE68A; "
                "border-left: 6px solid #D97706; border-radius: 6px; }");
        case NiveauAlerte::INFORMATION:
            return QStringLiteral(
                "QFrame#AlertCard { background-color: #EFF6FF; border: 1px solid #BFDBFE; "
                "border-left: 6px solid #2563EB; border-radius: 6px; }");
    }
    return QString();
}

QString card_badge_style(NiveauAlerte niveau) {
    switch (niveau) {
        case NiveauAlerte::BLOQUANTE:
            return QStringLiteral(
                "background: #DC2626; color: #FFFFFF; font-weight: 700; "
                "font-size: 11px; padding: 2px 8px; border-radius: 4px;");
        case NiveauAlerte::AVERTISSEMENT:
            return QStringLiteral(
                "background: #D97706; color: #FFFFFF; font-weight: 700; "
                "font-size: 11px; padding: 2px 8px; border-radius: 4px;");
        case NiveauAlerte::INFORMATION:
            return QStringLiteral(
                "background: #2563EB; color: #FFFFFF; font-weight: 700; "
                "font-size: 11px; padding: 2px 8px; border-radius: 4px;");
    }
    return QString();
}

} // namespace

Step4VerificationWidget::Step4VerificationWidget(QWidget* parent)
    : QWidget(parent) {
    setup_ui();
    update_summary_header();
    update_validate_button_state();
}

void Step4VerificationWidget::setup_ui() {
    auto* root_layout = new QVBoxLayout(this);
    root_layout->setContentsMargins(12, 12, 12, 12);
    root_layout->setSpacing(10);

    auto* title_label = new QLabel(
        QStringLiteral("Étape 4 — Vérification clinique CDS Hooks & validation médicale"),
        this);
    title_label->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #0F172A;"));
    root_layout->addWidget(title_label);

    // Summary header bar
    auto* summary_frame = new QFrame(this);
    summary_frame->setFrameShape(QFrame::StyledPanel);
    summary_frame->setStyleSheet(
        QStringLiteral("QFrame { background: #F8FAFC; border: 1px solid #CBD5E1; "
                       "border-radius: 8px; padding: 8px; }"));
    auto* summary_vbox = new QVBoxLayout(summary_frame);
    summary_vbox->setSpacing(6);

    auto* badges_row = new QHBoxLayout();
    badges_row->setSpacing(10);

    blocking_badge_label_ = new QLabel(summary_frame);
    blocking_badge_label_->setStyleSheet(
        QStringLiteral("background: #FEE2E2; color: #991B1B; border: 1px solid #FCA5A5; "
                       "font-weight: 700; padding: 4px 10px; border-radius: 12px;"));

    warning_badge_label_ = new QLabel(summary_frame);
    warning_badge_label_->setStyleSheet(
        QStringLiteral("background: #FEF3C7; color: #92400E; border: 1px solid #FCD34D; "
                       "font-weight: 700; padding: 4px 10px; border-radius: 12px;"));

    info_badge_label_ = new QLabel(summary_frame);
    info_badge_label_->setStyleSheet(
        QStringLiteral("background: #DBEAFE; color: #1E40AF; border: 1px solid #93C5FD; "
                       "font-weight: 700; padding: 4px 10px; border-radius: 12px;"));

    badges_row->addWidget(blocking_badge_label_);
    badges_row->addWidget(warning_badge_label_);
    badges_row->addWidget(info_badge_label_);
    badges_row->addStretch();
    summary_vbox->addLayout(badges_row);

    readiness_label_ = new QLabel(summary_frame);
    readiness_label_->setWordWrap(true);
    readiness_label_->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px; border: none;"));
    summary_vbox->addWidget(readiness_label_);

    root_layout->addWidget(summary_frame);

    // Scrollable CDS Hooks alert cards list
    scroll_area_ = new QScrollArea(this);
    scroll_area_->setWidgetResizable(true);
    scroll_area_->setFrameShape(QFrame::NoFrame);

    cards_container_ = new QWidget(scroll_area_);
    cards_layout_ = new QVBoxLayout(cards_container_);
    cards_layout_->setContentsMargins(0, 0, 4, 0);
    cards_layout_->setSpacing(10);
    cards_layout_->addStretch();

    scroll_area_->setWidget(cards_container_);
    root_layout->addWidget(scroll_area_, 1);

    // Footer action buttons
    auto* footer_layout = new QHBoxLayout();
    footer_layout->setSpacing(10);

    back_button_ = new QPushButton(QStringLiteral("← Corriger Protocole"), this);
    back_button_->setMinimumHeight(38);

    validate_button_ = new QPushButton(QStringLiteral("Valider et signer la prescription"), this);
    validate_button_->setMinimumHeight(38);
    validate_button_->setStyleSheet(
        QStringLiteral("QPushButton { background-color: #059669; color: #FFFFFF; font-weight: 700; "
                       "padding: 6px 18px; border-radius: 6px; border: none; } "
                       "QPushButton:hover { background-color: #047857; } "
                       "QPushButton:disabled { background-color: #CBD5E1; color: #64748B; }"));

    footer_layout->addWidget(back_button_);
    footer_layout->addStretch();
    footer_layout->addWidget(validate_button_);
    root_layout->addLayout(footer_layout);

    connect(back_button_, &QPushButton::clicked,
            this, &Step4VerificationWidget::back_to_protocol_requested);
    connect(validate_button_, &QPushButton::clicked,
            this, &Step4VerificationWidget::validate_and_sign_requested);
}

void Step4VerificationWidget::set_verification_state(const Examen& examen,
                                                     const std::vector<EvaluationRegle>& evals,
                                                     const Utilisateur& current_user) {
    const bool reuse = can_reuse_cards(examen, evals, current_user);

    examen_ = examen;
    evaluations_ = evals;
    current_user_ = current_user;

    if (reuse) {
        sync_cards_in_place();
    } else {
        rebuild_cards();
    }

    cached_urgence_vitale_ = examen_.urgence_vitale;
    cached_user_role_ = current_user_.role;
    cached_user_active_ = current_user_.actif;

    update_summary_header();
    update_validate_button_state();
}

std::vector<EvaluationRegle> Step4VerificationWidget::current_evaluations() const {
    return evaluations_;
}

bool Step4VerificationWidget::can_reuse_cards(const Examen& examen,
                                              const std::vector<EvaluationRegle>& evals,
                                              const Utilisateur& user) const {
    if (examen.urgence_vitale != cached_urgence_vitale_ ||
        user.role != cached_user_role_ ||
        user.actif != cached_user_active_ ||
        evals.size() != card_bindings_.size() ||
        evals.size() != evaluations_.size()) {
        return false;
    }
    for (const auto& binding : card_bindings_) {
        if (binding.eval_index >= evals.size()) {
            return false;
        }
        const auto& ev = evals[binding.eval_index];
        if (ev.regle_code != binding.regle_code ||
            ev.niveau != binding.niveau ||
            ev.overridable != binding.overridable) {
            return false;
        }
    }
    return true;
}

void Step4VerificationWidget::sync_cards_in_place() {
    for (const auto& binding : card_bindings_) {
        const auto& ev = evaluations_[binding.eval_index];
        if (binding.action_checkbox != nullptr) {
            const bool is_checked =
                (ev.niveau == NiveauAlerte::BLOQUANTE) ? (ev.derogation || ev.acquittee) : ev.acquittee;
            if (binding.action_checkbox->isChecked() != is_checked) {
                const QSignalBlocker blocker(binding.action_checkbox);
                binding.action_checkbox->setChecked(is_checked);
            }
        }
        if (binding.rationale_edit != nullptr) {
            const QString desired = QString::fromStdString(ev.motif_acquittement);
            if (!binding.rationale_edit->hasFocus() && binding.rationale_edit->text() != desired) {
                const QSignalBlocker blocker(binding.rationale_edit);
                binding.rationale_edit->setText(desired);
            }
            update_card_rationale_style(binding);
        }
    }
}

void Step4VerificationWidget::rebuild_cards() {
    std::string focused_rule_code;
    int focused_cursor_pos = -1;
    if (QWidget* fw = QApplication::focusWidget()) {
        for (const auto& binding : card_bindings_) {
            if (binding.rationale_edit == fw) {
                focused_rule_code = binding.regle_code;
                focused_cursor_pos = binding.rationale_edit->cursorPosition();
                break;
            }
        }
    }

    card_bindings_.clear();

    while (cards_layout_->count() > 0) {
        QLayoutItem* item = cards_layout_->takeAt(0);
        if (item->widget() != nullptr) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    if (evaluations_.empty()) {
        auto* empty_card = new QFrame(cards_container_);
        empty_card->setStyleSheet(
            QStringLiteral("QFrame { background: #ECFDF5; border: 1px solid #6EE7B7; "
                           "border-left: 6px solid #059669; border-radius: 6px; padding: 12px; }"));
        auto* empty_layout = new QVBoxLayout(empty_card);
        auto* empty_lbl = new QLabel(
            QStringLiteral("Aucune alerte clinique ou réglementaire déclenchée. "
                           "Le dossier et le protocole sont conformes aux règles CIRTACI / SFNR / législation tunisienne."),
            empty_card);
        empty_lbl->setWordWrap(true);
        empty_lbl->setStyleSheet(QStringLiteral("color: #065F46; font-weight: 600; border: none;"));
        empty_layout->addWidget(empty_lbl);
        cards_layout_->addWidget(empty_card);
        cards_layout_->addStretch();
        return;
    }

    // Sort display order: BLOQUANTE -> AVERTISSEMENT -> INFORMATION while preserving eval indices.
    std::vector<std::size_t> order(evaluations_.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return severity_rank(evaluations_[a].niveau) < severity_rank(evaluations_[b].niveau);
    });

    for (std::size_t idx : order) {
        QWidget* card = create_alert_card(idx);
        cards_layout_->addWidget(card);
    }
    cards_layout_->addStretch();

    if (!focused_rule_code.empty()) {
        for (const auto& binding : card_bindings_) {
            if (binding.regle_code == focused_rule_code && binding.rationale_edit != nullptr) {
                binding.rationale_edit->setFocus();
                if (focused_cursor_pos >= 0) {
                    binding.rationale_edit->setCursorPosition(focused_cursor_pos);
                }
                break;
            }
        }
    }
}

QWidget* Step4VerificationWidget::create_alert_card(std::size_t eval_index) {
    const EvaluationRegle& ev = evaluations_[eval_index];

    auto* card = new QFrame(cards_container_);
    card->setObjectName(QStringLiteral("AlertCard"));
    card->setFrameShape(QFrame::StyledPanel);
    card->setStyleSheet(card_frame_style(ev.niveau));

    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->setSpacing(6);

    // Header row: severity badge, rule code + domain, source
    auto* header_row = new QHBoxLayout();
    header_row->setSpacing(8);

    auto* badge = new QLabel(cds_badge_text(ev.niveau), card);
    badge->setStyleSheet(card_badge_style(ev.niveau));
    header_row->addWidget(badge);

    auto* code_lbl = new QLabel(
        QStringLiteral("<b>%1</b> — %2")
            .arg(QString::fromStdString(ev.regle_code), QString::fromStdString(ev.domaine)),
        card);
    code_lbl->setStyleSheet(QStringLiteral("color: #0F172A; font-size: 13px; border: none;"));
    header_row->addWidget(code_lbl);
    header_row->addStretch();

    auto* source_lbl = new QLabel(QString::fromStdString(ev.source), card);
    source_lbl->setStyleSheet(
        QStringLiteral("color: #475569; font-size: 11px; font-style: italic; border: none;"));
    header_row->addWidget(source_lbl);

    auto* why_btn = new QPushButton(QStringLiteral("Pourquoi ?"), card);
    why_btn->setObjectName(QStringLiteral("whyButton"));
    why_btn->setCursor(Qt::PointingHandCursor);
    why_btn->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: 1px solid #94a3b8; border-radius: 10px; "
        "padding: 2px 10px; color: #1e3a5f; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: #e2e8f0; }"));
    const std::string rule_code = ev.regle_code;
    connect(why_btn, &QPushButton::clicked, this, [this, rule_code]() {
        make_rule_provenance_dialog(this, rule_code)->open();
    });
    header_row->addWidget(why_btn);
    layout->addLayout(header_row);

    // Clinical message
    auto* msg_lbl = new QLabel(QString::fromStdString(ev.message_fr), card);
    msg_lbl->setWordWrap(true);
    msg_lbl->setStyleSheet(QStringLiteral("color: #1E293B; font-size: 12.5px; border: none;"));
    layout->addWidget(msg_lbl);

    CardBinding binding;
    binding.eval_index = eval_index;
    binding.regle_code = ev.regle_code;
    binding.niveau = ev.niveau;
    binding.overridable = ev.overridable;

    const bool is_active_physician =
        (current_user_.role == Role::MEDECIN && current_user_.actif);

    if (ev.niveau == NiveauAlerte::BLOQUANTE) {
        const bool vital_override_allowed =
            (ev.overridable == OverridablePolicy::VITAL_EMERGENCY_ONLY &&
             examen_.urgence_vitale &&
             current_user_.role == Role::MEDECIN);

        if (vital_override_allowed) {
            auto* override_row = new QHBoxLayout();
            override_row->setSpacing(8);

            auto* cb = new QCheckBox(
                QStringLiteral("Dérogation d'urgence vitale (Médecin senior)"),
                card);
            cb->setChecked(ev.derogation || ev.acquittee);
            cb->setEnabled(is_active_physician);
            cb->setStyleSheet(QStringLiteral("font-weight: 600; color: #991B1B;"));

            auto* edit = new QLineEdit(card);
            edit->setPlaceholderText(
                QStringLiteral("Justification médicale obligatoire (Décret 93-1155 / Loi 2004-63)..."));
            edit->setText(QString::fromStdString(ev.motif_acquittement));
            edit->setEnabled(is_active_physician);

            override_row->addWidget(cb);
            override_row->addWidget(edit, 1);
            layout->addLayout(override_row);

            binding.action_checkbox = cb;
            binding.rationale_edit = edit;
            update_card_rationale_style(binding);

            connect(cb, &QCheckBox::toggled, this, [this, eval_index, edit](bool checked) {
                handle_card_interaction(eval_index, checked, edit->text());
                if (checked && edit->text().trimmed().isEmpty()) {
                    edit->setFocus();
                }
            });
            connect(edit, &QLineEdit::textChanged, this, [this, eval_index, cb](const QString& text) {
                handle_card_interaction(eval_index, cb->isChecked(), text);
            });
        } else {
            QString block_reason;
            if (ev.overridable == OverridablePolicy::VITAL_EMERGENCY_ONLY) {
                block_reason = QStringLiteral(
                    "Blocage strict — Dérogation impossible hors urgence vitale et signature médecin senior.");
            } else {
                block_reason = QStringLiteral(
                    "Blocage strict non dérogeable — Corriger le dossier patient, le produit ou le protocole.");
            }
            auto* hard_block_lbl = new QLabel(block_reason, card);
            hard_block_lbl->setWordWrap(true);
            hard_block_lbl->setStyleSheet(
                QStringLiteral("color: #991B1B; font-weight: 700; font-size: 11.5px; border: none;"));
            layout->addWidget(hard_block_lbl);
        }
    } else if (ev.niveau == NiveauAlerte::AVERTISSEMENT) {
        auto* ack_row = new QHBoxLayout();
        ack_row->setSpacing(8);

        auto* cb = new QCheckBox(QStringLiteral("Acquitter"), card);
        cb->setChecked(ev.acquittee);
        cb->setEnabled(is_active_physician);
        cb->setStyleSheet(QStringLiteral("font-weight: 600; color: #92400E;"));
        if (!is_active_physician) {
            cb->setToolTip(QStringLiteral("Acquittement réservé à un médecin prescripteur actif."));
        }

        auto* edit = new QLineEdit(card);
        edit->setPlaceholderText(
            QStringLiteral("Justification obligatoire pour acquittement (R-TUN-03 / Décret 93-1155)..."));
        edit->setText(QString::fromStdString(ev.motif_acquittement));
        edit->setEnabled(is_active_physician);

        ack_row->addWidget(cb);
        ack_row->addWidget(edit, 1);
        layout->addLayout(ack_row);

        binding.action_checkbox = cb;
        binding.rationale_edit = edit;
        update_card_rationale_style(binding);

        connect(cb, &QCheckBox::toggled, this, [this, eval_index, edit](bool checked) {
            handle_card_interaction(eval_index, checked, edit->text());
            if (checked && edit->text().trimmed().isEmpty()) {
                edit->setFocus();
            }
        });
        connect(edit, &QLineEdit::textChanged, this, [this, eval_index, cb](const QString& text) {
            handle_card_interaction(eval_index, cb->isChecked(), text);
        });
    }

    card_bindings_.push_back(binding);
    return card;
}

void Step4VerificationWidget::update_card_rationale_style(const CardBinding& binding) const {
    if (binding.rationale_edit == nullptr || binding.action_checkbox == nullptr) {
        return;
    }
    const bool needs_rationale =
        binding.action_checkbox->isChecked() && binding.rationale_edit->text().trimmed().isEmpty();
    if (needs_rationale) {
        binding.rationale_edit->setStyleSheet(
            QStringLiteral("QLineEdit { border: 1.5px solid #DC2626; border-radius: 4px; "
                           "padding: 4px 6px; background: #FFFFFF; }"));
    } else {
        binding.rationale_edit->setStyleSheet(
            QStringLiteral("QLineEdit { border: 1px solid #CBD5E1; border-radius: 4px; "
                           "padding: 4px 6px; background: #FFFFFF; }"));
    }
}

void Step4VerificationWidget::handle_card_interaction(std::size_t eval_index,
                                                      bool checked,
                                                      const QString& text) {
    if (eval_index >= evaluations_.size()) {
        return;
    }
    EvaluationRegle& ev = evaluations_[eval_index];
    if (ev.niveau == NiveauAlerte::BLOQUANTE) {
        ev.derogation = checked;
        ev.acquittee = false;
    } else if (ev.niveau == NiveauAlerte::AVERTISSEMENT) {
        ev.acquittee = checked;
    }

    ev.motif_acquittement = text.trimmed().toStdString();

    if (ev.acquittee || ev.derogation) {
        ev.acteur_acquittement_id = current_user_.id;
        if (ev.date_acquittement_iso.empty()) {
            ev.date_acquittement_iso =
                QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
        }
    } else {
        ev.acteur_acquittement_id.clear();
        ev.date_acquittement_iso.clear();
    }

    for (const auto& binding : card_bindings_) {
        if (binding.eval_index == eval_index) {
            update_card_rationale_style(binding);
            break;
        }
    }

    update_summary_header();
    update_validate_button_state();
    emit evaluations_updated();
}

void Step4VerificationWidget::update_summary_header() {
    int blocking_total = 0;
    int blocking_resolved = 0;
    int warning_total = 0;
    int warning_ack = 0;
    int info_total = 0;

    for (const auto& ev : evaluations_) {
        switch (ev.niveau) {
            case NiveauAlerte::BLOQUANTE:
                ++blocking_total;
                if (ev.overridable == OverridablePolicy::VITAL_EMERGENCY_ONLY &&
                    examen_.urgence_vitale &&
                    (ev.derogation || ev.acquittee) &&
                    !ev.motif_acquittement.empty()) {
                    ++blocking_resolved;
                }
                break;
            case NiveauAlerte::AVERTISSEMENT:
                ++warning_total;
                if (ev.acquittee && !ev.motif_acquittement.empty()) {
                    ++warning_ack;
                }
                break;
            case NiveauAlerte::INFORMATION:
                ++info_total;
                break;
        }
    }

    blocking_badge_label_->setText(
        blocking_resolved > 0
            ? QStringLiteral("BLOQUANTE : %1 (%2 dérogée(s))").arg(blocking_total).arg(blocking_resolved)
            : QStringLiteral("BLOQUANTE : %1").arg(blocking_total));
    warning_badge_label_->setText(
        warning_total > 0
            ? QStringLiteral("AVERTISSEMENT : %1 (%2 acquittée(s))").arg(warning_total).arg(warning_ack)
            : QStringLiteral("AVERTISSEMENT : 0"));
    info_badge_label_->setText(QStringLiteral("INFORMATION : %1").arg(info_total));

    const bool rules_ok = ines::rules::RulesEngine::can_validate(examen_, evaluations_);
    const bool user_ok = (current_user_.role == Role::MEDECIN && current_user_.actif);

    if (rules_ok && user_ok) {
        readiness_label_->setText(
            QStringLiteral("Prêt pour validation et signature électronique par Dr %1.")
                .arg(QString::fromStdString(current_user_.nom)));
    } else if (!rules_ok) {
        readiness_label_->setText(
            QStringLiteral("Validation bloquée : résoudre les règles bloquantes et acquitter "
                           "tous les avertissements avec justification écrite (Décret 93-1155)."));
    } else {
        readiness_label_->setText(
            QStringLiteral("Validation médicale requise : seul un médecin actif (Role::MEDECIN) "
                           "peut signer la prescription (utilisateur actuel : %1 — %2).")
                .arg(QString::fromStdString(current_user_.nom),
                     QString::fromStdString(ines::domain::to_string(current_user_.role))));
    }
}

void Step4VerificationWidget::update_validate_button_state() {
    const bool can_sign =
        ines::rules::RulesEngine::can_validate(examen_, evaluations_) &&
        current_user_.role == Role::MEDECIN &&
        current_user_.actif;
    validate_button_->setEnabled(can_sign);
}

} // namespace ines::ui
