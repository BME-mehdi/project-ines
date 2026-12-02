#pragma once

#include <QDialog>

#include "core/domain/types.hpp"
#include "core/storage/database.hpp"

class QLabel;
class QLineEdit;
class QPushButton;

namespace ines::ui {

/**
 * @brief Modal authentication dialog with Tunisian clinical demo presets.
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
    void login_with_demo(const QString& login, const QString& password);

private:
    void setup_ui();

    ines::storage::Database& db_;
    ines::domain::Utilisateur authenticated_user_;

    QLineEdit* login_edit_ = nullptr;
    QLineEdit* password_edit_ = nullptr;
    QLabel* error_label_ = nullptr;
    QPushButton* login_button_ = nullptr;
};

} // namespace ines::ui
