// The checks of settings.cpp's screens and of the standby and the backlight (standby.hpp) (test.hpp), as the stock's
// SettingsMenu.qml, StandbySettingsScreen.qml, BrightnessManager and StandbyController drive them.
#include "test.hpp"

#include <filesystem>
#include <fstream>

#include "../board/board.hpp"
#include "screens.hpp"
#include "standby.hpp"

namespace coffee::bench {

namespace {

// The row titled ROW selected, from the top of the screen in front; false when there is none.
bool to_row(Ui& ui, const std::string& row) {
    ui.turn(-80);
    for (int i = 0; i < 80; ++i) {
        if (has(ui.menus().text(), "> " + row)) return true;
        ui.turn(+1);
    }
    return false;
}

bool asked(const Menus& m, const std::string& request) {
    for (const auto& a : m.asked)
        if (a == request) return true;
    return false;
}

std::string read(const std::string& path) {
    std::ifstream in(path);
    std::string s;
    std::getline(in, s);
    return s;
}

void backlight_device() {
    namespace fs = std::filesystem;
    const std::string tree = "/tmp/backlight-tree";
    fs::remove_all(tree);
    fs::create_directories(tree + "/sys/class/backlight/backlight");
    fs::create_directories(tree + "/sys/class/backlight/other");
    std::ofstream(tree + "/sys/class/backlight/backlight/brightness") << "7\n";
    std::ofstream(tree + "/sys/class/backlight/backlight/bl_power") << "0\n";
    const std::string saved = root;
    root = tree;
    Backlight b;
    check(b.open() && b.path() == "/sys/class/backlight/backlight", "the backlight is found by its name, not by order: " + b.path());
    check(b.set_brightness(9) && read(tree + "/sys/class/backlight/backlight/brightness") == "7", "a level over 7 is written as 7");
    check(b.set_brightness(0) && read(tree + "/sys/class/backlight/backlight/brightness") == "1", "under 1 as 1");
    check(b.set_brightness(5) && b.brightness() == 5 && read(tree + "/sys/class/backlight/backlight/brightness") == "5", "5 as 5");
    std::ofstream(tree + "/sys/class/backlight/backlight/brightness") << "x";
    check(b.set_brightness(5) && read(tree + "/sys/class/backlight/backlight/brightness") == "x",
          "the same level is not written again (setBrightness writes only a change)");
    check(b.set_power(false) && read(tree + "/sys/class/backlight/backlight/bl_power") == "1", "power off writes bl_power 1");
    check(b.set_power(true) && read(tree + "/sys/class/backlight/backlight/bl_power") == "0", "power on writes 0");
    fs::remove_all(tree + "/sys/class/backlight/backlight");
    Backlight none;
    check(!none.open() && !none.set_power(true) && !none.set_brightness(5), "a board without one named backlight: none, and nothing written");
    root = saved;
    fs::remove_all(tree);

    check(stored_brightness(std::nullopt) == 7 && stored_brightness(std::string("")) == 7, "reloadBrightness: none stored, the most, 7");
    check(stored_brightness(std::string("5")) == 5 && stored_brightness(std::string("12")) == 7 && stored_brightness(std::string("x")) == 7,
          "a stored 5 is 5; 12 is clamped to 7; a text not a number is 7");
}

void controller() {
    Standby s;
    std::vector<bool> said;
    s.changed = [&](bool on) { said.push_back(on); };
    s.set_time(180, 1000);
    s.tick(1000 + 179999);
    check(!s.active() && said.empty(), "the standby time not yet over: awake");
    s.tick(1000 + 180000);
    check(s.active() && said == std::vector<bool>{true}, "180 s after it started: standby");
    s.tick(1000 + 999999);
    check(said.size() == 1, "said once");
    s.press(2000000);
    check(!s.active() && said == std::vector<bool>{true, false}, "a press wakes it");
    s.block(true, 2000000 + 1000);
    s.tick(2000000 + 180000);
    check(!s.active(), "the time over while a blocked state holds: awake");
    s.block(false, 2000000 + 200000);
    s.tick(2000000 + 359999);
    check(!s.active(), "the timer started again at that timeout");
    s.tick(2000000 + 360000);
    check(s.active(), "and runs out with nothing blocking");
    s.block(true, 2400000);
    check(!s.active(), "a block that starts wakes it (a grind started by a portafilter)");
    s.block(false, 2400001);
    s.set_time(1800, 2400002);
    s.tick(2400000 + 180000);
    check(s.active(), "a new standby time takes effect at the timer's next start, as setStandbyTime's interval does");
}

}  // namespace

void settings_menus(Ui& ui, const std::string& out) {
    backlight_device();
    controller();

    Menus& m = ui.menus();
    if (m.open()) m.leave_menu();
    const nlohmann::json saved_settings = ui.menu_data().settings;
    clock_ms += 1000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    ui.menu_data().settings = {{"System.SetupWizard.State", "Completed"}};
    std::vector<int> levels;
    std::vector<bool> powers;
    ui.brightness = [&](int l) { levels.push_back(l); };
    ui.backlight_on = [&](bool on) { powers.push_back(on); };
    ui.update(s, clock_ms);

    // SettingsMenu as the panel's default role sees it, every setting unset.
    m.open_settings(clock_ms);
    const std::string all = [&] {
        std::string t = m.text();
        return t;
    }();
    check(has(all, "GENERAL SETTINGS\n> Welcome Name\n  Date = ") && has(all, "Time Display Format = 24 H\n  Time = ") &&
              has(all, "  Timezone") &&
              !has(all, "GBS SETTINGS") && !has(all, "Tolerance") && !has(all, "No Change Within") &&
              has(all, "CUSTOMIZATION\n  Display Brightness = High\n  Permanent LED Lighting [off]\n  Standby Mode >\n") &&
              !has(all, "Enable Color Fading") &&
              has(all, "AGSA MOTOR SETTINGS\n  Auto Adjust to Recipe DD [off]\n  Show Recipe DD [off]\n"),
          "SettingsMenu: each section in the QML's order, the rows the role and the E64 WS show:\n" + all);
    snapshot(out + "/settings.ppm");
    to_row(ui, "Display Brightness");
    snapshot(out + "/settings-customization.ppm");
    to_row(ui, "Show Recipe DD");
    snapshot(out + "/settings-agsa.ppm");

    // Display Brightness: each move shown at once, the stored level back on a cancel, a selection stored.
    to_row(ui, "Display Brightness");
    levels.clear();
    knob(ui);
    check(has(m.text(), "Display Brightness\n") && has(m.text(), "Low\n  Medium\n> High\n"), "Display Brightness: the level in use:\n" + m.text());
    snapshot(out + "/settings-brightness.ppm");
    ui.turn(-1);
    check(!levels.empty() && levels.back() == 6, "a move to Medium shows 6 at once (setBacklightBrightness)");
    ui.control(Control::Top, Click::Pressed);
    check(levels.size() >= 2 && levels.back() == 7 && levels[levels.size() - 2] == 6 && has(m.text(), "> Display Brightness"), "a cancel: the stored 7 again (reloadBrightness)");
    m.asked.clear();
    knob(ui);
    ui.turn(-2);
    knob(ui);
    check(levels.size() >= 3 && levels.back() == 5 && asked(m, R"({"do":"setting","key":"System.Brightness.Backlight","value":5})"),
          "Low selected: 5 shown and stored");
    ui.menu_data().settings["System.Brightness.Backlight"] = "5";
    const std::size_t before = levels.size();
    ui.update(s, clock_ms);
    check(levels.size() == before && has(m.text(), "Display Brightness = Low"), "the stored 5 reads Low, not written twice:\n" + m.text());
    ui.menu_data().settings["System.Brightness.Backlight"] = "6";
    ui.update(s, clock_ms);
    check(!levels.empty() && levels.back() == 6, "a level stored elsewhere (the web) is taken at once");

    // Ours: Grind by Sync, out of Settings, an entry of the main menu after Settings [my decision, 2026-12-06].
    check(!has(m.text(), "GRIND BY SYNC") && !has(m.text(), "Wendougee Data S"), "Settings no longer holds Grind by Sync:\n" + m.text());
    m.leave_menu();
    m.open_main_menu(clock_ms);
    check(has(m.text(), "  Settings\n  Grind by Sync\n  Service\n"), "the main menu: Grind by Sync after Settings:\n" + m.text());
    check(to_row(ui, "Grind by Sync"), "and selectable");
    clock_ms += 400;
    lv_timer_handler();
    snapshot(out + "/menu-main-grind-by-sync.ppm");
    knob(ui);
    check(has(m.text(), "WENDOUGEE DATA S\n> Status = Not running\n  Data S = Not paired\n  Last Request = None\n  Request History >\n"
                        "  DATA S SETTINGS\n  Bluetooth Link [on]\n  Apply to Recipe [off]\n") &&
              !has(m.text(), "per Step") && !has(m.text(), "Question"),
          "Grind by Sync, all unset: coffee-ares quiet, nothing asked, the link on, applying off:\n" + m.text());
    s["ares"] = {{"link", "linked"}, {"peer", "34:CD:B0:E3:7C:F2"}, {"asking", nullptr},
                 {"adjustment", {{"direction", 0}, {"size", 5}, {"counter", 3}, {"state", "applied"}}}};
    ui.menu_data().settings["Wendougee.ApplyAdjustments"] = "true";
    ui.update(s, clock_ms);
    check(has(m.text(), "Status = Linked\n  Data S = Not paired\n  Last Request = Finer 5, applied\n") &&
              has(m.text(), "Apply to Recipe [on]\n  \xC2\xB5m per Step = 1.0\xC2\xB5m\n  Ask Above = 5\xC2\xB5m\n  Largest Change = 10\xC2\xB5m\n"),
          "linked, finer by 5 applied, and with applying on its step and its limits:\n" + m.text());
    // The Data S paired by its address, from the panel alone (../../research/wendougee-link.md, "On the grinder's side"): the machine connected, asked
    // first; No sends nothing.
    to_row(ui, "Data S");
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "Pair the Data S\n34:CD:B0:E3:7C:F2?") && has(m.text(), "> No\n  Yes"), "unpaired, linked: it asks to pair that machine, No first:\n" + m.text());
    snapshot(out + "/grind-by-sync-pair.ppm");
    knob(ui);
    check(m.asked.empty() && has(m.text(), "> Data S = Not paired"), "No: nothing asked");
    knob(ui);
    ui.turn(1);
    knob(ui);
    check(asked(m, R"({"do":"ares","pair":true})"), "Yes: the machine connected paired");
    check(!asked(m, R"({"do":"ares","forget":true})"), "and must fail if it had forgotten instead");
    s["ares"]["paired"] = "34:CD:B0:E3:7C:F2";
    ui.update(s, clock_ms);
    check(has(m.text(), "> Data S = 34:CD:B0:E3:7C:F2\n"), "paired: its address shown:\n" + m.text());
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "Forget the Data S\n34:CD:B0:E3:7C:F2?"), "paired: its click asks to forget it:\n" + m.text());
    ui.turn(1);
    knob(ui);
    check(asked(m, R"({"do":"ares","forget":true})"), "Yes: forgotten");
    s["ares"]["paired"] = "";
    s["ares"]["link"] = "advertising";
    s["ares"]["peer"] = "";
    ui.update(s, clock_ms);
    knob(ui);
    check(has(m.text(), "Once it connects, pair it here."), "none paired, none connected: how to pair one:\n" + m.text());
    ui.control(Control::Knob, Click::Single);
    s["ares"]["link"] = "linked";
    s["ares"]["peer"] = "34:CD:B0:E3:7C:F2";
    ui.update(s, clock_ms);
    // Request History: the control program's requests, each with its answer, newest first.
    {
        const auto saved_recipes = ui.menu_data().recipes;
        for (auto& r : ui.menu_data().recipes)
            if (r.value("recipe_index", -1) == 2) r["name"] = "Espresso";
        nlohmann::json lines = nlohmann::json::array(
            {{{"at", "2026-12-05T07:00:00Z"}, {"direction", 2}, {"size", 0}, {"counter", 0}, {"recipe", 1}, {"state", "shown"}},
             {{"at", "2026-12-05T08:00:00Z"}, {"direction", 1}, {"size", 3}, {"counter", 1}, {"recipe", 1}, {"state", "shown"}},
             {{"at", "2026-12-05T09:00:00Z"}, {"direction", 0}, {"size", 5}, {"counter", 2}, {"recipe", 2}, {"state", "applied"},
              {"change", {{"id", 1}, {"recipe", 2}, {"from_um", 69}, {"to_um", 64}, {"direction", 0}, {"size", 5}}}},
             {{"at", "2026-12-05T10:00:00Z"}, {"direction", 1}, {"size", 16}, {"counter", 3}, {"recipe", 2}, {"state", "asking"},
              {"change", {{"id", 2}, {"recipe", 2}, {"from_um", 64}, {"to_um", 74}, {"direction", 1}, {"size", 16}, {"maxed", true}}}},
             {{"at", "2026-12-05T10:01:00Z"}, {"answer", 2}, {"state", "lapsed"}, {"why", "a distance was changed by hand"}}});
        answer = [lines](const nlohmann::json& r) -> nlohmann::json {
            if (r.value("get", "") == "ares_requests") return {{"ok", true}, {"requests", lines}};
            return nullptr;
        };
        to_row(ui, "Request History");
        m.asked.clear();
        knob(ui);
        check(asked(m, R"({"get":"ares_requests","n":60})"), "the requests asked of the control program");
        check(has(m.text(), "REQUEST HISTORY\n> Espresso Coarser / 12/5/26 10:00 AM = Lapsed\n  Espresso Finer / 12/5/26 9:00 AM = Applied\n"
                        "  Recipe 1 Coarser / 12/5/26 8:00 AM = Shown\n  Recipe 1 None / 12/5/26 7:00 AM = No change\n"),
              "newest first, each by its recipe's name, its answer taking its place:\n" + m.text());
        check(!has(m.text(), "AM = Asking"), "and must fail if the answer were not paired with its request");
        snapshot(out + "/grind-by-sync-history.ppm");
        knob(ui);
        check(has(m.text(), "Espresso\nCoarser: Far off, slow\n64 to 74 \xC2\xB5m\nLapsed: a distance was changed by hand"),
              "a request in full: the machine's 16 far off, the change, what became of it and why:\n" + m.text());
        snapshot(out + "/grind-by-sync-request.ppm");
        ui.control(Control::Knob, Click::Single);
        ui.turn(+1);
        knob(ui);
        check(has(m.text(), "Espresso\nFiner: 5 s fast\n69 to 64 \xC2\xB5m\nApplied"), "5 steps finer: the shot 5 s fast, a step a second:\n" + m.text());
        check(!has(m.text(), "0.5 s fast"), "and must fail if a step were a tenth of a second");
        ui.control(Control::Knob, Click::Single);
        ui.turn(+1);
        knob(ui);
        check(has(m.text(), "Recipe 1\nCoarser: 3 s slow\nShown") && !has(m.text(), " to "), "applying off: shown, no change:\n" + m.text());
        ui.control(Control::Knob, Click::Single);
        ui.control(Control::Top, Click::Pressed);
        answer = [](const nlohmann::json& r) -> nlohmann::json {
            if (r.value("get", "") == "ares_requests") return {{"ok", true}, {"requests", nlohmann::json::array()}};
            return nullptr;
        };
        to_row(ui, "Request History");
        knob(ui);
        check(has(m.text(), "REQUEST HISTORY\n> No Requests Yet\n"), "none yet: one row says so:\n" + m.text());
        ui.control(Control::Top, Click::Pressed);
        answer = nullptr;
        ui.menu_data().recipes = saved_recipes;
    }
    snapshot(out + "/settings-wendougee.ppm");
    m.asked.clear();
    to_row(ui, "Bluetooth Link");
    knob(ui);
    check(asked(m, R"({"do":"setting","key":"Wendougee.LinkEnabled","value":false})"), "Link: off asked");
    to_row(ui, "Ask Above");
    knob(ui);
    check(has(m.text(), "Ask Above"), "Ask Above: its editor:\n" + m.text());
    snapshot(out + "/settings-wendougee-ask-above.ppm");
    ui.control(Control::Top, Click::Pressed);
    ui.menu_data().settings["Wendougee.AskAboveUm"] = "0";
    ui.menu_data().settings["Wendougee.StepTenthsUm"] = "25";
    ui.update(s, clock_ms);
    check(has(m.text(), "per Step = 2.5\xC2\xB5m\n> Ask Above = Always\n"), "2.5 µm a step, always ask:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    ui.menu_data().settings.erase("Wendougee.ApplyAdjustments");
    ui.menu_data().settings.erase("Wendougee.AskAboveUm");
    ui.menu_data().settings.erase("Wendougee.StepTenthsUm");

    // Ours: the Bookoo scale's section, Grind by Sync's second, after the Data S's [my decision, 2026-12-06]. Off, its toggle
    // alone; on: Status, Scale, Grind by Sync, Largest Change, No Change Within, Last Shot, the web app's rows in its
    // order.
    check(to_row(ui, "Grind by Sync"), "back in the main menu, Grind by Sync again");
    knob(ui);
    check(has(m.text(), "BOOKOO SCALE\n  Grind by Sync [off]\n") && !has(m.text(), "Last Shot") && !has(m.text(), "Bookoo Scale >"),
          "Grind by Sync's last section, the scale off: its toggle alone, no row to another screen:\n" + m.text());
    to_row(ui, "Grind by Sync [off]");
    m.asked.clear();
    knob(ui);
    check(asked(m, R"({"do":"setting","key":"Bookoo.GbsEnabled","value":true})"), "Grind by Sync with the scale: on asked");
    ui.menu_data().settings["Bookoo.GbsEnabled"] = "true";
    s["bookoo"] = {{"link", "connected"}, {"battery", 80}, {"weight_g", 18.24}, {"search", false}, {"scale", "D1:05:1A:A1:15:2D 2 BOOKOO_SC 202004"},
                   {"found", {{{"address", "D1:05:1A:A1:15:2D"}, {"type", 2}, {"name", "BOOKOO_SC 202004"}},
                              {{"address", "AA:BB:CC:DD:EE:01"}, {"type", 1}, {"name", "BOOKOO_SC_U 1"}}}},
                   {"last_shot", {{"at", "2026-12-05T09:30:00Z"}, {"brew_s", 25.3}, {"weight_g", 36.1}, {"recipe", 2}, {"target_s", 28.0},
                                  {"from_um", 69}, {"to_um", 66}, {"state", "applied"}}}};
    ui.update(s, clock_ms);
    std::string rows = m.text();  // without the cursor, which stays at its place as rows come before it
    for (std::size_t i = rows.find("> "); i != std::string::npos; i = rows.find("> ", i)) rows.replace(i, 2, "  ");
    check(has(rows, "BOOKOO SCALE\n  Status / 18.2 g, battery 80 % = Connected\n  Scale = BOOKOO_SC 202004 >\n"
                    "  Grind by Sync [on]\n  Largest Change = 10\xC2\xB5m\n  No Change Within = Off\n"
                    "  Last Shot / 25.3 s of 28.0 s = Applied\n"),
          "on and connected: its status with the weight and battery, the scale, the toggle, the largest change, the tolerance, "
          "the last shot:\n" + m.text());
    check(!has(m.text(), "PAIR A SCALE") && !has(m.text(), "ADJUSTMENTS"), "and must fail if the old screen's headlines were back");
    snapshot(out + "/grind-by-sync-bookoo.ppm");
    // No Change Within: the stock's GbS Brew Time Tolerance, moved here from Settings [my decision, 2026-12-06].
    to_row(ui, "No Change Within");
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "> Off\n  2 s\n  4 s\n  6 s\n"), "No Change Within: its four, Off in use:\n" + m.text());
    snapshot(out + "/grind-by-sync-bookoo-tolerance.ppm");
    ui.turn(1);
    knob(ui);
    check(asked(m, R"({"do":"setting","key":"Gbs.Algo.PreventAgsaBrewtimeRange_ms","value":2000})"), "2 s is 2000 ms");
    check(!asked(m, R"({"do":"setting","key":"Gbs.Algo.PreventAgsaBrewtimeRange_ms","value":4000})"), "and must fail if 4 s had been asked");
    ui.menu_data().settings["Gbs.Algo.PreventAgsaBrewtimeRange_ms"] = "4000";
    ui.update(s, clock_ms);
    check(has(m.text(), "No Change Within = 4 s\n"), "4000 ms reads 4 s:\n" + m.text());
    ui.menu_data().settings["Gbs.Algo.PreventAgsaBrewtimeRange_ms"] = "2500";
    ui.update(s, clock_ms);
    check(has(m.text(), "No Change Within = 2.5 s\n"), "a value not named reads as seconds:\n" + m.text());
    ui.menu_data().settings.erase("Gbs.Algo.PreventAgsaBrewtimeRange_ms");
    ui.update(s, clock_ms);
    to_row(ui, "Last Shot");
    knob(ui);
    check(has(m.text(), "Recipe 2\n25.3 s of 28.0 s, 36.1 g\n69 to 66 \xC2\xB5m\nApplied"), "the last shot in full:\n" + m.text());
    snapshot(out + "/grind-by-sync-bookoo-shot.ppm");
    ui.control(Control::Knob, Click::Single);
    // The scale's screen.
    to_row(ui, "Scale");
    knob(ui);
    check(has(m.text(), "SCALE\n> Search\n  BOOKOO_SC 202004 = Paired\n  BOOKOO_SC_U 1\n  Forget Scale\n"),
          "Scale: the search, the two found, the paired one said, forget:\n" + m.text());
    snapshot(out + "/grind-by-sync-bookoo-scale.ppm");
    m.asked.clear();
    to_row(ui, "BOOKOO_SC_U 1");
    knob(ui);
    check(asked(m, R"({"do":"bookoo","pair":{"address":"AA:BB:CC:DD:EE:01","name":"BOOKOO_SC_U 1","type":1}})"), "a scale found: paired by a click");
    to_row(ui, "Search");
    knob(ui);
    check(asked(m, R"({"do":"bookoo","search":true})"), "Search: asked");
    s["bookoo"]["link"] = "away";
    s["bookoo"]["search"] = true;
    s["bookoo"]["last_shot"] = {{"at", "2026-12-05T09:40:00Z"}, {"brew_s", 8.0}, {"weight_g", 4.0}, {"state", "ignored"}, {"why", "10 s or shorter"}};
    ui.update(s, clock_ms);
    check(has(m.text(), "> Searching\n"), "searching: said:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "Status = Not found\n") && !has(m.text(), "battery") && has(m.text(), "Last Shot / 8.0 s = Ignored\n"),
          "away: no weight or battery; a short shot ignored:\n" + m.text());
    to_row(ui, "Last Shot");
    knob(ui);
    check(has(m.text(), "8.0 s, 4.0 g\nIgnored: 10 s or shorter") && !has(m.text(), " to "), "ignored, with why, no change:\n" + m.text());
    ui.control(Control::Knob, Click::Single);
    ui.control(Control::Top, Click::Pressed);
    s.erase("bookoo");
    ui.menu_data().settings.erase("Bookoo.GbsEnabled");
    ui.update(s, clock_ms);

    // The question over the main screen: a change past the limit asks; Yes applies it, leaving declines it.
    m.leave_menu();
    s["ares"]["asking"] = {{"id", 7}, {"recipe", 2}, {"from_um", 69}, {"to_um", 61}, {"direction", 0}, {"size", 8}};
    s["ares"]["adjustment"]["state"] = "asking";
    ui.update(s, clock_ms);
    check(ui.popup_shown() && has(ui.popups().text(), "Data S Request:\nModify Recipe 2\n69 [finer] 61 \xC2\xB5m\nAccept?") &&
              has(ui.popups().text(), "> No\n  Yes"),
          "the question as I drew it, four short lines, the finer icon between the distances, No first:\n" + ui.popups().text());
    check(!has(ui.popups().text(), "Grind Finer") && !has(ui.popups().text(), "Apply?"), "and must fail if the old wording were back");
    check(!ui.grind_start_allowed(), "while it asks, no grind starts");
    snapshot(out + "/main-wendougee-question.ppm");
    ui.popups().asked.clear();
    ui.turn(+1);
    knob(ui);
    check(asked(ui.popups(), R"({"answer":7,"apply":true,"do":"ares"})") && !ui.popup_shown(), "Yes: applied asked, the question gone");
    ui.update(s, clock_ms);
    check(!ui.popup_shown(), "the same change still in the state: not asked again");
    // Ours: the recipe by its name when it has one [my decision, 2026-12-06].
    const nlohmann::json saved_recipes = ui.menu_data().recipes;
    for (auto& r : ui.menu_data().recipes)
        if (r.value("recipe_index", -1) == 2) r["name"] = "Espresso Doppio!";
    s["ares"]["asking"] = {{"id", 8}, {"recipe", 2}, {"from_um", 69}, {"to_um", 49}, {"direction", 0}, {"size", 16}, {"maxed", true}};
    ui.update(s, clock_ms);
    check(has(ui.popups().text(), "Modify Espresso Doppio!\n69 [finer] 49 \xC2\xB5m\n"), "a named recipe by its name:\n" + ui.popups().text());
    check(!has(ui.popups().text(), "Recipe 2"), "and must fail if it still said Recipe 2");
    ui.menu_data().recipes = saved_recipes;
    check(ui.popup_shown() && has(ui.popups().text(), "\xC2\xB5m\nAccept?\n> No") && !has(ui.popups().text(), "Far Off"),
          "the shot far off: the stock's warning, no more words:\n" + ui.popups().text());
    snapshot(out + "/main-wendougee-question-outside.ppm");
    ui.popups().asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(asked(ui.popups(), R"({"answer":8,"apply":false,"do":"ares"})"), "left without an answer: declined");
    s["ares"]["asking"] = {{"id", 9}, {"recipe", 1}, {"from_um", 68}, {"to_um", 71}, {"direction", 1}, {"size", 3}};
    ui.update(s, clock_ms);
    check(has(ui.popups().text(), "Modify Recipe 1\n68 [coarser] 71 \xC2\xB5m\nAccept?"), "coarser: its icon between the distances:\n" + ui.popups().text());
    check(!has(ui.popups().text(), "[finer]"), "and must fail if coarser showed finer's icon");
    snapshot(out + "/main-wendougee-question-coarser.ppm");
    ui.control(Control::Top, Click::Pressed);
    s.erase("ares");
    ui.update(s, clock_ms);
    m.open_settings(clock_ms);

    // Permanent LED: its colour rows once on; the colour dialog previews on the nozzle light and stops.
    ui.menu_data().settings["System.PermanentLedLightingEnabled"] = "true";
    ui.update(s, clock_ms);
    check(has(m.text(), "Permanent LED Lighting [on]\n  Enable Color Fading [off]\n  Permanent LED Color (#7f7f7f)\n"),
          "Permanent LED Lighting on: fading and the colour:\n" + m.text());
    to_row(ui, "Permanent LED Color");
    snapshot(out + "/settings-led.ppm");
    m.asked.clear();
    knob(ui);
    check(asked(m, R"({"action":"adjust_start","do":"light"})"), "the colour dialog starts the nozzle light's preview");
    snapshot(out + "/settings-led-colour.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(asked(m, R"({"action":"adjust_stop","do":"light"})") && has(m.text(), "> Permanent LED Color"), "a cancel stops it");
    ui.menu_data().settings["System.PermanentLedColorFadingEnabled"] = "true";
    ui.update(s, clock_ms);
    check(!has(m.text(), "Permanent LED Color ("), "fading on: no colour to choose");

    // Standby Mode and its screen.
    to_row(ui, "Standby Mode");
    knob(ui);
    check(m.text() == "  STANDBY SETTINGS\n> Standby After = 5min\n  Enable LED [on]\n  Standby LED Color (#7f7f7f)\n",
          "Standby Settings: the time, 5 min unset, and the LED with its colour:\n" + m.text());
    snapshot(out + "/settings-standby.ppm");
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "3min\n") && has(m.text(), "> 5min (current)") && has(m.text(), "30min"), "Standby After: 3 to 30 min:\n" + m.text());
    ui.turn(+2);
    knob(ui);
    check(asked(m, R"({"do":"setting","key":"Standby.ActivationTimeSec","value":1200})"), "20min is 1200 s");
    ui.menu_data().settings["Standby.LedEnabled"] = "false";
    ui.update(s, clock_ms);
    check(has(m.text(), "Enable LED [off]") && !has(m.text(), "Standby LED Color"), "the LED off: no colour:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);

    // The date and time rows: shown with no cloud and in any Wi-Fi mode, and they work.
    ui.menu_data().settings.erase("Cloud.ConnectionEnabled");
    ui.menu_data().settings["Wifi.Mode"] = "0";
    ui.update(s, clock_ms);
    check(has(m.text(), "  Date = ") && has(m.text(), "Time Display Format = 24 H") && has(m.text(), "Timezone"),
          "with no cloud and the Wi-Fi off: Date, Time Display Format, Time, Timezone:\n" + m.text());
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("get", "") == "time_zones") return {{"ok", true}, {"ids", {"America/New_York", "Europe/Berlin", "Europe/Zurich", "UTC"}}};
        return nullptr;
    };
    to_row(ui, "Timezone");
    knob(ui);
    check(has(m.text(), "Timezone\n> America (current)") || has(m.text(), "Timezone\n> America\n"), "Timezone: the categories first:\n" + m.text());
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "Berlin") && has(m.text(), "Zurich"), "then Europe's regions:\n" + m.text());
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(asked(m, R"({"do":"setting","key":"timezoneId","value":"Europe/Zurich"})"), "a region sets timezoneId");
    answer = nullptr;
    ui.menu_data().settings.erase("Wifi.Mode");
    ui.update(s, clock_ms);

    // Welcome Name.
    to_row(ui, "Welcome Name");
    knob(ui);
    check(has(m.text(), "Welcome Name: "), "Welcome Name opens the string editor: " + m.text());
    ui.control(Control::Top, Click::Pressed);

    // No Language row: the screens are in English alone, and nothing sets System.Language.
    check(!has(m.text(), "Language"), "no Language row:\n" + m.text());

    // A refused change says why.
    to_row(ui, "Auto Adjust to Recipe DD");
    refuse_setting = true;
    knob(ui);
    check(has(m.text(), "> Ok"), "a refused change: an ErrorPopup:\n" + m.text());
    refuse_setting = false;
    knob(ui);
    m.leave_menu();

    // The standby on the panel: the time from the setting, a press the start.
    ui.menu_data().settings["Standby.ActivationTimeSec"] = "180";
    ui.update(s, clock_ms);
    ui.control(Control::Bottom, Click::Pressed);
    m.leave_menu();
    ui.control(Control::Bottom, Click::Released);
    const long pressed = clock_ms;
    powers.clear();
    ui.asked.clear();
    ui.update(s, pressed + 179999);
    check(!ui.standby_shown() && !ui.standby().active(), "179.999 s after the last press: awake");
    ui.update(s, pressed + 180000);
    clock_ms = pressed + 180000;
    check(ui.standby_shown() && powers == std::vector<bool>{false}, "180 s: the Standby Screen, the backlight out");
    bool led = false;
    for (const auto& a : ui.asked) led = led || a == R"({"action":"standby_start","do":"light"})";
    check(led, "and the nozzle light's standby asked");
    snapshot(out + "/standby.ppm");
    const int index = ui.carousel_index();
    ui.turn(+1);
    check(ui.standby_shown() && ui.carousel_index() == index, "a turn does not wake it, nor turns the carousel");
    ui.asked.clear();
    ui.control(Control::Bottom, Click::Pressed);
    ui.control(Control::Bottom, Click::Released);
    check(!ui.standby_shown() && !m.open() && powers == std::vector<bool>{false, true}, "a press wakes it, the backlight on; the press opens no menu");
    // Asleep again, the top button's press only wakes it: nothing reaches the grinding service, through its release,
    // its click and its long press; the next press grinds.
    ui.update(s, clock_ms + 180000);
    clock_ms += 180000;
    check(ui.standby_shown(), "asleep again");
    ui.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Top, Click::Long);
    ui.control(Control::Top, Click::ReleasedLong);
    ui.control(Control::Top, Click::Single);
    bool to_grinding = false;
    for (const auto& a : ui.asked) to_grinding = to_grinding || a.find(R"("do":"button")") != std::string::npos;
    check(!ui.standby_shown() && !to_grinding, "the top button's press wakes it and grinds nothing, held or clicked");
    ui.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(!ui.asked.empty() && ui.asked.back() == R"({"do":"button","event":"pressed","name":"top"})", "awake, the next press reaches the grinding service");
    ui.control(Control::Top, Click::Released);
    // A grind holds it off: the time over while grinding, awake.
    nlohmann::json grinding = state(2, {{"state", "GbtGrind"}, {"what", "GbT"}, {"process_s", 1.0}, {"grind_time_s", 6.5}}, no_routine);
    grinding["grinding"] = true;  // the control program's: a routine runs or the controller is busy
    ui.update(grinding, clock_ms + 180000);
    check(!ui.standby_shown(), "a grind running when the time is over: no standby");
    ui.update(s, clock_ms + 180001);
    check(!ui.standby_shown(), "nor at once after it");
    clock_ms += 400000;
    ui.update(s, clock_ms);
    check(ui.standby_shown(), "the timer started again, it does");
    ui.control(Control::Knob, Click::Pressed);
    ui.control(Control::Knob, Click::Released);
    ui.control(Control::Knob, Click::Single);
    check(!ui.standby_shown() && !m.open(), "a knob's press wakes it; its click opens nothing");

    // The standby time back to its longest, and its timer started again, for the checks after these.
    ui.menu_data().settings["Standby.ActivationTimeSec"] = "1800";
    ui.update(s, clock_ms);
    ui.control(Control::Bottom, Click::Pressed);
    m.leave_menu();
    ui.control(Control::Bottom, Click::Released);
    ui.brightness = nullptr;
    ui.backlight_on = nullptr;
    ui.menu_data().settings = saved_settings;
    clock_ms += 1000;
    ui.update(state(2, idle_grind, no_routine), clock_ms);
}

}  // namespace coffee::bench
