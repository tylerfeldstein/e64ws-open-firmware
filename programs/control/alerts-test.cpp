// The checks of the control program's alerts (alerts.hpp), the stock's AlertManager and AlertHistory, on a database
// of their own in /tmp. Exits 1 on any failure.
//
//   coffee-alerts-test

#include <cstdio>
#include <iostream>

#include <sqlite3.h>

#include "alerts.hpp"

using namespace coffee;

namespace {

int failures = 0;

void check(bool good, const std::string& what) {
    std::cout << (good ? "ok    " : "FAIL  ") << what << "\n";
    if (!good) ++failures;
}

std::string uuid_of(const nlohmann::json& list, const std::string& type) {
    for (const auto& a : list)
        if (a["type"] == type) return a["uuid"];
    return "";
}

std::string types(const nlohmann::json& list) {
    std::string s;
    for (const auto& a : list) s += (s.empty() ? "" : ",") + a["type"].get<std::string>() + (a["acknowledged"].get<bool>() ? "*" : "");
    return s;
}

const std::string path = "/tmp/coffee-alerts-test.db";

// The rows of alert_log WHERE ..., read on a connection of the check's own.
long long count(Database&, const std::string& where) {
    sqlite3* db = nullptr;
    long long n = -1;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK &&
        sqlite3_prepare_v2(db, ("SELECT COUNT(*) FROM alert_log WHERE " + where).c_str(), -1, &st, nullptr) == SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW)
        n = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(db);
    return n;
}

// The pop-up (updatePopupAlert @0x261734), on a database of its own.
void popups() {
    const std::string other = "/tmp/coffee-alerts-popup-test.db";
    for (const char* end : {"", "-wal", "-shm"}) std::remove((other + end).c_str());
    Database db;
    if (const auto e = db.open(other); !e.empty()) return check(false, "the pop-up's database: " + e);
    Alerts a(db);
    a.load();
    check(a.popup().is_null() && a.popups_count() == 0, "no alert: no pop-up");
    a.raise("HopperNotMounted");
    check(a.popup().is_null() && a.popups_count() == 0, "NoPopup: HopperNotMounted raised, no pop-up");
    a.grind_attempt();
    check(a.popup().is_object() && a.popup()["type"] == "HopperNotMounted" && a.popups_count() == 1,
          "PopupOnGrindAttempt: a grind attempt pops it up: " + a.popup().dump());
    const std::string hopper = a.popup()["uuid"];
    check(a.dismiss(hopper).empty() && a.popup().is_null() && a.active("HopperNotMounted"),
          "dismissed: no pop-up, still active (not AutoRemove)");
    a.raise("FastPortafilterSwapDetected");
    check(a.popup()["type"] == "FastPortafilterSwapDetected", "a raise that may pop up does");
    a.raise("AgsaTimeout");
    check(a.popup()["type"] == "AgsaTimeout" && a.popups_count() == 2, "the higher urgency wins, both counted: " + a.popup().dump());
    a.raise("Fan1Failure");
    check(a.popup()["type"] == "AgsaTimeout", "an equal urgency: the oldest stays");
    a.raise("InternetConnectionFailed");
    check(a.popups_count() == 3, "ConditionalPopup: not counted until allowed");
    a.set_conditional_popup(24, true);
    a.raise("DddFailed");
    check(a.popups_count() == 5 && a.popup()["type"] == "DddFailed", "allowed, it counts; High over Normal");
    const std::string swap = uuid_of(a.list(), "FastPortafilterSwapDetected");
    check(a.dismiss(swap).empty() && !a.active("FastPortafilterSwapDetected"), "AutoRemove: dismissed, it is revoked");
    a.acknowledge(uuid_of(a.list(), "DddFailed"));
    check(a.popup()["type"] == "AgsaTimeout", "acknowledged: its pop-up goes, the next takes it");
    check(a.popup()["flags"] == 0 && !a.dismiss("{nope}").empty(), "its flags given; an unknown uuid refused");
    // A case that must fail: a pop-up that was dismissed must not come back by itself.
    a.dismiss(uuid_of(a.list(), "AgsaTimeout"));
    check(a.popup()["type"] != "AgsaTimeout", "dismissed, it does not come back: " + a.popup().dump());
    for (const char* end : {"", "-wal", "-shm"}) std::remove((other + end).c_str());
}

}  // namespace

int main() {
    for (const char* end : {"", "-wal", "-shm"}) std::remove((path + end).c_str());
    Database db;
    if (const auto e = db.open(path); !e.empty()) return std::cerr << "database: " << e << "\n", 1;

    check(alert_type("UnreliableGbwOperation") && alert_type("UnreliableGbwOperation")->id == 32 && alert_of(2).name == std::string("FanFailure") &&
              static_cast<int>(alert_of(2).urgency) == 2 && alert_type(4)->urgency == Urgency::Highest,
          "the stock's numbers: UnreliableGbwOperation 32, FanFailure 2 with no record and Normal, System configuration Highest");

    Alerts a(db);
    a.load();
    check(a.list().empty() && a.urgency() == Urgency::NoUrgency, "an empty log: no alert, no urgency");

    check(a.raise("UnreliableGbwOperation").empty() && types(a.list()) == "UnreliableGbwOperation" && a.urgency() == Urgency::Low,
          "a raise lists it, Low: " + types(a.list()));
    const std::string first = uuid_of(a.list(), "UnreliableGbwOperation");
    check(first.size() == 38 && first.front() == '{' && first.back() == '}', "its uuid as QUuid writes it: " + first);
    const std::string time = a.list()[0]["time"];
    check(time.size() == 20 && time[10] == 'T' && time.back() == 'Z', "its time in UTC, Qt::ISODate: " + time);
    check(a.raise("UnreliableGbwOperation").empty() && a.list().size() == 1 && uuid_of(a.list(), "UnreliableGbwOperation") == first,
          "raised again while active: still one, the same");
    check(count(db, "1") == 0, "NoDatabaseLog: nothing written to alert_log");
    a.raise("FastPortafilterSwapDetected");
    check(types(a.list()) == "FastPortafilterSwapDetected,UnreliableGbwOperation", "the newest first: " + types(a.list()));
    check(a.raise("Ntc1Failed").empty() && count(db, "alert_type_id = 11 AND alert_active = 1 AND alert_related_id IS NULL") == 1,
          "a logged type's raise is written, active");
    check(a.urgency() == Urgency::Normal, "the urgency the highest: Normal");

    const std::string ntc = uuid_of(a.list(), "Ntc1Failed");
    check(a.acknowledge(ntc).empty() && types(a.list()) == "Ntc1Failed*,FastPortafilterSwapDetected,UnreliableGbwOperation" &&
              a.urgency() == Urgency::Low,
          "acknowledged: still listed, no longer in the urgency: " + types(a.list()));
    check(!a.acknowledge(ntc).empty(), "acknowledged twice: refused");
    check(!a.acknowledge("{00000000-0000-0000-0000-000000000000}").empty(), "an alert not active: refused");
    check(a.acknowledge(first).empty() && types(a.list()) == "Ntc1Failed*,FastPortafilterSwapDetected",
          "AutoRemove: acknowledged, it is revoked: " + types(a.list()));
    check(a.raise("UnreliableGbwOperation").empty() && uuid_of(a.list(), "UnreliableGbwOperation") != first,
          "and can be raised again, a new alert");
    check(a.revoke("Ntc1Failed").empty() && !a.active("Ntc1Failed") &&
              count(db, "alert_type_id = 11 AND alert_active = 0 AND alert_related_id = (SELECT alert_id FROM alert_log WHERE alert_type_id = 11 AND alert_active = 1)") == 1,
          "a revocation is written, inactive, its raise named");
    check(a.revoke("Ntc1Failed").empty() && count(db, "alert_type_id = 11") == 2, "revoked again: nothing written");
    check(!a.raise("NoSuchAlert").empty() && !a.active("NoSuchAlert"), "a type the stock does not have is refused");

    a.raise("DddFailed");
    a.raise("EspAliveFailed");
    Alerts b(db);
    b.load();
    check(types(b.list()) == "DddFailed,EspAliveFailed" && b.urgency() == Urgency::High,
          "after a start: the logged active alerts, unacknowledged, in the type's order: " + types(b.list()));
    b.acknowledge(uuid_of(b.list(), "DddFailed"));
    Alerts c(db);
    c.load();
    check(types(c.list()) == "DddFailed,EspAliveFailed", "an acknowledgement is not kept over a start");

    a.acknowledge_all();
    check(types(a.list()) == "EspAliveFailed*,DddFailed*" && a.urgency() == Urgency::NoUrgency,
          "Acknowledge All: each acknowledged, the AutoRemove ones revoked: " + types(a.list()));

    // The history: 101 raises of EspSdioFailed, the newest group first.
    for (int i = 0; i < 101; ++i) {
        Database::AlertRow r;
        r.type = 22;
        r.uuid = "{sdio-" + std::to_string(i) + "}";
        r.active = true;
        db.log_alert(r);
    }
    Database::AlertRow fan;
    fan.type = 2;
    fan.uuid = "{fan}";
    fan.time = "2026-04-02T18:19:32Z";
    fan.active = true;
    db.log_alert(fan);
    const auto h = a.history();
    check(h.size() == 5 && h[0]["type"] == "FanFailure" && h[1]["type"] == "EspSdioFailed" && h[2]["type"] == "EspAliveFailed" &&
              h[3]["type"] == "DddFailed" && h[4]["type"] == "Ntc1Failed",
          "the groups, by type, the newest first: " + h.dump().substr(0, 200));
    check(h[1]["alerts"].size() == 99 && h[1]["skipped"] == true && h[1]["alerts"][0]["uuid"] == "{sdio-100}",
          "a group keeps its 99 newest, and says it had more");
    check(h[4]["alerts"].size() == 1 && h[4]["skipped"] == false && h[0]["alerts"][0]["time"] == "2026-04-02T18:19:32Z",
          "a revocation is not in the history; a raise's time is kept");

    popups();

    // The cases that must fail: a log that cannot be written raises nothing.
    db.exec("DROP TABLE alert_log;");
    check(!a.raise("AgsaTimeout").empty() && !a.active("AgsaTimeout"), "an alert whose row cannot be written is not raised");
    check(a.raise("PfHolderTouchedAtPurgeGrindStart").empty() && a.active("PfHolderTouchedAtPurgeGrindStart"),
          "and one that is not logged still is");

    std::remove(path.c_str());
    return failures ? 1 : 0;
}
