#pragma once

#include <string>
#include <vector>

#include "core/domain/types.hpp"

namespace ines::interop {

/**
 * @brief Exports an examination and its optional audit trail as an HL7 FHIR R4 Bundle (type "collection") JSON string.
 *
 * Includes Patient, Consent (Loi 2004-63), AllergyIntolerance, Observations (LOINC 2160-0, 98979-8/50384-7,
 * 29463-7, 8302-2, and Digital Twin HU(t) summary), Conditions, MedicationStatements, Medication (ATC V08AB),
 * ServiceRequest, MedicationRequest, DetectedIssues, MedicationAdministration, AdverseEvent, AuditEvent,
 * and Provenance (Loi 2000-83 / ANCE-TunTrust readiness).
 */
std::string export_fhir_r4_bundle_json(
    const ines::domain::Examen& examen,
    const std::vector<ines::domain::AuditLog>& audit_logs = {});

/**
 * @brief Exports rule evaluations as a CDS Hooks JSON response (`{ "cards": [...] }`).
 */
std::string export_cds_hooks_response_json(
    const std::vector<ines::domain::EvaluationRegle>& evals);

/**
 * @brief Generates a pre-filled French CNPV (Centre National Chalbi Belkahia de Pharmacovigilance)
 *        adverse drug reaction notification draft for the given examination.
 */
std::string export_cnpv_adr_draft_text(const ines::domain::Examen& examen);

/**
 * @brief Computes the lowercase hexadecimal SHA-256 digest of a UTF-8/byte payload.
 */
std::string compute_sha256_hex(const std::string& payload);

} // namespace ines::interop
