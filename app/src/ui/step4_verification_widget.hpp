#pragma once

#include <QWidget>

#include <cstddef>
#include <string>
#include <vector>

#include "core/domain/types.hpp"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace ines::ui {

/**
 * @brief Step 4 widget displaying CDS Hooks-style rule evaluations and prescription sign-off.
 *
 * Groups and renders blocking (red), warning (amber), and informational (blue) clinical rules,
 * enforces vital-emergency physician-only overrides and R-TUN-03 acknowledgement rationales,
 * and gates final electronic signature through RulesEngine::can_validate().
 */
class Step4VerificationWidget : public QWidget {
    Q_OBJECT

public:
    explicit Step4VerificationWidget(QWidget* parent = nullptr);

    /**
     * @brief Populates the verification view with the current examination, evaluations, and user.
     * @param examen Current examination state (used for urgence_vitale and validation checks).
     * @param evals Triggered rule evaluations produced by RulesEngine::evaluate().
     * @param current_user Authenticated user attempting review or signature.
     */
    void set_verification_state(const ines::domain::Examen& examen,
                                const std::vector<ines::domain::EvaluationRegle>& evals,
                                const ines::domain::Utilisateur& current_user);

    /** @brief Returns the rule evaluations including any user acknowledgements or overrides. */
    std::vector<ines::domain::EvaluationRegle> current_evaluations() const;

signals:
    /** @brief Emitted when the clinician clicks "Valider et signer la prescription". */
    void validate_and_sign_requested();

    /** @brief Emitted when the user clicks "← Corriger Protocole". */
    void back_to_protocol_requested();

    /** @brief Emitted whenever an acknowledgement, override, or rationale changes. */
    void evaluations_updated();

private:
    struct CardBinding {
        std::size_t eval_index = 0;
        std::string regle_code;
        ines::domain::NiveauAlerte niveau = ines::domain::NiveauAlerte::INFORMATION;
        ines::domain::OverridablePolicy overridable = ines::domain::OverridablePolicy::NA;
        QCheckBox* action_checkbox = nullptr;
        QLineEdit* rationale_edit = nullptr;
    };

    void setup_ui();
    bool can_reuse_cards(const ines::domain::Examen& examen,
                         const std::vector<ines::domain::EvaluationRegle>& evals,
                         const ines::domain::Utilisateur& user) const;
    void sync_cards_in_place();
    void rebuild_cards();
    QWidget* create_alert_card(std::size_t eval_index);
    void update_card_rationale_style(const CardBinding& binding) const;
    void handle_card_interaction(std::size_t eval_index, bool checked, const QString& text);
    void update_summary_header();
    void update_validate_button_state();

    ines::domain::Examen examen_;
    std::vector<ines::domain::EvaluationRegle> evaluations_;
    ines::domain::Utilisateur current_user_;

    std::vector<CardBinding> card_bindings_;
    bool cached_urgence_vitale_ = false;
    ines::domain::Role cached_user_role_ = ines::domain::Role::TECHNICIEN;
    bool cached_user_active_ = false;

    QLabel* blocking_badge_label_ = nullptr;
    QLabel* warning_badge_label_ = nullptr;
    QLabel* info_badge_label_ = nullptr;
    QLabel* readiness_label_ = nullptr;

    QScrollArea* scroll_area_ = nullptr;
    QWidget* cards_container_ = nullptr;
    QVBoxLayout* cards_layout_ = nullptr;

    QPushButton* back_button_ = nullptr;
    QPushButton* validate_button_ = nullptr;
};

} // namespace ines::ui
