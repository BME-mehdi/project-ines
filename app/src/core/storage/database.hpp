#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../domain/types.hpp"

struct sqlite3;

namespace ines::storage {

/// PBKDF2-HMAC-SHA256, one 32-byte block, hex-encoded (RFC 8018). Exposed for its RFC 7914 test vector.
std::string pbkdf2_sha256_hex(const std::string& password, const std::string& salt, int iterations);
/// Hash to store for a new password: "pbkdf2-sha256$<iterations>$<salt hex>$<hash hex>", random salt per call.
std::string make_password_hash(const std::string& password);
/// Constant-time check of @p password against a stored make_password_hash() value.
bool verify_password(const std::string& password, const std::string& stored);
/// Minimum standard for a new password: >= 12 characters, a letter and a digit, not containing the login.
/// nullopt = acceptable.
std::optional<std::string> password_policy_error(const std::string& password, const std::string& login = "");

/**
 * @brief SQLite3 repository for users, patients, contrast products, exams, and tamper-evident audit logs.
 */
class Database {
public:
    /**
     * @brief Opens or creates the SQLite database at @p db_path (supports ":memory:") and initializes the schema.
     * @throws std::runtime_error if opening the database or initializing the schema fails.
     */
    explicit Database(const std::string& db_path);

    /**
     * @brief Closes the underlying SQLite3 connection.
     */
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    /**
     * @brief Returns the database path passed at construction.
     */
    const std::string& db_path() const noexcept { return db_path_; }

    /**
     * @brief Returns the raw sqlite3 connection pointer (for diagnostics or tests).
     */
    sqlite3* raw_handle() const noexcept { return db_; }

    /// Pre-2026-12 format (single SHA-256, shared salt). Only read to upgrade old accounts at login.
    static std::string legacy_sha256_hash(const std::string& password);

    /// True after 5 consecutive failed logins, for 15 minutes from the last failure.
    bool is_login_locked(const std::string& login) const;

    /**
     * @brief Authenticates a user by login and password and records LOGIN_SUCCESS / LOGIN_FAILED in audit_log.
     */
    std::optional<ines::domain::Utilisateur> authenticate(const std::string& login,
                                                          const std::string& password);

    /**
     * @brief Loads the contrast-product catalogue if the table is empty. Creates no accounts and no patients:
     *        the first administrator is created at first launch (see main.cpp).
     */
    void seed_product_catalog(const std::string& products_json_path = "");

    /**
     * @brief Returns all users ordered by id.
     */
    std::vector<ines::domain::Utilisateur> list_users() const;

    /**
     * @brief Inserts or updates a user account and logs the operation to audit_log.
     */
    bool upsert_user(const ines::domain::Utilisateur& u,
                     const std::string& raw_password_if_new,
                     const std::string& actor_id,
                     const std::string& actor_nom);

    /**
     * @brief Returns all patients with their medical record, renal lab work, and allergy data.
     */
    std::vector<ines::domain::Patient> list_patients() const;

    /**
     * @brief Inserts or updates a patient and nested medical record tables, logging to audit_log.
     */
    bool save_patient(const ines::domain::Patient& p,
                      const std::string& actor_id,
                      const std::string& actor_nom);

    /**
     * @brief Returns all contrast products with their active lot details.
     */
    std::vector<ines::domain::ProduitContraste> list_products() const;

    /**
     * @brief Inserts or updates a contrast product and its lot, logging to audit_log.
     */
    bool save_product(const ines::domain::ProduitContraste& prod,
                      const std::string& actor_id,
                      const std::string& actor_nom);

    /**
     * @brief Inserts or updates an exam, its rule evaluations, acknowledgements, injection, and JSON snapshot.
     */
    bool save_examen(const ines::domain::Examen& ex,
                     const std::string& actor_id,
                     const std::string& actor_nom);

    /**
     * @brief Returns all saved exams reconstructed from persistent storage.
     */
    std::vector<ines::domain::Examen> list_examens() const;

    /**
     * @brief Appends a chained SHA-256 tamper-evident entry to audit_log.
     */
    void append_audit(const std::string& utilisateur_id,
                      const std::string& utilisateur_nom,
                      const std::string& action,
                      const std::string& type_objet,
                      const std::string& id_objet,
                      const std::string& details);

    /**
     * @brief Lists all audit log entries in chronological seq_id order.
     */
    std::vector<ines::domain::AuditLog> list_audit_logs() const;

    /**
     * @brief Verifies the SHA-256 hash chain from seq_id = 1 and detects any modification or deletion.
     */
    bool verify_audit_chain() const;

private:
    sqlite3* db_ = nullptr;
    std::string db_path_;

    void init_schema();
    bool save_patient_internal(const ines::domain::Patient& p);
    bool save_product_internal(const ines::domain::ProduitContraste& prod);
    bool table_is_empty(const char* table_name) const;

    struct LoginFailures { int count = 0; std::chrono::steady_clock::time_point last; };
    std::unordered_map<std::string, LoginFailures> login_failures_;  // ponytail: per-process; persist if the app goes multi-instance
};

/// Exam snapshot (de)serialisation, as stored in SQLite. Also used by the vignette runner and capture mode.
std::string examen_to_json(const ines::domain::Examen& ex);
std::optional<ines::domain::Examen> examen_from_json(const std::string& json);
/// Parses a products JSON file (data/products_tunisia.json format).
std::vector<ines::domain::ProduitContraste> load_products_from_json(const std::string& path);

} // namespace ines::storage
