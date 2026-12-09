#pragma once
// One-click fixes proposed next to step-4 alerts. The clinician applies (or ignores) each one; the rules are
// re-run afterwards. Only mechanical corrections inside the protocol's own bounds are proposed; clinical
// judgement (renal risk, metformin, hydration...) gets no automatic fix.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/domain/types.hpp"

namespace ines::workflow {

enum class Action { DEBIT, VOLUME, CATHETER, RELAIS_SALINE, ALLER_ETAPE };

struct Proposition {
    std::string code;   // rule it answers
    std::string texte;  // button label
    Action action;
    double valeur;      // new value, or step index (0 Patient, 1 Produit) for ALLER_ETAPE
};

namespace detail {
inline std::string fmt(double v) {
    std::string s = std::to_string(std::round(v * 10.0) / 10.0);
    s = s.substr(0, s.find('.') + 2);
    if (s.size() >= 2 && s.substr(s.size() - 2) == ".0") s.resize(s.size() - 2);
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}
} // namespace detail

inline std::vector<Proposition> propositions(const domain::Examen& ex, const std::vector<domain::EvaluationRegle>& evals) {
    using domain::NiveauAlerte;
    const auto& p = ex.protocole;
    std::vector<Proposition> out;
    auto add = [&](Proposition prop) {
        for (const auto& o : out) {
            if (o.action == prop.action && o.valeur == prop.valeur) return;  // one button per distinct fix
        }
        out.push_back(std::move(prop));
    };
    // Catheter for the flow the proposals lead to (if the flow is out of bounds it will be brought back first, so
    // the catheter is sized for the corrected flow): >= 16 G above 5 mL/s (R-PAR-04), else the protocol's own.
    const bool flow_fixed = std::any_of(evals.begin(), evals.end(), [](const auto& e) { return e.regle_code == "R-PAR-01"; }) &&
                            p.debit_max_ml_s > 0.0;
    const double flow = flow_fixed ? std::clamp(p.debit_ml_s, p.debit_min_ml_s, p.debit_max_ml_s) : p.debit_ml_s;
    const int catheter_ok = flow > 5.0 ? std::min(p.calibre_recommande_g > 0 ? p.calibre_recommande_g : 16, 16)
                                       : p.calibre_recommande_g;
    for (const auto& ev : evals) {
        const bool a_traiter = ev.niveau == NiveauAlerte::BLOQUANTE ||
                               (ev.niveau == NiveauAlerte::AVERTISSEMENT && !ev.acquittee);
        if (!a_traiter) continue;
        const std::string& c = ev.regle_code;
        if (c == "R-PAR-01" && p.debit_max_ml_s > 0.0) {
            const double v = std::clamp(p.debit_ml_s, p.debit_min_ml_s, p.debit_max_ml_s);
            if (v != p.debit_ml_s)
                add({c, "Régler le débit à " + detail::fmt(v) + " mL/s (bornes " + detail::fmt(p.debit_min_ml_s) + "–" +
                            detail::fmt(p.debit_max_ml_s) + ")", Action::DEBIT, v});
        } else if (c == "R-PAR-02" && p.volume_max_ml > 0.0) {
            const double v = std::clamp(p.volume_ml, p.volume_min_ml, p.volume_max_ml);
            if (v != p.volume_ml)
                add({c, "Régler le volume à " + detail::fmt(v) + " mL (bornes " + detail::fmt(p.volume_min_ml) + "–" +
                            detail::fmt(p.volume_max_ml) + ")", Action::VOLUME, v});
        } else if ((c == "R-PAR-04" || c == "R-PAR-05") && catheter_ok > 0 && catheter_ok != p.calibre_g) {
            add({c, "Poser un cathéter " + std::to_string(catheter_ok) + " G", Action::CATHETER,
                 static_cast<double>(catheter_ok)});
        } else if (c == "R-PAR-07" && p.relais_saline_ml > 0.0) {
            const double v = std::clamp(p.relais_saline_ml, 20.0, 50.0);
            add({c, "Régler le relais NaCl à " + detail::fmt(v) + " mL (20–50)", Action::RELAIS_SALINE, v});
        } else if (c.rfind("R-PRO-", 0) == 0 || c == "R-ALL-01" || c == "R-ALL-02") {
            add({c, "Choisir un autre produit (étape 2)", Action::ALLER_ETAPE, 1});
        } else if (c == "R-REN-02" || c == "R-REN-01") {
            add({c, "Saisir une créatinine récente (étape 1)", Action::ALLER_ETAPE, 0});
        } else if (c == "R-DAT-01") {
            if (ex.patient.age_ans < 0 || ex.patient.poids_kg <= 0.0)
                add({c, "Compléter l'âge et le poids (étape 1)", Action::ALLER_ETAPE, 0});
            if (!ex.produit.has_value() || ex.produit->id.empty())
                add({c, "Choisir le produit (étape 2)", Action::ALLER_ETAPE, 1});
            if (p.calibre_g <= 0 && catheter_ok > 0)
                add({c, "Poser un cathéter " + std::to_string(catheter_ok) + " G", Action::CATHETER,
                     static_cast<double>(catheter_ok)});
        }
    }
    return out;
}

} // namespace ines::workflow
