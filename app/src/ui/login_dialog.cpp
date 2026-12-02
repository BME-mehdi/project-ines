#include "ui/login_dialog.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace ines::ui {

LoginDialog::LoginDialog(ines::storage::Database& db, QWidget* parent)
    : QDialog(parent), db_(db) {
    setup_ui();
}

ines::domain::Utilisateur LoginDialog::authenticated_user() const {
    return authenticated_user_;
}

void LoginDialog::setup_ui() {
    setWindowTitle(QStringLiteral("Connexion · Inès Contrast CDSS"));
    setModal(true);
    setMinimumWidth(460);

    setStyleSheet(QStringLiteral(
        "QDialog { background-color: #f4f7fb; }"
        "QFrame#card { background-color: #ffffff; border: 1px solid #d5e0ec; border-radius: 10px; }"
        "QLabel#title { font-size: 18px; font-weight: 700; color: #0f2942; }"
        "QLabel#subtitle { font-size: 12px; color: #4a657d; }"
        "QLabel#fieldLabel { font-size: 12px; font-weight: 600; color: #1e3a56; }"
        "QLabel#errorLabel { background-color: #fdecea; color: #b42318; border: 1px solid #f5c2c0; "
        "border-radius: 6px; padding: 8px 10px; font-size: 12px; }"
        "QLineEdit { background-color: #ffffff; border: 1px solid #bfd0e0; border-radius: 6px; "
        "padding: 8px 10px; font-size: 13px; color: #0f2942; }"
        "QLineEdit:focus { border-color: #1967d2; }"
        "QPushButton#primaryBtn { background-color: #1967d2; color: #ffffff; border: none; "
        "border-radius: 6px; padding: 9px 18px; font-size: 13px; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background-color: #1557b0; }"
        "QPushButton#secondaryBtn { background-color: #eef3f9; color: #1e3a56; border: 1px solid #c9d8e8; "
        "border-radius: 6px; padding: 8px 14px; font-size: 12px; font-weight: 600; }"
        "QPushButton#secondaryBtn:hover { background-color: #e1ebf5; }"
        "QPushButton#demoBtn { background-color: #f7fafd; color: #0f2942; border: 1px solid #c5d6e8; "
        "border-radius: 6px; padding: 7px 10px; font-size: 12px; text-align: left; }"
        "QPushButton#demoBtn:hover { background-color: #e8f1fb; border-color: #7fb0e6; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(14);

    auto* header_box = new QVBoxLayout();
    header_box->setSpacing(3);
    auto* title = new QLabel(QStringLiteral("Inès Contrast CDSS"), this);
    title->setObjectName(QStringLiteral("title"));
    auto* subtitle = new QLabel(
        QStringLiteral("Aide à la décision clinique · Imagerie neurovasculaire & produits de contraste iodés"),
        this);
    subtitle->setObjectName(QStringLiteral("subtitle"));
    subtitle->setWordWrap(true);
    header_box->addWidget(title);
    header_box->addWidget(subtitle);
    root->addLayout(header_box);

    auto* card = new QFrame(this);
    card->setObjectName(QStringLiteral("card"));
    auto* card_layout = new QVBoxLayout(card);
    card_layout->setContentsMargins(18, 18, 18, 18);
    card_layout->setSpacing(12);

    auto* login_label = new QLabel(QStringLiteral("Identifiant utilisateur"), card);
    login_label->setObjectName(QStringLiteral("fieldLabel"));
    login_edit_ = new QLineEdit(card);
    login_edit_->setPlaceholderText(QStringLiteral("ex. dr.dkhil"));

    auto* pass_label = new QLabel(QStringLiteral("Mot de passe"), card);
    pass_label->setObjectName(QStringLiteral("fieldLabel"));
    password_edit_ = new QLineEdit(card);
    password_edit_->setEchoMode(QLineEdit::Password);
    password_edit_->setPlaceholderText(QStringLiteral("Saisissez votre mot de passe"));

    error_label_ = new QLabel(card);
    error_label_->setObjectName(QStringLiteral("errorLabel"));
    error_label_->setWordWrap(true);
    error_label_->hide();

    card_layout->addWidget(login_label);
    card_layout->addWidget(login_edit_);
    card_layout->addWidget(pass_label);
    card_layout->addWidget(password_edit_);
    card_layout->addWidget(error_label_);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(10);
    auto* cancel_btn = new QPushButton(QStringLiteral("Quitter"), card);
    cancel_btn->setObjectName(QStringLiteral("secondaryBtn"));
    login_button_ = new QPushButton(QStringLiteral("Se connecter"), card);
    login_button_->setObjectName(QStringLiteral("primaryBtn"));
    login_button_->setDefault(true);
    btn_row->addStretch(1);
    btn_row->addWidget(cancel_btn);
    btn_row->addWidget(login_button_);
    card_layout->addLayout(btn_row);

    root->addWidget(card);

    auto* demo_card = new QFrame(this);
    demo_card->setObjectName(QStringLiteral("card"));
    auto* demo_layout = new QVBoxLayout(demo_card);
    demo_layout->setContentsMargins(16, 14, 16, 14);
    demo_layout->setSpacing(8);

    auto* demo_title = new QLabel(QStringLiteral("Accès rapide démonstration (comptes pré-configurés)"), demo_card);
    demo_title->setObjectName(QStringLiteral("fieldLabel"));
    demo_layout->addWidget(demo_title);

    auto* demo_grid = new QGridLayout();
    demo_grid->setSpacing(8);

    auto* btn_medecin = new QPushButton(
        QStringLiteral("Médecin Radiologue\ndr.dkhil · Radiologie2026!"), demo_card);
    btn_medecin->setObjectName(QStringLiteral("demoBtn"));

    auto* btn_tech = new QPushButton(
        QStringLiteral("Technicien TDM\ntech.radio · Manip2026!"), demo_card);
    btn_tech->setObjectName(QStringLiteral("demoBtn"));

    auto* btn_admin = new QPushButton(
        QStringLiteral("Administrateur SIH\nadmin.sih · Admin2026!"), demo_card);
    btn_admin->setObjectName(QStringLiteral("demoBtn"));

    demo_grid->addWidget(btn_medecin, 0, 0);
    demo_grid->addWidget(btn_tech, 0, 1);
    demo_grid->addWidget(btn_admin, 0, 2);
    demo_layout->addLayout(demo_grid);

    root->addWidget(demo_card);

    connect(login_button_, &QPushButton::clicked, this, &LoginDialog::attempt_login);
    connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);
    connect(password_edit_, &QLineEdit::returnPressed, this, &LoginDialog::attempt_login);
    connect(login_edit_, &QLineEdit::returnPressed, this, [this]() {
        password_edit_->setFocus();
    });

    connect(btn_medecin, &QPushButton::clicked, this, [this]() {
        login_with_demo(QStringLiteral("dr.dkhil"), QStringLiteral("Radiologie2026!"));
    });
    connect(btn_tech, &QPushButton::clicked, this, [this]() {
        login_with_demo(QStringLiteral("tech.radio"), QStringLiteral("Manip2026!"));
    });
    connect(btn_admin, &QPushButton::clicked, this, [this]() {
        login_with_demo(QStringLiteral("admin.sih"), QStringLiteral("Admin2026!"));
    });
}

void LoginDialog::attempt_login() {
    error_label_->hide();
    const std::string login = login_edit_->text().trimmed().toStdString();
    const std::string password = password_edit_->text().toStdString();

    if (login.empty() || password.empty()) {
        error_label_->setText(QStringLiteral("Veuillez saisir votre identifiant et votre mot de passe."));
        error_label_->show();
        return;
    }

    const auto user = db_.authenticate(login, password);
    if (!user.has_value()) {
        error_label_->setText(QStringLiteral(
            "Authentification refusée : identifiant ou mot de passe incorrect, ou compte inactif."));
        error_label_->show();
        password_edit_->clear();
        password_edit_->setFocus();
        return;
    }

    authenticated_user_ = *user;
    accept();
}

void LoginDialog::login_with_demo(const QString& login, const QString& password) {
    login_edit_->setText(login);
    password_edit_->setText(password);
    attempt_login();
}

} // namespace ines::ui
