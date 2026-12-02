#pragma once
// Role home screens: which exams each role sees first, grouped and ordered by what to do next.
#include <algorithm>
#include <string>
#include <vector>

#include "core/domain/types.hpp"

namespace ines::workflow {

struct WorklistItem {
    std::size_t index;   // position in the input vector
    int ordre;           // group order (0 = most urgent action)
    std::string groupe;  // user-facing group title
};

inline bool followup_pending(const domain::Examen& ex) {
    return ex.suivi.programme && !ex.suivi.creatinine_controle_umol_l.has_value();
}

// MEDECIN: everything still open, grouped by next action. TECHNICIEN: signed exams to inject only.
// ADMIN: everything, read-only. Archived/cancelled exams are hidden from clinical roles.
inline std::vector<WorklistItem> worklist_for(domain::Role role, const std::vector<domain::Examen>& exams) {
    using S = domain::StatutExamen;
    std::vector<WorklistItem> out;
    for (std::size_t i = 0; i < exams.size(); ++i) {
        const auto& ex = exams[i];
        const S s = ex.statut;
        if (role == domain::Role::ADMIN) {
            out.push_back({i, static_cast<int>(s), domain::libelle(s)});
        } else if (role == domain::Role::TECHNICIEN) {
            if (s == S::VALIDE) out.push_back({i, 0, "À injecter"});
        } else if (s == S::BROUILLON || s == S::A_VERIFIER || s == S::BLOQUE || s == S::A_VALIDER) {
            out.push_back({i, 0, "À compléter et signer"});
        } else if (s == S::VALIDE) {
            out.push_back({i, 1, "Signé — en attente d'injection"});
        } else if (s == S::INJECTE) {
            out.push_back(followup_pending(ex) ? WorklistItem{i, 2, "Injecté — créatinine de contrôle à saisir"}
                                               : WorklistItem{i, 3, "Injecté"});
        }
    }
    std::stable_sort(out.begin(), out.end(), [&](const auto& a, const auto& b) {
        if (a.ordre != b.ordre) return a.ordre < b.ordre;
        return exams[a.index].date_prevue_iso > exams[b.index].date_prevue_iso;  // newest first
    });
    return out;
}

} // namespace ines::workflow
