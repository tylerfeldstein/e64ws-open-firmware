// Our database: SQLite, one file, owned by the control program. Its tables are the stock's own (HsgSqlite.db at
// schema version 31 [live] 2026-12-03, the decompiled stock's notes/settings-calibration-storage.md 3), so that every
// value keeps the stock's meaning and unit (grinding-2.md 7): recipe_amount in mg by weight and ms by time,
// recipe_coarseness in whole µm, grind_ddd in tenths of a µm. Left out: the cloud's settings and grind by shot's
// tables [my decision, 2026-12-03]. Added: machine_config, the stock's HsgConfig.json one key a row, its value as JSON text;
// and counters, the stock's machineCounters.json.
//
// At its first start on a grinder the database takes the stock's recipes, portafilters, settings, logs, machine
// configuration and counters once, read-only [my decision, 2026-11-27].
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

struct sqlite3;

namespace coffee {

// Our schema's version, in settings as Coffee.SchemaVersion.
constexpr int schema_version = 1;

// A random uuid, version 4, as the stock's QUuid::createUuid makes them, without braces.
std::string new_uuid();
// Now, in UTC, as Qt::ISODate writes it: "2026-12-03T21:21:13Z".
std::string now_utc();

class Database {
public:
    // Opens or creates the file, and brings it to our schema. Empty when done, else what went wrong.
    std::string open(const std::string& path);
    ~Database();

    // Whether the stock's data has been taken, and when.
    std::optional<std::string> imported() const;
    // Takes the stock's data from `stock_dir` (its /db, mounted read-only), once: refused when it has been taken.
    // The stock's file is in WAL mode and its newest rows are in its -wal: both are copied into `work_dir` first and
    // read from there, so nothing of the stock's is ever opened for writing. All of it in one transaction. Empty when
    // done, else what went wrong, nothing taken.
    std::string import_stock(const std::string& stock_dir, const std::string& work_dir);

    // The recipes in their order, each with its mode, amount, type, icon, distance, brew time and weight.
    nlohmann::json recipes() const;
    // The portafilters in the stock's order, by portafilter_id (PortafilterSql::list [firmware]).
    nlohmann::json portafilters() const;
    // The stock's IPortafilterStorage, as PortafilterSql writes it [firmware]: a new portafilter with no recipe, its
    // id or none; one's weight and tolerance; its recipe index, or none; its removal. Empty when written, else what
    // went wrong.
    std::optional<long> add_portafilter(long weight_mg, long tolerance_mg);
    std::string update_portafilter(long id, long weight_mg, long tolerance_mg);
    std::string set_portafilter_recipe(long id, std::optional<int> recipe_index);
    std::string remove_portafilter(long id);
    // Every setting but those that hold a password or a sign-in, whose values are never given out: those say "set".
    nlohmann::json settings() const;
    std::optional<std::string> setting(const std::string& key) const;
    // Sets one setting; empty when written, else what went wrong.
    std::string set_setting(const std::string& key, const std::string& value);
    // Sets one field of a recipe, in the stock's units: "active" 0 or 1, "mode" a name of recipe_modes, "type" one of
    // recipe_types, "icon" one of recipe_icons, "amount" in mg or ms, "coarseness" in µm, "brew_weight" in mg, "name" ours, empty for none. Empty when written, else what went wrong; the caller checks the value's range.
    std::string set_recipe(int index, const std::string& field, const nlohmann::json& value);
    // A value of the machine configuration, as JSON.
    std::optional<nlohmann::json> machine_config(const std::string& key) const;
    nlohmann::json counters() const;

    // One grind of a recipe, in the stock's grind_log and its units (settings-calibration-storage.md): the distance
    // in tenths of a µm, the motor's time in ms, the weight in mg, the trigger 1 StartButton, 2 PortafilterSwitch or
    // 3 PortafilterDetection. Its uuid is made here, its time is now. Empty when written, else what went wrong.
    struct GrindRow {
        int recipe_index = 0;
        int ddd = 0, duration_ms = 0, weight_mg = 0, trigger = 1;
        bool successful = false;
    };
    std::string log_grind(const GrindRow& row);
    // The last `n` rows of grind_log, newest first.
    nlohmann::json grind_log(int n) const;
    // One run of the grind motor in the stock's counters (machineCounters.json): motorRunsCount by one, and
    // motorTime100ms and discUsageTime100ms by its time.
    std::string count_motor_run(double seconds);
    // One counter of machineCounters.json set outright: discUsageTime100ms to 0 at its reset, powerOnCycles at a
    // start. Empty when written, else what went wrong.
    std::string set_counter(const std::string& key, long long value);
    // A value of the machine configuration written, as the stock's MachineConfig::saveConfig writes HsgConfig.json:
    // the load cell's gbwAdcToWeightC0 and gbwAdcToWeightC1 after a calibration. Empty when written.
    std::string set_machine_config(const std::string& key, const nlohmann::json& value);

    // The service log, the stock's event_log (EventLogSql::insert @0x42a038 [firmware]): the type's number
    // (NgxSqliteTypes::EventType, 1 GrinderStartUp to 14 LoadcellGbwResolutionChange), now in UTC as Qt::ISODate, and
    // the details as JsonSerializer writes them, compact JSON with "@type" first; NULL when there are none. Empty when
    // written, else what went wrong.
    std::string log_event(int type, const std::optional<nlohmann::json>& details);
    // EventLogSql::createLogList @0x429ddc: every row, newest first, with its type's name.
    nlohmann::json events() const;
    // GrindLogSql::cumulativeStatistic @0x42e38c: the successful grinds from `from` to `to` (ISO UTC, compared as
    // text; an empty bound is none): {"count", "duration_ms", "weight_mg"}.
    nlohmann::json grind_statistic(const std::string& from, const std::string& to) const;
    // GrindLogSql::cumulativeRecipeStatistics @0x43120c: the same, by recipe_data_id, with the recipe's mode, icon,
    // distance and amount, the sums and the averages truncated, in the GROUP BY's order.
    nlohmann::json recipe_statistics(const std::string& from, const std::string& to) const;

    // One row of the stock's alert_log, as AlertLogSql::setAlert @0x42472c writes it [firmware]: the type's number
    // (NgxSqliteTypes::AlertType), the uuid as QUuid::toString gives it ("{…}"), the time in UTC as Qt::ISODate
    // ("2026-11-26T00:29:11Z", empty when the stock's clock was not known), the details (empty in every row the
    // stock has written [live]), whether it was raised (1) or revoked (0), and a revocation's raise.
    struct AlertRow {
        long long id = 0;
        int type = 0;
        std::string uuid, time, details;
        bool active = false;
        std::optional<long long> related;
    };
    // Writes ROW, its alert_id set. Empty when written, else what went wrong.
    std::string log_alert(AlertRow& row);
    // AlertLogSql::getActiveAlerts @0x425a0c: of each type, its newest row, when it is a raise; in the type's order.
    std::vector<AlertRow> active_alerts() const;
    // Every raise, newest first: what AlertHistory reads (AlertLogSql::getAlertRange @0x425410, alert_active = 1).
    std::vector<AlertRow> raised_alerts() const;

    // The stock's factory reset of its storage, for the E64 WS (FactoryResetService::resetToFactoryState, Storage::
    // resetStorageToFactoryState [firmware]): the settings to the stock's default, ours kept; the stock's six factory
    // recipes; no portafilters; the grind, alert and event logs emptied, then a FactoryReset event logged. The machine
    // configuration and counters are kept. One transaction: empty when done, else what went wrong, nothing changed.
    std::string factory_reset();

    // Runs SQL that returns no rows; for the checks and for later items.
    std::string exec(const std::string& sql);

private:
    nlohmann::json rows(const std::string& sql) const;
    sqlite3* db_ = nullptr;
};

}  // namespace coffee
