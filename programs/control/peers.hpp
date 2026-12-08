// Who may ask the control program what, over its socket. The socket is root:coffee
// 0660; the kernel says each client's uid (SO_PEERCRED), and the user it names is held to its own list here:
//
//   root            everything: the screen, and the tools run by hand
//   coffee-app      the web app: the state, the information and the panel menus' readings and changes, as its
//                   /api/control passes them on (../app/server.hpp); never a grind, a purge, a button, the screen's own,
//                   nor coffee-ares's or coffee-bookoo's own words
//   coffee-ares     the Data S's link: the settings and the state; of "ares", the link's word and an adjustment asked
//   coffee-bookoo   the Bookoo scale's link: the settings and the state; of "bookoo", the link's word, the scales found
//                   and a shot
//   anyone else     nothing
//
// The web app's /api/control is held to the same lists, so the two never differ.
#pragma once

#include <set>
#include <string>

#include <nlohmann/json.hpp>

namespace coffee::peers {

// The readings of the panel's menus the web app may ask for at /api/control.
inline const std::set<std::string> app_readings = {"grinds", "alert_history", "recipes", "portafilters", "settings", "counters", "time_zones",
                                                   "clock", "statistics", "shot_log", "service_log", "network", "network_diagnosis", "ares_requests"};

// Whether a change, {"do": D, ...}, is one of the web app's: those of the panel's menus (my decision, 2026-12-05: the web app
// drives the discs and never starts a grind). Of "ares", the screen's own: a person's answer to the machine's
// adjustment, the machine connected now paired, the paired one forgotten (my decision, 2026-12-06: pairing in the web
// app too, behind its admin's password); of "bookoo", the screen's own: a search for scales, a scale paired, the
// paired one forgotten (../../research/bookoo-link.md).
inline bool app_change(const nlohmann::json& request) {
    static const std::set<std::string> changes = {"tare", "select", "recipe", "recipe_dd_changed", "distance", "acknowledge", "dismiss",
                                                  "setting", "clock", "portafilter_scan", "portafilter", "portafilter_mask", "factory_reset",
                                                  "light", "loadcell_calibration", "disc_calibration", "disc_usage_reset", "statistics_reset",
                                                  "load_cell", "wifi_scan", "wifi_enabled", "wifi_connect", "wifi_reset", "ares", "bookoo"};
    if (!request.is_object() || !request.contains("do") || !request["do"].is_string() || request.contains("get")) return false;
    const auto what = request["do"].get<std::string>();
    if (!changes.contains(what)) return false;
    if (what == "ares")
        return (request.contains("answer") && request.size() <= 3) ||
               (request.size() == 2 && ((request.contains("pair") && request["pair"] == true) ||
                                        (request.contains("forget") && request["forget"] == true)));
    if (what == "bookoo")
        return request.size() == 2 && ((request.contains("search") && request["search"] == true) || request.contains("pair") ||
                                       (request.contains("forget") && request["forget"] == true));
    return true;
}

namespace detail {

inline bool reading(const nlohmann::json& request, std::initializer_list<const char*> names) {
    if (!request.is_object() || !request.contains("get") || !request["get"].is_string() || request.contains("do")) return false;
    const auto what = request["get"].get<std::string>();
    for (const char* n : names)
        if (what == n) return true;
    return false;
}

// {"do": WHAT, ...} with only KEYS beside "do", at least one of them.
inline bool only(const nlohmann::json& request, const char* what, std::initializer_list<const char*> keys) {
    if (!request.is_object() || !request.contains("do") || request["do"] != what || request.size() < 2) return false;
    for (const auto& [key, value] : request.items()) {
        if (key == "do") continue;
        bool known = false;
        for (const char* k : keys) known |= key == k;
        if (!known) return false;
    }
    return true;
}

}  // namespace detail

// Whether USER may make REQUEST of the control program.
inline bool allowed(const std::string& user, const nlohmann::json& request) {
    using namespace detail;
    if (user == "root") return true;
    if (user == "coffee-app")
        return app_change(request) || reading(request, {"state", "info"}) ||
               (request.is_object() && request.contains("get") && request["get"].is_string() && !request.contains("do") &&
                app_readings.contains(request["get"].get<std::string>()));
    if (user == "coffee-ares")
        return reading(request, {"settings", "state"}) || (only(request, "ares", {"link", "peer"}) && request.contains("link")) || only(request, "ares", {"adjustment"});
    if (user == "coffee-bookoo")
        return reading(request, {"settings", "state"}) || only(request, "bookoo", {"found", "searching"}) ||
               only(request, "bookoo", {"shot"}) ||
               (only(request, "bookoo", {"link", "scale", "weight_g", "timer_ms", "flow_gs", "battery", "brewing"}) && request.contains("link"));
    return false;
}

}  // namespace coffee::peers
