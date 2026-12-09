#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStringList>

#include <exception>
#include <optional>
#include <string>
#include <type_traits>

#include "core/domain/types.hpp"
#include "core/storage/database.hpp"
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
int run_capture(const std::string& vignette_path, const QString& outdir) {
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
    return win.capture_screens(v->examen, outdir, QString::fromStdString(v->id)) ? 0 : 1;
}

} // namespace

int main(int argc, char* argv[]) {
    const bool capture = argc == 4 && std::strcmp(argv[1], "--capture") == 0;
    if (capture) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_SCALE_FACTOR", "1.5"); // 1280x720 layout rendered at 1920x1080: legible on slides
    }
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("INES-Tunisia"));
    QCoreApplication::setApplicationName(QStringLiteral("InesContrastCDSS"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(clinical_light_stylesheet());

    if (capture) {
        return run_capture(argv[2], QString::fromLocal8Bit(argv[3]));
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
