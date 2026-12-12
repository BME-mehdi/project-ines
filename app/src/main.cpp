#include <QApplication>
#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStringList>

#include <algorithm>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>

#include "core/domain/types.hpp"
#include "core/storage/database.hpp"
#include "core/rules/rules_engine.hpp"
#include "ui/admin_panel_widget.hpp"
#include "ui/login_dialog.hpp"
#include "ui/main_window.hpp"
#include "ui/ui_helpers.hpp"
#include "core/math/clinical_math.hpp"
#include "core/vignette/vignette.hpp"

#include <cstdio>
#include <cstring>

namespace {

template <typename T>
std::optional<ines::domain::Utilisateur> extract_optional_user(const T& val) {
    if constexpr (std::is_same_v<std::decay_t<T>, ines::domain::Utilisateur>) {
        if (val.id.empty()) {
            return std::nullopt;
        }
        return val;
    } else {
        return val;
    }
}

std::string resolve_runtime_data_dir() {
    const QString app_dir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        app_dir + QStringLiteral("/data"),
        app_dir + QStringLiteral("/../data"),
        QStringLiteral("/home/mehdi/Documents/project-ines/app/data")
    };

    for (const QString& candidate : candidates) {
        const QDir dir(candidate);
        if (dir.exists() && QFileInfo::exists(dir.filePath(QStringLiteral("products_tunisia.json")))) {
            return dir.absolutePath().toStdString();
        }
    }

    for (const QString& candidate : candidates) {
        const QDir dir(candidate);
        if (dir.exists()) {
            return dir.absolutePath().toStdString();
        }
    }

    return "/home/mehdi/Documents/project-ines/app/data";
}

QString clinical_light_stylesheet() {
    return QStringLiteral(R"(
        QMainWindow, QDialog, QWidget {
            background-color: #F4F7FA;
            color: #0F172A;
            font-family: "Segoe UI", "Inter", "Noto Sans", sans-serif;
            font-size: 13px;
        }
        QGroupBox {
            background-color: #FFFFFF;
            border: 1px solid #CBD5E1;
            border-radius: 8px;
            margin-top: 12px;
            padding: 10px;
            font-weight: 600;
            color: #0F2942;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 12px;
            padding: 0 6px;
            background-color: #FFFFFF;
        }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QDateEdit, QTextEdit, QPlainTextEdit {
            background-color: #FFFFFF;
            color: #0F172A;
            border: 1px solid #CBD5E1;
            border-radius: 5px;
            padding: 4px 8px;
        }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QDateEdit:focus {
            border: 1px solid #0284C7;
        }
        QLineEdit:read-only, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
            background-color: #F1F5F9;
            color: #475569;
        }
        QPushButton {
            background-color: #FFFFFF;
            color: #0F2942;
            border: 1px solid #CBD5E1;
            border-radius: 5px;
            padding: 5px 12px;
            font-weight: 500;
        }
        QPushButton:hover {
            background-color: #E2E8F0;
        }
        QPushButton:disabled {
            background-color: #F1F5F9;
            color: #94A3B8;
            border-color: #E2E8F0;
        }
        QTableWidget {
            background-color: #FFFFFF;
            alternate-background-color: #F8FAFC;
            gridline-color: #E2E8F0;
            border: 1px solid #CBD5E1;
            border-radius: 6px;
        }
        QHeaderView::section {
            background-color: #E2E8F0;
            color: #0F2942;
            font-weight: 600;
            padding: 5px 8px;
            border: none;
            border-right: 1px solid #CBD5E1;
            border-bottom: 1px solid #CBD5E1;
        }
        QTabWidget::pane {
            border: 1px solid #CBD5E1;
            background-color: #FFFFFF;
            border-radius: 6px;
        }
        QTabBar::tab {
            background-color: #E2E8F0;
            color: #334155;
            padding: 7px 14px;
            border-top-left-radius: 6px;
            border-top-right-radius: 6px;
            margin-right: 2px;
            font-weight: 600;
        }
        QTabBar::tab:selected {
            background-color: #FFFFFF;
            color: #0284C7;
        }
    )");
}

// --capture <vignette.json> <outdir>: headless screenshots for the deck (synthetic data, in-memory DB).
int run_capture(const std::string& vignette_path, const QString& outdir, bool extras) {
    const std::string data_dir = resolve_runtime_data_dir();
    ines::storage::Database db(":memory:");
    db.seed_product_catalog(data_dir + "/products_tunisia.json");
    std::string err;
    const auto v = ines::vignette::load_vignette(vignette_path,
                                                 ines::storage::load_products_from_json(data_dir + "/products_tunisia.json"),
                                                 ines::math::load_protocols_from_json(data_dir + "/protocols.json"), &err);
    if (!v) {
        std::fprintf(stderr, "capture: %s\n", err.c_str());
        return 2;
    }
    ines::domain::Utilisateur user;
    user.id = "USR_CAPTURE";
    user.nom = "Médecin (synthétique)";  // --capture only: offscreen screenshots for the deck, in-memory DB
    user.login = "capture";
    user.role = ines::domain::Role::MEDECIN;
    ines::ui::MainWindow win(db, user, data_dir);
    win.resize(1280, 720);
    win.show();
    ines::ui::pinned_today() = QDate::fromString(QString::fromStdString(v->today), Qt::ISODate);
    const bool ok = win.capture_screens(v->examen, outdir, QString::fromStdString(v->id));
    if (!extras || !ok) return ok ? 0 : 1;

    // --capture-extras: the screens around the workflow (same in-memory DB, so the signed exam is listed).
    auto save = [&](QWidget* w, const char* name) {
        w->show();
        QCoreApplication::processEvents();
        return w->grab().save(QDir(outdir).filePath(QString::fromLatin1(name) + QStringLiteral(".png")));
    };
    bool all = true;
    {
        ines::ui::LoginDialog login(db);
        all = save(&login, "connexion") && all;
    }
    {
        const std::unique_ptr<QDialog> first(ines::ui::make_first_admin_dialog(db));
        all = save(first.get(), "premiere_mise_en_service") && all;
    }
    {
        ines::domain::Utilisateur tech{"USR_TECH_CAPTURE", "Manipulateur (synthétique)", "tech.capture", "",
                                       ines::domain::Role::TECHNICIEN, true};
        ines::ui::MainWindow tech_win(db, tech, data_dir);
        tech_win.resize(1280, 720);
        all = save(&tech_win, "accueil_manipulateur") && all;
    }
    {
        ines::domain::Utilisateur admin{"USR_ADMIN_CAPTURE", "Administrateur (synthétique)", "admin.capture", "",
                                        ines::domain::Role::ADMIN, true};
        db.upsert_user(admin, "Capture-Synthetique-01", "SYSTEM", "capture");  // so the user table is not empty
        db.upsert_user({"USR_MED_CAPTURE", "Médecin (synthétique)", "medecin.capture", "", ines::domain::Role::MEDECIN, true},
                       "Capture-Synthetique-02", "SYSTEM", "capture");
        db.upsert_user({"USR_TECH_CAPTURE", "Manipulateur (synthétique)", "tech.capture", "", ines::domain::Role::TECHNICIEN, true},
                       "Capture-Synthetique-03", "SYSTEM", "capture");
        ines::rules::RulesEngine engine;
        engine.load_from_json(data_dir + "/rules.json");
        ines::ui::AdminPanelWidget panel(db, engine, ines::math::load_protocols_from_json(data_dir + "/protocols.json"), admin);
        panel.resize(1280, 720);
        all = save(&panel, "administration") && all;
    }
    return all ? 0 : 1;
}

// --seed-demo <vignette_dir>: adds the synthetic test cases as demo patients with draft requests to the user's
// database. Never runs by itself (a fresh install stays empty); accounts untouched; idempotent.
int run_seed_demo(const QString& vignette_dir) {
    const std::string data_dir = resolve_runtime_data_dir();
    QString app_data_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(app_data_dir);
    ines::storage::Database db(QDir(app_data_dir).filePath(QStringLiteral("ines_tunisia.sqlite")).toStdString());
    db.seed_product_catalog(data_dir + "/products_tunisia.json");
    const auto products = ines::storage::load_products_from_json(data_dir + "/products_tunisia.json");
    const auto protocols = ines::math::load_protocols_from_json(data_dir + "/protocols.json");
    std::vector<std::string> known;
    for (const auto& p : db.list_patients()) known.push_back(p.id);
    int added = 0;
    const QStringList files = QDir(vignette_dir).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString& f : files) {
        std::string err;
        auto v = ines::vignette::load_vignette(QDir(vignette_dir).filePath(f).toStdString(), products, protocols, &err);
        if (!v) { std::fprintf(stderr, "seed-demo: %s: %s\n", qPrintable(f), err.c_str()); continue; }
        auto ex = v->examen;
        if (std::find(known.begin(), known.end(), ex.patient.id) != known.end()) continue;
        ex.id = "DEMO_" + v->id;
        ex.statut = ines::domain::StatutExamen::BROUILLON;
        ex.workflow_step = "VERIFICATION";
        ex.date_prevue_iso = QDate::currentDate().toString(Qt::ISODate).toStdString();
        db.save_patient(ex.patient, "SYSTEM", "Démonstration");
        db.save_examen(ex, "SYSTEM", "Démonstration");
        ++added;
    }
    std::printf("seed-demo: %d patients de démonstration ajoutés (%lld fichiers)\n", added, static_cast<long long>(files.size()));
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    const bool extras = argc == 4 && std::strcmp(argv[1], "--capture-extras") == 0;
    const bool capture = extras || (argc == 4 && std::strcmp(argv[1], "--capture") == 0);
    if (capture) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_SCALE_FACTOR", "1.5"); // 1280x720 layout rendered at 1920x1080: legible on slides
    }
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("INES-Tunisia"));
    // Kept as the data-location key (existing databases); the product is shown as MedFlow.
    QCoreApplication::setApplicationName(QStringLiteral("InesContrastCDSS"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("MedFlow"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    // Qt's own buttons and dialogs (Annuler, Oui/Non...) in French.
    QTranslator qt_fr;
    if (qt_fr.load(QLocale(QLocale::French), QStringLiteral("qtbase"), QStringLiteral("_"),
                   QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app.installTranslator(&qt_fr);
    }
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(clinical_light_stylesheet());

    if (argc == 3 && std::strcmp(argv[1], "--seed-demo") == 0) {
        return run_seed_demo(QString::fromLocal8Bit(argv[2]));
    }
    if (capture) {
        return run_capture(argv[2], QString::fromLocal8Bit(argv[3]), extras);
    }

    const std::string data_dir = resolve_runtime_data_dir();

    QString app_data_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (app_data_dir.isEmpty()) {
        app_data_dir = QCoreApplication::applicationDirPath();
    }
    QDir().mkpath(app_data_dir);
    const std::string db_path =
        QDir(app_data_dir).filePath(QStringLiteral("ines_tunisia.sqlite")).toStdString();

    try {
        ines::storage::Database db(db_path);
        db.seed_product_catalog(data_dir + "/products_tunisia.json");

        if (db.list_users().empty() && !ines::ui::create_first_admin(db)) {
            return 0;  // installation cancelled: nothing to log into
        }

        while (true) {
            ines::ui::LoginDialog login_dlg(db);
            if (login_dlg.exec() != QDialog::Accepted) {
                break;
            }

            const auto auth_user = extract_optional_user(login_dlg.authenticated_user());
            if (!auth_user.has_value() || !auth_user->actif) {
                continue;
            }

            ines::ui::MainWindow main_win(db, *auth_user, data_dir);
            main_win.show();
            app.exec();

            if (!main_win.is_logout_requested()) {
                break;
            }
        }
    } catch (const std::exception& ex) {
        QMessageBox::critical(
            nullptr, QStringLiteral("Erreur critique d'initialisation"),
            QStringLiteral("Impossible d'ouvrir ou d'initialiser la base SQLite :\n%1")
                .arg(QString::fromUtf8(ex.what())));
        return 1;
    }

    return 0;
}
