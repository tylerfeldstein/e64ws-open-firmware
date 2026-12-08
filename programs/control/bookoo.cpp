// Grind by Sync with a Bookoo scale (../../research/bookoo-link.md): coffee-bookoo's word on the scale, the search for scales
// and a scale paired, and each shot turned into its recipe's next distance by the stock's rule (../grinding/gbs.hpp).
// The espresso machine knows nothing of it [my decision, 2026-12-05]; the Wendougee link (control.cpp, ares) is apart.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iostream>

#include "../grinding/gbs.hpp"
#include "control.hpp"

namespace coffee {

namespace {

const char* const links[] = {"disabled", "none", "away", "connecting", "connected", "searching"};

// A recipe's Grind by Sync, kept as JSON in recipe_entries.recipe_gbs_data: {"gbsMode":1,"algo":{...}}, gbsMode 1
// the stock's StandardGbs [firmware: grinding.md 5, the recipe state's gbsMode]; anything else, the stock's own blob
// included, is none.
nlohmann::json gbs_data_of(const nlohmann::json& recipe) {
    if (!recipe.contains("gbs_data") || !recipe["gbs_data"].is_string()) return nlohmann::json::object();
    auto j = nlohmann::json::parse(recipe["gbs_data"].get<std::string>(), nullptr, false);
    return j.is_object() ? j : nlohmann::json::object();
}

}  // namespace

bool Control::recipe_gbs_on(const nlohmann::json& recipe) {
    const auto d = gbs_data_of(recipe);
    return d.contains("gbsMode") && d["gbsMode"] == 1;
}

nlohmann::json Control::bookoo_state() const {
    const bool heard = bookoo_said_ms_ >= 0 && now_ms() - bookoo_said_ms_ <= bookoo_quiet_ms;
    nlohmann::json b = bookoo_values_;
    b["link"] = heard ? bookoo_link_ : "off";
    b["search"] = bookoo_search_ms_ >= 0 && now_ms() - bookoo_search_ms_ < 1500;
    b["searching"] = heard && bookoo_link_ == "searching";
    b["found"] = bookoo_found_;
    b["scale"] = database_.setting("Bookoo.Scale").value_or("");
    b["gbs"] = setting_on("Bookoo.GbsEnabled");
    b["pending"] = bookoo_pending_;
    b["last_shot"] = bookoo_last_shot_;
    return b;
}

nlohmann::json Control::bookoo(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    // The screen's: a search for scales; a scale of those found paired; the paired one forgotten.
    if (request.value("search", false)) {
        bookoo_search_ms_ = now_ms();
        bookoo_found_ = nlohmann::json::array();
        return {{"ok", true}};
    }
    if (request.contains("pair")) {
        const auto& p = request["pair"];
        if (!p.is_object() || !p["address"].is_string() || !p["type"].is_number_integer() || !p["name"].is_string())
            return refuse("pair needs address, type and name");
        const std::string value = p["address"].get<std::string>() + " " + std::to_string(p["type"].get<int>()) + " " + p["name"].get<std::string>();
        auto r = handle_one({{"do", "setting"}, {"key", "Bookoo.Scale"}, {"value", value}});
        if (!r.value("ok", false)) return r;
        bookoo_values_ = nlohmann::json::object();
        return {{"ok", true}, {"scale", value}};
    }
    if (request.value("forget", false)) {
        auto r = handle_one({{"do", "setting"}, {"key", "Bookoo.Scale"}, {"value", ""}});
        bookoo_values_ = nlohmann::json::object();
        return r;
    }
    // coffee-bookoo's: the scales a search found; a shot; how the link stands with the scale's values.
    if (request.contains("found")) {
        if (!request["found"].is_array()) return refuse("found takes a list");
        bookoo_found_ = nlohmann::json::array();
        for (const auto& f : request["found"])
            if (f.is_object() && f["address"].is_string() && f["type"].is_number_integer() && f["name"].is_string() && bookoo_found_.size() < 16)
                bookoo_found_.push_back({{"address", f["address"]}, {"type", f["type"]}, {"name", f["name"]}, {"rssi", f.value("rssi", 0)}});
        return {{"ok", true}};
    }
    if (request.contains("shot")) {
        const auto& s = request["shot"];
        if (!s.is_object() || !s["brew_ms"].is_number_integer() || !s["weight_mg"].is_number_integer() || s["brew_ms"].get<long>() < 0 ||
            s["brew_ms"].get<long>() > 600000 || s["weight_mg"].get<long>() < 0 || s["weight_mg"].get<long>() > 2000000)
            return refuse("a shot needs brew_ms (0 to 600000) and weight_mg (0 to 2000000)");
        // Only the paired scale's: coffee-bookoo connects to no other and says whose shot it is; a shot from
        // another address is refused, and the dose it would have taken still waits.
        const std::string paired = database_.setting("Bookoo.Scale").value_or("").substr(0, 17);
        if (paired.empty()) return refuse("no scale is paired");
        std::string from = s.contains("scale") && s["scale"].is_string() ? s["scale"].get<std::string>() : "";
        std::transform(from.begin(), from.end(), from.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
        if (from != paired) return refuse("not from the paired scale, " + paired);
        bookoo_shot(s["brew_ms"].get<long>(), s["weight_mg"].get<long>(), s.value("end", ""));
        return {{"ok", true}, {"gbs", bookoo_last_shot_}};
    }
    const std::string link = request.value("link", "");
    if (std::find(std::begin(links), std::end(links), link) == std::end(links))
        return refuse("bookoo needs link: disabled, none, away, connecting, connected or searching; found; a shot; search; pair; or forget");
    bookoo_link_ = link;
    bookoo_said_ms_ = now_ms();
    nlohmann::json v = nlohmann::json::object();
    if (link == "connected") {
        for (const char* k : {"weight_g", "timer_ms", "flow_gs", "battery", "brewing"})
            if (request.contains(k) && (request[k].is_number() || request[k].is_boolean())) v[k] = request[k];
    }
    bookoo_values_ = v;
    return {{"ok", true}};
}

// A dose ground, a recipe's routine that put out coffee (routine_ended): with Grind by Sync on, the scale's and the
// recipe's, the brew it waits for (the stock's PendingBrewInfo, grinding.md 5), the recipe and the distance its dose was
// ground at, in place of any before. A purge, a grind by hand or a routine that put out nothing leaves it as it was.
void Control::bookoo_dose(int recipe) {
    bookoo_pending_ = nullptr;
    if (!setting_on("Bookoo.GbsEnabled")) return;
    for (const auto& r : database_.recipes()) {
        if (r.value("recipe_index", 0) != recipe || !recipe_gbs_on(r)) continue;
        const auto d = distance_dum();
        if (!d) return;
        bookoo_pending_ = {{"recipe", recipe}, {"dd_um", rounded(*d / 10.0, 0.1)}, {"at", now_utc()}};
    }
}

// One shot from the scale: its recipe's next distance by the stock's rule, cut to Bookoo.MaxChangeUm, in whole µm
// within the stock's range, set as a user's change of it on the recipe's screen
// is. What became of it is said in its "state": "applied"; "kept" when the rule moves nothing (the brew within the
// tolerance, or straight after a jump); "ignored" with why. Every shot is a line of bookoo-shots.jsonl.
void Control::bookoo_shot(long brew_ms, long weight_mg, const std::string& end) {
    auto& s = bookoo_last_shot_;
    s = {{"at", now_utc()}, {"brew_s", brew_ms / 1000.0}, {"weight_g", weight_mg / 1000.0}, {"end", end}, {"state", "ignored"}};
    const auto done = [&](const std::string& why) {
        if (!why.empty()) s["why"] = why;
        nlohmann::json line = s;
        record(bookoo_log_, line);
        std::cout << "control = a shot from the scale: " << s.dump() << std::endl;
    };
    if (!setting_on("Bookoo.GbsEnabled")) return done("Grind by Sync with the scale is off");
    if (!bookoo_pending_.is_object()) return done("no recipe with Grind by Sync was ground for it");
    // GbsService::receivedBrewEvent drops a brew of 10 s or less (brewEventDroppedDueToBrewDuration) [firmware]; the
    // dose still waits for its shot, a short one being a flush or a false start more often than the dose's.
    if (brew_ms <= long(gbs::shortest_brew_s * 1000)) return done("10 s or shorter");
    const auto pending = bookoo_pending_;
    bookoo_pending_ = nullptr;  // one shot for each dose
    const int recipe = pending["recipe"];
    s["recipe"] = recipe;
    nlohmann::json r;
    for (const auto& x : database_.recipes())
        if (x.value("recipe_index", 0) == recipe) r = x;
    if (!r.is_object() || !recipe_gbs_on(r)) return done("its recipe has no Grind by Sync now");
    if (!r["brew_time_ms"].is_number() || !r["coarseness_um"].is_number()) return done("its recipe has no brew time");
    auto data = gbs_data_of(r);
    auto algo = gbs::State::from_json(data.value("algo", nlohmann::json::object()));
    const double target_s = r["brew_time_ms"].get<double>() / 1000.0, dd_um = pending["dd_um"].get<double>();
    const double tolerance_s = setting_whole("Gbs.Algo.PreventAgsaBrewtimeRange_ms") / 1000.0;
    const auto result = gbs::adjust(algo, brew_ms / 1000.0, target_s, dd_um, tolerance_s);
    data["algo"] = algo.to_json();
    database_.set_recipe(recipe, "gbs", data.dump());
    const long from = std::lround(r["coarseness_um"].get<double>());
    s["target_s"] = target_s;
    s["ground_um"] = dd_um;
    s["mode"] = result.mode;
    s["from_um"] = from;
    if (!result.moved) {
        s["state"] = "kept";
        return done("");
    }
    const long most_by = setting_whole("Bookoo.MaxChangeUm");
    const long wanted = std::lround(result.dd_um);
    const long least = std::max<long>(dd_range_least_um, limit_lower_um()), most = std::min<long>(dd_range_most_um, limit_upper_um);
    const long to = std::clamp(std::clamp(wanted, from - most_by, from + most_by), least, most);
    s["rule_um"] = rounded(result.dd_um, 0.1);
    s["to_um"] = to;
    if (to == from) {
        s["state"] = "kept";
        return done("");
    }
    // The grind time with it, by time: on the E64 WS (isHsgFamily) the stock says at GbS's enabling that "the system
    // will self-adjust the grind time" (RecipeSettingsScreen.qml, idGbsAutoGrindInfoScreen, HNGX-457) [firmware].
    auto a = handle_one({{"do", "recipe"}, {"recipe", recipe}, {"field", "coarseness"}, {"value", to}, {"adjust_time", true}});
    if (!a.value("ok", false)) return done(a.value("error", "the recipe's distance was refused"));
    // Driven to at once, as the stock's processRecipeChangeTimeout drives to a distance its GbS gave, whatever
    // Agsa.AgsaUponRecipeChange says: the next dose is ground there, not first driven (change_recipe_dd's by_sync).
    change_recipe_dd(recipe, true);
    s["state"] = "applied";
    done("");
}

}  // namespace coffee
