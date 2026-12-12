#include "ui/login_dialog.hpp"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QUuid>

#include <memory>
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
    setWindowTitle(QStringLiteral("Connexion · MedFlow"));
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
        "QPushButton#secondaryBtn:hover { background-color: #e1ebf5; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(14);

    auto* header_box = new QVBoxLayout();
    header_box->setSpacing(3);
    auto* title = new QLabel(QStringLiteral("MedFlow"), this);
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
    login_edit_->setPlaceholderText(QStringLiteral("Votre identifiant"));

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

    connect(login_button_, &QPushButton::clicked, this, &LoginDialog::attempt_login);
    connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);
    connect(password_edit_, &QLineEdit::returnPressed, this, &LoginDialog::attempt_login);
    connect(login_edit_, &QLineEdit::returnPressed, this, [this]() {
        password_edit_->setFocus();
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
        error_label_->setText(db_.is_login_locked(login)
            ? QStringLiteral("Compte verrouillé 15 minutes après 5 essais infructueux. "
                             "En cas d'urgence, contactez l'administrateur.")
            : QStringLiteral("Identifiant ou mot de passe incorrect, ou compte désactivé."));
        error_label_->show();
        password_edit_->clear();
        password_edit_->setFocus();
        return;
    }

    authenticated_user_ = *user;
    accept();
}

QDialog* make_first_admin_dialog(ines::storage::Database& db, QWidget* parent) {
    auto* dlgp = new QDialog(parent);
    QDialog& dlg = *dlgp;
    dlg.setWindowTitle(QStringLiteral("Première mise en service · MedFlow"));
    dlg.setMinimumWidth(480);
    auto* v = new QVBoxLayout(&dlg);
    auto* intro = new QLabel(QStringLiteral(
        "Aucun compte n'existe encore. Créez le compte administrateur du service : il créera ensuite "
        "les comptes des médecins et des manipulateurs."), &dlg);
    intro->setWordWrap(true);
    v->addWidget(intro);
    auto* form = new QFormLayout();
    auto* nom = new QLineEdit(&dlg);
    auto* login = new QLineEdit(&dlg);
    auto* pwd = new QLineEdit(&dlg);
    auto* pwd2 = new QLineEdit(&dlg);
    pwd->setEchoMode(QLineEdit::Password);
    pwd2->setEchoMode(QLineEdit::Password);
    pwd->setPlaceholderText(QStringLiteral("12 caractères minimum, lettres et chiffres"));
    form->addRow(QStringLiteral("Nom complet :"), nom);
    form->addRow(QStringLiteral("Identifiant :"), login);
    form->addRow(QStringLiteral("Mot de passe :"), pwd);
    form->addRow(QStringLiteral("Confirmation :"), pwd2);
    v->addLayout(form);
    auto* error = new QLabel(&dlg);
    error->setStyleSheet(QStringLiteral("color: #b42318;"));
    error->setWordWrap(true);
    error->hide();
    v->addWidget(error);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dlg);
    auto* create = buttons->addButton(QStringLiteral("Créer le compte administrateur"), QDialogButtonBox::AcceptRole);
    create->setDefault(true);
    v->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(create, &QPushButton::clicked, dlgp, [dlgp, error, nom, login, pwd, pwd2, &db]() {
        auto fail = [error](const QString& msg) { error->setText(msg); error->show(); };
        if (nom->text().trimmed().isEmpty() || login->text().trimmed().isEmpty())
            return fail(QStringLiteral("Le nom et l'identifiant sont obligatoires."));
        if (pwd->text() != pwd2->text()) return fail(QStringLiteral("Les deux mots de passe diffèrent."));
        if (const auto problem = ines::storage::password_policy_error(pwd->text().toStdString(), login->text().trimmed().toStdString()))
            return fail(QString::fromStdString(*problem));
        ines::domain::Utilisateur u;
        u.id = "USR_" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8).toUpper().toStdString();
        u.nom = nom->text().trimmed().toStdString();
        u.login = login->text().trimmed().toStdString();
        u.role = ines::domain::Role::ADMIN;
        u.actif = true;
        if (!db.upsert_user(u, pwd->text().toStdString(), "SYSTEM", "Première mise en service"))
            return fail(QStringLiteral("Enregistrement impossible. Réessayez."));
        dlgp->accept();
    });
    return dlgp;
}

bool create_first_admin(ines::storage::Database& db, QWidget* parent) {
    const std::unique_ptr<QDialog> dlg(make_first_admin_dialog(db, parent));
    return dlg->exec() == QDialog::Accepted;
}


} // namespace ines::ui
