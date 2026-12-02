#include "ui/provenance_dialog.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>

namespace ines::ui {

namespace {

std::vector<ines::domain::RegleClinique>& rules() {
    static std::vector<ines::domain::RegleClinique> r;
    return r;
}

std::map<std::string, ines::rules::Reference>& refs() {
    static std::map<std::string, ines::rules::Reference> r;
    return r;
}

QString esc(const std::string& s) { return QString::fromStdString(s).toHtmlEscaped(); }

QString reference_html(const std::string& key) {
    const auto it = refs().find(key);
    if (it == refs().end()) {
        return QStringLiteral("<i>Référence %1 introuvable dans references.json</i>").arg(esc(key));
    }
    const auto& r = it->second;
    QString html = esc(r.citation);
    if (!r.doi.empty()) html += QStringLiteral("<br>DOI : %1").arg(esc(r.doi));
    if (!r.pmid.empty()) html += QStringLiteral(" · PMID : %1").arg(esc(r.pmid));
    if (!r.verified) html += QStringLiteral("<br><b style='color:#b45309'>[À VÉRIFIER]</b>");
    if (!r.note.empty()) html += QStringLiteral("<br><span style='color:#64748b'>%1</span>").arg(esc(r.note));
    return html;
}

QDialog* make_dialog(QWidget* parent, const QString& title, const QString& html) {
    auto* dlg = new QDialog(parent);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(title);
    dlg->setMinimumWidth(620);
    auto* layout = new QVBoxLayout(dlg);
    auto* label = new QLabel(html, dlg);
    label->setWordWrap(true);
    label->setTextFormat(Qt::RichText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setStyleSheet(QStringLiteral("font-size: 13px; color: #0f172a;"));
    layout->addWidget(label);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    layout->addWidget(buttons);
    return dlg;
}

} // namespace

void set_provenance_catalog(std::vector<ines::domain::RegleClinique> r,
                            std::map<std::string, ines::rules::Reference> references) {
    rules() = std::move(r);
    refs() = std::move(references);
}

QDialog* make_rule_provenance_dialog(QWidget* parent, const std::string& rule_code) {
    for (const auto& r : rules()) {
        if (r.code != rule_code) continue;
        const QString html = QStringLiteral(
            "<h3>%1 — %2</h3>"
            "<p><b>Pourquoi cette alerte ?</b><br>%3</p>"
            "<p><b>Source :</b> %4<br>%5</p>"
            "<p><b>Section :</b> %6%7</p>"
            "<p style='color:#475569'>Version de la règle : %8 · Dernière revue : %9</p>"
            "<p style='color:#475569'><i>Aide à la décision : le clinicien reste décisionnaire.</i></p>")
            .arg(esc(r.code), esc(r.domaine), esc(r.rationale_fr), esc(r.source_key), reference_html(r.source_key),
                 esc(r.section),
                 r.evidence_level.empty() ? QString()
                                          : QStringLiteral(" · Niveau de preuve : %1").arg(esc(r.evidence_level)),
                 esc(r.version), esc(r.last_reviewed));
        return make_dialog(parent, QStringLiteral("Pourquoi ? — %1").arg(esc(r.code)), html);
    }
    return make_dialog(parent, QStringLiteral("Pourquoi ?"),
                       QStringLiteral("Règle %1 introuvable dans le catalogue.").arg(esc(rule_code)));
}

QDialog* make_source_provenance_dialog(QWidget* parent, const QString& title, const QString& explanation,
                                       const std::string& source_key) {
    const QString html = QStringLiteral("<h3>%1</h3><p>%2</p><p><b>Source :</b> %3<br>%4</p>")
                             .arg(title.toHtmlEscaped(), explanation.toHtmlEscaped(), esc(source_key),
                                  reference_html(source_key));
    return make_dialog(parent, QStringLiteral("Pourquoi ?"), html);
}

} // namespace ines::ui
