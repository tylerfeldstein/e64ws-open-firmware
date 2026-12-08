#include "database.hpp"

#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <set>

#include <sqlite3.h>
#include <sys/random.h>

#include "../board/board.hpp"

namespace coffee {

namespace {

// The stock's tables as its schema 31 makes them [live] 2026-12-03 (sqlite3 .schema on the grinder), less the cloud's
// and grind by shot's; and ours, machine_config and counters. alert_types as the stock's holds it [live], which
// NgxSqliteTypes::AlertType's moc agrees with [firmware] (../control/alert-types.hpp); event_types as the stock's
// NgxSqliteTypes::EventType numbers them [firmware], which the stock's own table agrees with.
constexpr const char* schema = R"SQL(
CREATE TABLE IF NOT EXISTS "settings" ( "key" varchar(30) NOT NULL UNIQUE, "value" varchar(30), PRIMARY KEY("key") );
CREATE TABLE IF NOT EXISTS "recipe_modes" ( "recipe_mode_id" INTEGER NOT NULL, "recipe_mode_name" VARCHAR(20) NOT NULL UNIQUE, "description" VARCHAR(30), PRIMARY KEY("recipe_mode_id") );
CREATE TABLE IF NOT EXISTS "recipe_types" ( "recipe_type_id" INTEGER NOT NULL, "recipe_type_name" TEXT NOT NULL UNIQUE, PRIMARY KEY("recipe_type_id") );
CREATE TABLE IF NOT EXISTS "recipe_icons" ( "recipe_icon_id" INTEGER NOT NULL, "recipe_icon_name" VARCHAR(20) NOT NULL UNIQUE, PRIMARY KEY("recipe_icon_id") );
CREATE TABLE IF NOT EXISTS "recipe_data" ( "recipe_data_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "recipe_uuid" VARCHAR(37) NOT NULL UNIQUE, "recipe_mode_id" INTEGER NOT NULL, "recipe_amount" INTEGER, "recipe_type_id" INTEGER NOT NULL, "recipe_icon_id" INTEGER NOT NULL, "recipe_coarseness" INTEGER NOT NULL, "recipe_brew_time" INTEGER, "recipe_brew_weight" INTEGER, FOREIGN KEY("recipe_type_id") REFERENCES "recipe_types"("recipe_type_id"), FOREIGN KEY("recipe_icon_id") REFERENCES "recipe_icons"("recipe_icon_id"), FOREIGN KEY("recipe_mode_id") REFERENCES "recipe_modes"("recipe_mode_id") );
CREATE TABLE IF NOT EXISTS "recipe_entries" ( "recipe_index" INTEGER NOT NULL, "recipe_data_id" INTEGER NOT NULL, "recipe_active" INTEGER NOT NULL, "recipe_cpr_id" INTEGER NOT NULL DEFAULT 0, "recipe_gbs_data" BLOB, PRIMARY KEY("recipe_index"), FOREIGN KEY("recipe_data_id") REFERENCES "recipe_data"("recipe_data_id") ) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS "portafilters" ( "portafilter_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "weight" INTEGER, "weight_tolerance" INTEGER, "recipe_index" INTEGER DEFAULT NULL, FOREIGN KEY("recipe_index") REFERENCES "recipe_entries"("recipe_index") );
CREATE TABLE IF NOT EXISTS "grind_trigger_modes" ( "grind_trigger_id" INTEGER NOT NULL, "grind_trigger_name" TEXT NOT NULL UNIQUE, PRIMARY KEY("grind_trigger_id") );
CREATE TABLE IF NOT EXISTS "grind_log" ( "grind_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "grind_uuid" TEXT NOT NULL, "grind_date_time" TEXT NOT NULL, "recipe_index" INTEGER, "recipe_data_id" INTEGER, "recipe_cpr_id" INTEGER NOT NULL DEFAULT 0, "grind_ddd" INTEGER NOT NULL, "grind_duration" INTEGER NOT NULL, "grind_duration_noload" INTEGER NOT NULL, "grind_weight" INTEGER NOT NULL, "grind_successfull" INTEGER NOT NULL, "grind_trigger_id" INTEGER NOT NULL, "recipe_gbs_enabled" INTEGER, "grind_debug_data" BLOB, FOREIGN KEY("grind_trigger_id") REFERENCES "grind_trigger_modes"("grind_trigger_id"), FOREIGN KEY("recipe_data_id") REFERENCES "recipe_data"("recipe_data_id") );
CREATE TABLE IF NOT EXISTS "event_types" ( "event_type_id" INTEGER NOT NULL, "event_type_name" VARCHAR(20) NOT NULL UNIQUE, PRIMARY KEY("event_type_id") );
CREATE TABLE IF NOT EXISTS "event_log" ( "event_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "event_type_id" INTEGER NOT NULL, "event_date_time" TEXT NOT NULL, "event_details" TEXT, FOREIGN KEY("event_type_id") REFERENCES "event_types"("event_type_id") );
CREATE TABLE IF NOT EXISTS "alert_types" ( "alert_type_id" INTEGER NOT NULL, "alert_type_name" VARCHAR(20) NOT NULL UNIQUE, PRIMARY KEY("alert_type_id") );
CREATE TABLE IF NOT EXISTS "alert_log" ( "alert_id" INTEGER NOT NULL, "alert_type_id" INTEGER NOT NULL, "alert_uuid" TEXT NOT NULL, "alert_date_time" TEXT NOT NULL, "alert_details" TEXT, "alert_active" INTEGER, "alert_related_id" INTEGER, FOREIGN KEY("alert_type_id") REFERENCES "alert_types"("alert_type_id"), FOREIGN KEY("alert_related_id") REFERENCES "alert_log"("alert_id"), PRIMARY KEY("alert_id" AUTOINCREMENT) );
CREATE TABLE IF NOT EXISTS "machine_config" ( "key" TEXT NOT NULL PRIMARY KEY, "value" TEXT NOT NULL );
CREATE TABLE IF NOT EXISTS "counters" ( "key" TEXT NOT NULL PRIMARY KEY, "value" INTEGER NOT NULL );
-- Ours: a recipe's name, which the stock has not [my decision, 2026-12-06]; a recipe with none is "Recipe N".
CREATE TABLE IF NOT EXISTS "recipe_names" ( "recipe_index" INTEGER NOT NULL PRIMARY KEY, "name" TEXT NOT NULL );
INSERT OR IGNORE INTO recipe_modes VALUES (1, 'Manually', 'Manual Grinding'), (2, 'ByWeight', 'Grind by Weight (GbW)'), (3, 'ByTime', 'Grind by Time (GbT)');
INSERT OR IGNORE INTO recipe_types VALUES (1, 'SingleShot'), (2, 'DoubleShot'), (3, 'Custom'), (4, 'Filter'), (5, 'SingleLongShot'), (6, 'DoubleLongShot');
INSERT OR IGNORE INTO recipe_icons VALUES (1, 'BottomlessCup'), (3, 'DoubleCup'), (4, 'DoublePortafilter'), (5, 'SingleCup'), (6, 'SinglePortafilter');
INSERT OR IGNORE INTO grind_trigger_modes VALUES (1, 'StartButton'), (2, 'PortafilterSwitch'), (3, 'PortafilterDetection');
INSERT OR IGNORE INTO alert_types VALUES (1, 'HopperNotMounted'), (2, 'FanFailure'), (3, 'SecurityDataMissing'),
  (4, 'SystemConfigurationMissing'), (5, 'AgsaBlockage'), (6, 'AgsaTimeout'), (7, 'AgsaFaultPin'), (8, 'DiscCalibrationMissing'),
  (9, 'LoadcellCalibrationMissing'), (10, 'DddFailed'), (11, 'Ntc1Failed'), (12, 'Ntc2Failed'), (13, 'WifiConnectionFailed'),
  (14, 'WifiDisconnectionFailed'), (15, 'DateTimeInvalid'), (16, 'NewFirmwareUpdateAvailable'), (17, 'AgsaBlockagePrediction'),
  (18, 'AgsaOvercurrent'), (19, 'AgsaBlockedByHopper'), (20, 'EspUartFailed'), (21, 'EspAliveFailed'), (22, 'EspSdioFailed'),
  (23, 'EspFuseFailed'), (24, 'InternetConnectionFailed'), (25, 'Fan1Failure'), (26, 'Fan2Failure'), (27, 'AgsaLimitLowerHit'),
  (28, 'PfHolderTouchedAtPurgeGrindStart'), (29, 'LoadCellDisabled'), (30, 'PortafilterSwitchDisabled'),
  (31, 'LoadCellCalibrationReminder'), (32, 'UnreliableGbwOperation'), (33, 'NotInProductionCloud'),
  (34, 'ConnectivityDiagnosisProblem'), (35, 'FastPortafilterSwapDetected'), (36, 'BrewEventIgnoredForGbs');
INSERT OR IGNORE INTO event_types VALUES (1, 'GrinderStartUp'), (2, 'LogIn'), (3, 'FailedLogIn'), (4, 'LogInTimeOut'),
  (5, 'LogOut'), (6, 'PasswordChange'), (7, 'DateTimeChange'), (8, 'DiscUsageReset'), (9, 'FactoryReset'), (10, 'AgsaCalibration'),
  (11, 'AgsaLowerLimitSet'), (12, 'LoadcellCalibration'), (13, 'LoadcellEnable'), (14, 'LoadcellGbwResolutionChange');
)SQL";

// What is taken from the stock's tables, column by column; the stock's file must have every column named.
constexpr const char* taken = R"SQL(
DELETE FROM recipe_entries; DELETE FROM recipe_data; DELETE FROM recipe_names; DELETE FROM portafilters; DELETE FROM grind_log;
DELETE FROM event_log; DELETE FROM alert_log; DELETE FROM alert_types;
INSERT INTO recipe_data (recipe_data_id, recipe_uuid, recipe_mode_id, recipe_amount, recipe_type_id, recipe_icon_id, recipe_coarseness, recipe_brew_time, recipe_brew_weight)
  SELECT recipe_data_id, recipe_uuid, recipe_mode_id, recipe_amount, recipe_type_id, recipe_icon_id, recipe_coarseness, recipe_brew_time, recipe_brew_weight FROM stock.recipe_data;
INSERT INTO recipe_entries (recipe_index, recipe_data_id, recipe_active, recipe_cpr_id, recipe_gbs_data)
  SELECT recipe_index, recipe_data_id, recipe_active, recipe_cpr_id, recipe_gbs_data FROM stock.recipe_entries;
INSERT INTO portafilters (portafilter_id, weight, weight_tolerance, recipe_index)
  SELECT portafilter_id, weight, weight_tolerance, recipe_index FROM stock.portafilters;
INSERT INTO grind_log (grind_id, grind_uuid, grind_date_time, recipe_index, recipe_data_id, recipe_cpr_id, grind_ddd, grind_duration, grind_duration_noload, grind_weight, grind_successfull, grind_trigger_id, recipe_gbs_enabled, grind_debug_data)
  SELECT grind_id, grind_uuid, grind_date_time, recipe_index, recipe_data_id, recipe_cpr_id, grind_ddd, grind_duration, grind_duration_noload, grind_weight, grind_successfull, grind_trigger_id, recipe_gbs_enabled, grind_debug_data FROM stock.grind_log;
INSERT OR REPLACE INTO event_types SELECT event_type_id, event_type_name FROM stock.event_types;
INSERT INTO event_log (event_id, event_type_id, event_date_time, event_details) SELECT event_id, event_type_id, event_date_time, event_details FROM stock.event_log;
INSERT INTO alert_types SELECT alert_type_id, alert_type_name FROM stock.alert_types;
INSERT INTO alert_log (alert_id, alert_type_id, alert_uuid, alert_date_time, alert_details, alert_active, alert_related_id)
  SELECT alert_id, alert_type_id, alert_uuid, alert_date_time, alert_details, alert_active, alert_related_id FROM stock.alert_log;
INSERT OR REPLACE INTO settings (key, value) SELECT key, value FROM stock.settings
  WHERE key <> 'Version' AND key <> 'System.Language' AND key NOT LIKE 'Cloud.%' AND key NOT LIKE 'Gbs.%';
)SQL";

// The machine configuration's keys that are the cloud's or the factory's, not the grinder's: not taken.
const std::set<std::string> config_left_out = {"cloudBaseUrl", "mobileAppPairingUrl", "productionWifiPassword", "productionWifiSsid"};

bool secret(const std::string& key) {
    return key.find("Password") != std::string::npos || key.find("LoginData") != std::string::npos;
}

}  // namespace

std::string now_utc() {
    char s[32];
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    gmtime_r(&t, &tm);
    std::strftime(s, sizeof s, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return s;
}

namespace {

// A JSON file, or nothing when it is missing or not JSON.
std::optional<nlohmann::json> json_file(const std::string& path) {
    std::ifstream in(at(path));
    if (!in) return std::nullopt;
    auto j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return std::nullopt;
    return j;
}

}  // namespace

std::string Database::open(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(at(path)).parent_path(), ec);
    if (sqlite3_open_v2(at(path).c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK)
        return path + ": " + (db_ ? sqlite3_errmsg(db_) : "cannot be opened");
    sqlite3_busy_timeout(db_, 2000);
    // As the stock's: WAL, so that a reset in the middle of a write loses only that write.
    if (auto e = exec("PRAGMA journal_mode = WAL; PRAGMA synchronous = NORMAL;"); !e.empty()) return e;
    if (auto e = exec(std::string("BEGIN;") + schema + "COMMIT;"); !e.empty()) {
        exec("ROLLBACK;");
        return "schema: " + e;
    }
    const auto version = setting("Coffee.SchemaVersion");
    if (version && *version != std::to_string(schema_version)) return "schema version " + *version + ", not ours, " + std::to_string(schema_version);
    return exec("INSERT OR IGNORE INTO settings VALUES ('Coffee.SchemaVersion', '" + std::to_string(schema_version) + "');");
}

Database::~Database() {
    if (db_) sqlite3_close(db_);
}

std::string Database::exec(const std::string& sql) {
    char* message = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &message) == SQLITE_OK) return "";
    std::string e = message ? message : "error";
    sqlite3_free(message);
    return e;
}

nlohmann::json Database::rows(const std::string& sql) const {
    nlohmann::json out = nlohmann::json::array();
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return out;
    while (sqlite3_step(st) == SQLITE_ROW) {
        nlohmann::json row = nlohmann::json::object();
        for (int c = 0; c < sqlite3_column_count(st); ++c) {
            const std::string name = sqlite3_column_name(st, c);
            switch (sqlite3_column_type(st, c)) {
                case SQLITE_INTEGER: row[name] = sqlite3_column_int64(st, c); break;
                case SQLITE_FLOAT: row[name] = sqlite3_column_double(st, c); break;
                case SQLITE_TEXT: row[name] = reinterpret_cast<const char*>(sqlite3_column_text(st, c)); break;
                case SQLITE_BLOB: row[name] = std::to_string(sqlite3_column_bytes(st, c)) + " bytes"; break;
                default: row[name] = nullptr;
            }
        }
        out.push_back(row);
    }
    sqlite3_finalize(st);
    return out;
}

std::optional<std::string> Database::setting(const std::string& key) const {
    sqlite3_stmt* st = nullptr;
    std::optional<std::string> value;
    if (sqlite3_prepare_v2(db_, "SELECT value FROM settings WHERE key = ?", -1, &st, nullptr) != SQLITE_OK) return value;
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) value = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
    return value;
}

std::optional<std::string> Database::imported() const { return setting("Coffee.ImportedFromStock"); }

std::string Database::import_stock(const std::string& stock_dir, const std::string& work_dir) {
    if (const auto when = imported()) return "the stock's data was taken on " + *when;
    const std::string file = stock_dir + "/HsgSqlite.db";
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(at(file))) return file + ": not there";
    auto config = json_file(stock_dir + "/HsgConfig.json");
    if (!config) return stock_dir + "/HsgConfig.json: missing or not JSON";
    auto counters = json_file(stock_dir + "/machineCounters.json");
    if (!counters) counters = json_file(stock_dir + "/machineCounters-backup.json");  // the stock's own fallback (notes 7)

    // A copy to read: the stock's own file is on a read-only mount, and its -wal holds its newest rows, which only a
    // writable copy can replay.
    fs::remove_all(at(work_dir), ec);
    fs::create_directories(at(work_dir), ec);
    const std::string copy = work_dir + "/HsgSqlite.db";
    fs::copy_file(at(file), at(copy), ec);
    if (ec) return copy + ": " + ec.message();
    if (fs::exists(at(file + "-wal"))) {
        fs::copy_file(at(file + "-wal"), at(copy + "-wal"), ec);
        if (ec) return copy + "-wal: " + ec.message();
    }

    sqlite3_stmt* st = nullptr;
    std::string e = exec("ATTACH DATABASE '" + at(copy) + "' AS stock;");
    if (!e.empty()) return "the stock's file: " + e;
    e = exec(std::string("BEGIN;") + taken);
    if (e.empty()) {
        exec("DELETE FROM machine_config; DELETE FROM counters;");
        for (auto add : {std::pair{"INSERT INTO machine_config VALUES (?, ?)", &*config}, {"INSERT INTO counters VALUES (?, ?)", counters ? &*counters : nullptr}}) {
            if (!add.second) continue;
            for (const auto& [key, value] : add.second->items()) {
                if (config_left_out.count(key)) continue;
                sqlite3_prepare_v2(db_, add.first, -1, &st, nullptr);
                sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
                const std::string text = value.dump();
                if (add.second == &*config) sqlite3_bind_text(st, 2, text.c_str(), -1, SQLITE_TRANSIENT);
                else sqlite3_bind_int64(st, 2, value.is_number_integer() ? value.get<long long>() : 0);
                if (sqlite3_step(st) != SQLITE_DONE && e.empty()) e = key + ": " + sqlite3_errmsg(db_);
                sqlite3_finalize(st);
            }
        }
    }
    if (e.empty()) e = exec("INSERT OR REPLACE INTO settings VALUES ('Coffee.ImportedFromStock', '" + now_utc() + "'); COMMIT;");
    if (!e.empty()) exec("ROLLBACK;");
    exec("DETACH DATABASE stock;");
    fs::remove_all(at(work_dir), ec);
    return e;
}

nlohmann::json Database::recipes() const {
    return rows(R"SQL(
SELECT e.recipe_index AS recipe_index, e.recipe_active AS active, m.recipe_mode_name AS mode, d.recipe_amount AS amount,
       t.recipe_type_name AS type, i.recipe_icon_name AS icon, d.recipe_coarseness AS coarseness_um,
       d.recipe_brew_time AS brew_time_ms, d.recipe_brew_weight AS brew_weight_mg, CAST(d.recipe_uuid AS TEXT) AS uuid,
       COALESCE(n.name, '') AS name, CAST(e.recipe_gbs_data AS TEXT) AS gbs_data
FROM recipe_entries e JOIN recipe_data d ON d.recipe_data_id = e.recipe_data_id
LEFT JOIN recipe_names n ON n.recipe_index = e.recipe_index
LEFT JOIN recipe_modes m ON m.recipe_mode_id = d.recipe_mode_id
LEFT JOIN recipe_types t ON t.recipe_type_id = d.recipe_type_id
LEFT JOIN recipe_icons i ON i.recipe_icon_id = d.recipe_icon_id
ORDER BY e.recipe_index)SQL");
}

nlohmann::json Database::portafilters() const {
    return rows("SELECT portafilter_id, weight AS weight_mg, weight_tolerance AS weight_tolerance_mg, recipe_index FROM portafilters ORDER BY portafilter_id");
}

nlohmann::json Database::settings() const {
    nlohmann::json out = nlohmann::json::object();
    for (const auto& row : rows("SELECT key, value FROM settings ORDER BY key")) {
        const std::string key = row["key"];
        out[key] = secret(key) ? nlohmann::json("set") : row["value"];
    }
    return out;
}

std::optional<nlohmann::json> Database::machine_config(const std::string& key) const {
    sqlite3_stmt* st = nullptr;
    std::optional<nlohmann::json> value;
    if (sqlite3_prepare_v2(db_, "SELECT value FROM machine_config WHERE key = ?", -1, &st, nullptr) != SQLITE_OK) return value;
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
        auto j = nlohmann::json::parse(reinterpret_cast<const char*>(sqlite3_column_text(st, 0)), nullptr, false);
        if (!j.is_discarded()) value = j;
    }
    sqlite3_finalize(st);
    return value;
}

nlohmann::json Database::counters() const {
    nlohmann::json out = nlohmann::json::object();
    for (const auto& row : rows("SELECT key, value FROM counters ORDER BY key")) out[row["key"].get<std::string>()] = row["value"];
    return out;
}

}  // namespace coffee

namespace coffee {

std::string new_uuid() {
    unsigned char b[16];
    if (getrandom(b, sizeof b, 0) != static_cast<ssize_t>(sizeof b)) return "";
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    char s[37];
    std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3],
                  b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return s;
}

std::string Database::log_grind(const GrindRow& r) {
    const std::string uuid = new_uuid();
    if (uuid.empty()) return "no random uuid";
    sqlite3_stmt* st = nullptr;
    const char* sql = R"SQL(
INSERT INTO grind_log (grind_uuid, grind_date_time, recipe_index, recipe_data_id, recipe_cpr_id, grind_ddd, grind_duration,
                       grind_duration_noload, grind_weight, grind_successfull, grind_trigger_id, recipe_gbs_enabled)
SELECT ?1, ?2, ?3, (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?3), 0, ?4, ?5, 0, ?6, ?7, ?8, 0)SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db_);
    sqlite3_bind_text(st, 1, uuid.c_str(), -1, SQLITE_TRANSIENT);
    const std::string now = now_utc();
    sqlite3_bind_text(st, 2, now.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, r.recipe_index);
    sqlite3_bind_int(st, 4, r.ddd);
    sqlite3_bind_int(st, 5, r.duration_ms);
    sqlite3_bind_int(st, 6, r.weight_mg);
    sqlite3_bind_int(st, 7, r.successful ? 1 : 0);
    sqlite3_bind_int(st, 8, r.trigger);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? "" : sqlite3_errmsg(db_);
}

nlohmann::json Database::grind_log(int n) const {
    return rows("SELECT grind_id, CAST(grind_uuid AS TEXT) AS uuid, grind_date_time AS time, recipe_index, grind_ddd AS ddd, "
                "grind_duration AS duration_ms, grind_weight AS weight_mg, grind_successfull AS successful, "
                "grind_trigger_id AS trigger FROM grind_log ORDER BY grind_id DESC LIMIT " + std::to_string(n));
}

std::string Database::set_setting(const std::string& key, const std::string& value) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO settings VALUES (?, ?)", -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db_);
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, value.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? "" : sqlite3_errmsg(db_);
}

std::string Database::set_recipe(int index, const std::string& field, const nlohmann::json& value) {
    const char* sql = nullptr;
    if (field == "active") sql = "UPDATE recipe_entries SET recipe_active = ?1 WHERE recipe_index = ?2";
    else if (field == "amount") sql = "UPDATE recipe_data SET recipe_amount = ?1 WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2)";
    else if (field == "coarseness") sql = "UPDATE recipe_data SET recipe_coarseness = ?1 WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2)";
    else if (field == "brew_weight") sql = "UPDATE recipe_data SET recipe_brew_weight = ?1 WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2)";
    else if (field == "gbs") sql = "UPDATE recipe_entries SET recipe_gbs_data = NULLIF(?1, '') WHERE recipe_index = ?2";
    else if (field == "brew_time") sql = "UPDATE recipe_data SET recipe_brew_time = ?1 WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2)";
    else if (field == "mode")
        sql = "UPDATE recipe_data SET recipe_mode_id = (SELECT recipe_mode_id FROM recipe_modes WHERE recipe_mode_name = ?1) "
              "WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2) "
              "AND EXISTS (SELECT 1 FROM recipe_modes WHERE recipe_mode_name = ?1)";
    else if (field == "type")
        sql = "UPDATE recipe_data SET recipe_type_id = (SELECT recipe_type_id FROM recipe_types WHERE recipe_type_name = ?1) "
              "WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2) "
              "AND EXISTS (SELECT 1 FROM recipe_types WHERE recipe_type_name = ?1)";
    else if (field == "icon")
        sql = "UPDATE recipe_data SET recipe_icon_id = (SELECT recipe_icon_id FROM recipe_icons WHERE recipe_icon_name = ?1) "
              "WHERE recipe_data_id = (SELECT recipe_data_id FROM recipe_entries WHERE recipe_index = ?2) "
              "AND EXISTS (SELECT 1 FROM recipe_icons WHERE recipe_icon_name = ?1)";
    else if (field == "name")
        // Ours: an empty name takes the row away, the recipe "Recipe N" again.
        sql = value.is_string() && value.get<std::string>().empty()
                  ? "DELETE FROM recipe_names WHERE ?1 = '' AND recipe_index = ?2"
                  : "INSERT OR REPLACE INTO recipe_names SELECT ?2, ?1 WHERE EXISTS (SELECT 1 FROM recipe_entries WHERE recipe_index = ?2)";
    else return "no recipe field " + field;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db_);
    if (value.is_string()) sqlite3_bind_text(st, 1, value.get<std::string>().c_str(), -1, SQLITE_TRANSIENT);
    else if (value.is_number_integer() || value.is_boolean()) sqlite3_bind_int64(st, 1, value.is_boolean() ? value.get<bool>() : value.get<long long>());
    else if (value.is_number()) sqlite3_bind_double(st, 1, value.get<double>());
    else return sqlite3_finalize(st), "not a value: " + value.dump();
    sqlite3_bind_int(st, 2, index);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return sqlite3_errmsg(db_);
    return sqlite3_changes(db_) == 1 ? "" : "no recipe " + std::to_string(index) + (field == "mode" || field == "type" || field == "icon" ? " or no " + field + " " + value.dump() : "");
}

namespace {

// One statement that returns no rows, its ?N bound in order to the numbers given, none bound as NULL; it must change
// exactly one row.
std::string change_one(sqlite3* db, const char* sql, std::initializer_list<std::optional<long long>> values) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db);
    int n = 0;
    for (const auto& v : values) {
        ++n;
        if (v) sqlite3_bind_int64(st, n, *v);
        else sqlite3_bind_null(st, n);
    }
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return sqlite3_errmsg(db);
    return sqlite3_changes(db) == 1 ? "" : "no such portafilter";
}

}  // namespace

std::optional<long> Database::add_portafilter(long weight_mg, long tolerance_mg) {
    if (!change_one(db_, "INSERT INTO portafilters (weight, weight_tolerance, recipe_index) VALUES (?1, ?2, NULL)", {weight_mg, tolerance_mg}).empty())
        return std::nullopt;
    return static_cast<long>(sqlite3_last_insert_rowid(db_));
}

std::string Database::update_portafilter(long id, long weight_mg, long tolerance_mg) {
    return change_one(db_, "UPDATE portafilters SET weight = ?1, weight_tolerance = ?2 WHERE portafilter_id = ?3", {weight_mg, tolerance_mg, id});
}

std::string Database::set_portafilter_recipe(long id, std::optional<int> recipe_index) {
    return change_one(db_, "UPDATE portafilters SET recipe_index = ?1 WHERE portafilter_id = ?2",
                      {recipe_index ? std::optional<long long>(*recipe_index) : std::nullopt, id});
}

std::string Database::remove_portafilter(long id) {
    return change_one(db_, "DELETE FROM portafilters WHERE portafilter_id = ?1", {id});
}

// MachineCounter::onMotorStopped @0x3b91f0 [firmware]: the run's time is the 100 ms ticks of its timer that fell in
// it, so truncated.
std::string Database::count_motor_run(double seconds) {
    const long tenths = static_cast<long>(std::floor(seconds * 10));
    return exec("INSERT INTO counters VALUES ('motorRunsCount', 1) ON CONFLICT(key) DO UPDATE SET value = value + 1;"
                "INSERT INTO counters VALUES ('motorTime100ms', " + std::to_string(tenths) + ") ON CONFLICT(key) DO UPDATE SET value = value + excluded.value;"
                "INSERT INTO counters VALUES ('discUsageTime100ms', " + std::to_string(tenths) + ") ON CONFLICT(key) DO UPDATE SET value = value + excluded.value;");
}

std::string Database::log_alert(AlertRow& row) {
    sqlite3_stmt* st = nullptr;
    const char* sql = "INSERT INTO alert_log (alert_type_id, alert_date_time, alert_details, alert_active, alert_uuid, alert_related_id) "
                      "VALUES (?1, ?2, ?3, ?4, ?5, ?6)";
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db_);
    sqlite3_bind_int(st, 1, row.type);
    sqlite3_bind_text(st, 2, row.time.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, row.details.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 4, row.active ? 1 : 0);
    sqlite3_bind_text(st, 5, row.uuid.c_str(), -1, SQLITE_TRANSIENT);
    if (row.related) sqlite3_bind_int64(st, 6, *row.related);
    else sqlite3_bind_null(st, 6);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return sqlite3_errmsg(db_);
    row.id = sqlite3_last_insert_rowid(db_);
    return "";
}

namespace {

std::vector<Database::AlertRow> alert_rows(const nlohmann::json& rows) {
    std::vector<Database::AlertRow> out;
    for (const auto& r : rows) {
        Database::AlertRow a;
        a.id = r.value("alert_id", 0LL);
        a.type = r.value("alert_type_id", 0);
        a.uuid = r["alert_uuid"].is_string() ? r["alert_uuid"].get<std::string>() : "";
        a.time = r["alert_date_time"].is_string() ? r["alert_date_time"].get<std::string>() : "";
        a.details = r["alert_details"].is_string() ? r["alert_details"].get<std::string>() : "";
        a.active = r.value("alert_active", 0) == 1;
        if (r["alert_related_id"].is_number_integer()) a.related = r["alert_related_id"].get<long long>();
        out.push_back(a);
    }
    return out;
}

constexpr const char* alert_columns =
    "alert_id, alert_type_id, CAST(alert_uuid AS TEXT) AS alert_uuid, alert_date_time, alert_details, alert_active, alert_related_id";

}  // namespace

std::vector<Database::AlertRow> Database::active_alerts() const {
    // The stock's query takes each type's row from a GROUP BY over rows ordered newest first, which SQLite answers
    // with the newest [live] (on the stock's own file, 2026-12-03); here that row is named outright.
    return alert_rows(rows(std::string("SELECT ") + alert_columns + " FROM alert_log WHERE alert_id IN "
                           "(SELECT MAX(alert_id) FROM alert_log GROUP BY alert_type_id) AND alert_active = 1 ORDER BY alert_type_id"));
}

std::vector<Database::AlertRow> Database::raised_alerts() const {
    return alert_rows(rows(std::string("SELECT ") + alert_columns + " FROM alert_log WHERE alert_active = 1 ORDER BY alert_id DESC"));
}

std::string Database::set_counter(const std::string& key, long long value) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO counters VALUES (?, ?)", -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db_);
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, value);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? "" : sqlite3_errmsg(db_);
}

std::string Database::set_machine_config(const std::string& key, const nlohmann::json& value) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO machine_config VALUES (?, ?)", -1, &st, nullptr) != SQLITE_OK) return sqlite3_errmsg(db_);
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    const std::string text = value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    sqlite3_bind_text(st, 2, text.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? "" : sqlite3_errmsg(db_);
}

std::string Database::log_event(int type, const std::optional<nlohmann::json>& details) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT INTO event_log (event_type_id, event_date_time, event_details) VALUES (?1, ?2, ?3)", -1, &st, nullptr) != SQLITE_OK)
        return sqlite3_errmsg(db_);
    sqlite3_bind_int(st, 1, type);
    const std::string now = now_utc(), text = details ? details->dump() : "";
    sqlite3_bind_text(st, 2, now.c_str(), -1, SQLITE_TRANSIENT);
    if (details) sqlite3_bind_text(st, 3, text.c_str(), -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(st, 3);
    const int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? "" : sqlite3_errmsg(db_);
}

nlohmann::json Database::events() const {
    return rows("SELECT event_id AS id, event_log.event_type_id AS type, event_type_name AS name, event_date_time AS time, "
                "event_details AS details FROM event_log LEFT JOIN event_types ON event_log.event_type_id = event_types.event_type_id "
                "ORDER BY event_id DESC");
}

namespace {

// The WHERE of cumulativeStatistic: each bound only when it is given, then grind_successfull == 1.
std::string between(const std::string& from, const std::string& to) {
    std::string w;
    if (!from.empty()) w += "grind_date_time >= ?1 AND ";
    if (!to.empty()) w += "grind_date_time <= ?2 AND ";
    return w + "grind_successfull == 1";
}

}  // namespace

nlohmann::json Database::grind_statistic(const std::string& from, const std::string& to) const {
    sqlite3_stmt* st = nullptr;
    const std::string sql = "SELECT COUNT(*), SUM(grind_duration), SUM(grind_weight) FROM grind_log WHERE " + between(from, to);
    nlohmann::json out = {{"count", 0}, {"duration_ms", 0}, {"weight_mg", 0}};
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return out;
    if (!from.empty()) sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT);
    if (!to.empty()) sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW)
        out = {{"count", sqlite3_column_int64(st, 0)}, {"duration_ms", sqlite3_column_int64(st, 1)}, {"weight_mg", sqlite3_column_int64(st, 2)}};
    sqlite3_finalize(st);
    return out;
}

nlohmann::json Database::recipe_statistics(const std::string& from, const std::string& to) const {
    sqlite3_stmt* st = nullptr;
    const std::string sql =
        "SELECT grind_log.recipe_data_id, recipe_mode_name, recipe_icon_name, recipe_coarseness, recipe_amount, count(), sum(grind_duration), "
        "avg(grind_duration), sum(grind_weight), avg(grind_weight) FROM grind_log LEFT JOIN recipe_data ON (grind_log.recipe_data_id = "
        "recipe_data.recipe_data_id) LEFT JOIN recipe_modes ON recipe_data.recipe_mode_id = recipe_modes.recipe_mode_id LEFT JOIN "
        "recipe_icons ON recipe_data.recipe_icon_id = recipe_icons.recipe_icon_id WHERE ( " + between(from, to) + ") GROUP BY grind_log.recipe_data_id";
    nlohmann::json out = nlohmann::json::array();
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return out;
    if (!from.empty()) sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT);
    if (!to.empty()) sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    auto text = [&](int c) { return sqlite3_column_type(st, c) == SQLITE_NULL ? nlohmann::json(nullptr) : nlohmann::json(reinterpret_cast<const char*>(sqlite3_column_text(st, c))); };
    while (sqlite3_step(st) == SQLITE_ROW)
        out.push_back({{"recipe_data_id", sqlite3_column_int64(st, 0)}, {"mode", text(1)}, {"icon", text(2)},
                       {"dd_um", sqlite3_column_int(st, 3)}, {"amount", sqlite3_column_int(st, 4)}, {"count", sqlite3_column_int64(st, 5)},
                       {"duration_sum_ms", sqlite3_column_int64(st, 6)}, {"duration_avg_ms", static_cast<long long>(sqlite3_column_double(st, 7))},
                       {"weight_sum_mg", sqlite3_column_int64(st, 8)}, {"weight_avg_mg", static_cast<long long>(sqlite3_column_double(st, 9))}});
    sqlite3_finalize(st);
    return out;
}

namespace {

// The stock's Storage::resetStorageToFactoryState for the E64 WS (GrinderType 5) [firmware], its rows as
// RecipeDataSql::resetToFactory and RecipeEntrySql::resetToFactory insert them (libNgxUi.so, the strings at 0x4a36f4,
// 0x4a374c, 0x4a37a4, 0x4a33e0 to 0x4a348c, 0x4a4198 to 0x4a4240; the switch on the grinder type picks them): two
// recipes by weight, 12 and 18 g, active; four by time, inactive. Settings: StorageSqliteImpl::resetSettingsToFactory's
// "DELETE FROM settings;" (its one row after, System.Language en_US, is left out, as ours is in English alone; its
// Cloud.State rows and Version are the cloud's and its schema's, not ours); our own Coffee.* rows are kept, so that the stock's data is never taken again.
// The logs and the portafilters emptied, as BrewEventsSql, GrindLogSql, PortafilterSql, AlertLogSql and EventLogSql do;
// machine_config and counters kept, as the stock keeps HsgConfig.json and machineCounters.json.
constexpr const char* factory = R"SQL(
DELETE FROM settings WHERE key NOT LIKE 'Coffee.%';
DELETE FROM grind_log; DELETE FROM portafilters; DELETE FROM alert_log; DELETE FROM event_log;
DELETE FROM recipe_entries; DELETE FROM recipe_data; DELETE FROM recipe_names;
INSERT INTO recipe_data (recipe_data_id, recipe_uuid, recipe_mode_id, recipe_amount, recipe_type_id, recipe_icon_id, recipe_coarseness, recipe_brew_time, recipe_brew_weight) VALUES
  ( 1, '404081d9-ce7b-40b6-8dff-5a24340582c2', 2, 12000, 1, 6, 100, 24000, 48000 ),
  ( 2, 'f31ca988-cc9e-487b-806b-a34c97ed187d', 2, 18000, 2, 4, 100, 24000, 48000 ),
  ( 3, '79a5eff2-7621-4844-8629-2ebead24bde5', 3, 10000, 1, 6, 100, 24000, 48000 ),
  ( 4, '5e22a834-e596-4366-9e64-92c046ea7884', 3, 3000, 1, 6,  50, 24000, 48000 ),
  ( 5, '939f7154-01b0-41a0-8ac3-6240a36a1bbb', 3, 3000, 1, 6,  50, 24000, 48000 ),
  ( 6, '99e2e62a-586e-4105-bcbf-c14587c39336', 3, 3000, 1, 6,  50, 24000, 48000 );
INSERT INTO recipe_entries (recipe_index, recipe_data_id, recipe_active, recipe_cpr_id) VALUES
  ( 1, 1, 1, 0 ), ( 2, 2, 1, 0 ), ( 3, 3, 0, 0 ), ( 4, 4, 0, 0 ), ( 5, 5, 0, 0 ), ( 6, 6, 0, 0 );
INSERT OR IGNORE INTO event_types VALUES (9, 'FactoryReset');
)SQL";

}  // namespace

std::string Database::factory_reset() {
    std::string e = exec(std::string("BEGIN;") + factory);
    // The stock's FactoryResetService raises its FactoryReset event (EventType 9) once the storage is reset.
    if (e.empty()) e = exec("INSERT INTO event_log (event_type_id, event_date_time) VALUES (9, '" + now_utc() + "'); COMMIT;");
    if (!e.empty()) exec("ROLLBACK;");
    return e;
}

}  // namespace coffee
