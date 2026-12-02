#include "core/interop/fhir_exporter.hpp"
#include "core/renal/renal_assessment.hpp"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <utility>

namespace ines::interop {
namespace {

constexpr const char* kFhirBaseUrl = "https://ines-cdss.tn/fhir/";

QString qs(const std::string& s) {
    return QString::fromStdString(s);
}

std::string sanitize_id(const std::string& raw, const std::string& fallback) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw) {
        if (std::isalnum(ch) || ch == '-' || ch == '.') {
            out.push_back(static_cast<char>(ch));
        } else if (ch == '_' || ch == ' ') {
            out.push_back('-');
        }
    }
    if (out.empty()) {
        return fallback;
    }
    if (out.size() > 64) {
        out.resize(64);
    }
    return out;
}

QString current_utc_iso() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

QString non_empty_or(const std::string& value, const QString& fallback) {
    return value.empty() ? fallback : qs(value);
}

std::string fmt_double(double v, int precision = 1) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << v;
    return oss.str();
}

QJsonObject coding_obj(const QString& system, const QString& code, const QString& display = {}) {
    QJsonObject obj;
    if (!system.isEmpty()) obj["system"] = system;
    if (!code.isEmpty()) obj["code"] = code;
    if (!display.isEmpty()) obj["display"] = display;
    return obj;
}

QJsonObject codeable_concept(const QString& system, const QString& code, const QString& display, const QString& text = {}) {
    QJsonObject cc;
    if (!code.isEmpty() || !system.isEmpty()) {
        cc["coding"] = QJsonArray{coding_obj(system, code, display)};
    }
    if (!text.isEmpty()) {
        cc["text"] = text;
    } else if (!display.isEmpty()) {
        cc["text"] = display;
    }
    return cc;
}

QJsonObject quantity_obj(double value, const QString& unit, const QString& ucum_code = {}) {
    QJsonObject q;
    q["value"] = value;
    q["unit"] = unit;
    q["system"] = QStringLiteral("http://unitsofmeasure.org");
    q["code"] = ucum_code.isEmpty() ? unit : ucum_code;
    return q;
}

QJsonObject ref_obj(const QString& resource_type, const std::string& id, const QString& display = {}) {
    QJsonObject r;
    r["reference"] = resource_type + QStringLiteral("/") + qs(id);
    if (!display.isEmpty()) {
        r["display"] = display;
    }
    return r;
}

void add_bundle_entry(QJsonArray& entries, const QJsonObject& resource) {
    const QString rtype = resource.value(QStringLiteral("resourceType")).toString();
    const QString rid = resource.value(QStringLiteral("id")).toString();
    QJsonObject entry;
    entry["fullUrl"] = QString::fromLatin1(kFhirBaseUrl) + rtype + QStringLiteral("/") + rid;
    entry["resource"] = resource;
    entries.append(entry);
}

QString exam_type_display(ines::domain::TypeExamen t) {
    switch (t) {
        case ines::domain::TypeExamen::CTP: return QStringLiteral("TDM de Perfusion Cérébrale (CTP)");
        case ines::domain::TypeExamen::TSA_CTA: return QStringLiteral("Angioscanner des Troncs Supra-Aortiques et Cérébral (TSA CTA)");
        case ines::domain::TypeExamen::CTA_ART: return QStringLiteral("Angioscanner Artériel Cérébral");
        case ines::domain::TypeExamen::CTA_VEN: return QStringLiteral("Angioscanner Veineux Cérébral");
        case ines::domain::TypeExamen::BRAIN_CT: return QStringLiteral("TDM Cérébrale avec injection");
        case ines::domain::TypeExamen::BRAIN_DEATH: return QStringLiteral("Angioscanner Cérébral — Diagnostic de Mort Encéphalique (Fiche 21)");
        case ines::domain::TypeExamen::AUTRE_CT: return QStringLiteral("TDM avec Produit de Contraste Iodé");
    }
    return QStringLiteral("TDM avec Produit de Contraste Iodé");
}

QString exam_type_loinc_code(ines::domain::TypeExamen t) {
    switch (t) {
        case ines::domain::TypeExamen::CTP: return QStringLiteral("79084-0");
        case ines::domain::TypeExamen::TSA_CTA: return QStringLiteral("36087-5");
        case ines::domain::TypeExamen::CTA_ART: return QStringLiteral("24727-0");
        case ines::domain::TypeExamen::CTA_VEN: return QStringLiteral("30616-7");
        case ines::domain::TypeExamen::BRAIN_CT: return QStringLiteral("24726-2");
        case ines::domain::TypeExamen::BRAIN_DEATH: return QStringLiteral("24727-0");
        case ines::domain::TypeExamen::AUTRE_CT: return QStringLiteral("24725-4");
    }
    return QStringLiteral("24725-4");
}

QString route_snomed_code(ines::domain::VoieAdministration v) {
    switch (v) {
        case ines::domain::VoieAdministration::INTRAVEINEUSE:
            return QStringLiteral("47625008");
        case ines::domain::VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE:
        case ines::domain::VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE:
            return QStringLiteral("58100008");
    }
    return QStringLiteral("47625008");
}

QString route_display(ines::domain::VoieAdministration v) {
    switch (v) {
        case ines::domain::VoieAdministration::INTRAVEINEUSE:
            return QStringLiteral("Intravenous route");
        case ines::domain::VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE:
            return QStringLiteral("Intra-arterial route (2nd pass)");
        case ines::domain::VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE:
            return QStringLiteral("Intra-arterial route (1st pass)");
    }
    return QStringLiteral("Intravenous route");
}

QString twin_diagnosis_label(ines::ai::InjectionDiagnosis d) {
    switch (d) {
        case ines::ai::InjectionDiagnosis::NOMINAL_INJECTION:
            return QStringLiteral("NOMINAL_INJECTION");
        case ines::ai::InjectionDiagnosis::EXTRAVASATION_SUSPECTED:
            return QStringLiteral("EXTRAVASATION_SUSPECTED");
        case ines::ai::InjectionDiagnosis::PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION:
            return QStringLiteral("PARTIAL_DELIVERY_OR_LINE_OBSTRUCTION");
        case ines::ai::InjectionDiagnosis::LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS:
            return QStringLiteral("LOW_CARDIAC_OUTPUT_OR_VENOUS_STASIS");
        case ines::ai::InjectionDiagnosis::SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH:
            return QStringLiteral("SCAN_TIMING_OR_BOLUS_TRACKING_MISMATCH");
    }
    return QStringLiteral("NOMINAL_INJECTION");
}

QString service_request_status(ines::domain::StatutExamen s) {
    switch (s) {
        case ines::domain::StatutExamen::BROUILLON:
        case ines::domain::StatutExamen::A_VERIFIER:
        case ines::domain::StatutExamen::A_VALIDER:
            return QStringLiteral("draft");
        case ines::domain::StatutExamen::BLOQUE:
            return QStringLiteral("on-hold");
        case ines::domain::StatutExamen::VALIDE:
            return QStringLiteral("active");
        case ines::domain::StatutExamen::INJECTE:
        case ines::domain::StatutExamen::ARCHIVE:
            return QStringLiteral("completed");
        case ines::domain::StatutExamen::ANNULE:
            return QStringLiteral("revoked");
    }
    return QStringLiteral("active");
}

QString med_request_status(ines::domain::StatutExamen s) {
    switch (s) {
        case ines::domain::StatutExamen::BROUILLON:
        case ines::domain::StatutExamen::A_VERIFIER:
        case ines::domain::StatutExamen::A_VALIDER:
            return QStringLiteral("draft");
        case ines::domain::StatutExamen::BLOQUE:
            return QStringLiteral("on-hold");
        case ines::domain::StatutExamen::VALIDE:
            return QStringLiteral("active");
        case ines::domain::StatutExamen::INJECTE:
        case ines::domain::StatutExamen::ARCHIVE:
            return QStringLiteral("completed");
        case ines::domain::StatutExamen::ANNULE:
            return QStringLiteral("cancelled");
    }
    return QStringLiteral("active");
}

QJsonObject build_patient_resource(const ines::domain::Patient& p, const std::string& patient_id) {
    QJsonObject res;
    res["resourceType"] = QStringLiteral("Patient");
    res["id"] = qs(patient_id);

    QJsonObject id_entry;
    id_entry["use"] = QStringLiteral("official");
    id_entry["system"] = QStringLiteral("urn:oid:2.16.788.1.1");
    id_entry["type"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/v2-0203"),
        QStringLiteral("MR"),
        QStringLiteral("IPP / Identifiant National de Santé (Tunisie)"));
    id_entry["value"] = non_empty_or(p.identifiant_patient, qs(patient_id));
    res["identifier"] = QJsonArray{id_entry};

    if (!p.nom_complet.empty()) {
        QJsonObject name_obj;
        name_obj["use"] = QStringLiteral("official");
        name_obj["text"] = qs(p.nom_complet);
        res["name"] = QJsonArray{name_obj};
    }

    res["gender"] = (p.sexe == ines::domain::Sexe::MASCULIN)
                        ? QStringLiteral("male")
                        : QStringLiteral("female");

    if (p.age_ans >= 0) {
        const int birth_year = QDate::currentDate().year() - p.age_ans;
        res["birthDate"] = QString::number(birth_year);
        QJsonObject ext;
        ext["url"] = QStringLiteral("https://ines-cdss.tn/fhir/StructureDefinition/patient-age-note");
        ext["valueString"] = QStringLiteral("Âge déclaré: %1 ans (année de naissance estimée: %2)")
                                 .arg(p.age_ans)
                                 .arg(birth_year);
        res["extension"] = QJsonArray{ext};
    }

    return res;
}

QJsonObject build_consent_resource(
    const ines::domain::Examen& examen,
    const std::string& exam_id,
    const std::string& patient_id,
    const QString& timestamp) {

    const auto& dossier = examen.patient.dossier;
    const bool is_minor = examen.patient.age_ans < 18;
    const bool emergency_basis = examen.urgence_vitale || !dossier.justification_soin_urgent.empty();
    const bool permitted = dossier.consentement_patient_ou_tuteur || emergency_basis;

    QJsonObject res;
    res["resourceType"] = QStringLiteral("Consent");
    res["id"] = QStringLiteral("consent-") + qs(exam_id);
    res["status"] = permitted ? QStringLiteral("active") : QStringLiteral("draft");
    res["scope"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/consentscope"),
        QStringLiteral("treatment"),
        QStringLiteral("Treatment"));
    res["category"] = QJsonArray{
        codeable_concept(QStringLiteral("http://loinc.org"), QStringLiteral("59284-0"), QStringLiteral("Consent Document"))
    };
    res["patient"] = ref_obj(QStringLiteral("Patient"), patient_id);
    res["dateTime"] = non_empty_or(examen.date_signature_iso, timestamp);

    QString policy_text;
    QString policy_uri;
    if (is_minor) {
        policy_uri = QStringLiteral("urn:tunisia:loi-2004-63:art-28");
        policy_text = QStringLiteral("Loi organique n° 2004-63, Art. 28 — Consentement du tuteur légal requis pour patient mineur (< 18 ans)");
    } else if (emergency_basis) {
        policy_uri = QStringLiteral("urn:tunisia:loi-2004-63:art-62-4");
        policy_text = QStringLiteral("Loi organique n° 2004-63, Art. 62(4°) — Traitement nécessaire aux soins préventifs ou thérapeutiques d'urgence sous secret médical (Art. 63)");
    } else {
        policy_uri = QStringLiteral("urn:tunisia:loi-2004-63:art-62");
        policy_text = QStringLiteral("Loi organique n° 2004-63 — Consentement éclairé du patient pour administration de produit de contraste iodé");
    }

    QJsonObject policy;
    policy["uri"] = policy_uri;
    res["policy"] = QJsonArray{policy};
    res["policyRule"] = codeable_concept(QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/tunisia-law"), policy_uri, policy_text);

    QJsonObject provision;
    provision["type"] = permitted ? QStringLiteral("permit") : QStringLiteral("deny");
    if (!dossier.justification_soin_urgent.empty()) {
        provision["purpose"] = QJsonArray{
            coding_obj(
                QStringLiteral("http://terminology.hl7.org/CodeSystem/v3-ActReason"),
                QStringLiteral("ETREAT"),
                qs(dossier.justification_soin_urgent))
        };
    }
    res["provision"] = provision;
    return res;
}

QJsonObject build_allergy_resource(
    const ines::domain::Allergie& allergie,
    const std::string& patient_id) {

    const std::string aid = sanitize_id(allergie.id, "allergy-icm-" + patient_id);
    const bool is_ige = (allergie.reaction_type == ines::ai::ReactionType::IGE_ALLERGIC);
    const int grade = std::clamp(allergie.grade_ring_messmer, 1, 4);

    QJsonObject res;
    res["resourceType"] = QStringLiteral("AllergyIntolerance");
    res["id"] = qs(aid);
    res["clinicalStatus"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/allergyintolerance-clinical"),
        QStringLiteral("active"),
        QStringLiteral("Active"));
    res["verificationStatus"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/allergyintolerance-verification"),
        QStringLiteral("confirmed"),
        QStringLiteral("Confirmed"));
    res["type"] = is_ige ? QStringLiteral("allergy") : QStringLiteral("intolerance");
    res["category"] = QJsonArray{QStringLiteral("medication")};
    res["criticality"] = (grade >= 3) ? QStringLiteral("high") : QStringLiteral("low");

    const QString culprit_text = !allergie.culprit_molecule.empty()
                                     ? qs(allergie.culprit_molecule)
                                     : (!allergie.culprit_product_id.empty()
                                            ? qs(allergie.culprit_product_id)
                                            : QStringLiteral("Produit de contraste iodé"));
    res["code"] = codeable_concept(
        QStringLiteral("http://www.whocc.no/atc"),
        QStringLiteral("V08AB"),
        QStringLiteral("Produits de contraste iodés hydrosolubles"),
        culprit_text);
    res["patient"] = ref_obj(QStringLiteral("Patient"), patient_id);

    QString eaaci_label;
    switch (allergie.reaction_type) {
        case ines::ai::ReactionType::IGE_ALLERGIC:
            eaaci_label = QStringLiteral("EAACI: Hypersensibilité allergique médiée par les IgE");
            break;
        case ines::ai::ReactionType::NON_ALLERGIC_CHEMOTOXIC:
            eaaci_label = QStringLiteral("EAACI: Hypersensibilité non allergique (chémotoxique / histamino-libération non spécifique)");
            break;
        case ines::ai::ReactionType::UNKNOWN:
            eaaci_label = QStringLiteral("EAACI: Mécanisme d'hypersensibilité immédiate indéterminé");
            break;
    }

    QString fhir_severity = QStringLiteral("mild");
    if (grade >= 3) fhir_severity = QStringLiteral("severe");
    else if (grade == 2) fhir_severity = QStringLiteral("moderate");

    QJsonObject reaction;
    if (!allergie.culprit_molecule.empty() || !allergie.culprit_product_id.empty()) {
        reaction["substance"] = codeable_concept(
            QStringLiteral("http://www.whocc.no/atc"),
            QStringLiteral("V08AB"),
            culprit_text);
    }
    const QString manifest_text = !allergie.reaction_description.empty()
                                      ? qs(allergie.reaction_description)
                                      : QStringLiteral("Réaction d'hypersensibilité immédiate aux PCI");
    reaction["manifestation"] = QJsonArray{
        codeable_concept(QString(), QString(), manifest_text)
    };
    reaction["severity"] = fhir_severity;

    QString desc = QStringLiteral("Grade Ring & Messmer %1/4 — %2").arg(grade).arg(eaaci_label);
    if (!allergie.skin_positive_ids.empty()) {
        QStringList pos;
        for (const auto& id : allergie.skin_positive_ids) pos << qs(id);
        desc += QStringLiteral(" | Tests cutanés positifs: ") + pos.join(QStringLiteral(", "));
    }
    if (!allergie.skin_negative_ids.empty()) {
        QStringList neg;
        for (const auto& id : allergie.skin_negative_ids) neg << qs(id);
        desc += QStringLiteral(" | Tests cutanés négatifs: ") + neg.join(QStringLiteral(", "));
    }
    reaction["description"] = desc;

    res["reaction"] = QJsonArray{reaction};
    return res;
}

QJsonObject make_numeric_observation(
    const std::string& obs_id,
    const QString& loinc_code,
    const QString& loinc_display,
    const QString& category_code,
    const QString& category_display,
    double value,
    const QString& unit,
    const QString& ucum_code,
    const std::string& patient_id,
    const QString& effective_dt) {

    QJsonObject obs;
    obs["resourceType"] = QStringLiteral("Observation");
    obs["id"] = qs(obs_id);
    obs["status"] = QStringLiteral("final");
    obs["category"] = QJsonArray{
        codeable_concept(
            QStringLiteral("http://terminology.hl7.org/CodeSystem/observation-category"),
            category_code,
            category_display)
    };
    obs["code"] = codeable_concept(QStringLiteral("http://loinc.org"), loinc_code, loinc_display);
    obs["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    if (!effective_dt.isEmpty()) {
        obs["effectiveDateTime"] = effective_dt;
    }
    obs["valueQuantity"] = quantity_obj(value, unit, ucum_code);
    return obs;
}

QJsonObject build_twin_observation(
    const ines::ai::TwinSurveillanceReport& rep,
    const std::string& exam_id,
    const std::string& patient_id,
    const QString& effective_dt) {

    QJsonObject obs;
    obs["resourceType"] = QStringLiteral("Observation");
    obs["id"] = QStringLiteral("obs-digital-twin-") + qs(exam_id);
    obs["status"] = QStringLiteral("final");
    obs["category"] = QJsonArray{
        codeable_concept(
            QStringLiteral("http://terminology.hl7.org/CodeSystem/observation-category"),
            QStringLiteral("imaging"),
            QStringLiteral("Imaging"))
    };
    obs["code"] = codeable_concept(
        QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/digital-twin"),
        QStringLiteral("TAC-HU-SURVEILLANCE"),
        QStringLiteral("Jumeau Numérique — Surveillance Courbe Temps-Atténuation HU(t)"));
    obs["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    if (!effective_dt.isEmpty()) {
        obs["effectiveDateTime"] = effective_dt;
    }

    const QString diag_str = twin_diagnosis_label(rep.diagnosis);
    obs["valueString"] = QStringLiteral("%1 [%2] (confiance %3 %)")
                             .arg(diag_str)
                             .arg(qs(rep.severity))
                             .arg(qs(fmt_double(rep.confidence * 100.0, 0)));

    auto make_comp = [](const QString& code, const QString& display, double val, const QString& unit, const QString& ucum) {
        QJsonObject c;
        c["code"] = codeable_concept(QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/digital-twin"), code, display);
        c["valueQuantity"] = quantity_obj(val, unit, ucum);
        return c;
    };

    QJsonArray components;
    components.append(make_comp(QStringLiteral("peak-ratio"), QStringLiteral("Ratio Pic ΔHU observé/attendu"), rep.peak_ratio, QStringLiteral("1"), QStringLiteral("1")));
    components.append(make_comp(QStringLiteral("auc-ratio"), QStringLiteral("Ratio AUC observée/attendue"), rep.auc_ratio, QStringLiteral("1"), QStringLiteral("1")));
    components.append(make_comp(QStringLiteral("bat-delay-s"), QStringLiteral("Délai d'arrivée du bolus (ΔBAT)"), rep.bat_delay_s, QStringLiteral("s"), QStringLiteral("s")));
    components.append(make_comp(QStringLiteral("fwhm-ratio"), QStringLiteral("Ratio largeur à mi-hauteur (FWHM)"), rep.fwhm_ratio, QStringLiteral("1"), QStringLiteral("1")));
    components.append(make_comp(QStringLiteral("rmse-hu"), QStringLiteral("Erreur quadratique moyenne (RMSE)"), rep.rmse_hu, QStringLiteral("HU"), QStringLiteral("[arb'U]")));
    components.append(make_comp(QStringLiteral("observed-delta-hu-peak"), QStringLiteral("Pic ΔHU observé"), rep.observed_delta_hu_peak, QStringLiteral("HU"), QStringLiteral("[arb'U]")));
    components.append(make_comp(QStringLiteral("expected-delta-hu-peak"), QStringLiteral("Pic ΔHU attendu"), rep.expected.expected_delta_hu_peak, QStringLiteral("HU"), QStringLiteral("[arb'U]")));
    obs["component"] = components;

    if (!rep.recommended_actions.empty()) {
        QJsonArray notes;
        for (const auto& act : rep.recommended_actions) {
            QJsonObject note;
            note["text"] = qs(act);
            notes.append(note);
        }
        obs["note"] = notes;
    }

    return obs;
}

QJsonObject build_condition(
    const std::string& cond_id,
    const QString& icd10_code,
    const QString& display,
    const std::string& patient_id) {

    QJsonObject c;
    c["resourceType"] = QStringLiteral("Condition");
    c["id"] = qs(cond_id);
    c["clinicalStatus"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/condition-clinical"),
        QStringLiteral("active"),
        QStringLiteral("Active"));
    c["verificationStatus"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/condition-ver-status"),
        QStringLiteral("confirmed"),
        QStringLiteral("Confirmed"));
    c["code"] = codeable_concept(QStringLiteral("http://hl7.org/fhir/sid/icd-10"), icd10_code, display);
    c["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    return c;
}

QJsonObject build_medication_statement(
    const std::string& stmt_id,
    const QString& atc_code,
    const QString& display,
    const std::string& patient_id) {

    QJsonObject ms;
    ms["resourceType"] = QStringLiteral("MedicationStatement");
    ms["id"] = qs(stmt_id);
    ms["status"] = QStringLiteral("active");
    ms["medicationCodeableConcept"] = codeable_concept(QStringLiteral("http://www.whocc.no/atc"), atc_code, display);
    ms["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    return ms;
}

QJsonObject build_medication_resource(
    const ines::domain::ProduitContraste& prod,
    const std::string& med_id) {

    QJsonObject med;
    med["resourceType"] = QStringLiteral("Medication");
    med["id"] = qs(med_id);

    QJsonArray codings;
    codings.append(coding_obj(
        QStringLiteral("http://www.whocc.no/atc"),
        QStringLiteral("V08AB"),
        QStringLiteral("Water-soluble, nephrotropic, low osmolar X-ray contrast media")));
    if (qs(prod.molecule).contains(QStringLiteral("iodixanol"), Qt::CaseInsensitive)) {
        codings.append(coding_obj(
            QStringLiteral("http://www.whocc.no/atc"),
            QStringLiteral("V08AB09"),
            QStringLiteral("Iodixanol")));
    }
    if (!prod.code_pct.empty()) {
        codings.append(coding_obj(
            QStringLiteral("https://pct.tn/fhir/CodeSystem/medicaments"),
            qs(prod.code_pct),
            qs(prod.nom)));
    }
    QJsonObject code_cc;
    code_cc["coding"] = codings;
    code_cc["text"] = non_empty_or(prod.nom, qs(prod.molecule));
    med["code"] = code_cc;

    QJsonObject ing;
    ing["itemCodeableConcept"] = codeable_concept(
        QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/contrast-molecule"),
        qs(prod.epitope_group),
        non_empty_or(prod.molecule, qs(prod.nom)));
    ing["isActive"] = true;
    QJsonObject strength;
    strength["numerator"] = quantity_obj(prod.concentration_mg_i_ml, QStringLiteral("mg I/mL"), QStringLiteral("mg/mL"));
    strength["denominator"] = quantity_obj(1.0, QStringLiteral("mL"), QStringLiteral("mL"));
    ing["strength"] = strength;
    med["ingredient"] = QJsonArray{ing};

    if (!prod.lot.numero_lot.empty() || !prod.lot.date_peremption_iso.empty()) {
        QJsonObject batch;
        if (!prod.lot.numero_lot.empty()) {
            batch["lotNumber"] = qs(prod.lot.numero_lot);
        }
        if (!prod.lot.date_peremption_iso.empty()) {
            batch["expirationDate"] = qs(prod.lot.date_peremption_iso);
        }
        med["batch"] = batch;
    }

    QJsonObject ext;
    ext["url"] = QStringLiteral("https://ines-cdss.tn/fhir/StructureDefinition/contrast-osmolality");
    ext["valueQuantity"] = quantity_obj(prod.osmolalite_mosm_kg, QStringLiteral("mOsm/kg"), QStringLiteral("mosm/kg"));
    med["extension"] = QJsonArray{ext};

    return med;
}

QJsonObject build_service_request(
    const ines::domain::Examen& examen,
    const std::string& exam_id,
    const std::string& patient_id) {

    QJsonObject sr;
    sr["resourceType"] = QStringLiteral("ServiceRequest");
    sr["id"] = QStringLiteral("srvreq-") + qs(exam_id);
    sr["status"] = service_request_status(examen.statut);
    sr["intent"] = QStringLiteral("order");
    sr["priority"] = examen.urgence_vitale ? QStringLiteral("stat") : QStringLiteral("routine");

    const QString title = !examen.protocole.nom.empty()
                              ? qs(examen.protocole.nom)
                              : exam_type_display(examen.type);
    sr["code"] = codeable_concept(
        QStringLiteral("http://loinc.org"),
        exam_type_loinc_code(examen.type),
        exam_type_display(examen.type),
        title);
    sr["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);

    if (!examen.date_prevue_iso.empty()) {
        sr["authoredOn"] = qs(examen.date_prevue_iso);
    }
    if (!examen.medecin_prescripteur_nom.empty() || !examen.medecin_prescripteur_id.empty()) {
        QJsonObject req;
        if (!examen.medecin_prescripteur_nom.empty()) {
            req["display"] = qs(examen.medecin_prescripteur_nom);
        }
        if (!examen.medecin_prescripteur_id.empty()) {
            QJsonObject ident;
            ident["value"] = qs(examen.medecin_prescripteur_id);
            req["identifier"] = ident;
        }
        sr["requester"] = req;
    }

    if (!examen.protocole.source_reference.empty()) {
        QJsonObject note;
        note["text"] = QStringLiteral("Référence protocole: ") + qs(examen.protocole.source_reference);
        sr["note"] = QJsonArray{note};
    }

    return sr;
}

QJsonObject build_medication_request(
    const ines::domain::Examen& examen,
    const std::string& exam_id,
    const std::string& patient_id,
    const std::string& med_id,
    bool has_med) {

    QJsonObject mr;
    mr["resourceType"] = QStringLiteral("MedicationRequest");
    mr["id"] = QStringLiteral("medreq-") + qs(exam_id);
    mr["status"] = med_request_status(examen.statut);
    mr["intent"] = QStringLiteral("order");
    mr["priority"] = examen.urgence_vitale ? QStringLiteral("stat") : QStringLiteral("routine");

    if (has_med) {
        mr["medicationReference"] = ref_obj(QStringLiteral("Medication"), med_id);
    } else {
        mr["medicationCodeableConcept"] = codeable_concept(
            QStringLiteral("http://www.whocc.no/atc"),
            QStringLiteral("V08AB"),
            QStringLiteral("Produit de contraste iodé"));
    }

    mr["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    mr["basedOn"] = QJsonArray{ref_obj(QStringLiteral("ServiceRequest"), "srvreq-" + exam_id)};

    if (!examen.date_prevue_iso.empty()) {
        mr["authoredOn"] = qs(examen.date_prevue_iso);
    }
    if (!examen.medecin_prescripteur_nom.empty()) {
        QJsonObject req;
        req["display"] = qs(examen.medecin_prescripteur_nom);
        mr["requester"] = req;
    }

    const auto& proto = examen.protocole;
    QJsonObject dosage;
    dosage["text"] = QStringLiteral("Volume planifié %1 mL à %2 mL/s, relais sérum physiologique %3 mL, cathéter %4 G")
                         .arg(qs(fmt_double(proto.volume_ml, 1)))
                         .arg(qs(fmt_double(proto.debit_ml_s, 1)))
                         .arg(qs(fmt_double(proto.relais_saline_ml, 0)))
                         .arg(proto.calibre_g);
    dosage["route"] = codeable_concept(
        QStringLiteral("http://snomed.info/sct"),
        route_snomed_code(proto.voie),
        route_display(proto.voie));

    QJsonObject dose_and_rate;
    dose_and_rate["doseQuantity"] = quantity_obj(proto.volume_ml, QStringLiteral("mL"), QStringLiteral("mL"));
    dose_and_rate["rateQuantity"] = quantity_obj(proto.debit_ml_s, QStringLiteral("mL/s"), QStringLiteral("mL/s"));
    dosage["doseAndRate"] = QJsonArray{dose_and_rate};
    mr["dosageInstruction"] = QJsonArray{dosage};

    return mr;
}

QString detected_issue_severity(ines::domain::NiveauAlerte n) {
    switch (n) {
        case ines::domain::NiveauAlerte::BLOQUANTE: return QStringLiteral("high");
        case ines::domain::NiveauAlerte::AVERTISSEMENT: return QStringLiteral("moderate");
        case ines::domain::NiveauAlerte::INFORMATION: return QStringLiteral("low");
    }
    return QStringLiteral("low");
}

QJsonObject build_detected_issue(
    const ines::domain::EvaluationRegle& ev,
    std::size_t index,
    const std::string& exam_id,
    const std::string& patient_id) {

    const std::string issue_id = sanitize_id(
        ev.id.empty() ? ("issue-" + exam_id + "-" + std::to_string(index)) : ev.id,
        "issue-" + std::to_string(index));

    QJsonObject di;
    di["resourceType"] = QStringLiteral("DetectedIssue");
    di["id"] = qs(issue_id);
    di["status"] = ev.acquittee ? QStringLiteral("mitigated") : QStringLiteral("final");
    di["code"] = codeable_concept(
        QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/cirtaci-rules"),
        non_empty_or(ev.regle_code, QStringLiteral("RULE")),
        non_empty_or(ev.domaine, QStringLiteral("Aide à la décision")),
        qs(ev.source));
    di["severity"] = detected_issue_severity(ev.niveau);
    di["patient"] = ref_obj(QStringLiteral("Patient"), patient_id);
    di["detail"] = qs(ev.message_fr);

    if (ev.acquittee || !ev.motif_acquittement.empty()) {
        QJsonObject mit;
        QString action_txt = ev.derogation
                                 ? QStringLiteral("Dérogation clinicien")
                                 : QStringLiteral("Acquittement clinicien");
        if (!ev.motif_acquittement.empty()) {
            action_txt += QStringLiteral(" : ") + qs(ev.motif_acquittement);
        }
        mit["action"] = codeable_concept(
            QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/mitigation"),
            ev.derogation ? QStringLiteral("OVERRIDE") : QStringLiteral("ACKNOWLEDGE"),
            action_txt);
        if (!ev.date_acquittement_iso.empty()) {
            mit["date"] = qs(ev.date_acquittement_iso);
        }
        if (!ev.acteur_acquittement_id.empty()) {
            QJsonObject author;
            author["display"] = qs(ev.acteur_acquittement_id);
            mit["author"] = author;
        }
        di["mitigation"] = QJsonArray{mit};
    }

    return di;
}

QJsonObject build_medication_administration(
    const ines::domain::Examen& examen,
    const ines::domain::Injection& inj,
    const std::string& exam_id,
    const std::string& patient_id,
    const std::string& med_id,
    bool has_med,
    const std::string& medadmin_id) {

    QJsonObject ma;
    ma["resourceType"] = QStringLiteral("MedicationAdministration");
    ma["id"] = qs(medadmin_id);
    ma["status"] = QStringLiteral("completed");

    if (has_med) {
        ma["medicationReference"] = ref_obj(QStringLiteral("Medication"), med_id);
    } else {
        ma["medicationCodeableConcept"] = codeable_concept(
            QStringLiteral("http://www.whocc.no/atc"),
            QStringLiteral("V08AB"),
            non_empty_or(inj.produit_id, QStringLiteral("Produit de contraste iodé")));
    }

    ma["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    ma["request"] = ref_obj(QStringLiteral("MedicationRequest"), "medreq-" + exam_id);
    if (!inj.heure_debut_iso.empty()) {
        ma["effectiveDateTime"] = qs(inj.heure_debut_iso);
    }

    QJsonObject dosage;
    dosage["route"] = codeable_concept(
        QStringLiteral("http://snomed.info/sct"),
        route_snomed_code(examen.protocole.voie),
        route_display(examen.protocole.voie));
    dosage["dose"] = quantity_obj(inj.volume_reel_ml, QStringLiteral("mL"), QStringLiteral("mL"));
    dosage["rateQuantity"] = quantity_obj(inj.debit_reel_ml_s, QStringLiteral("mL/s"), QStringLiteral("mL/s"));
    dosage["text"] = QStringLiteral("Lot: %1 | Cathéter: %2 G | Relais NaCl: %3 mL | Hydratation: %4 mL/kg | Surveillance 30 min: %5")
                         .arg(non_empty_or(inj.numero_lot, QStringLiteral("N/R")))
                         .arg(inj.calibre_reel_g)
                         .arg(qs(fmt_double(inj.relais_saline_reel_ml, 0)))
                         .arg(qs(fmt_double(inj.hydratation_ml_kg, 1)))
                         .arg(inj.surveillance_30min_effectuee ? QStringLiteral("OUI") : QStringLiteral("NON"));
    ma["dosage"] = dosage;

    if (!inj.numero_lot.empty()) {
        QJsonObject note;
        note["text"] = QStringLiteral("Numéro de lot administré: ") + qs(inj.numero_lot);
        ma["note"] = QJsonArray{note};
    }

    return ma;
}

QJsonObject build_adverse_event(
    const ines::domain::Injection& inj,
    const std::string& exam_id,
    const std::string& patient_id,
    const std::string& med_id,
    bool has_med,
    const std::string& medadmin_id) {

    const bool twin_extrav = inj.twin_report.has_value() &&
                             inj.twin_report->diagnosis == ines::ai::InjectionDiagnosis::EXTRAVASATION_SUSPECTED;

    QJsonObject ae;
    ae["resourceType"] = QStringLiteral("AdverseEvent");
    ae["id"] = QStringLiteral("adverse-") + qs(exam_id);
    ae["actuality"] = QStringLiteral("actual");
    ae["category"] = QJsonArray{
        codeable_concept(
            QStringLiteral("http://terminology.hl7.org/CodeSystem/adverse-event-category"),
            QStringLiteral("medication-mishap"),
            QStringLiteral("Medication Mishap"))
    };

    QStringList parts;
    if (inj.incident_survenu) {
        if (inj.grade_ring_messmer_incident > 0) {
            parts << QStringLiteral("Réaction post-PCI Grade Ring & Messmer %1/4").arg(inj.grade_ring_messmer_incident);
        }
        if (!inj.incidents_description.empty()) {
            parts << qs(inj.incidents_description);
        }
    }
    if (twin_extrav) {
        parts << QStringLiteral("Alerte Jumeau Numérique HU(t): suspicion d'extravasation (pic %1 %, AUC %2 %)")
                     .arg(qs(fmt_double(inj.twin_report->peak_ratio * 100.0, 0)))
                     .arg(qs(fmt_double(inj.twin_report->auc_ratio * 100.0, 0)));
    }
    const QString event_text = parts.isEmpty()
                                   ? QStringLiteral("Incident post-injection de produit de contraste iodé")
                                   : parts.join(QStringLiteral(" — "));
    ae["event"] = codeable_concept(
        QStringLiteral("https://ines-cdss.tn/fhir/CodeSystem/cnpv-event"),
        twin_extrav ? QStringLiteral("EXTRAVASATION_SUSPECTED") : QStringLiteral("ICM_ADR"),
        event_text);
    ae["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
    if (!inj.heure_debut_iso.empty()) {
        ae["date"] = qs(inj.heure_debut_iso);
    }

    QString sev = QStringLiteral("mild");
    if (inj.grade_ring_messmer_incident >= 3 || twin_extrav) {
        sev = QStringLiteral("severe");
    } else if (inj.grade_ring_messmer_incident == 2) {
        sev = QStringLiteral("moderate");
    }
    ae["severity"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/adverse-event-severity"),
        sev,
        sev);

    QJsonObject suspect;
    suspect["instance"] = has_med
                              ? ref_obj(QStringLiteral("Medication"), med_id)
                              : ref_obj(QStringLiteral("MedicationAdministration"), medadmin_id);
    ae["suspectEntity"] = QJsonArray{suspect};

    return ae;
}

QJsonObject build_audit_event_from_log(
    const ines::domain::AuditLog& log,
    std::size_t idx,
    const std::string& exam_id) {

    const std::string aid = sanitize_id(
        log.id.empty() ? ("audit-" + exam_id + "-" + std::to_string(idx)) : log.id,
        "audit-" + std::to_string(idx));

    QJsonObject ae;
    ae["resourceType"] = QStringLiteral("AuditEvent");
    ae["id"] = qs(aid);
    ae["type"] = coding_obj(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/audit-event-type"),
        QStringLiteral("rest"),
        QStringLiteral("RESTful Operation"));
    ae["action"] = QStringLiteral("E");
    ae["recorded"] = non_empty_or(log.horodatage_iso, current_utc_iso());
    ae["outcome"] = QStringLiteral("0");
    ae["outcomeDesc"] = qs(log.action + (log.details.empty() ? "" : (": " + log.details)));

    QJsonObject agent;
    if (!log.utilisateur_nom.empty()) {
        agent["name"] = qs(log.utilisateur_nom);
    }
    if (!log.utilisateur_id.empty()) {
        QJsonObject who;
        QJsonObject ident;
        ident["value"] = qs(log.utilisateur_id);
        who["identifier"] = ident;
        agent["who"] = who;
    }
    agent["requestor"] = true;
    ae["agent"] = QJsonArray{agent};

    QJsonObject source;
    source["observer"] = QJsonObject{{"display", QStringLiteral("Project Ines ICM CDSS")}};
    ae["source"] = source;

    QJsonObject entity;
    if (!log.id_objet.empty()) {
        entity["name"] = qs(log.type_objet + "/" + log.id_objet);
    }
    if (!log.entry_hash.empty()) {
        QJsonObject det;
        det["type"] = QStringLiteral("sha256-entry-hash");
        det["valueString"] = qs(log.entry_hash);
        entity["detail"] = QJsonArray{det};
    }
    ae["entity"] = QJsonArray{entity};
    return ae;
}

QJsonObject build_validation_audit_event(
    const ines::domain::Examen& examen,
    const std::string& exam_id,
    const std::string& patient_id,
    const std::string& sha256_digest,
    const QString& timestamp) {

    QJsonObject ae;
    ae["resourceType"] = QStringLiteral("AuditEvent");
    ae["id"] = QStringLiteral("audit-validation-") + qs(exam_id);
    ae["type"] = coding_obj(
        QStringLiteral("http://dicom.nema.org/resources/ontology/DCM"),
        QStringLiteral("110114"),
        QStringLiteral("User Authentication / Clinical Validation"));
    ae["action"] = QStringLiteral("E");
    ae["recorded"] = non_empty_or(examen.date_signature_iso, timestamp);
    ae["outcome"] = QStringLiteral("0");
    ae["outcomeDesc"] = QStringLiteral("Validation clinicien et scellement SHA-256 (Loi 2000-83 / ANCE-TunTrust)");

    QJsonObject agent;
    agent["name"] = non_empty_or(examen.medecin_prescripteur_nom, QStringLiteral("Médecin prescripteur"));
    if (!examen.medecin_prescripteur_id.empty()) {
        QJsonObject who;
        who["identifier"] = QJsonObject{{"value", qs(examen.medecin_prescripteur_id)}};
        agent["who"] = who;
    }
    agent["requestor"] = true;
    ae["agent"] = QJsonArray{agent};

    QJsonObject source;
    source["observer"] = QJsonObject{{"display", QStringLiteral("Project Ines — Traceability & Loi 2000-83 Module")}};
    ae["source"] = source;

    QJsonObject entity;
    entity["what"] = ref_obj(QStringLiteral("Patient"), patient_id);
    QJsonObject det;
    det["type"] = QStringLiteral("sha256-signature");
    det["valueString"] = qs(sha256_digest);
    entity["detail"] = QJsonArray{det};
    ae["entity"] = QJsonArray{entity};

    return ae;
}

QJsonObject build_provenance(
    const ines::domain::Examen& examen,
    const std::string& exam_id,
    const QJsonArray& target_refs,
    const std::string& sha256_digest,
    const QString& timestamp) {

    const QString recorded_dt = non_empty_or(examen.date_signature_iso, timestamp);

    QJsonObject prov;
    prov["resourceType"] = QStringLiteral("Provenance");
    prov["id"] = QStringLiteral("provenance-") + qs(exam_id);
    prov["target"] = target_refs;
    prov["recorded"] = recorded_dt;
    prov["policy"] = QJsonArray{
        QStringLiteral("urn:tunisia:loi-2000-83"),
        QStringLiteral("urn:tunisia:ance-tuntrust"),
        QStringLiteral("urn:tunisia:loi-2004-63")
    };

    QJsonObject who_obj;
    who_obj["display"] = non_empty_or(examen.medecin_prescripteur_nom, QStringLiteral("Médecin validateur"));
    if (!examen.medecin_prescripteur_id.empty()) {
        who_obj["identifier"] = QJsonObject{{"value", qs(examen.medecin_prescripteur_id)}};
    }

    QJsonObject agent;
    agent["type"] = codeable_concept(
        QStringLiteral("http://terminology.hl7.org/CodeSystem/provenance-participant-type"),
        QStringLiteral("verifier"),
        QStringLiteral("Verifier"));
    agent["who"] = who_obj;
    prov["agent"] = QJsonArray{agent};

    QJsonObject sig;
    sig["type"] = QJsonArray{
        coding_obj(
            QStringLiteral("urn:iso-astm:E1762-95:2013"),
            QStringLiteral("1.2.840.10065.1.12.1.1"),
            QStringLiteral("Author's Signature"))
    };
    sig["when"] = recorded_dt;
    sig["who"] = who_obj;
    sig["sigFormat"] = QStringLiteral("application/sha256+hex");
    sig["data"] = QString::fromLatin1(QByteArray::fromStdString(sha256_digest).toBase64());
    prov["signature"] = QJsonArray{sig};

    return prov;
}

QString cds_indicator_for(const ines::domain::EvaluationRegle& ev) {
    if (ev.cds_indicator == "critical" || ev.cds_indicator == "warning" || ev.cds_indicator == "info") {
        return qs(ev.cds_indicator);
    }
    switch (ev.niveau) {
        case ines::domain::NiveauAlerte::BLOQUANTE: return QStringLiteral("critical");
        case ines::domain::NiveauAlerte::AVERTISSEMENT: return QStringLiteral("warning");
        case ines::domain::NiveauAlerte::INFORMATION: return QStringLiteral("info");
    }
    return QStringLiteral("info");
}

QString cds_source_label(const ines::domain::EvaluationRegle& ev) {
    if (!ev.source.empty()) {
        return qs(ev.source);
    }
    if (ev.regle_code.rfind("R-TUN", 0) == 0) {
        return QStringLiteral("Loi 2004-63");
    }
    if (ev.regle_code.rfind("R-PRO", 0) == 0) {
        return QStringLiteral("Dr DKHIL");
    }
    return QStringLiteral("SFR-CIRTACI");
}

} // namespace

std::string compute_sha256_hex(const std::string& payload) {
    const QByteArray bytes = QByteArray::fromRawData(payload.data(), static_cast<qsizetype>(payload.size()));
    const QByteArray digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    return digest.toStdString();
}

std::string export_fhir_r4_bundle_json(
    const ines::domain::Examen& examen,
    const std::vector<ines::domain::AuditLog>& audit_logs) {

    const QString now_iso = current_utc_iso();
    const std::string exam_id = sanitize_id(examen.id, "examen-001");
    const std::string patient_id = sanitize_id(
        !examen.patient.id.empty() ? examen.patient.id : examen.patient.identifiant_patient,
        "patient-" + exam_id);
    const std::string med_id = examen.produit.has_value()
                                   ? sanitize_id(examen.produit->id, "med-" + exam_id)
                                   : std::string{};
    const bool has_med = examen.produit.has_value();

    QJsonArray entries;
    QJsonArray provenance_targets;

    // 1. Patient
    add_bundle_entry(entries, build_patient_resource(examen.patient, patient_id));

    // 2. Consent (Loi 2004-63)
    add_bundle_entry(entries, build_consent_resource(examen, exam_id, patient_id, now_iso));

    // 3. AllergyIntolerance
    const auto& dossier = examen.patient.dossier;
    if (dossier.allergie.hypersensibilite_iode_documentee) {
        add_bundle_entry(entries, build_allergy_resource(dossier.allergie, patient_id));
    }

    // 4. Observations (LOINC 2160-0, 98979-8 / 50384-7, 29463-7, 8302-2, Digital Twin)
    const QString renal_dt = non_empty_or(dossier.bilan_renal.date_dosage_iso, now_iso);
    if (dossier.bilan_renal.creatinine_umol_l.has_value()) {
        add_bundle_entry(
            entries,
            make_numeric_observation(
                "obs-creatinine-" + exam_id,
                QStringLiteral("2160-0"),
                QStringLiteral("Creatinine [Moles/volume] in Serum or Plasma"),
                QStringLiteral("laboratory"),
                QStringLiteral("Laboratory"),
                *dossier.bilan_renal.creatinine_umol_l,
                QStringLiteral("umol/L"),
                QStringLiteral("umol/L"),
                patient_id,
                renal_dt));
    }

    if (dossier.bilan_renal.edfg_relatif.has_value()) {
        const bool is_ped = (dossier.bilan_renal.formule == ines::domain::FormuleEDFG::SCHWARTZ_2009_PEDIATRIQUE);
        add_bundle_entry(
            entries,
            make_numeric_observation(
                "obs-egfr-" + exam_id,
                is_ped ? QStringLiteral("50384-7") : QStringLiteral("98979-8"),
                is_ped
                    ? QStringLiteral("Glomerular filtration rate/1.73 sq M.predicted [Volume Rate/Area] in Serum, Plasma or Blood by Creatinine-based formula (Schwartz)")
                    : QStringLiteral("Glomerular filtration rate/1.73 sq M.predicted [Volume Rate/Area] in Serum, Plasma or Blood by Creatinine-based formula (CKD-EPI 2021)"),
                QStringLiteral("laboratory"),
                QStringLiteral("Laboratory"),
                *dossier.bilan_renal.edfg_relatif,
                QStringLiteral("mL/min/1.73 m2"),
                QStringLiteral("mL/min/{1.73_m2}"),
                patient_id,
                renal_dt));
    }

    if (examen.patient.poids_kg > 0.0) {
        add_bundle_entry(
            entries,
            make_numeric_observation(
                "obs-weight-" + exam_id,
                QStringLiteral("29463-7"),
                QStringLiteral("Body weight"),
                QStringLiteral("vital-signs"),
                QStringLiteral("Vital Signs"),
                examen.patient.poids_kg,
                QStringLiteral("kg"),
                QStringLiteral("kg"),
                patient_id,
                now_iso));
    }

    if (examen.patient.taille_cm.has_value() && *examen.patient.taille_cm > 0.0) {
        add_bundle_entry(
            entries,
            make_numeric_observation(
                "obs-height-" + exam_id,
                QStringLiteral("8302-2"),
                QStringLiteral("Body height"),
                QStringLiteral("vital-signs"),
                QStringLiteral("Vital Signs"),
                *examen.patient.taille_cm,
                QStringLiteral("cm"),
                QStringLiteral("cm"),
                patient_id,
                now_iso));
    }

    // 5. Conditions
    struct CondSpec {
        bool active;
        const char* slug;
        const char* icd10;
        const char* display;
    };
    const std::vector<CondSpec> cond_specs = {
        {dossier.hypertension, "hta", "I10", "Hypertension artérielle essentielle"},
        {dossier.diabete, "diabete", "E11", "Diabète sucré"},
        {dossier.myelome, "myelome", "C90.0", "Myélome multiple"},
        {dossier.pathologie_renale_connue, "mrc", "N18", "Maladie rénale chronique / pathologie rénale connue"},
        {dossier.insuffisance_renale_aigue, "ira", "N17", "Insuffisance rénale aiguë"},
        {dossier.hypovolemie_ou_deshydratation, "hypovolemie", "E86", "Hypovolémie ou déshydratation"},
        {dossier.insuffisance_cardiaque, "ic", "I50", "Insuffisance cardiaque"},
        {dossier.risque_surcharge_hydrosodee, "surcharge", "E87.7", "Risque de surcharge hydrosodée"},
        {dossier.insuffisance_hepatique, "ih", "K72", "Insuffisance hépatique"},
    };
    for (const auto& cs : cond_specs) {
        if (cs.active) {
            add_bundle_entry(
                entries,
                build_condition(
                    std::string("cond-") + cs.slug + "-" + exam_id,
                    QString::fromLatin1(cs.icd10),
                    QString::fromUtf8(cs.display),
                    patient_id));
        }
    }
    if (dossier.dialyse != ines::domain::DialyseType::NONE) {
        QString dial_txt = QStringLiteral("Dépendance à la dialyse rénale");
        if (dossier.dialyse == ines::domain::DialyseType::HEMODIALYSIS) {
            dial_txt = QStringLiteral("Hémodialyse chronique");
        } else if (dossier.dialyse == ines::domain::DialyseType::PERITONEAL_WITH_DIURESIS) {
            dial_txt = QStringLiteral("Dialyse péritonéale avec diurèse résiduelle");
        } else if (dossier.dialyse == ines::domain::DialyseType::PERITONEAL_WITHOUT_DIURESIS) {
            dial_txt = QStringLiteral("Dialyse péritonéale sans diurèse résiduelle");
        }
        add_bundle_entry(
            entries,
            build_condition("cond-dialyse-" + exam_id, QStringLiteral("Z99.2"), dial_txt, patient_id));
    }

    // 6. MedicationStatements
    struct MedSpec {
        bool active;
        const char* slug;
        const char* atc;
        const char* display;
    };
    const std::vector<MedSpec> med_specs = {
        {dossier.metformine, "metformine", "A10BA02", "Metformine"},
        {dossier.ains, "ains", "M01A", "Anti-inflammatoires non stéroïdiens (AINS)"},
        {dossier.iec_ara2, "iec-ara2", "C09", "Inhibiteurs de l'enzyme de conversion / ARA-II"},
        {dossier.diuretiques, "diuretiques", "C03", "Diurétiques"},
    };
    for (const auto& ms : med_specs) {
        if (ms.active) {
            add_bundle_entry(
                entries,
                build_medication_statement(
                    std::string("medstmt-") + ms.slug + "-" + exam_id,
                    QString::fromLatin1(ms.atc),
                    QString::fromUtf8(ms.display),
                    patient_id));
        }
    }

    // 7. Medication
    if (has_med) {
        add_bundle_entry(entries, build_medication_resource(*examen.produit, med_id));
    }

    // 8. ServiceRequest & MedicationRequest
    add_bundle_entry(entries, build_service_request(examen, exam_id, patient_id));
    provenance_targets.append(ref_obj(QStringLiteral("ServiceRequest"), "srvreq-" + exam_id));

    add_bundle_entry(entries, build_medication_request(examen, exam_id, patient_id, med_id, has_med));
    provenance_targets.append(ref_obj(QStringLiteral("MedicationRequest"), "medreq-" + exam_id));

    // 9. DetectedIssue per EvaluationRegle
    for (std::size_t i = 0; i < examen.evaluations.size(); ++i) {
        const auto di = build_detected_issue(examen.evaluations[i], i, exam_id, patient_id);
        const std::string di_id = di.value(QStringLiteral("id")).toString().toStdString();
        add_bundle_entry(entries, di);
        provenance_targets.append(ref_obj(QStringLiteral("DetectedIssue"), di_id));
    }

    // 10. MedicationAdministration, Digital Twin Observation & AdverseEvent
    if (examen.injection.has_value()) {
        const auto& inj = *examen.injection;
        const std::string medadmin_id = sanitize_id(
            inj.id.empty() ? ("medadmin-" + exam_id) : inj.id,
            "medadmin-" + exam_id);

        add_bundle_entry(
            entries,
            build_medication_administration(examen, inj, exam_id, patient_id, med_id, has_med, medadmin_id));
        provenance_targets.append(ref_obj(QStringLiteral("MedicationAdministration"), medadmin_id));

        if (inj.twin_report.has_value()) {
            const QString twin_dt = non_empty_or(inj.heure_debut_iso, now_iso);
            add_bundle_entry(entries, build_twin_observation(*inj.twin_report, exam_id, patient_id, twin_dt));
        }

        const bool twin_extrav = inj.twin_report.has_value() &&
                                 inj.twin_report->diagnosis == ines::ai::InjectionDiagnosis::EXTRAVASATION_SUSPECTED;
        if (inj.incident_survenu || twin_extrav) {
            add_bundle_entry(
                entries,
                build_adverse_event(inj, exam_id, patient_id, med_id, has_med, medadmin_id));
            provenance_targets.append(ref_obj(QStringLiteral("AdverseEvent"), "adverse-" + exam_id));
        }
    }

    // 10b. Renal pivot: creatinine history, post-contrast follow-up, prevention plan (CarePlan)
    for (std::size_t i = 0; i < dossier.historique_creatinine.size(); ++i) {
        const auto& m = dossier.historique_creatinine[i];
        add_bundle_entry(entries,
                         make_numeric_observation("obs-creat-hist-" + std::to_string(i) + "-" + exam_id,
                                                  QStringLiteral("2160-0"),
                                                  QStringLiteral("Creatinine [Moles/volume] in Serum or Plasma"),
                                                  QStringLiteral("laboratory"), QStringLiteral("Laboratory"),
                                                  m.creatinine_umol_l, QStringLiteral("umol/L"),
                                                  QStringLiteral("umol/L"), patient_id, qs(m.date_heure_iso)));
    }
    if (examen.suivi.creatinine_controle_umol_l.has_value()) {
        QJsonObject obs = make_numeric_observation(
            "obs-creat-suivi-" + exam_id, QStringLiteral("2160-0"),
            QStringLiteral("Creatinine [Moles/volume] in Serum or Plasma"), QStringLiteral("laboratory"),
            QStringLiteral("Laboratory"), *examen.suivi.creatinine_controle_umol_l, QStringLiteral("umol/L"),
            QStringLiteral("umol/L"), patient_id, non_empty_or(examen.suivi.date_controle_iso, now_iso));
        obs["note"] = QJsonArray{QJsonObject{{"text", QStringLiteral("Contrôle post-contraste à %1 h")
                                                         .arg(examen.suivi.heures_apres_injection, 0, 'f', 0)}}};
        add_bundle_entry(entries, obs);
    }
    const bool ca_aki = std::any_of(examen.evaluations.begin(), examen.evaluations.end(),
                                    [](const auto& ev) { return ev.regle_code == "R-REN-15"; });
    if (ca_aki) {
        add_bundle_entry(entries,
                         build_condition("cond-ca-aki-" + exam_id, QStringLiteral("N17.9"),
                                         QStringLiteral("IRA associée au produit de contraste (CA-AKI) — causalité non établie"),
                                         patient_id));
    }
    {
        const auto plan = ines::renal::plan_prevention(examen);
        QJsonArray activities;
        for (const auto& l : plan.lignes) {
            activities.append(QJsonObject{
                {"detail", QJsonObject{{"status", QStringLiteral("not-started")},
                                       {"description", qs(l.texte + " [" + l.source_key + "]")}}}});
        }
        if (!activities.isEmpty()) {
            QJsonObject cp;
            cp["resourceType"] = QStringLiteral("CarePlan");
            cp["id"] = qs("careplan-renal-" + exam_id);
            cp["status"] = QStringLiteral("draft");
            cp["intent"] = QStringLiteral("proposal");
            cp["title"] = QStringLiteral("Plan de prévention de l'IRA post-contraste");
            cp["description"] = QStringLiteral("Proposition d'aide à la décision ; validation par le clinicien requise.");
            cp["subject"] = ref_obj(QStringLiteral("Patient"), patient_id);
            cp["activity"] = activities;
            add_bundle_entry(entries, cp);
        }
    }

    // 11. AuditEvent & Provenance (Loi 2000-83 / ANCE-TunTrust readiness)
    std::string sig_digest = examen.signature_sha256;
    if (sig_digest.empty()) {
        const std::string canonical_seed =
            examen.id + "|" + examen.patient.identifiant_patient + "|" +
            examen.date_prevue_iso + "|" + examen.medecin_prescripteur_id;
        sig_digest = compute_sha256_hex(canonical_seed);
    }

    add_bundle_entry(
        entries,
        build_validation_audit_event(examen, exam_id, patient_id, sig_digest, now_iso));

    for (std::size_t i = 0; i < audit_logs.size(); ++i) {
        add_bundle_entry(entries, build_audit_event_from_log(audit_logs[i], i, exam_id));
    }

    add_bundle_entry(
        entries,
        build_provenance(examen, exam_id, provenance_targets, sig_digest, now_iso));

    QJsonObject bundle;
    bundle["resourceType"] = QStringLiteral("Bundle");
    bundle["id"] = QStringLiteral("bundle-") + qs(exam_id);
    bundle["type"] = QStringLiteral("collection");
    bundle["timestamp"] = now_iso;
    bundle["entry"] = entries;

    return QJsonDocument(bundle).toJson(QJsonDocument::Indented).toStdString();
}

std::string export_cds_hooks_response_json(
    const std::vector<ines::domain::EvaluationRegle>& evals) {

    QJsonArray cards;
    for (std::size_t i = 0; i < evals.size(); ++i) {
        const auto& ev = evals[i];

        QJsonObject card;
        card["uuid"] = non_empty_or(ev.id, QStringLiteral("card-%1").arg(i));
        card["indicator"] = cds_indicator_for(ev);

        QString summary = QStringLiteral("[%1] %2")
                              .arg(non_empty_or(ev.regle_code, QStringLiteral("REGLE")))
                              .arg(non_empty_or(ev.domaine, QStringLiteral("Contrôle clinique")));
        if (ev.acquittee) {
            summary += ev.derogation
                           ? QStringLiteral(" (Dérogation validée)")
                           : QStringLiteral(" (Acquittée)");
        }
        card["summary"] = summary;

        QString detail = qs(ev.message_fr);
        if (ev.acquittee && !ev.motif_acquittement.empty()) {
            detail += QStringLiteral("\nMotif d'acquittement: ") + qs(ev.motif_acquittement);
        }
        card["detail"] = detail;

        QJsonObject source;
        source["label"] = cds_source_label(ev);
        card["source"] = source;

        cards.append(card);
    }

    QJsonObject root;
    root["cards"] = cards;
    return QJsonDocument(root).toJson(QJsonDocument::Indented).toStdString();
}

std::string export_cnpv_adr_draft_text(const ines::domain::Examen& examen) {
    std::ostringstream oss;

    const auto& p = examen.patient;
    const auto& d = p.dossier;

    const std::string anon_id = !p.identifiant_patient.empty()
                                    ? p.identifiant_patient
                                    : (!p.id.empty() ? p.id : "NON_RENSEIGNE");

    oss << "====================================================================\n";
    oss << "FICHE DE NOTIFICATION D'EFFET INDÉSIRABLE (BROUILLON PRÉ-REMPLI)\n";
    oss << "Centre National Chalbi Belkahia de Pharmacovigilance (CNPV — Tunisie)\n";
    oss << "Cadre réglementaire : Loi n° 84-84 / Loi n° 2004-63 (Données anonymisées)\n";
    oss << "====================================================================\n\n";

    oss << "1. IDENTIFICATION DU PATIENT (ANONYMISÉE)\n";
    oss << "   - Identifiant anonymisé / IPP : " << anon_id << "\n";
    oss << "   - Âge                         : " << p.age_ans << " ans\n";
    oss << "   - Sexe                        : "
        << (p.sexe == ines::domain::Sexe::MASCULIN ? "Masculin" : "Féminin") << "\n";
    oss << "   - Poids                       : " << fmt_double(p.poids_kg, 1) << " kg\n";
    if (p.taille_cm.has_value()) {
        oss << "   - Taille                      : " << fmt_double(*p.taille_cm, 1) << " cm\n";
    }
    if (d.bilan_renal.edfg_relatif.has_value()) {
        oss << "   - DFGe                        : " << fmt_double(*d.bilan_renal.edfg_relatif, 1)
            << " mL/min/1,73 m² ("
            << (d.bilan_renal.formule == ines::domain::FormuleEDFG::SCHWARTZ_2009_PEDIATRIQUE
                    ? "Schwartz 2009"
                    : "CKD-EPI 2021")
            << ")\n";
    }
    if (d.allergie.hypersensibilite_iode_documentee) {
        oss << "   - Antécédent d'hypersensibilité PCI : OUI (Grade Ring & Messmer antérieur "
            << d.allergie.grade_ring_messmer << "/4";
        if (!d.allergie.culprit_molecule.empty()) {
            oss << ", molécule incriminée : " << d.allergie.culprit_molecule;
        }
        oss << ")\n";
    } else {
        oss << "   - Antécédent d'hypersensibilité PCI : Non documenté\n";
    }

    oss << "\n2. MÉDICAMENT / PRODUIT DE CONTRASTE SUSPECT\n";
    std::string lot_num = "NON_RENSEIGNE";
    std::string exp_iso = "NON_RENSEIGNEE";
    if (examen.produit.has_value()) {
        const auto& prod = *examen.produit;
        oss << "   - Spécialité                  : " << prod.nom << "\n";
        oss << "   - DCI / Molécule              : " << prod.molecule
            << " (Cluster : " << prod.epitope_group << ")\n";
        oss << "   - Concentration               : " << fmt_double(prod.concentration_mg_i_ml, 0) << " mg I/mL\n";
        oss << "   - Osmolalité                  : " << fmt_double(prod.osmolalite_mosm_kg, 0)
            << " mOsm/kg (" << prod.osmolalite_classe << ")\n";
        if (!prod.code_pct.empty()) {
            oss << "   - Code PCT                    : " << prod.code_pct << "\n";
        }
        if (!prod.lot.numero_lot.empty()) {
            lot_num = prod.lot.numero_lot;
        }
        if (!prod.lot.date_peremption_iso.empty()) {
            exp_iso = prod.lot.date_peremption_iso;
        }
    } else if (examen.injection.has_value() && !examen.injection->produit_id.empty()) {
        oss << "   - Identifiant produit         : " << examen.injection->produit_id << "\n";
    } else {
        oss << "   - Spécialité                  : Non renseignée\n";
    }

    if (examen.injection.has_value() && !examen.injection->numero_lot.empty()) {
        lot_num = examen.injection->numero_lot;
    }
    oss << "   - Numéro de lot (numero_lot)  : " << lot_num << "\n";
    oss << "   - Date de péremption          : " << exp_iso << "\n";

    oss << "\n3. MODALITÉS D'ADMINISTRATION ET DOSE\n";
    oss << "   - Examen                      : " << ines::domain::to_string(examen.type)
        << " (" << examen.protocole.nom << ")\n";
    oss << "   - Voie d'administration       : " << ines::domain::to_string(examen.protocole.voie) << "\n";
    if (examen.injection.has_value()) {
        const auto& inj = *examen.injection;
        oss << "   - Horodatage injection        : "
            << (inj.heure_debut_iso.empty() ? examen.date_prevue_iso : inj.heure_debut_iso) << "\n";
        oss << "   - Volume réel administré      : " << fmt_double(inj.volume_reel_ml, 1) << " mL\n";
        oss << "   - Débit d'injection réel      : " << fmt_double(inj.debit_reel_ml_s, 1) << " mL/s\n";
        oss << "   - Relais sérum physiologique  : " << fmt_double(inj.relais_saline_reel_ml, 0) << " mL\n";
        oss << "   - Calibre cathéter            : " << inj.calibre_reel_g << " G\n";
        oss << "   - Surveillance 30 min (CIRTACI): "
            << (inj.surveillance_30min_effectuee ? "Effectuée" : "Non confirmée") << "\n";
    } else {
        oss << "   - Volume planifié             : " << fmt_double(examen.protocole.volume_ml, 1) << " mL\n";
        oss << "   - Débit planifié              : " << fmt_double(examen.protocole.debit_ml_s, 1) << " mL/s\n";
        oss << "   - Calibre cathéter            : " << examen.protocole.calibre_g << " G\n";
    }

    oss << "\n4. DESCRIPTION DE L'EFFET INDÉSIRABLE (RING & MESSMER / EAACI)\n";
    if (examen.injection.has_value()) {
        const auto& inj = *examen.injection;
        oss << "   - Incident clinique déclaré   : " << (inj.incident_survenu ? "OUI" : "NON") << "\n";
        oss << "   - Grade Ring & Messmer        : " << inj.grade_ring_messmer_incident << " / 4\n";
        if (!inj.incidents_description.empty()) {
            oss << "   - Description clinique        : " << inj.incidents_description << "\n";
        }
        if (inj.twin_report.has_value()) {
            const auto& rep = *inj.twin_report;
            oss << "\n5. SYNTHÈSE JUMEAU NUMÉRIQUE — COURBE HU(t) (SCANNER CT)\n";
            oss << "   - Diagnostic                  : " << twin_diagnosis_label(rep.diagnosis).toStdString()
                << " (Sévérité : " << rep.severity
                << ", Confiance : " << fmt_double(rep.confidence * 100.0, 0) << " %)\n";
            oss << "   - Pic ΔHU (observé/attendu)   : " << fmt_double(rep.observed_delta_hu_peak, 1)
                << " / " << fmt_double(rep.expected.expected_delta_hu_peak, 1)
                << " HU (Ratio " << fmt_double(rep.peak_ratio * 100.0, 0) << " %)\n";
            oss << "   - AUC (observée/attendue)     : " << fmt_double(rep.observed_auc_hu_s, 0)
                << " / " << fmt_double(rep.expected.expected_auc_hu_s, 0)
                << " HU·s (Ratio " << fmt_double(rep.auc_ratio * 100.0, 0) << " %)\n";
            oss << "   - ΔBAT / Ratio FWHM / RMSE    : " << fmt_double(rep.bat_delay_s, 1) << " s | "
                << fmt_double(rep.fwhm_ratio, 2) << " | " << fmt_double(rep.rmse_hu, 1) << " HU\n";
            if (!rep.recommended_actions.empty()) {
                oss << "   - Conduite à tenir suggérée   :\n";
                for (const auto& act : rep.recommended_actions) {
                    oss << "       * " << act << "\n";
                }
            }
        }
    } else {
        oss << "   - Aucune injection enregistrée pour cet examen.\n";
    }

    if (examen.suivi.creatinine_controle_umol_l.has_value()) {
        const auto& br = examen.patient.dossier.bilan_renal;
        oss << "\n5b. SUIVI RÉNAL POST-CONTRASTE\n";
        oss << "   - Créatinine pré-examen       : "
            << (br.creatinine_umol_l.has_value() ? fmt_double(*br.creatinine_umol_l, 0) + " µmol/L" : "non disponible")
            << "\n";
        oss << "   - Créatinine de contrôle      : " << fmt_double(*examen.suivi.creatinine_controle_umol_l, 0)
            << " µmol/L à " << fmt_double(examen.suivi.heures_apres_injection, 0) << " h\n";
        const bool ca_aki = std::any_of(examen.evaluations.begin(), examen.evaluations.end(),
                                        [](const auto& ev) { return ev.regle_code == "R-REN-15"; });
        oss << "   - Conclusion                  : "
            << (ca_aki ? "IRA associée au produit de contraste (CA-AKI) — causalité non établie (ACR–NKF 2020)"
                       : "Pas d'IRA selon les critères KDIGO / CIRTACI")
            << "\n";
    }
    oss << "\n6. NOTIFICATEUR & TRAÇABILITÉ MÉDICALE\n";
    oss << "   - Médecin notificateur        : "
        << (examen.medecin_prescripteur_nom.empty() ? "NON_RENSEIGNE" : examen.medecin_prescripteur_nom) << "\n";
    oss << "   - Identifiant praticien       : "
        << (examen.medecin_prescripteur_id.empty() ? "NON_RENSEIGNE" : examen.medecin_prescripteur_id) << "\n";
    oss << "   - Référence examen            : " << (examen.id.empty() ? "NON_RENSEIGNE" : examen.id) << "\n";
    oss << "   - Date de validation          : "
        << (examen.date_signature_iso.empty() ? examen.date_prevue_iso : examen.date_signature_iso) << "\n";
    if (!examen.signature_sha256.empty()) {
        oss << "   - Empreinte SHA-256 (Loi 2000-83) : " << examen.signature_sha256 << "\n";
    }
    oss << "====================================================================\n";

    return oss.str();
}

} // namespace ines::interop
