// The control program's records (control.hpp): the stock's MachineCounter, StatisticsManager and the reset of the
// discs' usage, over our database's counters, grind_log and event_log [firmware]
// (the decompiled stock's application/by-namespace/MachineCounter.c, StatisticsManager.c, ServiceEventManager.c).

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iostream>

#include "control.hpp"

namespace coffee {

namespace {

// The discs' life: 250 hours of grinding, in tenths of a second; the health shown is the used share, kept within 1 %
// and 100 % [firmware].
constexpr double disc_life_100ms = 9000000;

// A local time as UTC in the form the logs keep, "yyyy-mm-ddThh:mm:ssZ".
std::string utc_of(std::time_t t) {
    std::tm u{};
    gmtime_r(&t, &u);
    char out[24];
    std::strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &u);
    return out;
}

// The start of today, of this week (its Monday) or of this month, on the board's own clock and zone.
std::time_t local_start(int timeframe) {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_r(&now, &t);
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_isdst = -1;
    if (timeframe == 2) t.tm_mday -= (t.tm_wday + 6) % 7;
    if (timeframe == 3) t.tm_mday = 1;
    return std::mktime(&t);
}

}  // namespace

// MachineCounter's start: powerOnCycles one more. Its onTimeSecs is counted in memory only: the stock's file has no
// such key [live].
void Control::count_power_on() {
    const auto c = database_.counters();
    const long long n = c.contains("powerOnCycles") && c["powerOnCycles"].is_number_integer() ? c["powerOnCycles"].get<long long>() : 0;
    if (const auto e = database_.set_counter("powerOnCycles", n + 1); !e.empty()) std::cout << "control = counters: " << e << std::endl;
}

nlohmann::json Control::counters() const {
    nlohmann::json c = database_.counters();
    const double usage = c.contains("discUsageTime100ms") && c["discUsageTime100ms"].is_number() ? c["discUsageTime100ms"].get<double>() : 0;
    return {{"ok", true},
            {"counters", c},
            {"on_time_s", (now_ms() - started_ms_) / 1000},
            {"disc_health", std::clamp(usage / disc_life_100ms, 0.01, 1.0)},
            {"disc_life_100ms", static_cast<long long>(disc_life_100ms)}};
}

// resetDiscUsage: refused when it is 0 already; else 0, and the service event DiscUsageReset (8) with the old value.
std::string Control::disc_usage_reset() {
    const auto c = database_.counters();
    const long long old = c.contains("discUsageTime100ms") && c["discUsageTime100ms"].is_number_integer() ? c["discUsageTime100ms"].get<long long>() : 0;
    if (old == 0) return "the discs' usage is 0 already";
    if (const auto e = database_.set_counter("discUsageTime100ms", 0); !e.empty()) return e;
    return database_.log_event(8, nlohmann::json{{"@type", "DiscUsageReset"}, {"oldDiscUsage100ms", old}});
}

// StatisticsManager::load: today, from local midnight but not before the reset; the total, from the reset
// (Statistics.Reset.TimeStamp, else 1970) to now; and the recipes' over the chosen timeframe: 0 since the reset,
// 1 today, 2 this week from its Monday, 3 this month, none before the reset. Successful grinds only.
nlohmann::json Control::statistics(int timeframe) const {
    const std::string reset = database_.setting("Statistics.Reset.TimeStamp").value_or("");
    const std::string now = utc_of(std::time(nullptr) + 1);
    auto from = [&](int t) {
        if (t == 0) return reset;
        const std::string start = utc_of(local_start(t));
        return reset > start ? reset : start;
    };
    return {{"ok", true},
            {"today", database_.grind_statistic(from(1), now)},
            {"total", database_.grind_statistic(reset, now)},
            {"reset", reset.empty() ? nlohmann::json(nullptr) : nlohmann::json(reset)},
            {"timeframe", timeframe},
            {"from", from(timeframe)},
            {"recipes", database_.recipe_statistics(from(timeframe), now)}};
}

}  // namespace coffee
