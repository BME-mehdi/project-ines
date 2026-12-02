#pragma once

#include <map>
#include <string>
#include <vector>

class QByteArray;

#include "../domain/types.hpp"

namespace ines::rules {

/// One entry of data/references.json (rule provenance, R8).
struct Reference {
    std::string key;
    std::string citation; // Vancouver
    std::string doi;
    std::string pmid;
    std::string note;
    bool verified = false;
};

/// Loads data/references.json; returns an empty map on failure.
std::map<std::string, Reference> load_references(const std::string& path);

/**
 * @brief Externalised clinical decision support rules engine (canonical rules).
 *
 * Loads rule metadata from JSON (or canonical built-in defaults), evaluates
 * patient/exam/product/protocol/traceability state against CANONICAL_SPEC §4,
 * and enforces Tunisian legal and medical validation gates.
 */
class RulesEngine {
public:
    /** @brief Constructs the engine preloaded with the canonical rules. */
    RulesEngine();

    /** @brief Populates rule definitions with the canonical rules embedded from data/rules.json. */
    void load_defaults();

    /**
     * @brief Loads rule metadata from a JSON file via Qt6Core QJsonDocument.
     * @param path Filesystem path to the rules JSON array (e.g. data/rules.json).
     * @return true if loaded and parsed successfully; false otherwise (existing rules preserved).
     */
    bool load_from_json(const std::string& path);

    /** @brief Parses a rules JSON array from memory; existing rules are kept on failure. */
    bool load_from_bytes(const QByteArray& bytes);

    /** @brief Returns the currently loaded clinical rule definitions. */
    const std::vector<ines::domain::RegleClinique>& rule_definitions() const;

    /**
     * @brief Evaluates all loaded rules against an examination on a given date.
     * @param examen Examination context (patient, dossier, product, protocol, injection).
     * @param today_iso Reference date in ISO-8601 format (YYYY-MM-DD or timestamp).
     * @return List of triggered rule evaluations with CDS Hooks indicators.
     */
    std::vector<ines::domain::EvaluationRegle> evaluate(
        const ines::domain::Examen& examen,
        const std::string& today_iso) const;

    /**
     * @brief Checks whether all blocking rules are resolved/overridden and all warnings acknowledged.
     * @param examen Examination context (used for urgence_vitale check).
     * @param evals Triggered rule evaluations with acknowledgement/derogation metadata.
     * @return true if validation is clinically permitted; false otherwise.
     */
    static bool can_validate(
        const ines::domain::Examen& examen,
        const std::vector<ines::domain::EvaluationRegle>& evals);

    /**
     * @brief Validates and signs an examination when authorized and permitted by rules.
     *
     * Sets StatutExamen::BLOQUE if any blocking rule is unresolved, StatutExamen::A_VALIDER
     * if warnings remain unacknowledged or the actor is not an active MEDECIN, or
     * StatutExamen::VALIDE with prescriber identity and signature timestamp on success.
     *
     * @param examen Examination to update in place.
     * @param evals Evaluations to inspect and stamp with actor/date when validated.
     * @param actor Clinician attempting validation (must have Role::MEDECIN).
     * @param now_iso Signature timestamp in ISO-8601 format.
     * @return true if the examination transitioned to StatutExamen::VALIDE.
     */
    static bool validate_examen(
        ines::domain::Examen& examen,
        std::vector<ines::domain::EvaluationRegle>& evals,
        const ines::domain::Utilisateur& actor,
        const std::string& now_iso);

private:
    std::vector<ines::domain::RegleClinique> rules_;
};

} // namespace ines::rules
