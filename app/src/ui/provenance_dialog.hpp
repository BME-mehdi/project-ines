#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/domain/types.hpp"
#include "core/rules/rules_engine.hpp"

#include <QDialog>
class QString;
class QWidget;

namespace ines::ui {

/// Process-wide rule + reference catalogue used by every "Pourquoi ?" button (R8).
void set_provenance_catalog(std::vector<ines::domain::RegleClinique> rules,
                            std::map<std::string, ines::rules::Reference> references);

/// Builds (does not show) the provenance dialog for a rule code.
QDialog* make_rule_provenance_dialog(QWidget* parent, const std::string& rule_code);

/// Builds the dialog for a risk-profile line (no rule, just a source key + explanation).
QDialog* make_source_provenance_dialog(QWidget* parent, const QString& title, const QString& explanation,
                                       const std::string& source_key);

} // namespace ines::ui
