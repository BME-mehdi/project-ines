#pragma once
// Which input each step-4 alert points at, so going back ("Modifier le protocole") can outline it:
// red for a Bloquante, yellow for an Avertissement not yet maintained with a motif.
#include <algorithm>
#include <map>
#include <utility>
#include <string>
#include <vector>

#include "core/domain/types.hpp"

namespace ines::workflow {

enum class Cible { PATIENT, PRODUIT, VOLUME, DEBIT, CATHETER, RELAIS_SALINE, CRITERES_ME };

/// Step index (0 Patient, 1 Produit, 2 Protocole) holding the target.
inline int etape_de(Cible c) {
    switch (c) {
        case Cible::PATIENT: return 0;
        case Cible::PRODUIT: return 1;
        default: return 2;
    }
}

/// Targets of a rule (by code). Rules about signature or traceability (steps 4-5) have none.
inline std::vector<Cible> cibles_de(const std::string& code) {
    static const std::map<std::string, std::vector<Cible>> table = {
        {"R-PAR-01", {Cible::DEBIT}},
        {"R-PAR-02", {Cible::VOLUME}},
        {"R-PAR-03", {Cible::VOLUME}},
        {"R-PAR-04", {Cible::CATHETER}},
        {"R-PAR-05", {Cible::CATHETER}},
        {"R-PAR-06", {Cible::CRITERES_ME}},
        {"R-PAR-07", {Cible::RELAIS_SALINE}},
        {"R-PRO-01", {Cible::PRODUIT}},
        {"R-PRO-02", {Cible::PRODUIT}},
        {"R-PRO-03", {Cible::PRODUIT}},
        {"R-ALL-01", {Cible::PRODUIT}},
        {"R-ALL-02", {Cible::PRODUIT}},
        {"R-DAT-01", {Cible::PATIENT, Cible::PRODUIT, Cible::CATHETER}},  // missing age/weight, product or catheter
        {"R-TUN-01", {Cible::PATIENT}},                                   // consent
        {"R-REN-01", {Cible::PATIENT}},                                   // creatinine to enter
        {"R-REN-02", {Cible::PATIENT}},                                   // creatinine too old
    };
    if (const auto it = table.find(code); it != table.end()) return it->second;
    // Clinical-judgement warnings (renal risk, metformin, delay, pregnancy...) have no input to change:
    // they are confirmed with a motif at step 4.
    return {};
}

struct Surlignage {
    domain::NiveauAlerte niveau;
    std::string message;  // rule message, for the tooltip / banner
    std::string code;
};

/// Every alert still to act on, with the step that handles it (banner list): 0-2 for an input on steps 1-3,
/// 3 for signature-level rules, 4 for traceability (R-TRA-*). Information is never listed.
inline std::vector<std::pair<int, Surlignage>> points_a_verifier(const std::vector<domain::EvaluationRegle>& evals) {
    using domain::NiveauAlerte;
    std::vector<std::pair<int, Surlignage>> out;
    for (const bool bloquantes : {true, false}) {  // red first
        for (const auto& ev : evals) {
            const bool a_traiter = ev.niveau == NiveauAlerte::BLOQUANTE ||
                                   (ev.niveau == NiveauAlerte::AVERTISSEMENT && !ev.acquittee);
            const auto cibles = cibles_de(ev.regle_code);
            if (!a_traiter || (ev.niveau == NiveauAlerte::BLOQUANTE) != bloquantes) continue;
            int etape = ev.regle_code.rfind("R-TRA-", 0) == 0 ? 4 : 3;  // no input to fix: handled at step 4 or 5
            if (!cibles.empty()) {
                etape = 0;  // the latest step it concerns (protocol fields win: that is where the user is)
                for (Cible c : cibles) etape = std::max(etape, etape_de(c));
            }
            out.push_back({etape, {ev.niveau, ev.message_fr, ev.regle_code}});
        }
    }
    return out;
}

/// Highest-severity alert still to act on, per target. Information never highlights; a maintained
/// (acknowledged, with motif) Avertissement no longer does.
inline std::map<Cible, Surlignage> surlignages(const std::vector<domain::EvaluationRegle>& evals) {
    using domain::NiveauAlerte;
    std::map<Cible, Surlignage> out;
    for (const auto& ev : evals) {
        const bool a_traiter = ev.niveau == NiveauAlerte::BLOQUANTE ||
                               (ev.niveau == NiveauAlerte::AVERTISSEMENT && !ev.acquittee);
        if (!a_traiter) continue;
        for (Cible c : cibles_de(ev.regle_code)) {
            const auto it = out.find(c);
            if (it == out.end() || (ev.niveau == NiveauAlerte::BLOQUANTE && it->second.niveau != NiveauAlerte::BLOQUANTE)) {
                out[c] = {ev.niveau, ev.message_fr, ev.regle_code};
            }
        }
    }
    return out;
}

} // namespace ines::workflow
