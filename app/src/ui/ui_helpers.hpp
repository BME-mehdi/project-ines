#pragma once

#include <QByteArray>
#include <QDate>
#include <QFile>
#include <QFileDialog>
#include <QIODevice>
#include <QLabel>
#include <QMessageBox>
#include <QString>
#include <QWidget>

#include <string>

namespace ines::ui {

/// Clinical "today" for the UI. Normally the system date; --capture pins it to the vignette's reference date so
/// screenshots (creatinine age, validity) match the validated case instead of drifting day by day.
inline QDate& pinned_today() { static QDate d; return d; }
inline QDate today() { return pinned_today().isValid() ? pinned_today() : QDate::currentDate(); }

/**
 * @brief Styles a QLabel as a compact status pill with uniform typography and padding.
 */
inline void apply_pill_style(QLabel* label, const QString& bg, const QString& fg, const QString& border) {
    if (!label) return;
    label->setStyleSheet(
        QStringLiteral("QLabel { background:%1; color:%2; border:1px solid %3; "
                       "border-radius:10px; padding:3px 9px; font-weight:600; }")
            .arg(bg, fg, border));
}

/**
 * @brief Prompts for a destination path, ensures @p required_ext, writes UTF-8 @p content,
 *        and displays uniform error/success feedback. Returns the written path or empty on cancel/error.
 */
inline QString save_exported_text(
    QWidget* parent,
    const QString& dialog_title,
    const QString& default_filename,
    const QString& file_filter,
    const QString& required_ext,
    const QString& success_title,
    const std::string& content) {

    const QString path = QFileDialog::getSaveFileName(parent, dialog_title, default_filename, file_filter);
    if (path.isEmpty()) {
        return {};
    }

    const QString final_path =
        (!required_ext.isEmpty() && !path.endsWith(required_ext, Qt::CaseInsensitive))
            ? (path + required_ext)
            : path;

    QFile file(final_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            QStringLiteral("Erreur d'exportation"),
            QStringLiteral("Impossible d'écrire le fichier : %1").arg(final_path));
        return {};
    }

    file.write(QByteArray::fromStdString(content));
    file.close();

    QMessageBox::information(
        parent,
        success_title,
        QStringLiteral("Fichier enregistré :\n%1").arg(final_path));
    return final_path;
}

} // namespace ines::ui
