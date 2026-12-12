#pragma once

#include <QDialog>

#include "core/domain/types.hpp"
#include "core/storage/database.hpp"

class QLabel;
class QLineEdit;
class QPushButton;

namespace ines::ui {

/**
 * @brief Modal authentication dialog (login + password, lockout after repeated failures).
 */
class LoginDialog : public QDialog {
    Q_OBJECT

public:
    /**
     * @brief Constructs the login dialog bound to @p db.
     */
    explicit LoginDialog(ines::storage::Database& db, QWidget* parent = nullptr);

    /**
     * @brief Returns the user authenticated during the accepted dialog session.
     */
    ines::domain::Utilisateur authenticated_user() const;

private slots:
    void attempt_login();

private:
    void setup_ui();

    ines::storage::Database& db_;
    ines::domain::Utilisateur authenticated_user_;

    QLineEdit* login_edit_ = nullptr;
    QLineEdit* password_edit_ = nullptr;
    QLabel* error_label_ = nullptr;
    QPushButton* login_button_ = nullptr;
};

/// First launch (no account yet): asks for the service administrator. Returns false if cancelled.
bool create_first_admin(ines::storage::Database& db, QWidget* parent = nullptr);
/// The same dialog, not shown (used by --capture-extras for screenshots).
QDialog* make_first_admin_dialog(ines::storage::Database& db, QWidget* parent = nullptr);

} // namespace ines::ui
