#include "core/math/clinical_math.hpp"

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ines::math {
namespace {

void require_positive(double value, const char* message) {
    if (!std::isfinite(value) || value <= 0.0) {
        throw std::invalid_argument(message);
    }
}

void require_nonnegative(double value, const char* message) {
    if (!std::isfinite(value) || value < 0.0) {
        throw std::invalid_argument(message);
    }
}

ines::domain::TypeExamen parse_type_examen(const QString& raw) {
    const QString upper = raw.trimmed().toUpper();
    if (upper == "CTP") return ines::domain::TypeExamen::CTP;
    if (upper == "TSA_CTA") return ines::domain::TypeExamen::TSA_CTA;
    if (upper == "CTA_ART") return ines::domain::TypeExamen::CTA_ART;
    if (upper == "CTA_VEN") return ines::domain::TypeExamen::CTA_VEN;
    if (upper == "BRAIN_CT") return ines::domain::TypeExamen::BRAIN_CT;
    if (upper == "BRAIN_DEATH") return ines::domain::TypeExamen::BRAIN_DEATH;
    return ines::domain::TypeExamen::AUTRE_CT;
}

ines::domain::VoieAdministration parse_voie(const QString& raw) {
    const QString upper = raw.trimmed().toUpper();
    if (upper == "INTRA_ARTERIELLE_1ER_PASSAGE" || upper == "IA_1ST_PASS") {
        return ines::domain::VoieAdministration::INTRA_ARTERIELLE_1ER_PASSAGE;
    }
    if (upper == "INTRA_ARTERIELLE_2E_PASSAGE" || upper == "IA_2ND_PASS") {
        return ines::domain::VoieAdministration::INTRA_ARTERIELLE_2E_PASSAGE;
    }
    return ines::domain::VoieAdministration::INTRAVEINEUSE;
}

double read_double(const QJsonObject& obj, const char* primary, const char* secondary, double fallback) {
    if (obj.contains(QLatin1String(primary)) && obj.value(QLatin1String(primary)).isDouble()) {
        return obj.value(QLatin1String(primary)).toDouble();
    }
    if (secondary != nullptr && obj.contains(QLatin1String(secondary)) &&
        obj.value(QLatin1String(secondary)).isDouble()) {
        return obj.value(QLatin1String(secondary)).toDouble();
    }
    return fallback;
}

int read_int(const QJsonObject& obj, const char* primary, const char* secondary, int fallback) {
    if (obj.contains(QLatin1String(primary)) && obj.value(QLatin1String(primary)).isDouble()) {
        return obj.value(QLatin1String(primary)).toInt();
    }
    if (secondary != nullptr && obj.contains(QLatin1String(secondary)) &&
        obj.value(QLatin1String(secondary)).isDouble()) {
        return obj.value(QLatin1String(secondary)).toInt();
    }
    return fallback;
}

QString read_string(const QJsonObject& obj, const char* primary, const char* secondary, const QString& fallback = {}) {
    if (obj.contains(QLatin1String(primary)) && obj.value(QLatin1String(primary)).isString()) {
        return obj.value(QLatin1String(primary)).toString();
    }
    if (secondary != nullptr && obj.contains(QLatin1String(secondary)) &&
        obj.value(QLatin1String(secondary)).isString()) {
        return obj.value(QLatin1String(secondary)).toString();
    }
    return fallback;
}

ines::domain::Protocole make_protocol(const char* id,
                                      ines::domain::TypeExamen type,
                                      const char* nom,
                                      const char* source,
                                      double volume_ml,
                                      double volume_min_ml,
                                      double volume_max_ml,
                                      double debit_ml_s,
                                      double debit_min_ml_s,
                                      double debit_max_ml_s,
                                      int calibre_g,
                                      double relais_saline_ml,
                                      double duree_acquisition_s) {
    ines::domain::Protocole p;
    p.id = id;
    p.type_examen = type;
    p.nom = nom;
    p.source_reference = source;
    p.voie = ines::domain::VoieAdministration::INTRAVEINEUSE;
    p.volume_ml = volume_ml;
    p.volume_min_ml = volume_min_ml;
    p.volume_max_ml = volume_max_ml;
    p.debit_ml_s = debit_ml_s;
    p.debit_min_ml_s = debit_min_ml_s;
    p.debit_max_ml_s = debit_max_ml_s;
    p.concentration_min_mg_i_ml = 350.0;
    p.calibre_g = calibre_g;
    p.calibre_recommande_g = calibre_g;
    p.relais_saline_ml = relais_saline_ml;
    p.duree_acquisition_s = duree_acquisition_s;
    p.injecteur_automatique = true;
    return p;
}

} // namespace

double creatinine_umol_to_mg_dl(double umol_l) {
    require_positive(umol_l, "Creatinine (umol/L) must be positive and finite");
    return umol_l / 88.4;
}

double compute_ckd_epi_2021(double creatinine_umol_l, int age_years, ines::domain::Sexe sexe) {
    if (age_years < 0) {
        throw std::invalid_argument("Age cannot be negative");
    }
    const double scr_mg_dl = creatinine_umol_to_mg_dl(creatinine_umol_l);
    const bool is_female = (sexe == ines::domain::Sexe::FEMININ);
    const double k = is_female ? 0.7 : 0.9;
    const double alpha = is_female ? -0.241 : -0.302;
    const double sex_factor = is_female ? 1.012 : 1.000;
    const double ratio = scr_mg_dl / k;

    return 142.0
        * std::pow(std::min(ratio, 1.0), alpha)
        * std::pow(std::max(ratio, 1.0), -1.200)
        * std::pow(0.9938, static_cast<double>(age_years))
        * sex_factor;
}

double compute_revised_schwartz_2009(double creatinine_umol_l, double height_cm) {
    const double scr_mg_dl = creatinine_umol_to_mg_dl(creatinine_umol_l);
    require_positive(height_cm, "Height (cm) must be positive and finite");
    return 0.413 * height_cm / scr_mg_dl;
}

double compute_mosteller_bsa(double weight_kg, double height_cm) {
    require_positive(weight_kg, "Weight (kg) must be positive and finite");
    require_positive(height_cm, "Height (cm) must be positive and finite");
    return std::sqrt((height_cm * weight_kg) / 3600.0);
}

double compute_relative_egfr(double creatinine_umol_l,
                             int age_years,
                             ines::domain::Sexe sexe,
                             std::optional<double> height_cm) {
    if (age_years < 0) {
        throw std::invalid_argument("Age cannot be negative");
    }
    if (age_years < 18) {
        if (!height_cm.has_value()) {
            throw std::invalid_argument("Height (cm) is required for pediatric eGFR (age < 18)");
        }
        return compute_revised_schwartz_2009(creatinine_umol_l, *height_cm);
    }
    return compute_ckd_epi_2021(creatinine_umol_l, age_years, sexe);
}

double compute_absolute_egfr(double relative_egfr, double weight_kg, double height_cm) {
    require_nonnegative(relative_egfr, "Relative eGFR must be non-negative and finite");
    const double bsa = compute_mosteller_bsa(weight_kg, height_cm);
    return relative_egfr * (bsa / 1.73);
}

void update_patient_renal_calculations(ines::domain::Patient& patient) {
    auto& bilan = patient.dossier.bilan_renal;
    bilan.formule = (patient.age_ans < 18)
        ? ines::domain::FormuleEDFG::SCHWARTZ_2009_PEDIATRIQUE
        : ines::domain::FormuleEDFG::CKD_EPI_2021_ADULTE;

    const bool valid_age = patient.age_ans >= 0;
    const bool valid_creatinine = bilan.creatinine_umol_l.has_value()
        && std::isfinite(*bilan.creatinine_umol_l)
        && (*bilan.creatinine_umol_l > 0.0);
    const bool valid_height = patient.taille_cm.has_value()
        && std::isfinite(*patient.taille_cm)
        && (*patient.taille_cm > 0.0);

    if (!valid_age || !valid_creatinine || (patient.age_ans < 18 && !valid_height)) {
        bilan.edfg_relatif.reset();
        bilan.edfg_absolu.reset();
        return;
    }

    const double rel = compute_relative_egfr(
        *bilan.creatinine_umol_l, patient.age_ans, patient.sexe, patient.taille_cm);
    bilan.edfg_relatif = rel;

    if (valid_height && std::isfinite(patient.poids_kg) && patient.poids_kg > 0.0) {
        bilan.edfg_absolu = compute_absolute_egfr(rel, patient.poids_kg, *patient.taille_cm);
    } else {
        bilan.edfg_absolu.reset();
    }
}

double compute_iodine_dose_g(double volume_ml, double concentration_mg_i_ml) {
    require_nonnegative(volume_ml, "Volume (mL) must be non-negative and finite");
    require_nonnegative(concentration_mg_i_ml, "Concentration (mg I/mL) must be non-negative and finite");
    return (volume_ml * concentration_mg_i_ml) / 1000.0;
}

double compute_injection_duration_s(double volume_ml, double flow_ml_s) {
    require_nonnegative(volume_ml, "Volume (mL) must be non-negative and finite");
    require_positive(flow_ml_s, "Flow rate (mL/s) must be positive and finite");
    return volume_ml / flow_ml_s;
}

std::pair<double, double> compute_hydration_range_ml(double weight_kg) {
    require_positive(weight_kg, "Weight (kg) must be positive and finite");
    return {7.0 * weight_kg, 15.0 * weight_kg};
}

std::vector<ines::domain::Protocole> default_protocols() {
    return {
        make_protocol("CTP",
                      ines::domain::TypeExamen::CTP,
                      "Scanner de perfusion cérébrale",
                      "Dr DKHIL + Neuro Fiche 20",
                      50.0, 35.0, 50.0,
                      5.0, 5.0, 10.0,
                      16, 40.0, 40.0),
        make_protocol("TSA_CTA",
                      ines::domain::TypeExamen::TSA_CTA,
                      "Angioscanner des TSA",
                      "Dr DKHIL + Neuro Fiches 18/19",
                      80.0, 60.0, 80.0,
                      3.0, 3.0, 4.0,
                      18, 35.0, 0.0),
        make_protocol("CTA_ART",
                      ines::domain::TypeExamen::CTA_ART,
                      "Angioscanner cérébral artériel",
                      "Neuro Fiche 18",
                      80.0, 60.0, 80.0,
                      3.0, 3.0, 4.0,
                      18, 35.0, 10.0),
        make_protocol("CTA_VEN",
                      ines::domain::TypeExamen::CTA_VEN,
                      "Angioscanner cérébral veineux",
                      "Neuro Fiche 19",
                      80.0, 60.0, 80.0,
                      3.0, 3.0, 4.0,
                      18, 35.0, 25.0),
        make_protocol("BRAIN_CT",
                      ines::domain::TypeExamen::BRAIN_CT,
                      "Scanner cérébral sans/avec injection",
                      "Neuro Fiche 17",
                      60.0, 50.0, 80.0,
                      2.5, 2.0, 3.0,
                      20, 0.0, 0.0),
        make_protocol("BRAIN_DEATH",
                      ines::domain::TypeExamen::BRAIN_DEATH,
                      "Angioscanner de mort encéphalique",
                      "Neuro Fiche 21 (SFNR)",
                      0.0, 0.0, 0.0,
                      3.0, 3.0, 3.0,
                      18, 0.0, 60.0),
    };
}

std::vector<ines::domain::Protocole> load_protocols_from_json(const std::string& json_path) {
    QFile file(QString::fromStdString(json_path));
    if (!file.open(QIODevice::ReadOnly)) {
        return default_protocols();
    }

    const QByteArray payload = file.readAll();
    QJsonParseError parse_error{};
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parse_error);
    if (parse_error.error != QJsonParseError::NoError || doc.isNull()) {
        return default_protocols();
    }

    QJsonArray array;
    if (doc.isArray()) {
        array = doc.array();
    } else if (doc.isObject() && doc.object().value(QStringLiteral("protocols")).isArray()) {
        array = doc.object().value(QStringLiteral("protocols")).toArray();
    } else {
        return default_protocols();
    }

    std::vector<ines::domain::Protocole> protocols;
    protocols.reserve(static_cast<std::size_t>(array.size()));

    for (const QJsonValue& val : array) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString id = read_string(obj, "id", nullptr);
        if (id.isEmpty()) {
            continue;
        }

        const QString type_str = read_string(obj, "type_examen", "id", id);
        const ines::domain::TypeExamen type = parse_type_examen(type_str);
        ines::domain::Protocole p = preset_for_type(type);

        p.id = id.toStdString();
        p.type_examen = type;
        p.nom = read_string(obj, "nom", nullptr, QString::fromStdString(p.nom)).toStdString();
        p.source_reference = read_string(
            obj, "source", "source_reference", QString::fromStdString(p.source_reference)).toStdString();

        const QString voie_str = read_string(obj, "voie", nullptr);
        if (!voie_str.isEmpty()) {
            p.voie = parse_voie(voie_str);
        }

        p.volume_ml = read_double(obj, "volumeDefautMl", "volume_ml", p.volume_ml);
        p.volume_min_ml = read_double(obj, "volumeMinMl", "volume_min_ml", p.volume_min_ml);
        p.volume_max_ml = read_double(obj, "volumeMaxMl", "volume_max_ml", p.volume_max_ml);
        p.debit_ml_s = read_double(obj, "debitDefautMlParS", "debit_ml_s", p.debit_ml_s);
        p.debit_min_ml_s = read_double(obj, "debitMinMlParS", "debit_min_ml_s", p.debit_min_ml_s);
        p.debit_max_ml_s = read_double(obj, "debitMaxMlParS", "debit_max_ml_s", p.debit_max_ml_s);
        p.concentration_min_mg_i_ml = read_double(
            obj, "concentrationMinMgIParMl", "concentration_min_mg_i_ml", p.concentration_min_mg_i_ml);
        p.calibre_recommande_g = read_int(
            obj, "calibreRecommandeG", "calibre_recommande_g", p.calibre_recommande_g);
        p.calibre_g = read_int(obj, "calibreG", "calibre_g", p.calibre_recommande_g);
        p.relais_saline_ml = read_double(obj, "relaisSalineDefautMl", "relais_saline_ml", p.relais_saline_ml);
        p.duree_acquisition_s = read_double(obj, "dureeAcquisitionS", "duree_acquisition_s", p.duree_acquisition_s);

        if (obj.contains(QStringLiteral("injecteurAutomatique"))) {
            p.injecteur_automatique = obj.value(QStringLiteral("injecteurAutomatique")).toBool(p.injecteur_automatique);
        } else if (obj.contains(QStringLiteral("injecteur_automatique"))) {
            p.injecteur_automatique = obj.value(QStringLiteral("injecteur_automatique")).toBool(p.injecteur_automatique);
        }

        protocols.push_back(std::move(p));
    }

    if (protocols.empty()) {
        return default_protocols();
    }
    return protocols;
}

ines::domain::Protocole preset_for_type(ines::domain::TypeExamen type) {
    for (const auto& p : default_protocols()) {
        if (p.type_examen == type) {
            return p;
        }
    }
    return make_protocol("AUTRE_CT",
                         ines::domain::TypeExamen::AUTRE_CT,
                         "Autre scanner injecté",
                         "CIRTACI V2.4",
                         60.0, 35.0, 100.0,
                         3.0, 2.0, 5.0,
                         18, 30.0, 0.0);
}

} // namespace ines::math
