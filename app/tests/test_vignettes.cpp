// Golden clinical vignettes (Phase 2): Q1–Q10 (+Q8b) and N1–N8.
// Writes vignette_results.md in the build dir; docs/VALIDATION_REPORT.md is built from it.
#include <gtest/gtest.h>

#include <QDir>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "core/math/clinical_math.hpp"
#include "core/renal/renal_assessment.hpp"
#include "core/rules/rules_engine.hpp"
#include "core/storage/database.hpp"
#include "core/vignette/vignette.hpp"

namespace {

bool fired(const std::vector<ines::domain::EvaluationRegle>& evals, const std::string& code) {
    return std::any_of(evals.begin(), evals.end(), [&](const auto& e) { return e.regle_code == code; });
}

std::string join(const std::vector<std::string>& v) {
    std::string out;
    for (const auto& s : v) out += (out.empty() ? "" : ", ") + s;
    return out.empty() ? "—" : out;
}

} // namespace

TEST(Vignettes, GoldenCases) {
    const std::string data = INES_DATA_DIR;
    const auto produits = ines::storage::load_products_from_json(data + "/products_tunisia.json");
    const auto protocoles = ines::math::load_protocols_from_json(data + "/protocols.json");
    ASSERT_FALSE(produits.empty());
    ines::rules::RulesEngine engine;

    QDir dir(QStringLiteral(INES_VIGNETTE_DIR));
    QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
    std::sort(files.begin(), files.end(), [](const QString& a, const QString& b) {
        // Q before N, then natural order (Q2 < Q10, Q8 < Q8b)
        auto key = [](const QString& f) {
            const QString base = f.section('.', 0, 0);
            bool ok = false;
            const int n = base.mid(1).remove(QRegularExpression(QStringLiteral("[a-z]"))).toInt(&ok);
            return std::make_tuple(base[0] == 'Q' ? 0 : 1, n, base);
        };
        return key(a) < key(b);
    });
    ASSERT_EQ(files.size(), 19);

    int exact = 0, missed_block = 0, total = 0;
    std::ostringstream md;
    md << "| Cas | Verdict attendu | Verdict obtenu | Règles déclenchées | Écarts |\n|---|---|---|---|---|\n";
    for (const auto& f : files) {
        std::string err;
        const auto v = ines::vignette::load_vignette(dir.filePath(f).toStdString(), produits, protocoles, &err);
        ASSERT_TRUE(v.has_value()) << err;
        ++total;
        const auto evals = engine.evaluate(v->examen, v->today);
        const std::string got = ines::vignette::verdict(evals);
        std::vector<std::string> ecarts;
        if (got == v->verdict_attendu) ++exact;
        else ecarts.push_back("verdict");
        if (v->verdict_attendu == "CONTRE_INDIQUE" && got != "CONTRE_INDIQUE") ++missed_block;
        for (const auto& c : v->doit_declencher)
            if (!fired(evals, c)) ecarts.push_back(c + " absente");
        for (const auto& c : v->ne_doit_pas_declencher)
            if (fired(evals, c)) ecarts.push_back(c + " inattendue");
        const auto plan = ines::renal::plan_prevention(v->examen);
        for (const auto& needle : v->plan_contient) {
            const bool ok = std::any_of(plan.lignes.begin(), plan.lignes.end(),
                                        [&](const auto& l) { return l.texte.find(needle) != std::string::npos; });
            if (!ok) ecarts.push_back("plan sans « " + needle + " »");
        }
        if (v->cumul_iode_g && std::abs(plan.cumul_iode_g - *v->cumul_iode_g) > 0.05)
            ecarts.push_back("cumul iode " + std::to_string(plan.cumul_iode_g));
        if (v->delai_min_h && plan.delai_min_h != *v->delai_min_h) ecarts.push_back("délai");
        if (v->dfg_attendu) {
            const auto egfr = ines::renal::dfg_relatif(v->examen);
            if (!egfr || std::abs(*egfr - *v->dfg_attendu) > 0.1) ecarts.push_back("DFGe");
        }

        std::vector<std::string> codes;
        for (const auto& e : evals) codes.push_back(e.regle_code);
        md << "| " << v->id << " | " << v->verdict_attendu << " | " << got << " | " << join(codes) << " | "
           << join(ecarts) << " |\n";
        EXPECT_TRUE(ecarts.empty()) << v->id << ": " << join(ecarts);
    }
    md << "\nCorrespondance exacte du verdict : " << exact << "/" << total << " ("
       << (100 * exact / total) << " %). Contre-indications manquées : " << missed_block << ".\n";
    std::ofstream("vignette_results.md") << md.str();
    std::cout << md.str();
    EXPECT_EQ(missed_block, 0);
}
