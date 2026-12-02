#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/domain/types.hpp"

/// Clinical vignettes (golden cases) shared by the ctest runner and the --capture mode.
namespace ines::vignette {

struct Vignette {
    std::string id;
    std::string titre;
    std::string today;           // reference date for the rules (YYYY-MM-DD)
    std::string source;          // where the case and its expected verdict come from
    std::string notes;
    ines::domain::Examen examen;
    std::string verdict_attendu; // POSSIBLE | PRECAUTIONS | CONTRE_INDIQUE
    std::vector<std::string> doit_declencher;
    std::vector<std::string> ne_doit_pas_declencher;
    std::vector<std::string> plan_contient; // substrings of the prevention plan
    std::optional<double> cumul_iode_g;
    std::optional<double> dfg_attendu;
    std::optional<double> delai_min_h;
};

/// Builds the exam from a compact JSON case. Products and protocols are looked up by id.
std::optional<Vignette> load_vignette(const std::string& path,
                                      const std::vector<ines::domain::ProduitContraste>& produits,
                                      const std::vector<ines::domain::Protocole>& protocoles,
                                      std::string* error = nullptr);

/// Verdict from evaluations: any Bloquante → CONTRE_INDIQUE, any Avertissement → PRECAUTIONS, else POSSIBLE.
std::string verdict(const std::vector<ines::domain::EvaluationRegle>& evaluations);

} // namespace ines::vignette
