// The screen program's checks: the clicks' state machine against the stock's timings (clicks.hpp), the picture's
// quarter turn (display.hpp), and the screens (ui.hpp) drawn into memory from made-up states of the control program,
// with every request they make taken down. It writes the pictures it draws as PPM files into the folder given, to be
// looked at. Exits 1 on any failure.
//
//   coffee-screen-test ART_DIR OUT_DIR

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "clicks.hpp"
#include "display.hpp"
#include "emergency.hpp"
#include "screens.hpp"
#include "test.hpp"
#include "ui.hpp"

using namespace coffee;
using namespace coffee::bench;

namespace coffee::bench {

int failures = 0;

void check(bool good, const std::string& what) {
    std::cout << (good ? "ok    " : "FAIL  ") << what << "\n";
    if (!good) ++failures;
}

std::string said(const std::vector<Click>& v) {
    std::string s;
    for (const auto c : v) s += std::string(s.empty() ? "" : ",") + name(c);
    return s;
}

void clicks() {
    {
        Clicks c;
        check(said(c.press(0, 0)) == "pressed", "a press is given at once");
        check(said(c.release(100, 0)) == "released", "a release at once, not long");
        check(said(c.tick(399, 0)).empty(), "no click before 400 ms from the press");
        check(said(c.tick(400, 0)) == "click", "a single click 400 ms after the press, not after the release");
    }
    {
        Clicks c;
        c.press(0, 0);
        check(said(c.tick(400, 0)).empty(), "held at 400 ms: nothing yet");
        check(said(c.tick(799, 0)).empty() && said(c.tick(800, 0)) == "long", "a long press at 800 ms, while held");
        check(said(c.release(1500, 0)) == "released long", "its release says it was long");
        check(said(c.tick(5000, 0)).empty(), "and nothing more");
    }
    {
        Clicks c;
        c.press(0, 0);
        c.tick(400, 0);
        check(said(c.release(600, 0)) == "released long" && said(c.tick(800, 0)).empty(),
              "let go between 400 and 800 ms: neither a click nor a long press");
    }
    {
        Clicks c;
        c.press(0, 0);
        c.release(100, 0);
        check(said(c.press(300, 0)).empty(), "a second press within 400 ms of the first");
        check(said(c.release(350, 0)) == "double,released", "let go, a double click");
        check(said(c.tick(400, 0)).empty(), "and no single click after it");
    }
    {
        Clicks c;
        c.press(0, 0);
        c.release(100, 0);
        c.press(300, 0);
        c.tick(400, 0);
        check(said(c.release(700, 0)) == "released", "a second press held past the timer: no double click");
    }
    {
        Clicks c;
        c.press(0, 0);
        c.release(100, 1);
        check(said(c.tick(400, 1)).empty(), "a click whose screen changed since the press is dropped");
        c.press(1000, 1);
        check(said(c.tick(1400, 1)).empty() && said(c.tick(1800, 0)).empty(), "and a long press too");
    }
}

// A made-up state of the control program, as its {"get":"state"} answers.
nlohmann::json state(int selected, const nlohmann::json& grind, const nlohmann::json& routine, const nlohmann::json& last) {
    return {{"ok", true}, {"distance_um", 68.8}, {"moving", false}, {"weight_g", 0.4}, {"alerts", nlohmann::json::array()},
            {"alert_urgency", 0}, {"popup", nullptr}, {"popups", 0}, {"selected_recipe", selected}, {"dd_limits_um", {5, 391}},
            {"portafilter", {{"state", "None"}, {"recipe", nullptr}, {"id", nullptr}, {"index", -1}, {"jump_g", 0.0}}},
            {"grind", grind}, {"routine", routine}, {"last_grind", last}};
}

const nlohmann::json idle_grind = {{"state", "Idle"}, {"what", ""}, {"motor_on", false}};
const nlohmann::json no_routine = {{"running", false}, {"pause", "NoPause"}, {"uses_top_button", false}};

std::vector<uint16_t> picture(screen_width* screen_height);

void snapshot(const std::string& path) {
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << screen_width << " " << screen_height << "\n255\n";
    for (const uint16_t c : picture) {
        const unsigned char rgb[3] = {static_cast<unsigned char>((c >> 11 & 0x1f) << 3), static_cast<unsigned char>((c >> 5 & 0x3f) << 2),
                                      static_cast<unsigned char>((c & 0x1f) << 3)};
        out.write(reinterpret_cast<const char*>(rgb), 3);
    }
}

void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const auto* src = reinterpret_cast<const uint16_t*>(px);
    const int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; ++y)
        for (int x = a->x1; x <= a->x2; ++x) picture[static_cast<std::size_t>(y * screen_width + x)] = src[(y - a->y1) * w + (x - a->x1)];
    lv_display_flush_ready(d);
}

long clock_ms = 0;
bool refuse_setting = false;  // the made-up control program refuses a setting's change
nlohmann::json history_answer = {{"ok", true}, {"groups", nlohmann::json::array()}};  // its {"get":"alert_history"}
// The made-up control program's answer to a request, when it gives one; else it answers ok.
std::function<nlohmann::json(const nlohmann::json&)> answer;
uint32_t tick() { return static_cast<uint32_t>(clock_ms); }

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A knob's press and release on the same screen, as a click of it opens or confirms there.
void knob(Ui& ui) {
    ui.control(Control::Knob, Click::Pressed);
    ui.control(Control::Knob, Click::Released);
}

void open_entry(Ui& ui, const std::string& entry) {
    if (!ui.menus().open()) ui.control(Control::Bottom, Click::Pressed);
    ui.turn(-20);
    for (int i = 0; i < 20 && !has(ui.menus().text(), "> " + entry + "\n"); ++i) ui.turn(+1);
    check(has(ui.menus().text(), "> " + entry + "\n"), "the main menu has " + entry + ":\n" + ui.menus().text());
    knob(ui);
}

}  // namespace coffee::bench

namespace {

// The menus (menu.hpp), as the stock's QML drives them.
void menus(Ui& ui, const std::string& out) {
    clock_ms += 10000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    ui.menu_data().settings = {{"Grinding.DoseTimeout1ms", "8000"}, {"Grinding.BreakDuringShot1ms", "0"},
                               {"Grinding.BreakFunctionEnabled", "false"}};
    ui.update(s, clock_ms);
    Menus& m = ui.menus();
    check(!m.open() && ui.grind_start_allowed(), "no menu: the main screen allows a grind to start");

    ui.control(Control::Bottom, Click::Pressed);
    check(m.open() && has(m.text(), "> Setup Assistance\n  Edit Recipes\n  Notifications\n  Settings\n  Grind by Sync\n  Service\n  Connectivity\n  Info\n"),
          "the bottom button's press opens MainMenu, every entry the Owner may enter, its first selected:\n" + m.text());
    check(!ui.grind_start_allowed(), "and a menu does not allow a grind to start");
    snapshot(out + "/menu-main.ppm");
    ui.turn(+9);
    check(has(m.text(), "> Info"), "a turn past the end stops at the last entry (selectRelative clamps)");
    ui.turn(-1);
    check(has(m.text(), "> Connectivity"), "and goes back one");
    ui.turn(-3);
    check(has(m.text(), "> Settings"), "Settings, three up, past ours, Grind by Sync");
    snapshot(out + "/menu-main-settings.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "> Settings"), "MainMenuScreen has no top button");
    ui.control(Control::Knob, Click::Released);
    check(has(m.text(), "GENERAL SETTINGS\n> Welcome Name") && !has(m.text(), "Language") && has(m.text(), "GRINDING SETTINGS\n  Adjust grind time if DD is adjusted [off]\n"),
          "its release opens SettingsMenu: the headline, and Adjust grind time if DD is adjusted, off while unset:\n" + m.text());
    ui.turn(+5);
    check(has(m.text(), "> Adjust grind time if DD is adjusted [off]"), "five turns down, past the date, the time and the headline: " + m.text());
    check(!has(m.text(), "Break Function") && !has(m.text(), "Break During Shot") && !has(m.text(), "Dose Timeout") &&
              !has(m.text(), "Manual Grind"),
          "no Break Function, Break During Shot, Dose Timeout or Manual Grind Display: the panel's roles hold none of their "
          "privileges:\n" +
              m.text());
    snapshot(out + "/menu-settings.ppm");
    ui.control(Control::Knob, Click::Released);
    check(m.asked.empty() || m.asked.back().find("setting") == std::string::npos,
          "a release whose press was on another screen does nothing (pressInSameFocus)");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() >= 1 && m.asked[0] == R"({"do":"setting","key":"Grinding.AdjustTimeForCustomDd","value":true})",
          "a click of it turns it on, as its onClicked: " + (m.asked.empty() ? std::string() : m.asked[0]));
    ui.menu_data().settings["Grinding.AdjustTimeForCustomDd"] = "true";
    m.refresh(clock_ms);
    check(has(m.text(), "> Adjust grind time if DD is adjusted [on]"), "on, the toggle shows it:\n" + m.text());
    snapshot(out + "/menu-settings-adjust-on.ppm");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() >= 1 && m.asked[0] == R"({"do":"setting","key":"Grinding.AdjustTimeForCustomDd","value":false})",
          "and a second click off again");
    ui.menu_data().settings.erase("Grinding.AdjustTimeForCustomDd");
    m.refresh(clock_ms);
    // EditQuantityScreen, as a value row opens it: no row of the Grinding Settings the panel shows has one yet.
    m.push(edit_quantity(m, "Dose Timeout", 8000, 0, 59999, timeoutMetric,
                         [&m](long raw, long at) { m.set_setting("Grinding.DoseTimeout1ms", raw, at); }),
           clock_ms);
    check(m.text() == "Dose Timeout: 8.0s", "EditQuantityScreen: " + m.text());
    snapshot(out + "/menu-editor.ppm");
    ui.turn(+5);
    check(m.text() == "Dose Timeout: 8.5s", "a detent steps the last digit, 0.1 s: " + m.text());
    ui.turn(-600);
    check(m.text() == "Dose Timeout: 0.0s", "within its range: " + m.text());
    ui.turn(+15);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"setting","key":"Grinding.DoseTimeout1ms","value":1500})" &&
              has(m.text(), "GRINDING SETTINGS"),
          "the release confirms, 1.5 s as 1500 ms, and the editor leaves");
    // ChoicePopUp, as a choice row opens it: none of the Grinding Settings the panel shows has one yet.
    m.push(std::make_unique<ChoicePopUp>(m, "Manual Grind\nDisplay", std::vector<std::string>{"Time", "Weight"}, 0,
                                         [&m](int i, long at) {
                                             m.leave_screen(at);
                                             m.set_setting("Grinding.ManualGrind.DisplayedVariable", i == 1 ? "weight" : "time", at);
                                         }),
           clock_ms);
    check(has(m.text(), "Manual Grind\nDisplay\n") && has(m.text(), "> Time (current)") && has(m.text(), "Weight"),
          "a ChoicePopUp, the value in use marked:\n" + m.text());
    snapshot(out + "/menu-choice.ppm");
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"setting","key":"Grinding.ManualGrind.DisplayedVariable","value":"weight"})" &&
              has(m.text(), "GRINDING SETTINGS"),
          "an option is taken at the release, and the popup leaves");
    // A change the control program refuses, asked as any row asks it.
    refuse_setting = true;
    check(!m.set_setting("Grinding.DoseTimeout1ms", 1500, clock_ms), "a refused change is not made");
    check(has(m.text(), "no") && has(m.text(), "> Ok"), "a refused change says why, on an ErrorPopup:\n" + m.text());
    snapshot(out + "/menu-failed.ppm");
    m.refresh(clock_ms + 10 * 60000);
    check(m.open(), "an ErrorPopup does not leave the menus after 4 minutes");
    refuse_setting = false;
    knob(ui);
    check(has(m.text(), "GRINDING SETTINGS") && !has(m.text(), "> Ok"), "its Ok leaves only itself: " + m.text());
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "> Settings"), "the top button's press leaves the screen");
    ui.control(Control::Bottom, Click::Pressed);
    check(!m.open(), "the bottom button's press leaves the menus");

    clock_ms += 1000;
    ui.update(s, clock_ms);
    ui.control(Control::Bottom, Click::Pressed);
    m.refresh(clock_ms + 239999);
    check(m.open(), "a menu stays open 4 minutes without a turn or a press");
    m.refresh(clock_ms + 240000);
    check(!m.open(), "then leaves for the main screen");
}

// Edit Recipes and a recipe's screens (recipes.cpp), as their QML drives them.
void recipe_menus(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    if (m.open()) m.leave_menu();
    const nlohmann::json saved_recipes = ui.menu_data().recipes, saved_settings = ui.menu_data().settings;
    clock_ms += 1000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    auto recipes = nlohmann::json::array(
        {{{"recipe_index", 1}, {"active", 1}, {"mode", "ByWeight"}, {"amount", 12000}, {"type", "DoubleShot"}, {"icon", "DoubleCup"},
          {"coarseness_um", 85}, {"brew_weight_mg", 36000}},
         {{"recipe_index", 2}, {"active", 1}, {"mode", "ByWeight"}, {"amount", 19000}, {"type", "SingleShot"}, {"icon", "SinglePortafilter"},
          {"coarseness_um", 69}, {"brew_weight_mg", 18000}},
         {{"recipe_index", 3}, {"active", 0}, {"mode", "Manually"}, {"amount", 0}, {"type", "Custom"}, {"icon", "BottomlessCup"},
          {"coarseness_um", 70}, {"brew_weight_mg", nullptr}},
         {{"recipe_index", 4}, {"active", 1}, {"mode", "ByTime"}, {"amount", 6500}, {"type", "DoubleLongShot"}, {"icon", "DoubleCup"},
          {"coarseness_um", 72}, {"brew_weight_mg", 40000}}});
    ui.set_recipes(recipes, false);
    ui.menu_data().settings = {{"Grinding.Portafilter.DetectionEnabled", "false"}};
    ui.update(s, clock_ms);
    // The animations ended, and the screens given the clock.
    auto settle = [&] {
        clock_ms += 400;
        lv_timer_handler();
        ui.update(s, clock_ms);
    };
    // A screen's leaveTimer: 500 ms with the clock the screens were last given.
    auto confirmed = [&] {
        m.refresh(clock_ms + 499);
        const std::string before = m.text();
        m.refresh(clock_ms + 500);
        return before;
    };

    // RecipeMenuScreen.
    open_entry(ui, "Edit Recipes");
    check(m.text() == "> 12.0g DoubleCup shown\n  19.0g SinglePortafilter shown\n  0.0s BottomlessCup hidden\n  6.5s DoubleCup shown\n"
                      "  ---\n  Portafilter Detection Mode [off]\n",
          "Edit Recipes: every recipe, its valueString and unit, icon and indicator; then the detection toggle:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipes.ppm");
    ui.turn(+9);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"setting","key":"Grinding.Portafilter.DetectionEnabled","value":true})",
          "the toggle flips where it is");
    ui.menu_data().settings["Grinding.Portafilter.DetectionEnabled"] = "true";
    ui.update(s, clock_ms);
    check(has(m.text(), "> Portafilter Detection Mode [on]\n  Portafilter Management >\n"), "and with it on, Portafilter Management shows:\n" + m.text());
    ui.menu_data().settings["Grinding.Portafilter.DetectionEnabled"] = "false";
    ui.update(s, clock_ms);
    ui.turn(-9);

    // RecipeSettingsScreen.
    knob(ui);
    check(m.text() == "> Weight based\n  12.0 g\n  Double shot\n  icon DoubleCup\n"
                      "  Disc Distance [DiscDistance-32px_white] 85 \xC2\xB5m\n  Brew Weight  36 g\n  Show Recipe [on]\n  Recipe 1\n",
          "a recipe's settings: mode, weight, type, icon, its own distance (85 µm), "
          "brew weight, Show Recipe, then ours, its name, \"Recipe 1\" while it has none:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe.ppm");
    ui.control(Control::Knob, Click::Released);
    check(has(m.text(), "> Weight based\n"), "a release whose press was on another screen does nothing (pressInSameFocus)");

    // RecipeModeScreen.
    knob(ui);
    check(m.text() == "> Weight based (current)\n  Time based\n",
          "the modes, the one in use selected and marked; no Manual based on the HSG board:\n" + m.text());
    check(!has(m.text(), "Manual"), "and must fail if Manual based were offered");
    settle();
    snapshot(out + "/menu-recipe-mode.ppm");
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"mode","recipe":1,"value":"ByTime"})", "a release sets the mode");
    ui.turn(-1);
    check(has(confirmed(), "> Time based"), "no input while the screen waits its 500 ms");
    check(has(m.text(), "> Weight based\n"), "then it leaves:\n" + m.text());
    recipes[0]["mode"] = "ByTime";
    ui.set_recipes(recipes, false);
    ui.update(s, clock_ms);
    check(has(m.text(), "> Time based\n  12.0 s\n"), "the settings follow the data: " + m.text());

    // RecipeValueScreen: the time.
    ui.turn(+1);
    knob(ui);
    check(m.text() == "12.0s", "the time row opens RecipeValueScreen: " + m.text());
    settle();
    snapshot(out + "/menu-recipe-time.ppm");
    ui.turn(+5);
    settle();
    check(m.text() == "12.5s", "a detent 0.1 s: " + m.text());
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && m.text() == "12.5s", "a release does not confirm it");
    ui.control(Control::Knob, Click::Single);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"amount","recipe":1,"value":12500})" && has(m.text(), "> 12.0 s"),
          "its single click does, in ms, and leaves");
    ui.turn(-1);
    ui.control(Control::Bottom, Click::Pressed);
    check(!m.open(), "the bottom button leaves the menus");

    // RecipeTypeScreen, and the icon it asks for.
    recipes[0]["mode"] = "ByWeight";
    ui.set_recipes(recipes, false);
    ui.update(s, clock_ms);
    open_entry(ui, "Edit Recipes");
    knob(ui);
    ui.turn(+2);
    knob(ui);
    check(m.text() == "  Single shot\n> Double shot (current)\n  Custom\n", "the HSG board's types:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe-type.ppm");
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"type","recipe":1,"value":"Custom"})" &&
              has(confirmed(), "> Custom") && has(m.text(), "> Double shot\n"),
          "Custom keeps its DoubleCup: set, and the screen leaves 500 ms later");
    knob(ui);
    ui.turn(-1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"type","recipe":1,"value":"SingleShot"})" &&
              m.text() == "> SingleCup (current)\n  SinglePortafilter\n",
          "Single shot has no DoubleCup: the icon screen opens in its place:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe-icon.ppm");
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"icon","recipe":1,"value":"SingleCup"})" &&
              has(m.text(), "> Double shot\n"),
          "left with no choice, the first icon is set (onLeftWithoutUserInput): " + m.text());
    ui.turn(+1);
    knob(ui);
    check(m.text() == "> DoubleCup (current)\n  DoublePortafilter\n", "the icon row opens the icons of its type:\n" + m.text());
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"icon","recipe":1,"value":"DoublePortafilter"})" &&
              has(confirmed(), "DoublePortafilter") && has(m.text(), "> icon DoubleCup"),
          "a release sets it, and the screen leaves 500 ms later");

    // RecipeValueScreen: the disc distance, with its icon.
    ui.turn(+1);
    settle();
    snapshot(out + "/menu-recipe-dd-row.ppm");
    knob(ui);
    check(m.text() == "[DiscDistance-32px_white] 85\xC2\xB5m",
          "Disc Distance opens its value screen at the recipe's own 85 µm, within the stock's 5 to 391: " + m.text());
    ui.turn(-1);
    settle();
    check(m.text() == "[DiscDistance-32px_white] 84\xC2\xB5m", "a detent a µm: " + m.text());
    snapshot(out + "/menu-recipe-dd.ppm");
    m.asked.clear();
    ui.control(Control::Knob, Click::Long);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"recipe","field":"coarseness","recipe":1,"value":84})" &&
              m.asked[1] == R"({"do":"recipe_dd_changed","recipe":1})",
          "the long press confirms it by weight at once: setRecipeDd, then changeRecipeDd");
    // The stock's range: up to agsaLimitUpper's 391 µm, and 150 µm taken.
    knob(ui);
    ui.turn(+1000);
    check(m.text() == "[DiscDistance-32px_white] 391\xC2\xB5m", "never past the stock's 391 µm: " + m.text());
    ui.turn(-241);
    settle();
    snapshot(out + "/menu-recipe-dd-150.ppm");
    m.asked.clear();
    ui.control(Control::Knob, Click::Long);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"recipe","field":"coarseness","recipe":1,"value":150})",
          "150 µm is set: " + (m.asked.empty() ? std::string("nothing asked") : m.asked[0]));
    knob(ui);
    ui.turn(-1000);
    check(m.text() == "[DiscDistance-32px_white] 5\xC2\xB5m", "nor below agsaLimitLower's 5 µm: " + m.text());
    ui.control(Control::Top, Click::Pressed);
    {
        // The row shows the recipe's own stored distance, 150 µm.
        auto r150 = recipes;
        r150[0]["coarseness_um"] = 150;
        ui.set_recipes(r150, false);
        ui.update(s, clock_ms);
        check(has(m.text(), "Disc Distance [DiscDistance-32px_white] 150 \xC2\xB5m"), "a recipe at 150 µm shows 150 µm:\n" + m.text());
        settle();
        snapshot(out + "/menu-recipe-150.ppm");
        ui.set_recipes(recipes, false);
        ui.update(s, clock_ms);
    }

    // RecipeValueScreen: the brew weight.
    ui.turn(+1);
    knob(ui);
    check(m.text() == "36g", "Brew Weight, no decimals: " + m.text());
    ui.turn(+1);
    m.asked.clear();
    ui.control(Control::Knob, Click::Single);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"brew_weight","recipe":1,"value":37000})", "a gram a detent");
    ui.turn(+1);
    settle();
    snapshot(out + "/menu-recipe-show.ppm");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"active","recipe":1,"value":false})", "Show Recipe flips it");
    ui.control(Control::Top, Click::Pressed);

    // A by-time recipe's distance asks about its time; a hidden one may be shown.
    ui.turn(+3);
    knob(ui);
    ui.turn(+4);
    knob(ui);
    ui.turn(-2);
    ui.control(Control::Knob, Click::Single);
    check(has(m.text(), "Coarseness influences grinding speed. Should time be adjusted for this?\n> Yes\n  No\n  Cancel"),
          "for a by-time recipe the value screen gives way to ddVolumePopup:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe-dd-time.ppm");
    ui.turn(+2);
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && has(m.text(), "> Disc Distance"), "Cancel sets nothing");
    knob(ui);
    ui.control(Control::Knob, Click::Single);
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"recipe","field":"coarseness","recipe":4,"value":72})" &&
              m.asked[1] == R"({"do":"recipe_dd_changed","recipe":4})",
          "No sets the distance, its time left alone, then changeRecipeDd");
    knob(ui);
    ui.turn(-2);
    ui.control(Control::Knob, Click::Single);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 2 && m.asked[0] == R"({"adjust_time":true,"do":"recipe","field":"coarseness","recipe":4,"value":70})" &&
              m.asked[1] == R"({"do":"recipe_dd_changed","recipe":4})" && has(m.text(), "> Disc Distance"),
          "Yes sets the distance with the time adjusted (setRecipeDdWithTimeAdjustment), then changeRecipeDd");
    ui.control(Control::Top, Click::Pressed);
    ui.turn(-1);
    knob(ui);
    check(has(m.text(), "> Manual based\n  Custom\n") && has(m.text(), "Brew Weight  0 g\n  Show Recipe [off]"),
          "by hand: no value row; no brew weight reads 0:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe-manual.ppm");
    ui.control(Control::Bottom, Click::Pressed);

    // The main screen's double click: the selected recipe's value.
    m.open_recipe_value(2, clock_ms);
    check(m.text() == "19.0g", "a recipe by weight opens its weight: " + m.text());
    settle();
    snapshot(out + "/recipe-value.ppm");
    ui.turn(-140);
    m.asked.clear();
    ui.control(Control::Knob, Click::Single);
    check(!m.open() && m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"amount","recipe":2,"value":5000})",
          "within 5.0 to 30.0 g; the click confirms and leaves for the main screen");
    m.open_recipe_value(3, clock_ms);
    check(!m.open(), "a recipe by hand opens nothing");

    // ValueEditor: a stored value outside the range opens clamped; one between two digits opens rounded, and is kept
    // when confirmed with no turn.
    recipes[1]["amount"] = 35000;
    ui.set_recipes(recipes, false);
    m.open_recipe_value(2, clock_ms);
    check(m.text() == "30.0g", "35 g opens at the range's 30.0 g: " + m.text());
    check(m.text() != "35.0g", "and must fail if it opened at 35.0 g");
    m.asked.clear();
    ui.control(Control::Knob, Click::Single);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"amount","recipe":2,"value":30000})",
          "confirmed, the clamped value is set");
    recipes[1]["amount"] = 18050;
    ui.set_recipes(recipes, false);
    m.open_recipe_value(2, clock_ms);
    check(m.text() == "18.1g", "18050 mg shows toDigits' 18.1 g: " + m.text());
    m.asked.clear();
    ui.control(Control::Knob, Click::Single);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"amount","recipe":2,"value":18050})",
          "confirmed with no turn, the raw 18050 mg is kept");
    m.open_recipe_value(2, clock_ms);
    ui.turn(+1);
    m.asked.clear();
    ui.control(Control::Knob, Click::Single);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"amount","recipe":2,"value":18200})",
          "a detent from 18.1 sets 18.2 g: " + (m.asked.empty() ? std::string() : m.asked[0]));
    {
        // The scroll indicator: the value's place among its ten's values within the range.
        ValueEditor v(18050, 5000, 30000, 1000, 1);
        check(v.digit_index() == 1 && v.digit_count_in_decade() == 10, "18.1 g: the second of ten");
        ValueEditor low(5000, 5000, 30000, 1000, 1);
        check(low.digit_index() == 0 && low.digit_count_in_decade() == 10, "5.0 g: the first of 5.0 to 5.9");
        ValueEditor top(30000, 5000, 30000, 1000, 1);
        check(top.digit_index() == 0 && top.digit_count_in_decade() == 1, "30.0 g: the only one of its ten");
        ValueEditor dd(64, 64, 73, 1, 0);
        check(dd.digit_index() == 0 && dd.digit_count_in_decade() == 6 && dd.apply(-1) == 0 && dd.apply(+20) == 9 &&
                  dd.digit_index() == 3 && dd.digit_count_in_decade() == 4,
              "64 to 73 µm: 64 the first of 64 to 69, 73 the fourth of 70 to 73");
        check(!(top.digit_count_in_decade() == 10), "and must fail if the range were not taken in");
    }

    // Ours: a recipe's name [my decision, 2026-12-06].
    check(recipe_title(recipes[0], 1) == "Recipe 1" && recipe_title({{"name", ""}}, 3) == "Recipe 3" &&
              recipe_title({{"name", "Espresso"}}, 3) == "Espresso",
          "a recipe's title: its name, else \"Recipe N\"");
    check(recipe_title({{"name", ""}}, 3) != "", "and must fail if a recipe with no name had no title");
    recipes[1]["name"] = "Espresso";
    ui.set_recipes(recipes, false);
    open_entry(ui, "Edit Recipes");
    ui.turn(+1);
    knob(ui);
    ui.turn(+20);
    check(has(m.text(), "Show Recipe [on]\n> Espresso\n"), "the name's row last, the stock's rows in their places, titled by the name:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe-name-row.ppm");
    // Its release: the stock's keyboard with the name; a long press on delete empties it; confirmed empty, it is
    // cleared.
    knob(ui);
    check(m.text() == "Recipe Name: Espresso[ ] #ffffff > A", "the keyboard opens with the name, the cursor after it: " + m.text());
    settle();
    snapshot(out + "/menu-recipe-name.ppm");
    ui.turn(+27);
    check(has(m.text(), "> delete"), "the delete key: " + m.text());
    ui.control(Control::Knob, Click::Long);
    ui.turn(-1);
    check(m.text() == "Recipe Name: [ ] #ffffff > confirm", "emptied, on confirm: " + m.text());
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"name","recipe":2,"value":""})" && has(m.text(), "> Espresso\n"),
          "confirmed empty, the name is cleared, the screen left: " + (m.asked.empty() ? std::string() : m.asked[0]));
    // Recipe 1, no name: 16 characters typed, a 17th refused with the stock's red flash, 16 confirmed.
    ui.control(Control::Bottom, Click::Pressed);
    open_entry(ui, "Edit Recipes");
    knob(ui);
    ui.turn(+20);
    check(has(m.text(), "> Recipe 1\n"), "a recipe with no name: \"Recipe 1\":\n" + m.text());
    knob(ui);
    check(m.text() == "Recipe Name: [ ] #ffffff > A", "its keyboard opens empty: " + m.text());
    ui.turn(+22);
    for (int i = 0; i < recipe_name_most; ++i) knob(ui);
    const std::string sixteen(static_cast<std::size_t>(recipe_name_most), 'W');
    check(m.text() == "Recipe Name: " + sixteen + "[ ] #ffffff > W", "16 W typed: " + m.text());
    settle();
    snapshot(out + "/menu-recipe-name-16.ppm");
    knob(ui);
    check(m.text() == "Recipe Name: " + sixteen + "[ ] #ff465f > W", "a 17th refused, the line red: " + m.text());
    check(!has(m.text(), sixteen + "W"), "and must fail if the 17th were typed");
    m.refresh(clock_ms + 1000);
    ui.turn(+4);
    check(has(m.text(), "> confirm"), "on confirm: " + m.text());
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"name","recipe":1,"value":")" + sixteen + R"("})",
          "the 16 confirmed: " + (m.asked.empty() ? std::string() : m.asked[0]));
    ui.control(Control::Bottom, Click::Pressed);
    recipes[1].erase("name");
    // Grind by Sync with the scale (the stock's GbS rows, GbsEnableScreen, GbsInfoScreen): hidden while it is off.
    recipes[1]["amount"] = 19000;
    ui.set_recipes(recipes, false);
    open_entry(ui, "Edit Recipes");
    knob(ui);
    check(!has(m.text(), "Enable GbS") && !has(m.text(), "Brew Time") && !has(m.text(), "GbS start DD"),
          "with the scale's Grind by Sync off, no GbS row:\n" + m.text());
    ui.control(Control::Bottom, Click::Pressed);
    ui.menu_data().settings["Bookoo.GbsEnabled"] = "true";
    ui.update(s, clock_ms);
    auto to = [&](const std::string& row) {
        for (int i = 0; i < 12 && !has(m.text(), "> " + row); ++i) ui.turn(+1);
        return has(m.text(), "> " + row);
    };
    open_entry(ui, "Edit Recipes");
    knob(ui);
    check(has(m.text(), "Disc Distance [DiscDistance-32px_white] 85 \xC2\xB5m\n  Enable GbS [off]\n  Brew Weight  36 g\n") &&
              !has(m.text(), "Brew Time") && !has(m.text(), "GbS start DD"),
          "on: Enable GbS after the distance, off, no Brew Time nor start value:\n" + m.text());
    check(to("Enable GbS"), "Enable GbS selectable");
    knob(ui);
    check(has(m.text(), "SELECT START VALUE\n") && has(m.text(), "Recipe DD\n") && has(m.text(), "Current DD\n") &&
              !has(m.text(), "SELECT DOSE TYPE"),
          "GbsEnableScreen: the start values first:\n" + m.text());
    settle();
    snapshot(out + "/gbs-enable.ppm");
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 3 && m.asked[0] == R"({"do":"recipe","field":"type","recipe":1,"value":"DoubleShot"})" &&
              m.asked[1] == R"({"do":"recipe","field":"icon","recipe":1,"value":"DoubleCup"})" &&
              m.asked[2] == R"({"do":"recipe","field":"gbs","recipe":1,"start":"current","value":true})",
          "a double shot in a double cup is ready for GbS: Current DD enables it at once");
    check(has(m.text(), "You activated GbS.\nThe system will self-adjust the grind time"), "then the HSG's note:\n" + m.text());
    settle();
    snapshot(out + "/gbs-activated.ppm");
    ui.control(Control::Knob, Click::Single);
    check(has(m.text(), "> Enable GbS"), "its click leaves it for the recipe's settings:\n" + m.text());
    recipes[0]["gbs"] = true;
    recipes[0]["gbs_data"] = R"({"gbsMode":1,"start_um":85})";
    recipes[0]["brew_time_ms"] = 25000;
    ui.set_recipes(recipes, false);
    ui.update(s, clock_ms);
    check(has(m.text(), "icon DoubleCup [gbs]\n") && has(m.text(), "Enable GbS [on]\n  Brew Time [Time-32px_white] 25.0 s\n  Brew Weight  36 g\n"
                                                                    "  GbS start DD 85 \xC2\xB5m\n  Show Recipe [on]"),
          "on: the icon's GbS overlay, Brew Time, Brew Weight, the start value:\n" + m.text());
    settle();
    snapshot(out + "/menu-recipe-gbs.ppm");
    check(to("Brew Time"), "Brew Time selectable");
    knob(ui);
    check(m.text() == "[Time-32px_white] 25.0s", "its value screen: " + m.text());
    ui.turn(+1);
    m.asked.clear();
    ui.control(Control::Knob, Click::Single);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"brew_time","recipe":1,"value":25100})", "a tenth of a second a detent");
    ui.turn(-12);
    knob(ui);
    check(has(m.text(), "If you need to adjust the recipe, you need to first disable GbS."), "the mode with GbS: GbsInfoScreen:\n" + m.text());
    settle();
    snapshot(out + "/gbs-info.ppm");
    ui.control(Control::Knob, Click::Single);
    check(to("Disc Distance"), "back, and to the distance");
    knob(ui);
    check(has(m.text(), "If you need to adjust Recipe DD, you need to first disable GbS."), "the distance with GbS: GbsInfoScreen:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    check(to("Enable GbS"), "back, and to Enable GbS");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"recipe","field":"gbs","recipe":1,"value":false})", "on, a release turns it off");
    check(to("Show Recipe"), "to Show Recipe");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"recipe","field":"gbs","recipe":1,"value":false})" &&
              m.asked[1] == R"({"do":"recipe","field":"active","recipe":1,"value":false})",
          "a recipe hidden loses its GbS first");
    check(recipe_icon_name(recipes[0]) == "DoubleCup/ByWeight+gbs", "the main screen's icon has it too: " + recipe_icon_name(recipes[0]));
    ui.control(Control::Top, Click::Pressed);
    // A single shot in a single portafilter is not: its dose type is asked.
    ui.turn(+1);
    knob(ui);
    check(to("Enable GbS"), "the second recipe's Enable GbS");
    knob(ui);
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && has(m.text(), "SELECT DOSE TYPE\n") && has(m.text(), "Single shot\n") && has(m.text(), "Double shot\n") &&
              !has(m.text(), "Single long shot"),
          "Recipe DD, the icon not GbS's: the dose types GbS offers on the HSG board:\n" + m.text());
    settle();
    snapshot(out + "/gbs-dose-type.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "SELECT START VALUE\n  Recipe DD\n> Current DD\n"),
          "the top button goes back to the start values, at Recipe DD's ddInitType − 1, as the stock's:\n" + m.text());
    ui.turn(-1);
    knob(ui);
    check(to("Double shot"), "the double shot");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 3 && m.asked[0] == R"({"do":"recipe","field":"type","recipe":2,"value":"DoubleShot"})" &&
              m.asked[1] == R"({"do":"recipe","field":"icon","recipe":2,"value":"DoubleCup"})" &&
              m.asked[2] == R"({"do":"recipe","field":"gbs","recipe":2,"start":"recipe","value":true})",
          "its type and icon, then GbS from Recipe DD");
    ui.control(Control::Bottom, Click::Pressed);

    ui.set_recipes(saved_recipes, true);
    ui.menu_data().settings = saved_settings;
}

// Notifications, Info and the disc distance screen (alerts.cpp, info.cpp, disc-distance.cpp), as their QML drives them.
void info_menus(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    if (m.open()) m.leave_menu();
    clock_ms += 1000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    ui.update(s, clock_ms);
    // Let the menus' animations end before a picture is taken.
    auto settle = [] {
        clock_ms += 400;
        lv_timer_handler();
    };
    // ActiveAlertsMenu.
    open_entry(ui, "Notifications");
    check(has(m.text(), "NOTIFICATIONS\n  No active alerts\n  ---\n> Historic Alerts >\n") && !has(m.text(), "Acknowledge All"),
          "Notifications with no alert: the passive No active alerts, no Acknowledge All, Historic Alerts:\n" + m.text());
    settle();
    snapshot(out + "/menu-notifications-none.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "> Notifications"), "its top button leaves it");
    check(has(m.text(), "notifications icon: Notification-72px_white\n"), "no urgency: the main menu's Plain icon");
    auto active = [](const char* type, const char* uuid, const char* time, bool acknowledged) {
        return nlohmann::json{{"type", type}, {"uuid", uuid}, {"time", time}, {"acknowledged", acknowledged}};
    };
    s["alerts"] = {active("UnreliableGbwOperation", "{gbw}", "2026-11-26T00:29:11Z", false),
                   active("FastPortafilterSwapDetected", "{swap}", "2026-04-02T18:19:32Z", false)};
    s["alert_urgency"] = 1;
    ui.update(s, clock_ms);
    check(has(m.text(), "notifications icon: Notification_Info-72px_white\n"), "Low: the Info icon, while the menu is open");
    settle();
    snapshot(out + "/menu-main-notification-info.ppm");
    s["alert_urgency"] = 2;
    ui.update(s, clock_ms);
    check(has(m.text(), "notifications icon: Notification_Alert-72px_white\n"), "Normal: the Warning icon (its file Notification_Alert)");
    s["alert_urgency"] = 4;
    ui.update(s, clock_ms);
    check(has(m.text(), "notifications icon: Notification_Error-72px_white\n"), "Highest: the Alert icon (its file Notification_Error)");
    s["alert_urgency"] = 0;
    ui.update(s, clock_ms);
    check(has(m.text(), "notifications icon: Notification-72px_white\n"),
          "every alert acknowledged: Plain again, though alerts are listed");
    s["alert_urgency"] = 1;
    ui.update(s, clock_ms);
    knob(ui);
    check(has(m.text(), "> [info] Unreliable GbW operation\n") && has(m.text(), "  [info] Fast Portafilter Swap Detected\n") &&
              has(m.text(), "---\n  Acknowledge All >\n  Historic Alerts >") && !has(m.text(), "No active alerts") &&
              !has(m.text(), "AM"),
          "each active alert a row, its title and urgency from the stock's table, no time; Acknowledge All, Historic "
          "Alerts:\n" + m.text());
    settle();
    snapshot(out + "/menu-notifications.ppm");
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "Unreliable GbW operation\n> The GbW function is currently unreliable") &&
              has(m.text(), "  11/26/26 12:29 AM\n  Acknowledge\n") && m.asked.empty(),
          "a row opens AlertDetailsScreen, the subtitle's first line selected, the time as Qt's en_US short format "
          "gives it, and Acknowledge for this alert alone:\n" + m.text());
    settle();
    snapshot(out + "/menu-alert-details.ppm");
    ui.turn(+1);
    check(has(m.text(), "> (line)"), "the knob scrolls through the subtitle's lines");
    ui.turn(+9);
    check(has(m.text(), "> Acknowledge\n"), "the time is passive; the cursor stops on Acknowledge:\n" + m.text());
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"acknowledge","uuid":"{gbw}"})" && has(m.text(), "NOTIFICATIONS"),
          "Acknowledge asks for this alert by its uuid, and leaves: " + (m.asked.empty() ? "" : m.asked[0]));
    s["alerts"][0]["acknowledged"] = true;
    ui.update(s, clock_ms);
    ui.turn(-9);
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "Unreliable GbW operation") && has(m.text(), "11/26/26 12:29 AM") && !has(m.text(), "Acknowledge"),
          "an acknowledged alert is still listed, and cannot be acknowledged again:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "  4/2/26 6:19 PM\n  Acknowledge\n"), "the other alert, its time in the afternoon:\n" + m.text());
    s["alerts"][1]["acknowledged"] = true;
    ui.update(s, clock_ms);
    check(has(m.text(), "4/2/26 6:19 PM") && !has(m.text(), "Acknowledge"),
          "acknowledged elsewhere while open: its Acknowledge goes, as canAcknowledge's binding does:\n" + m.text());
    s["alerts"][1]["acknowledged"] = false;
    ui.update(s, clock_ms);
    check(has(m.text(), "  Acknowledge\n"), "and comes back with it");
    ui.control(Control::Top, Click::Pressed);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "Acknowledge all alerts?\n> No\n  Yes"), "Acknowledge All asks, the cursor on No:\n" + m.text());
    settle();
    snapshot(out + "/menu-acknowledge-all.ppm");
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && has(m.text(), "> Acknowledge All"), "No asks nothing and leaves");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"acknowledge"})" && has(m.text(), "> Acknowledge All"),
          "Yes acknowledges all, and leaves");
    s["alerts"] = {active("PfHolderTouchedAtPurgeGrindStart", "{touch}", "", false)};
    ui.update(s, clock_ms);
    // SettingsScreen makes its rows again and keeps the cursor's index, here on Historic Alerts; the stock's
    // Repeater would keep it on Acknowledge All's own row.
    check(has(m.text(), "  [info] Touch detected\n  ---\n  Acknowledge All >\n"),
          "the list follows the alerts: " + m.text());
    ui.turn(-9);
    knob(ui);
    check(has(m.text(), "Touch detected") && has(m.text(), "\n  \n"), "a time not known: the row empty, as the stock's:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);

    // AlertsHistoryMenu and AlertsHistorySubMenu, from the control program's history.
    nlohmann::json ntc = nlohmann::json::array();
    for (int i = 0; i < 99; ++i) ntc.push_back({{"type", "Ntc1Failed"}, {"uuid", "{ntc-" + std::to_string(i) + "}"}, {"time", "2026-11-02T08:01:00Z"}});
    history_answer = {{"ok", true},
                      {"groups",
                       {{{"type", "Ntc1Failed"}, {"skipped", true}, {"alerts", ntc}},
                        {{"type", "InternetConnectionFailed"},
                         {"skipped", false},
                         {"alerts", {{{"type", "InternetConnectionFailed"}, {"uuid", "{net}"}, {"time", "2026-11-03T13:05:00Z"}}}}},
                        {{"type", "UnreliableGbwOperation"},
                         {"skipped", false},
                         {"alerts", {{{"type", "UnreliableGbwOperation"}, {"uuid", "{gbw-2}"}, {"time", "2026-11-04T09:00:00Z"}},
                                     {{"type", "UnreliableGbwOperation"}, {"uuid", "{gbw-1}"}, {"time", "2026-11-04T08:00:00Z"}}}}}}}};
    ui.turn(+9);
    check(has(m.text(), "> Historic Alerts >"), "Historic Alerts last:\n" + m.text());
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"get":"alert_history"})", "Historic Alerts asks for the history");
    check(has(m.text(), "ALERT HISTORY\n> [warning] NTC1 failed (99+) | 11/2/26 8:01 AM | NTC1 sensor") &&
              has(m.text(), "  [warning] Internet connection failed (1) | 11/3/26 1:05 PM | No cloud or GbS") &&
              has(m.text(), "  [info] Unreliable GbW operation (2) | 11/4/26 9:00 AM | The GbW") && has(m.text(), "…\n"),
          "a row a group, its newest alert, its count (99+ past 99), its time, its subtitle on one line:\n" + m.text());
    settle();
    snapshot(out + "/menu-alert-history.ppm");
    knob(ui);
    const std::string group = m.text();
    check(has(group, "ALERT HISTORY GROUP\n> [warning] NTC1 failed | 11/2/26 8:01 AM | NTC1 sensor") &&
              std::count(group.begin(), group.end(), '\n') == 100,
          "a group of more opens its alerts, 99, without a counter: " + group.substr(0, 200));
    settle();
    snapshot(out + "/menu-alert-history-group.ppm");
    knob(ui);
    check(has(m.text(), "NTC1 failed\n> NTC1 sensor") && has(m.text(), "11/2/26 8:01 AM") && !has(m.text(), "Acknowledge"),
          "each opens its AlertDetailsScreen; not active, not acknowledged:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Top, Click::Pressed);
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "Internet connection failed\n> No cloud or GbS") && has(m.text(), "  Do not show again [off]\n") &&
              !has(m.text(), "Acknowledge") && m.asked.empty(),
          "a group of one opens its AlertDetailsScreen at once; InternetConnectionFailed has Do not show again:\n" + m.text());
    ui.turn(+9);
    knob(ui);
    check(!m.asked.empty() && m.asked[0] == R"({"do":"setting","key":"Cloud.InternetAlertPopupAccepted","value":true})",
          "Do not show again sets Cloud.InternetAlertPopupAccepted: " + (m.asked.empty() ? "" : m.asked[0]));
    ui.menu_data().settings["Cloud.InternetAlertPopupAccepted"] = "true";
    ui.update(s, clock_ms);
    check(has(m.text(), "> Do not show again [on]\n"), "and shows it turned on, the cursor kept:\n" + m.text());
    settle();
    snapshot(out + "/menu-alert-details-internet.ppm");
    ui.control(Control::Top, Click::Pressed);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "ALERT HISTORY GROUP\n> [info] Unreliable GbW operation | 11/4/26 9:00 AM") &&
              has(m.text(), "  [info] Unreliable GbW operation | 11/4/26 8:00 AM") && !has(m.text(), "Do not show again"),
          "a group of two: both, the newest first; Do not show again is InternetConnectionFailed's alone:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Top, Click::Pressed);
    history_answer = {{"ok", true}, {"groups", nlohmann::json::array()}};
    knob(ui);
    check(has(m.text(), "ALERT HISTORY\n  No active alerts"), "an empty log: No active alerts:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    history_answer = {{"ok", false}, {"error", "the log cannot be read"}};
    knob(ui);
    check(has(m.text(), "the log cannot be read") && !has(m.text(), "ALERT HISTORY"), "a history refused: the ErrorPopup says why");
    ui.control(Control::Top, Click::Pressed);
    s["alerts"] = nlohmann::json::array();
    s["alert_urgency"] = 0;
    ui.update(s, clock_ms);
    ui.control(Control::Bottom, Click::Pressed);
    check(!m.open(), "the bottom button leaves the menus");

    // InfoMenu.
    ui.menu_data().info = {{"ok", true}, {"grinder_sn", "1234567"}, {"hmi_sn", "35659A"}, {"software_version", "V00.01-20261203"}};
    ui.menu_data().counters = {{"discUsageTime100ms", 2250000}};
    open_entry(ui, "Info");
    check(has(m.text(), "MACHINE INFO\n> Grinder SN = 1234567 | HMI SN = 35659A | Software Version = V00.01-20261203\n  BURR HEALTH\n"
                        "  Burr Health [bar 0.2500]"),
          "Info: the machine's group as one stop, then the burr's health over 250 h:\n" + m.text());
    settle();
    snapshot(out + "/menu-info.ppm");
    ui.turn(+1);
    check(has(m.text(), "> Burr Health [bar"), "the health bar is a stop of its own");
    settle();
    snapshot(out + "/menu-info-burr.ppm");
    ui.menu_data().counters = nlohmann::json::object();
    ui.menu_data().info = nlohmann::json::object();
    ui.update(s, clock_ms);
    check(has(m.text(), "Grinder SN = Invalid") && has(m.text(), "[bar 0.0100]"), "with nothing known: Invalid, and the bar at its least 0.01");
    ui.control(Control::Bottom, Click::Pressed);

    // DirectAgsaScreen.
    ui.control(Control::Knob, Click::Single);
    check(m.text() == "Disc distance: 69\xC2\xB5m (5 to 391)",
          "the knob's click opens the disc distance at the discs' distance, in the stock's range: " + m.text());
    settle();
    snapshot(out + "/disc-distance.ppm");
    ui.turn(-3);
    check(m.text() == "Disc distance: 66\xC2\xB5m (5 to 391)", "a detent a µm: " + m.text());
    settle();
    snapshot(out + "/disc-distance-66.ppm");
    ui.turn(+1000);
    check(m.text() == "Disc distance: 391\xC2\xB5m (5 to 391)", "never past the stock's top: " + m.text());
    ui.turn(-1000);
    check(m.text() == "Disc distance: 5\xC2\xB5m (5 to 391)", "nor below its bottom: " + m.text());
    ui.turn(+59);
    m.asked.clear();
    knob(ui);
    check(!m.open() && m.asked.size() == 1 && m.asked[0] == R"({"do":"distance","um":64})",
          "the knob's release drives the discs there and leaves the menus");
    // A drive the control program refuses: an ErrorPopup says why; else nothing pops up.
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("do", "") == "distance") return {{"ok", false}, {"error", "the discs are moving"}};
        return nullptr;
    };
    ui.control(Control::Knob, Click::Single);
    ui.turn(+16);
    knob(ui);
    check(m.open() && has(m.text(), "the discs are moving"), "a refused drive: an ErrorPopup says why:\n" + m.text());
    knob(ui);
    check(!m.open(), "Ok leaves it");
    answer = nullptr;
    ui.control(Control::Knob, Click::Single);
    ui.turn(+16);
    m.asked.clear();
    knob(ui);
    check(!m.open() && m.asked.size() == 1 && m.asked[0] == R"({"do":"distance","um":85})", "85 µm, 16.2 µm past the stored 68.8, goes and nothing pops up");
    ui.control(Control::Knob, Click::Single);
    ui.turn(+1);
    m.asked.clear();
    ui.control(Control::Knob, Click::Long);
    check(!m.open() && m.asked.size() == 1 && m.asked[0] == R"({"do":"distance","um":70})", "so does its long press");
    ui.control(Control::Knob, Click::Single);
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(!m.open() && m.asked.empty(), "the top button leaves without a move");
    ui.control(Control::Knob, Click::Single);
    ui.control(Control::Bottom, Click::Pressed);
    check(m.text().find("> Adjust to 69\xC2\xB5m and save as Recipe DD\n  Use Recipe DD 69\xC2\xB5m\n") != std::string::npos,
          "the bottom button opens ddEditMenu, its second row the binding's completion value as Qt 5.15 gives it:\n" + m.text());
    check(m.text().find("\n  \n") == std::string::npos, "and must fail if that row were untitled");
    settle();
    snapshot(out + "/disc-distance-menu.ppm");
    knob(ui);
    check(!m.open() && m.asked.size() == 2 && m.asked[0] == R"({"do":"recipe","field":"coarseness","recipe":2,"value":69})" &&
              m.asked[1] == R"({"do":"distance","um":69})",
          "Adjust saves the recipe's distance and drives there, leaving both screens");
    ui.control(Control::Knob, Click::Single);
    ui.turn(-2);
    ui.control(Control::Bottom, Click::Pressed);
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(!m.open() && m.asked.size() == 1 && m.asked[0] == R"({"do":"distance","um":69})", "Use Recipe DD drives to recipe 2's 69 µm");

    // fakeTargetedDdValue: the distance read in whole µm, the target instead within 2 µm of it, 0 with none read.
    auto opened_at = [&](const nlohmann::json& state_now) {
        ui.update(state_now, clock_ms);
        ui.control(Control::Knob, Click::Single);
        const std::string t = m.text();
        ui.control(Control::Top, Click::Pressed);
        return t;
    };
    nlohmann::json t = s;
    t["target_um"] = 70.5;  // 71 µm, 2 from the 69 read
    check(opened_at(t) == "Disc distance: 71\xC2\xB5m (5 to 391)", "within 2 µm of the target, the target: " + opened_at(t));
    t["target_um"] = 72;
    check(opened_at(t) == "Disc distance: 69\xC2\xB5m (5 to 391)", "3 µm from it, the distance read: " + opened_at(t));
    t["distance_um"] = 66.5;  // 665 dum: (665 + 5) / 10 = 67
    t.erase("target_um");
    check(opened_at(t) == "Disc distance: 67\xC2\xB5m (5 to 391)", "a tenth rounded half away from zero: " + opened_at(t));
    t["distance_um"] = nullptr;
    check(opened_at(t) == "Disc distance: 5\xC2\xB5m (5 to 391)", "with no distance read, 0, which the range takes to its least: " + opened_at(t));
    check(opened_at(t) != "Disc distance: 69\xC2\xB5m (5 to 391)", "and must fail if it kept the last distance");
    ui.update(s, clock_ms);
}

// Portafilter Management, a recipe's PF Allocation and Info's release notes (portafilters.cpp, recipes.cpp, info.cpp),
// as their QML drives them, against a made-up control program that answers as the stock's PortafilterManager does.
void portafilter_menus(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    if (m.open()) m.leave_menu();
    const nlohmann::json saved_recipes = ui.menu_data().recipes, saved_settings = ui.menu_data().settings;
    clock_ms += 1000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    s["portafilter"]["index"] = -1;
    s["portafilter"]["scan"] = {{"state", "Idle"}, {"weight_mg", 0}};
    auto scan = [&](const char* st, long mg) {
        s["portafilter"]["scan"] = {{"state", st}, {"weight_mg", mg}};
        ui.update(s, clock_ms);
    };
    auto settle = [&] {
        clock_ms += 400;
        lv_timer_handler();
        ui.update(s, clock_ms);
    };
    auto pf = [](int id, long mg, const nlohmann::json& recipe) {
        return nlohmann::json{{"portafilter_id", id}, {"weight_mg", mg}, {"weight_tolerance_mg", 3000}, {"recipe_index", recipe}};
    };
    const nlohmann::json two = nlohmann::json::array({pf(1, 520000, 1), pf(2, 610000, nullptr)});
    ui.set_recipes(nlohmann::json::array({{{"recipe_index", 1}, {"active", 1}, {"mode", "ByWeight"}, {"amount", 12000}, {"type", "DoubleShot"},
                                           {"icon", "DoubleCup"}, {"coarseness_um", 70}, {"brew_weight_mg", 36000}},
                                          {{"recipe_index", 2}, {"active", 1}, {"mode", "ByWeight"}, {"amount", 19000}, {"type", "SingleShot"},
                                           {"icon", "SinglePortafilter"}, {"coarseness_um", 69}, {"brew_weight_mg", 18000}}}),
                   true);
    ui.menu_data().settings = {{"Grinding.Portafilter.DetectionEnabled", "true"}, {"Grinding.LoadCell.Disabled", "false"}};
    ui.menu_data().portafilters = two;
    ui.update(s, clock_ms);

    // RecipeMenuScreen: a recipe's row shows its portafilters' icon.
    open_entry(ui, "Edit Recipes");
    check(has(m.text(), "> 12.0g DoubleCup shown [PF1]\n  19.0g SinglePortafilter shown\n"),
          "Edit Recipes: recipe 1's row with the PortafilterIcon of its portafilter, recipe 2's without:\n" + m.text());
    settle();
    snapshot(out + "/pf-recipes.ppm");

    // PortafilterMenu.
    ui.turn(+9);
    knob(ui);
    check(m.text() == "  PORTAFILTER MANAGEMENT\n> [PF1] Portafilter 1 = 520.0g | Tolerance +/- = 3.0g ---\n"
                      "  [PF2] Portafilter 2 = 610.0g | Tolerance +/- = 3.0g ---\n  Add Portafilter\n",
          "Portafilter Management opens PortafilterMenu: a group a portafilter, then Add Portafilter:\n" + m.text());
    settle();
    snapshot(out + "/pf-menu.ppm");
    s["portafilter"]["index"] = 1;
    ui.update(s, clock_ms);
    check(has(m.text(), "[PF2] Portafilter 2 = 610.0g | Tolerance +/- = 3.0g (detected)") && !has(m.text(), "3.0g (detected) ---\n  [PF2]"),
          "the detected portafilter, and only it, is highlighted:\n" + m.text());
    settle();
    snapshot(out + "/pf-menu-detected.ppm");
    s["portafilter"]["index"] = -1;
    ui.menu_data().portafilters = nlohmann::json::array();
    for (int i = 1; i <= 6; ++i) ui.menu_data().portafilters.push_back(pf(i, 100000 * i, nullptr));
    ui.update(s, clock_ms);
    check(has(m.text(), "[PF6] Portafilter 6") && !has(m.text(), "Add Portafilter"), "six portafilters: no Add (portafiltersExhausted)");
    ui.menu_data().portafilters = two;
    ui.menu_data().settings["Grinding.Portafilter.DetectionEnabled"] = "false";
    ui.update(s, clock_ms);
    check(!has(m.text(), "Add Portafilter"), "detection off: no Add");
    ui.menu_data().settings["Grinding.Portafilter.DetectionEnabled"] = "true";
    ui.update(s, clock_ms);

    // PortafilterScan from Add Portafilter.
    ui.turn(+9);
    m.asked.clear();
    s["portafilter"]["scan"] = {{"state", "Succeeded"}, {"weight_mg", 700000}};  // a scan's result from before
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"portafilter_scan","on":true})" && m.text() == "Please insert Portafilter\n0.000g",
          "Add Portafilter opens the scan, which starts it: " + m.text());
    ui.update(s, clock_ms);
    check(m.text() == "Please insert Portafilter\n0.000g", "a result from before this scan is passed over");
    scan("Scanning", 300000);
    check(m.text() == "Please insert Portafilter\n300.0g", "the weight while it scans: " + m.text());
    settle();
    snapshot(out + "/pf-scan.ppm");
    scan("Succeeded", 559000);
    check(m.text() == "Please insert Portafilter\n559.0g (succeeded)", "its success shows the weight: " + m.text());
    settle();
    snapshot(out + "/pf-scan-succeeded.ppm");
    answer = [](const nlohmann::json& r) {
        return r.value("action", "") == "add" ? nlohmann::json{{"ok", true}, {"result", "Success"}} : nlohmann::json();
    };
    m.asked.clear();
    clock_ms += 599;
    ui.update(s, clock_ms);
    check(m.asked.empty() && has(m.text(), "(succeeded)"), "for 1 s");
    clock_ms += 1;
    ui.update(s, clock_ms);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"portafilter_scan","on":false})" &&
              m.asked[1] == R"({"action":"add","do":"portafilter","weight_mg":559000})" && has(m.text(), "PORTAFILTER 3\n"),
          "then the scan stops and leaves, the weight is added, and the new portafilter's settings open:\n" + m.text());
    answer = nullptr;
    ui.menu_data().portafilters.push_back({{"portafilter_id", 3}, {"weight_mg", 559000}, {"weight_tolerance_mg", 2000}, {"recipe_index", nullptr}});
    scan("Idle", 0);
    check(m.text() == "  PORTAFILTER 3\n> Weight / Click to rescan = 559.0g\n  Tolerance +/- = 2.0g\n  Delete\n",
          "PortafilterSettings: weight, tolerance, delete:\n" + m.text());
    settle();
    snapshot(out + "/pf-settings.ppm");

    // The tolerance.
    ui.turn(+1);
    knob(ui);
    check(m.text() == "Tolerance +/-: 2.0g", "Tolerance opens EditQuantityScreen: " + m.text());
    ui.turn(-100);
    check(m.text() == "Tolerance +/-: 0.5g", "not below 0.5 g: " + m.text());
    ui.turn(+200);
    check(m.text() == "Tolerance +/-: 10.0g", "nor above 10.0 g: " + m.text());
    answer = [](const nlohmann::json& r) {
        return r.value("action", "") == "tolerance"
                   ? nlohmann::json{{"ok", false}, {"result", "RangeOverlap"}, {"overlap_mask", 3}, {"error", "RangeOverlap"}}
                   : nlohmann::json();
    };
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"action":"tolerance","do":"portafilter","index":2,"tolerance_mg":10000})" &&
              m.text() == "[1/2] Portafilter tolerance overlaps\nwith existing portafilter\n> Ok\n",
          "a tolerance that overlaps: its popup with the overlapped portafilters' icon:\n" + m.text());
    settle();
    snapshot(out + "/pf-overlap.ppm");
    answer = nullptr;
    knob(ui);
    check(has(m.text(), "> Tolerance +/- = 2.0g"), "its Ok leaves it: " + m.text());

    // The weight's rescan: refused with the load cell disabled; failed, retried, cancelled; overlapping; left.
    ui.turn(-1);
    ui.menu_data().settings["Grinding.LoadCell.Disabled"] = "true";
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && m.text() == "Scan for PF not\npossible while\nGbW is disabled\n> Ok\n",
          "with the load cell disabled no scan, an ErrorPopup:\n" + m.text());
    settle();
    snapshot(out + "/pf-gbw-disabled.ppm");
    knob(ui);
    ui.menu_data().settings["Grinding.LoadCell.Disabled"] = "false";
    knob(ui);
    scan("Scanning", 100000);
    scan("Failed", 100000);
    check(m.text() == "PF scan failed\n> Retry\n  Cancel\n", "a failed scan asks Retry or Cancel:\n" + m.text());
    settle();
    snapshot(out + "/pf-scan-failed.ppm");
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"portafilter_scan","on":false})" &&
              m.asked[1] == R"({"do":"portafilter_scan","on":true})" && has(m.text(), "Please insert Portafilter"),
          "Retry stops the scan and starts it again");
    ui.update(s, clock_ms);
    check(has(m.text(), "Please insert Portafilter"), "the failure from before is passed over");
    scan("Scanning", 0);
    scan("Failed", 0);
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(m.asked.size() == 2 && m.asked[0] == R"({"do":"portafilter_scan","on":false})" && has(m.text(), "> Weight / Click to rescan"),
          "Cancel stops it and leaves the scan too: " + m.text());
    knob(ui);
    scan("Scanning", 520000);
    scan("Succeeded", 521000);
    answer = [](const nlohmann::json& r) {
        return r.value("action", "") == "weight"
                   ? nlohmann::json{{"ok", false}, {"result", "RangeOverlap"}, {"overlap_mask", 1}, {"error", "RangeOverlap"}}
                   : nlohmann::json();
    };
    m.asked.clear();
    clock_ms += 1000;
    ui.update(s, clock_ms);
    check(m.asked.size() == 2 && m.asked[1] == R"({"action":"weight","do":"portafilter","index":2,"weight_mg":521000})" &&
              m.text() == "[PF1] Portafilter weight overlaps\nwith existing portafilter\n> Ok\n",
          "a rescanned weight that overlaps PF1:\n" + m.text());
    answer = nullptr;
    knob(ui);
    scan("Idle", 0);
    knob(ui);
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"portafilter_scan","on":false})" && has(m.text(), "> Weight"),
          "the top button leaves the scan, which stops it");
    answer = [](const nlohmann::json& r) {
        return r.value("do", "") == "portafilter_scan" && r.value("on", false) ? nlohmann::json{{"ok", false}, {"error", "grinding"}}
                                                                               : nlohmann::json();
    };
    knob(ui);
    ui.update(s, clock_ms);
    check(m.text() == "grinding\n> Ok\n", "a scan the control program refuses says why: " + m.text());
    answer = nullptr;
    knob(ui);
    check(has(m.text(), "> Weight"), "and leaves for the settings");

    // Delete.
    ui.turn(+2);
    knob(ui);
    check(m.text() == "Delete PF3?\n> Cancel\n  Delete\n", "Delete asks, Cancel first:\n" + m.text());
    settle();
    snapshot(out + "/pf-delete.ppm");
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && has(m.text(), "> Delete"), "Cancel deletes nothing");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(m.asked.size() == 1 && m.asked[0] == R"({"action":"delete","do":"portafilter","index":2})" &&
              has(m.text(), "PORTAFILTER MANAGEMENT"),
          "Delete leaves both screens, then removes it:\n" + m.text());
    ui.menu_data().portafilters = two;
    ui.update(s, clock_ms);

    // Add with a weight that overlaps; and a result that is neither.
    ui.turn(+9);
    knob(ui);
    scan("Scanning", 520000);
    scan("Succeeded", 520400);
    answer = [](const nlohmann::json& r) {
        return r.value("action", "") == "add" ? nlohmann::json{{"ok", false}, {"result", "RangeOverlap"}, {"overlap_mask", 1}, {"error", "RangeOverlap"}}
                                              : nlohmann::json();
    };
    clock_ms += 1000;
    ui.update(s, clock_ms);
    check(m.text() == "[PF1] Portafilter weight overlaps\nwith existing portafilter\n> Ok\n", "a new weight that overlaps PF1:\n" + m.text());
    settle();
    snapshot(out + "/pf-add-overlap.ppm");
    knob(ui);
    check(has(m.text(), "> Add Portafilter"), "its Ok leaves for the menu");
    knob(ui);
    scan("Scanning", 800000);
    scan("Succeeded", 800000);
    answer = [](const nlohmann::json& r) {
        return r.value("action", "") == "add" ? nlohmann::json{{"ok", false}, {"result", "PortafiltersExhausted"}, {"error", "PortafiltersExhausted"}}
                                              : nlohmann::json();
    };
    clock_ms += 1000;
    ui.update(s, clock_ms);
    check(has(m.text(), "PORTAFILTER MANAGEMENT\n") && has(m.text(), "> Add Portafilter"), "any other result shows nothing, as the stock's");
    answer = nullptr;
    scan("Idle", 0);
    ui.control(Control::Bottom, Click::Pressed);

    // RecipeSettingsScreen's PF Allocation and RecipePortafilterScreen.
    ui.menu_data().portafilters.push_back(pf(3, 700000, 2));
    ui.update(s, clock_ms);
    open_entry(ui, "Edit Recipes");
    knob(ui);
    check(has(m.text(), "  icon DoubleCup\n  PF Allocation [PF1]\n  Disc Distance"),
          "a recipe's settings: PF Allocation with its portafilters' icon, after the icon:\n" + m.text());
    settle();
    snapshot(out + "/pf-recipe.ppm");
    ui.turn(+4);
    knob(ui);
    check(m.text() == "Multiple\nSelect / Deselect\n> PF1 [chosen]\n  PF2\n  PF3 [unavailable]\n",
          "PF Allocation opens RecipePortafilterScreen: its own chosen, a free one, another recipe's unavailable:\n" + m.text());
    settle();
    snapshot(out + "/pf-allocation.ppm");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(m.text() == "Multiple\nSelect / Deselect\n  PF1\n  PF2 [chosen]\n> PF3 [unavailable]\n",
          "the knob flips PF1 off and PF2 on; another recipe's is not taken:\n" + m.text());
    s["portafilter"]["index"] = 0;
    ui.update(s, clock_ms);
    check(has(m.text(), "  PF1 [chosen]\n"), "the detected portafilter is chosen as it is detected");
    s["portafilter"]["index"] = -1;
    ui.update(s, clock_ms);
    check(has(m.text(), "  PF1\n  PF2 [chosen]"), "and let go of as it goes");
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(m.asked.size() == 1 && m.asked[0] == R"({"do":"portafilter_mask","mask":2,"recipe":1})" && has(m.text(), "> PF Allocation"),
          "the top button saves the changed mask and leaves");
    knob(ui);
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(m.asked.empty(), "an unchanged mask is not saved");
    knob(ui);
    knob(ui);
    answer = [](const nlohmann::json& r) {
        return r.value("do", "") == "portafilter_mask" ? nlohmann::json{{"ok", false}, {"error", "no recipe 1"}} : nlohmann::json();
    };
    ui.control(Control::Top, Click::Pressed);
    check(m.text() == "no recipe 1\n> Ok\n", "a refused save says why: " + m.text());
    knob(ui);
    answer = nullptr;
    m.asked.clear();
    ui.control(Control::Bottom, Click::Pressed);
    check(!m.open() && m.asked.size() == 1, "the bottom button saves and leaves the menus");
    ui.menu_data().portafilters = nlohmann::json::array();
    ui.update(s, clock_ms);
    open_entry(ui, "Edit Recipes");
    knob(ui);
    check(!has(m.text(), "PF Allocation") && !has(m.text(), "[PF"), "no portafilters: no PF Allocation, no icon");
    ui.menu_data().portafilters = two;
    ui.menu_data().settings["Grinding.LoadCell.Disabled"] = "true";
    ui.update(s, clock_ms);
    check(!has(m.text(), "PF Allocation"), "the load cell disabled: no PF Allocation");
    ui.control(Control::Bottom, Click::Pressed);

    // InfoMenu's Release Notes.
    ui.menu_data().info = {{"ok", true}, {"grinder_sn", "1234567"}, {"hmi_sn", "35659A"}, {"software_version", "V00.01-20261203"},
                           {"release_notes", "Our own firmware for the E64 WS: the stock grinder's grinding, recipes, portafilters and "
                                             "menus, without the cloud."}};
    open_entry(ui, "Info");
    check(has(m.text(), "Software Version = V00.01-20261203\n  Release Notes >\n"), "Info: Release Notes, as there are notes:\n" + m.text());
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "RELEASE NOTES\n> Software Version = V00.01-20261203\n  Our own firmware for the E64 WS") && has(m.text(), "  (line)\n"),
          "the notes' screen: the version, then the notes, a stop a line:\n" + m.text());
    settle();
    snapshot(out + "/info-release-notes.ppm");
    ui.turn(+3);
    check(has(m.text(), "> (line)"), "the knob scrolls through them");
    settle();
    snapshot(out + "/info-release-notes-end.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(!has(m.text(), "Web Certificate"), "no certificate's fingerprint: no Web Certificate row");
    ui.menu_data().info["certificate_sha256"] =
        "A0:A1:A2:A3:A4:A5:A6:A7:A8:A9:AA:AB:AC:AD:AE:AF:B0:B1:B2:B3:B4:B5:B6:B7:B8:B9:BA:BB:BC:BD:BE:BF";
    ui.update(s, clock_ms);
    check(has(m.text(), "Release Notes >\n  Web Certificate >\n"), "Info: Web Certificate after Release Notes:\n" + m.text());
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "WEB CERTIFICATE\n> SHA-256 fingerprint:\nA0:A1:A2:A3:A4:A5:A6:A7\nA8:A9:AA:AB:AC:AD:AE:AF\n"
                        "B0:B1:B2:B3:B4:B5:B6:B7\nB8:B9:BA:BB:BC:BD:BE:BF\n  (line)\n"),
          "its screen: the fingerprint in four lines of eight pairs:\n" + m.text());
    settle();
    snapshot(out + "/info-web-certificate.ppm");
    ui.control(Control::Top, Click::Pressed);
    ui.menu_data().info["release_notes"] = "";
    ui.update(s, clock_ms);
    check(!has(m.text(), "Release Notes"), "no notes: no row");
    ui.control(Control::Bottom, Click::Pressed);

    ui.menu_data().info = nlohmann::json::object();
    ui.menu_data().portafilters = nlohmann::json::array();
    ui.set_recipes(saved_recipes, true);
    ui.menu_data().settings = saved_settings;
}

// The grind screen's part of the state: the routine with its "screen" (routine.hpp's Routine::screen).
nlohmann::json grind_routine(bool running, long started, long finished, const std::string& st, int progress, long value,
                             const std::string& unit, const std::string& pause = "NoPause", bool top = false) {
    return {{"running", running}, {"pause", pause}, {"uses_top_button", top},
            {"screen", {{"started", started}, {"finished", finished}, {"state", st}, {"progress", progress}, {"value", value}, {"unit", unit}}}};
}

// The emergency factory reset's hold (emergency.hpp), as the stock's emergencyFactoryReset.sh decides it.
void emergency_hold() {
    {
        EmergencyHold h;
        check(h.sample(6.3, true) == EmergencyHold::State::Ongoing && h.sample(14.99, true) == EmergencyHold::State::Ongoing,
              "the emergency reset: held, before 15 s of uptime, it waits");
        check(h.sample(15.0, true) == EmergencyHold::State::Requested, "held until 15 s: requested");
        check(h.sample(16.0, false) == EmergencyHold::State::Requested, "and that is final");
    }
    {
        EmergencyHold h;
        h.sample(6.3, true);
        check(h.sample(9.1, false) == EmergencyHold::State::Released, "let go before 15 s: nothing");
        check(h.sample(15.2, true) == EmergencyHold::State::Released, "held again after: still nothing, as the script's break");
    }
    {
        EmergencyHold h;
        check(h.sample(20.0, false) == EmergencyHold::State::Released, "the screen started after 15 s, nothing held: nothing");
        EmergencyHold g;
        check(g.sample(20.0, true) == EmergencyHold::State::Requested, "held at its start after 15 s: requested");
        EmergencyHold n;
        check(n.sample(1.0, false) == EmergencyHold::State::Released, "nothing held at the start: nothing");
    }
}

// The Service menu's factory reset, the emergency factory reset's dialog, the alert's Manual Firmware Update and the
// firmware update screen (updates.cpp).
void update_screens(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    if (m.open()) m.leave_menu();
    clock_ms += 1000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    ui.update(s, clock_ms);
    auto settle = [] {
        clock_ms += 400;
        lv_timer_handler();
    };
    auto asked = [&](const std::string& what) { return std::find(m.asked.begin(), m.asked.end(), what) != m.asked.end(); };

    // ServiceMenuHsgService: its Reset section's Factory Reset.
    open_entry(ui, "Service");
    for (int i = 0; i < 40 && !has(m.text(), "> Factory Reset >"); ++i) ui.turn(+1);
    check(has(m.text(), "RESET\n> Factory Reset >\n"), "Service: the Reset headline, Factory Reset with its arrow:\n" + m.text());
    settle();
    snapshot(out + "/menu-service.ppm");
    knob(ui);
    check(has(m.text(), "Factory Reset?\n> No\n  Yes\n"), "FactoryResetWizard: Factory Reset?, the cursor on No:\n" + m.text());
    settle();
    snapshot(out + "/factory-reset-question.ppm");
    m.asked.clear();
    knob(ui);
    check(!asked(R"({"do":"factory_reset"})") && has(m.text(), "> Factory Reset >"), "No: nothing reset, back in the Service menu");
    knob(ui);
    ui.control(Control::Top, Click::Pressed);
    check(!asked(R"({"do":"factory_reset"})") && has(m.text(), "> Factory Reset >"), "the top button: the same");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "Factory reset\nongoing ...") && !asked(R"({"do":"factory_reset"})"), "Yes: the ongoing screen, drawn before the reset");
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Bottom, Click::Pressed);
    check(has(m.text(), "Factory reset\nongoing ..."), "  no press takes it away");
    ui.update(s, clock_ms);
    check(asked(R"({"do":"factory_reset"})"), "  the reset asked of the control program at the next state");
    settle();
    snapshot(out + "/factory-reset-ongoing.ppm");
    clock_ms += style::successPopUpTimeout - 400 - 1;
    ui.update(s, clock_ms);
    check(has(m.text(), "Factory reset\nongoing ..."), "  shown at least 2 s (Style.successPopUpTimeout)");
    clock_ms += 1;
    ui.update(s, clock_ms);
    check(m.text() == "Factory reset done!\n", "then Factory reset done!, without buttons:\n" + m.text());
    settle();
    snapshot(out + "/factory-reset-done.ppm");
    clock_ms += style::successPopUpTimeout;
    ui.update(s, clock_ms);
    check(has(m.text(), "> Factory Reset >"), "2 s later the wizard ends, back in the Service menu:\n" + m.text());
    answer = [](const nlohmann::json& r) {
        return r.value("do", "") == "factory_reset" ? nlohmann::json{{"ok", false}, {"error", "grinding"}} : nlohmann::json();
    };
    knob(ui);
    ui.turn(+1);
    knob(ui);
    ui.update(s, clock_ms);
    clock_ms += style::successPopUpTimeout;
    ui.update(s, clock_ms);
    check(has(m.text(), "grinding\n> Ok"), "a reset the control program refuses: an ErrorPopup says why, not done:\n" + m.text());
    answer = nullptr;
    m.leave_menu();

    // FactoryResetScreen: the emergency's dialog, which leaves the menus at its end.
    m.open_emergency_factory_reset(clock_ms);
    check(has(m.text(), "Factory Reset?\n> No\n  Yes\n"), "the emergency factory reset: the same question");
    ui.turn(+1);
    knob(ui);
    ui.update(s, clock_ms);
    clock_ms += style::successPopUpTimeout;
    ui.update(s, clock_ms);
    clock_ms += style::successPopUpTimeout;
    ui.update(s, clock_ms);
    check(!m.open(), "  done, it leaves the menus: the main screen");

    // AlertDetailsScreen's Manual Firmware Update.
    s["alerts"] = {{{"type", "NewFirmwareUpdateAvailable"}, {"uuid", "{fw}"}, {"time", "2026-12-03T21:00:00Z"}, {"acknowledged", false}}};
    s["alert_urgency"] = 1;
    s["update"] = {{"available", "V00.01-20991231"}, {"state", {{"state", "STAGED"}, {"progress", 0}, {"errorReason", ""}, {"timeout", 0}}}};
    ui.update(s, clock_ms);
    check(!m.open(), "a package staged: nothing shown by itself");
    open_entry(ui, "Notifications");
    knob(ui);
    check(has(m.text(), "  Manual Firmware Update to V00.01-20991231\n"), "the alert's details offer Manual Firmware Update to its version:\n" + m.text());
    settle();
    snapshot(out + "/alert-manual-update.ppm");
    ui.menu_data().settings["Connectivity.ChangesPermitted"] = "false";
    ui.update(s, clock_ms);
    check(has(m.text(), "Manual Firmware Update"), "  with Connectivity.ChangesPermitted false too: the Owner holds ExecuteManualUpdate");
    ui.menu_data().settings.erase("Connectivity.ChangesPermitted");
    s["update"]["available"] = nullptr;
    ui.update(s, clock_ms);
    check(!has(m.text(), "Manual Firmware Update"), "  nor with none available");
    s["update"]["available"] = "V00.01-20991231";
    ui.update(s, clock_ms);
    ui.turn(+9);
    m.asked.clear();
    knob(ui);
    check(asked(R"({"do":"update"})"), "its click: the control program's update (doManualUpdate)");

    // FirmwareUpdateScreen, following the update's state.
    auto at = [&](const char* st, int progress = 0, const char* reason = "") {
        s["update"]["state"] = {{"state", st}, {"progress", progress}, {"errorReason", reason}, {"timeout", 0}};
        ui.update(s, clock_ms);
    };
    at("UPLOAD_COMPLETED");
    check(has(m.text(), "Firmware update is in progress.\nDo not touch any buttons\nor turn the grinder off!\n\nUpdate image #1 of 3\n[bar 0%]"),
          "the install starts: the update screen in front, image #1 of 3:\n" + m.text());
    at("EVALUATE_PACKAGE");
    clock_ms += 70000;
    at("EVALUATE_PACKAGE");
    check(has(m.text(), "Update image #1 of 3\n[bar 50%]"), "  its progress simulated over 140 s: 50 % at 70 s:\n" + m.text());
    settle();
    snapshot(out + "/firmware-update-image1.ppm");
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Bottom, Click::Pressed);
    ui.turn(+1);
    check(has(m.text(), "Update image #1 of 3"), "  no press or turn takes it away");
    at("UNPACK_ROOTFS");
    clock_ms += 20000;
    at("UNPACK_ROOTFS");
    // 70 s, the snapshot's 0.4 s and 20 s: 90.4 s of 140, 65 %.
    check(has(m.text(), "Update image #2 of 3\n[bar 65%]"), "the root filesystem: image #2 of 3, the simulation running on, 65 % at 90.4 s:\n" + m.text());
    at("REBOOT");
    check(has(m.text(), "System reboot"), "then System reboot");
    settle();
    snapshot(out + "/firmware-update-reboot.ppm");
    at("UPDATE_CONFIRMED");
    check(!has(m.text(), "Firmware update"), "a state the screen does not show takes it away");
    m.leave_menu();
    at("UPLOAD_STARTED");
    at("UPLOAD_IN_PROGRESS", 49);
    check(has(m.text(), "Download in progress\n[bar 49%]"), "an upload through the web interface: Download in progress, its own progress:\n" + m.text());
    settle();
    snapshot(out + "/firmware-update-upload.ppm");
    at("PACKAGE_NO_UPGRADE", 0, "Downgrading is prohibited");
    check(m.text() == "Update was aborted\nwith error!\nReason:\nPackage is no upgrade!\n", "an older package: the stock's words, no retry:\n" + m.text());
    settle();
    snapshot(out + "/firmware-update-error.ppm");
    ui.control(Control::Bottom, Click::Pressed);
    check(has(m.text(), "Update was aborted"), "  the bottom button does nothing");
    ui.control(Control::Top, Click::Pressed);
    ui.update(s, clock_ms);
    check(!m.open(), "  the top button confirms it; the same state does not bring it back");
    at("UPLOAD_STARTED");
    at("UPDATE_FAILED", 0, "The other slot holds the stock system: it is never written by an update");
    check(has(m.text(), "Reason:\nThe other slot holds the stock system"), "UPDATE_FAILED: coffee-update's reason:\n" + m.text());
    ui.control(Control::Top, Click::Pressed);
    s["update"]["state"] = {{"state", "PACKAGE_FAILED"}};
    nlohmann::json fresh = s;
    m.leave_menu();
    ui.update(fresh, clock_ms);
    check(!m.open(), "an error that comes without an update under way opens nothing");
    s.erase("update");
    s["alerts"] = nlohmann::json::array();
    s["alert_urgency"] = 0;
    ui.update(s, clock_ms);
}

void screens(const std::string& art, const std::string& out) {
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t* d = lv_display_create(screen_width, screen_height);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    static std::vector<uint8_t> band(screen_width * 40 * 2);
    lv_display_set_buffers(d, band.data(), nullptr, static_cast<uint32_t>(band.size()), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    static Style style;
    std::string error;
    check(load_style(art, style, error), "the fonts open " + error);
    Style none;
    check(!load_style("/nowhere", none, error = ""), "and an art folder without them is refused: " + error);
    {
        // The stock's Mono_Numbers: every figure the zero's width in settingsNumberFont, and the plain face's
        // figures not, which is why it is done (a check that every face passed would prove nothing).
        bool even = true;
        for (const char* d : {"1", "4", "7", "9"})
            even = even && advance_width(style.settingsNumberFont, d) == advance_width(style.settingsNumberFont, "0");
        check(even, "settingsNumberFont's figures are each one width");
        check(advance_width(style.settingsEntryFont, "1") != advance_width(style.settingsEntryFont, "0"),
              "and the plain face's are not");
        check(advance_width(style.settingsNumberFont, "0.5") > 0 &&
                  advance_width(style.settingsNumberFont, "A") == advance_width(style.settingsEntryFont, "A"),
              "letters and points in settingsNumberFont as in the plain face");
    }
    {
        // A tinted icon as the stock's ColorizedImageProvider makes it: each pixel multiplied by the colour. The
        // by-weight overlay is a white disc with a dark glyph: tinted, the disc takes the colour and the glyph stays
        // dark, which a recolouring that replaces every pixel's colour would not keep.
        const auto* white = tinted(style, icons::recipeOverlayGbwWhite, 0xFFFFFF);
        const auto* teal = tinted(style, icons::recipeOverlayGbwWhite, style::selectionColor);
        int dark = 0, coloured = 0, wrong = 0;
        if (white && teal && white->header.w == teal->header.w && white->header.h == teal->header.h) {
            const unsigned k[3] = {style::selectionColor & 0xFF, (style::selectionColor >> 8) & 0xFF, (style::selectionColor >> 16) & 0xFF};
            for (uint32_t y = 0; y < white->header.h; ++y)
                for (uint32_t x = 0; x < white->header.w; ++x) {
                    const uint8_t* a = white->data + y * white->header.stride + x * 4;
                    const uint8_t* b = teal->data + y * teal->header.stride + x * 4;
                    for (int c = 0; c < 3; ++c) wrong += b[c] != ((a[c] * k[c]) >> 8);
                    wrong += a[3] != b[3];
                    if (a[3] > 200 && a[0] < 60 && a[1] < 60 && a[2] < 60) dark += b[0] < 60 && b[1] < 60 && b[2] < 60;
                    if (a[3] > 200 && a[0] > 200 && a[1] > 200 && a[2] > 200) coloured += b[1] == ((a[1] * k[1]) >> 8) && b[1] != a[1];
                }
        }
        check(white && teal && wrong == 0 && dark > 0 && coloured > 0,
              "a tinted icon: each pixel multiplied by the colour, its alpha kept (" + std::to_string(wrong) + " wrong), its dark glyph dark (" +
                  std::to_string(dark) + " pixels), its white the colour (" + std::to_string(coloured) + ")");
        check(!(dark == 0), "and must fail if the glyph took the colour too");
    }

    // The control program answers ok, but refuses the top button's click when `refuse_other` is set.
    static bool refuse_other = false;
    Ui ui(style, [](const nlohmann::json& r) {
        if (refuse_other && r.value("event", "") == "click") return nlohmann::json{{"ok", false}, {"error", "a grind is running"}};
        if (refuse_setting && r.value("do", "") == "setting") return nlohmann::json{{"ok", false}, {"error", "no"}};
        if (r.value("get", "") == "alert_history") return history_answer;
        if (answer)
            if (auto a = answer(r); !a.is_null()) return a;
        return nlohmann::json{{"ok", true}};
    });
    ui.build(lv_screen_active());
    auto settle = [] {
        clock_ms += 400;
        lv_timer_handler();
    };
    // This grinder's recipes [live] 2026-12-03, the first two: 12 g and 19 g by weight; the others made up.
    const nlohmann::json recipes = nlohmann::json::array(
        {{{"recipe_index", 1}, {"active", 1}, {"mode", "ByWeight"}, {"amount", 12000}, {"coarseness_um", 85}, {"icon", "SingleCup"}, {"type", "SingleShot"}},
         {{"recipe_index", 2}, {"active", 1}, {"mode", "ByWeight"}, {"amount", 19000}, {"coarseness_um", 69}, {"icon", "DoublePortafilter"}, {"type", "DoubleShot"}},
         {{"recipe_index", 3}, {"active", 0}, {"mode", "ByWeight"}, {"amount", 18000}, {"icon", "SingleCup"}, {"type", "SingleShot"}},
         {{"recipe_index", 4}, {"active", 1}, {"mode", "ByTime"}, {"amount", 6500}, {"coarseness_um", 65}, {"icon", "DoubleCup"}, {"type", "DoubleLongShot"}},
         {{"recipe_index", 5}, {"active", 1}, {"mode", "Manually"}, {"coarseness_um", 70}, {"icon", "BottomlessCup"}, {"type", "Custom"}}});
    ui.set_recipes(recipes, true);
    check(ui.carousel_count() == 5, "the rotary: the four active recipes, then the portafilter detection");
    // MainScreen's Component.onCompleted: with System.SetupWizard.State NotRun the setup wizard opens by itself, once
    // the settings are there; not before them, not again.
    ui.update(state(2, idle_grind, no_routine), clock_ms);
    check(!ui.menus().open(), "no settings yet: no setup wizard");
    ui.menu_data().settings = {{"System.SetupWizard.State", "NotRun"}};
    ui.update(state(2, idle_grind, no_routine), clock_ms);
    check(ui.menus().open(), "the settings there, NotRun: the setup wizard opens by itself:\n" + ui.menus().text());
    snapshot(out + "/setup-wizard-at-start.ppm");
    ui.menus().leave_menu();
    ui.update(state(2, idle_grind, no_routine), clock_ms);
    check(!ui.menus().open(), "and only once");
    ui.menu_data().settings = nlohmann::json::object();

    // Idle, by weight.
    ui.update(state(2, idle_grind, no_routine), clock_ms);
    settle();
    check(ui.carousel_index() == 1 && ui.rotary_text() == "SingleCup/ByWeight [DoublePortafilter/ByWeight] DoubleCup-long/ByTime "
                                                          "BottomlessCup/Manually PFDetection (5 arcs)",
          "it follows the selected recipe, 2, a segment an entry: " + ui.rotary_text());
    check(ui.value_text() == "19.0g", "MainRecipeValue: its weight in weightMetric: " + ui.value_text());
    check(ui.distance_text() == "69 \xC2\xB5m | bar 110", "the disc distance, fakeTargetedDdValue in whole µm, the bar at 69 × 480 / 300: " +
                                                             ui.distance_text());
    check(ui.buttons_text() == "Manually-40px_white|Menu-40px_white|Edit-40px_white",
          "grind by hand, the menu, edit: " + ui.buttons_text());
    check(ui.detection_text().empty() && ui.status_text().empty() && !ui.grind_shown() && ui.focus() == 0,
          "no detection indicator, no status icon, no grind screen");
    snapshot(out + "/main-weight.ppm");
    {
        // Ours: the selected recipe's name under its value, "Recipe 2" while it has none, right-aligned to end 4 px left
        // of the next recipe's icon (x 388); 16 wide characters within the screen, clear of the left buttons (48 wide).
        check(ui.name_text() == "Recipe 2 321..384", "the name line: \"Recipe 2\", it has none: " + ui.name_text());
        auto named = recipes;
        named[1]["name"] = std::string(static_cast<std::size_t>(recipe_name_most), 'W');
        ui.set_recipes(named, true);
        ui.update(state(2, idle_grind, no_routine), clock_ms);
        settle();
        const std::string t = ui.name_text();
        const auto space = t.rfind(' '), dots = t.find("..", space);
        const int left = space == std::string::npos || dots == std::string::npos ? -1 : std::atoi(t.c_str() + space + 1);
        const int right = dots == std::string::npos ? 9999 : std::atoi(t.c_str() + dots + 2);
        check(t.rfind(named[1]["name"].get<std::string>() + " ", 0) == 0 && left >= 48 && right <= 388,
              "16 W fit whole between the left buttons and the next icon: " + t);
        check(!(right > 388), "and must fail if they ran under the next icon");
        snapshot(out + "/main-name-16.ppm");
        named[1]["name"] = "Espresso";
        ui.set_recipes(named, true);
        ui.update(state(2, idle_grind, no_routine), clock_ms);
        check(has(ui.name_text(), "Espresso ") && !has(ui.name_text(), "Recipe 2"), "a name in place of the number: " + ui.name_text());
        settle();
        snapshot(out + "/main-name.ppm");
        ui.set_recipes(recipes, true);
        ui.update(state(2, idle_grind, no_routine), clock_ms);
    }

    // Idle, by time.
    ui.asked.clear();
    ui.turn(+1);
    settle();
    check(ui.carousel_index() == 2 && ui.asked.size() == 1 && ui.asked[0] == R"({"do":"select","recipe":4})",
          "a turn down selects the next active recipe, 4, asked of the control program");
    ui.update(state(4, idle_grind, no_routine), clock_ms);
    check(ui.value_text() == "6.5s", "recipe 4 shows its time in timeMetric: " + ui.value_text());
    snapshot(out + "/main-time.ppm");
    {
        // MainRecipeValue.qml: with Grinding.AdjustTimeForCustomDd a recipe by time shows its time adjusted to
        // fakeTargetedDdValue; without, its own.
        nlohmann::json t = state(4, idle_grind, no_routine);
        t["distance_um"] = 30.0;
        const auto saved = ui.menu_data().settings;
        ui.update(t, clock_ms);
        check(ui.value_text() == "6.5s", "Grinding.AdjustTimeForCustomDd unset: the recipe's own time at 30 µm: " + ui.value_text());
        ui.menu_data().settings["Grinding.AdjustTimeForCustomDd"] = "true";
        ui.update(t, clock_ms);
        check(ui.value_text() == "7.0s", "set: 6.5 s at 65 µm adjusted to the 30 µm the discs are at, adjustTime's 6970 ms: " + ui.value_text());
        ui.menu_data().settings = saved;
    }

    // Idle, by hand: 0 in the time's metric, or the weight's with Grinding.ManualGrind.DisplayedVariable "weight".
    ui.turn(+1);
    settle();
    ui.update(state(5, idle_grind, no_routine), clock_ms);
    check(ui.value_text() == "0.0s", "a recipe by hand: 0.0 s: " + ui.value_text());
    snapshot(out + "/main-manual.ppm");
    ui.menu_data().settings["Grinding.ManualGrind.DisplayedVariable"] = "weight";
    ui.update(state(5, idle_grind, no_routine), clock_ms);
    check(ui.value_text() == "0.0g", "with the weight shown: 0.0 g: " + ui.value_text());
    ui.menu_data().settings["Grinding.LoadCell.Disabled"] = "true";
    ui.update(state(5, idle_grind, no_routine), clock_ms);
    check(ui.value_text() == "0.0s" && ui.status_text() == "NoScale",
          "with the load cell disabled a time again, and the StatusIndicator's load cell icon: " + ui.value_text());
    snapshot(out + "/main-load-cell-disabled.ppm");
    {
        // Ours: the Wendougee link and the machine's adjustment, in the StatusIndicator's Row beside the load cell's.
        nlohmann::json t = state(5, idle_grind, no_routine);
        t["ares"] = {{"link", "connected"}, {"peer", "34:CD:B0:E3:7C:F2"}, {"adjustment", nullptr}};
        ui.update(t, clock_ms);
        check(ui.status_text() == "NoScale connected", "a machine connected, not linked: its icon: " + ui.status_text());
        t["ares"]["link"] = "linked";
        t["ares"]["adjustment"] = {{"direction", 0}, {"size", 5}, {"counter", 3}, {"at", "2026-12-04T18:00:00Z"}};
        ui.update(t, clock_ms);
        check(ui.status_text() == "NoScale linked finer 5um", "linked, and finer by 5 asked: 5 µm at 1.0 µm a step: " + ui.status_text());
        snapshot(out + "/main-wendougee-finer.ppm");
        ui.menu_data().settings.erase("Grinding.LoadCell.Disabled");
        t["ares"]["adjustment"]["direction"] = 1;
        t["ares"]["adjustment"]["size"] = 16;
        t["ares"]["adjustment"]["change"] = {{"recipe", 2}, {"from_um", 62}, {"to_um", 72}, {"cut_from_um", 16}, {"maxed", true}};
        ui.update(t, clock_ms);
        check(ui.status_text() == "linked coarser 10um", "the load cell in use, coarser by 16 cut to 10 µm: the recipe's change: " + ui.status_text());
        snapshot(out + "/main-wendougee-coarser.ppm");
        t["ares"]["adjustment"]["direction"] = 2;
        ui.update(t, clock_ms);
        check(ui.status_text() == "linked", "an adjustment of none: the link alone: " + ui.status_text());
        snapshot(out + "/main-wendougee-linked.ppm");
        t["ares"] = {{"link", "advertising"}, {"peer", ""}, {"adjustment", {{"direction", 0}, {"size", 2}, {"counter", 4}}}};
        ui.menu_data().settings["Wendougee.StepTenthsUm"] = "25";
        ui.update(t, clock_ms);
        check(ui.status_text() == "finer 5um", "no machine connected: no link icon, the adjustment kept, 2 steps at 2.5 µm: " + ui.status_text());
        ui.menu_data().settings.erase("Wendougee.StepTenthsUm");
        t["ares"] = {{"link", "off"}, {"peer", ""}, {"adjustment", nullptr}};
        ui.update(t, clock_ms);
        check(ui.status_text().empty(), "coffee-ares quiet, nothing asked: nothing: " + ui.status_text());
        ui.menu_data().settings["Grinding.LoadCell.Disabled"] = "true";
    }
    ui.menu_data().settings.erase("Grinding.ManualGrind.DisplayedVariable");
    ui.menu_data().settings.erase("Grinding.LoadCell.Disabled");

    ui.asked.clear();
    ui.turn(+5);
    check(ui.carousel_index() == 4 && ui.asked.back() == R"({"do":"select","recipe":-1})",
          "past the end it stops at the portafilter detection, -1: no wrap-around");
    ui.turn(-9);
    check(ui.carousel_index() == 0, "and at the first entry going up");

    // The portafilter detection selected.
    nlohmann::json s = state(-1, idle_grind, no_routine);
    ui.update(s, clock_ms);
    settle();
    check(ui.carousel_index() == 4 && ui.value_text().empty() && ui.detection_text() == "blurred|Portafilter Detection" &&
              ui.buttons_text() == "-|Menu-40px_white|-",
          "the detection: the blurred portafilter and its title, no value, no top or knob icon: " + ui.detection_text() + " " + ui.buttons_text());
    snapshot(out + "/main-detection.ppm");
    ui.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(ui.asked.empty(), "its top button's press with no unknown portafilter: nothing");
    ui.control(Control::Top, Click::Single);
    ui.control(Control::Knob, Click::Long);
    check(ui.asked.size() == 2 && ui.asked[0] == R"({"do":"button","event":"click","name":"top"})" &&
              ui.asked[1] == R"({"do":"button","event":"long","name":"jog"})",
          "its click and the knob's long press go to the grinding service whatever is selected");

    // An unknown portafilter: added from the top button.
    s["portafilter"] = {{"state", "Unknown"}, {"jump_g", 612.3}, {"index", -1}, {"recipe", nullptr}, {"id", nullptr}};
    ui.update(s, clock_ms);
    check(ui.detection_text() == "blurred|Unknown" && ui.buttons_text() == "Add-PF-40px_white|Menu-40px_white|-",
          "an unknown one: the warning and Unknown, the top button adds it: " + ui.detection_text() + " " + ui.buttons_text());
    snapshot(out + "/main-unknown-portafilter.ppm");
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("action", "") == "add") return {{"ok", true}, {"result", "RangeOverlap"}, {"overlap_mask", 2}};
        return nullptr;
    };
    ui.control(Control::Top, Click::Pressed);
    answer = nullptr;
    check(ui.menus().asked.back() == R"({"action":"add","do":"portafilter","weight_mg":612300})" && ui.menus().open() &&
              has(ui.menus().text(), "Portafilter will overlap existing portafilter"),
          "addNewPortafilter of unknownPortafilterWeight; a RangeOverlap says so:\n" + ui.menus().text());
    ui.menus().leave_menu();
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("action", "") == "add") return {{"ok", true}, {"result", "Success"}};
        return nullptr;
    };
    ui.menu_data().portafilters = nlohmann::json::array({{{"weight_mg", 550000}, {"weight_tolerance_mg", 2000}}});
    ui.control(Control::Top, Click::Pressed);
    answer = nullptr;
    check(ui.menus().open() && has(ui.menus().text(), "PORTAFILTER 2"), "a Success opens the one added, the last:\n" + ui.menus().text());
    ui.menus().leave_menu();
    ui.menu_data().portafilters = nlohmann::json::array();

    // A known portafilter, and one whose recipe was detected.
    s["portafilter"] = {{"state", "Free"}, {"jump_g", 550.0}, {"index", 1}, {"recipe", nullptr}, {"id", 7}};
    ui.update(s, clock_ms);
    check(ui.detection_text() == "plain|PF2" && ui.buttons_text() == "-|Menu-40px_white|-", "a known one, free: PF2: " + ui.detection_text());
    s["portafilter"] = {{"state", "Recipe"}, {"jump_g", 550.0}, {"index", 1}, {"recipe", 2}, {"id", 7}};
    ui.update(s, clock_ms);
    check(ui.detection_text() == "tinted|PF2" && ui.rotary_text() == "detected DoublePortafilter/ByWeight",
          "one whose recipe was detected: PF2 and its recipe alone, in pfDetectResultColor: " + ui.detection_text() + " " + ui.rotary_text());
    check(ui.name_text().empty(), "no recipe selected, the detection's: no name line: " + ui.name_text());
    ui.asked.clear();
    ui.turn(+1);
    ui.control(Control::Knob, Click::Single);
    ui.control(Control::Bottom, Click::Pressed);
    check(ui.asked.empty() && !ui.menus().open() && ui.carousel_index() == 4,
          "a detected recipe holds the rotary, the knob's click and the menu");
    snapshot(out + "/main-portafilter-detected.ppm");

    // The disc distance's header: the recipe's target with Agsa.ShowRecipeDdEnabled, more than 5 µm away.
    ui.update(state(1, idle_grind, no_routine), clock_ms);
    settle();
    check(ui.distance_text() == "69 \xC2\xB5m | bar 110", "Agsa.ShowRecipeDdEnabled unset: no target: " + ui.distance_text());
    ui.menu_data().settings["Agsa.ShowRecipeDdEnabled"] = "true";
    ui.update(state(1, idle_grind, no_routine), clock_ms);
    check(ui.distance_text() == "69 \xC2\xB5m | target 85 \xC2\xB5m right | bar 110 target 136",
          "set: recipe 1's 85 µm, further: toSmall, the target right of the value: " + ui.distance_text());
    snapshot(out + "/main-target.ppm");
    ui.update(state(2, idle_grind, no_routine), clock_ms);
    check(ui.distance_text() == "69 \xC2\xB5m | bar 110 target 110", "recipe 2's 69 µm, within 5: no target shown: " + ui.distance_text());
    s = state(1, idle_grind, no_routine);
    s["distance_um"] = 120.0;
    ui.update(s, clock_ms);
    check(ui.distance_text() == "120 \xC2\xB5m | target 85 \xC2\xB5m left | bar 192 target 136", "nearer: toBig, left: " + ui.distance_text());
    s["distance_um"] = 70.0;
    s["target_um"] = 85.0;
    s["moving"] = true;
    ui.update(s, clock_ms);
    s["distance_um"] = 76.0;
    ui.update(s, clock_ms);
    check(ui.distance_text() == "70 \xC2\xB5m | target 85 \xC2\xB5m right | bar 121 target 136 | moving right",
          "while the discs move: the start held, the arrows towards the target: " + ui.distance_text());
    clock_ms += 600;
    lv_timer_handler();
    snapshot(out + "/main-discs-moving.ppm");
    s["moving"] = false;
    s["distance_um"] = 85.0;
    ui.update(s, clock_ms);
    check(ui.distance_text() == "85 \xC2\xB5m | bar 136 target 136", "arrived: the distance again: " + ui.distance_text());
    s["distance_um"] = nullptr;
    ui.update(s, clock_ms);
    check(ui.distance_text() == "0 \xC2\xB5m | target 85 \xC2\xB5m right | bar 0 target 136 | failed", "no distance read: 0: " + ui.distance_text());
    ui.menu_data().settings.erase("Agsa.ShowRecipeDdEnabled");

    // The bottom button's icon by the alerts' urgency.
    s = state(2, idle_grind, no_routine);
    for (const auto& [u, icon] : std::vector<std::pair<int, std::string>>{
             {1, "Menu-Warning_40px_white-white"}, {2, "Menu-Warning_40px_white-orange"}, {3, "Menu-Warning_40px_white-red"}, {4, "Menu-Warning_40px_white-red"}, {0, "Menu-40px_white"}}) {
        s["alert_urgency"] = u;
        ui.update(s, clock_ms);
        check(has(ui.buttons_text(), "|" + icon + "|"), "urgency " + std::to_string(u) + ": " + ui.buttons_text());
        if (u == 2) snapshot(out + "/main-alert-icon.ppm");
    }

    // The main screen's buttons, to the grinding service.
    ui.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Top, Click::Released);
    ui.control(Control::Top, Click::Single);
    ui.control(Control::Top, Click::Long);
    ui.control(Control::Knob, Click::Long);
    check(ui.asked.size() == 5 && ui.asked[0] == R"({"do":"button","event":"pressed","name":"top"})" &&
              ui.asked[1] == R"({"do":"button","event":"released","name":"top"})" && ui.asked[2] == R"({"do":"button","event":"click","name":"top"})" &&
              ui.asked[3] == R"({"do":"button","event":"long","name":"top"})" && ui.asked[4] == R"({"do":"button","event":"long","name":"jog"})",
          "with a recipe: the top button's press, release, click and long press, the knob's long press");
    // A refusal shows nothing, as the stock's.
    refuse_other = true;
    ui.control(Control::Top, Click::Single);
    refuse_other = false;
    check(!ui.menus().open(), "a refusal shows nothing, as the stock's");

    // The grind screen: opened at grindingStarted, by weight.
    ui.update(state(2, idle_grind, grind_routine(false, 0, 0, "grinding", 0, 0, "")), clock_ms);
    const nlohmann::json gbw = {{"state", "GbwGrind"}, {"what", "GbW"}, {"motor_on", true}};
    ui.update(state(2, gbw, grind_routine(true, 1, 0, "grinding", 600, 11400, "g", "CanPause")), clock_ms);
    check(ui.grind_shown() && ui.focus() == 1 && ui.grind_text() == "grinding | 11.4g | 600\xE2\x80\xB0 | -|Pause-40px_white | note",
          "grindingStarted: the grind screen, its circle at 600 ‰, the weight, pause, the green note: " + ui.grind_text());
    snapshot(out + "/grinding-weight.ppm");
    ui.asked.clear();
    ui.turn(+1);
    ui.control(Control::Top, Click::Single);
    ui.control(Control::Top, Click::Long);
    check(ui.asked.empty() && ui.carousel_index() == 1, "there a turn, the top button's click and long press do nothing");
    ui.control(Control::Top, Click::Pressed);
    ui.control(Control::Top, Click::Released);
    ui.control(Control::Knob, Click::Single);
    ui.control(Control::Bottom, Click::Pressed);
    check(ui.asked.size() == 4 && ui.asked[0] == R"({"do":"button","event":"pressed","name":"top"})" &&
              ui.asked[1] == R"({"do":"button","event":"released","name":"top"})" && ui.asked[2] == R"({"do":"button","event":"click","name":"jog"})" &&
              ui.asked[3] == R"({"do":"button","event":"click","name":"home"})",
          "the top button's press and release, the knob's click pauses, the bottom button is Home");
    ui.update(state(2, gbw, grind_routine(true, 1, 0, "grinding", 600, 11400, "g", "Paused")), clock_ms);
    check(has(ui.grind_text(), "-|Start-40px_white"), "paused: the knob's icon is Start: " + ui.grind_text());
    snapshot(out + "/paused.ppm");
    ui.update(state(2, idle_grind, grind_routine(true, 1, 0, "succeeded", 1000, 19000, "g", "NoPause", true)), clock_ms);
    check(ui.grind_text() == "succeeded | 19.0g | 1000\xE2\x80\xB0 | Manually-40px_white|-",
          "grindingSucceeded: the whole screen green, the weight snapped to the target, the purge's window: " + ui.grind_text());
    snapshot(out + "/succeeded-purge-window.ppm");
    ui.update(state(2, idle_grind, grind_routine(false, 1, 1, "succeeded", 1000, 19000, "g")), clock_ms);
    check(!ui.grind_shown() && ui.focus() == 0, "grindingFinished: the main screen again");

    // By time, by hand, and failed.
    const nlohmann::json gbt = {{"state", "GbtGrind"}, {"what", "GbT"}, {"motor_on", true}};
    ui.update(state(4, gbt, grind_routine(true, 2, 1, "grinding", 450, 2930, "s", "CanPause")), clock_ms);
    check(ui.grind_text() == "grinding | 2.9s | 450\xE2\x80\xB0 | -|Pause-40px_white | note", "by time: its time: " + ui.grind_text());
    snapshot(out + "/grinding-time.ppm");
    ui.update(state(4, idle_grind, grind_routine(true, 2, 1, "failed", 450, 2930, "s", "NoPause", true)), clock_ms);
    check(ui.grind_text() == "failed | 2.9s | 450\xE2\x80\xB0 | -|-", "grindingFailed: red, no top icon, no note: " + ui.grind_text());
    snapshot(out + "/failed-time.ppm");
    ui.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(ui.asked.empty(), "failed, the top button's press is not passed on");
    ui.update(state(4, idle_grind, grind_routine(false, 2, 2, "failed", 450, 2930, "s")), clock_ms);
    ui.update(state(5, gbt, grind_routine(true, 3, 2, "grinding", 1000, 4200, "s", "NoPause", true)), clock_ms);
    check(ui.grind_text() == "grinding | 4.2s | 1000\xE2\x80\xB0 | Manually-40px_white|- | note",
          "by hand: all of the circle, its time, the top button's icon: " + ui.grind_text());
    snapshot(out + "/grinding-manual.ppm");
    ui.update(state(2, idle_grind, grind_routine(true, 3, 2, "failed", 300, 5200, "g", "NoPause", true)), clock_ms);
    snapshot(out + "/failed-weight.ppm");
    ui.update(state(2, idle_grind, grind_routine(false, 3, 3, "failed", 300, 5200, "g")), clock_ms);
    // A case that must fail: a grind that starts with a menu open opens no grind screen.
    ui.control(Control::Bottom, Click::Pressed);
    ui.update(state(2, gbw, grind_routine(true, 4, 3, "grinding", 100, 1000, "g")), clock_ms);
    check(!ui.grind_shown() && ui.menus().open(), "grindingStarted with a menu open: no grind screen");
    ui.menus().leave_menu();
    ui.update(state(2, idle_grind, grind_routine(false, 4, 4, "succeeded", 1000, 18000, "g")), clock_ms);
    check(!ui.grind_shown(), "and none at its end");

    // The alert pop-up: HopperNotMounted at a grind attempt.
    s = state(2, idle_grind, grind_routine(false, 4, 4, "succeeded", 1000, 18000, "g"));
    const nlohmann::json hopper = {{"type", "HopperNotMounted"}, {"uuid", "{h}"}, {"time", "2026-12-03T10:00:00Z"}, {"acknowledged", false}, {"flags", 0x15}};
    s["alerts"] = nlohmann::json::array({hopper});
    s["alert_urgency"] = 1;
    s["popup"] = hopper;
    s["popups"] = 1;
    ui.update(s, clock_ms);
    check(ui.popup_shown() && ui.focus() > 1000000 && has(ui.popups().text(), "Hopper dismounted") && has(ui.popups().text(), "\n  Acknowledge") &&
              !has(ui.popups().text(), "12/3/26"),
          "the pop-up: AlertDetailsScreen, no timestamp:\n" + ui.popups().text());
    check(!ui.grind_start_allowed(), "an alert pop-up without AllowsGrindTrigger: no grind may start");
    snapshot(out + "/alert-popup.ppm");
    ui.asked.clear();
    ui.turn(+1);
    check(ui.asked.empty() && ui.carousel_index() == 1, "a turn goes to the pop-up, not the rotary");
    ui.control(Control::Top, Click::Pressed);
    check(ui.popups().asked.back() == R"({"do":"dismiss","uuid":"{h}"})" && ui.popup_shown(),
          "its top button dismisses the alert, and stays till the state says what next");
    s["popup"] = nullptr;
    s["popups"] = 0;
    ui.update(s, clock_ms);
    check(!ui.popup_shown() && ui.grind_start_allowed(), "dismissed: gone, and a grind may start");
    const nlohmann::json prediction = {{"type", "AgsaBlockagePrediction"}, {"uuid", "{p}"}, {"time", ""}, {"acknowledged", false}, {"flags", 0xa1}};
    s["alerts"] = nlohmann::json::array({prediction, hopper});
    s["popup"] = prediction;
    s["popups"] = 1;
    ui.update(s, clock_ms);
    check(ui.popup_shown() && has(ui.popups().text(), "Possible AGSA blocking") && ui.grind_start_allowed(),
          "a pop-up that AllowsGrindTrigger lets a grind start:\n" + ui.popups().text());
    ui.turn(+9);
    knob(ui);
    check(ui.popups().asked.back() == R"({"do":"acknowledge","uuid":"{p}"})" && ui.popup_shown(), "Acknowledge in a pop-up stays");
    ui.control(Control::Bottom, Click::Pressed);
    check(ui.popups().asked.back() == R"({"do":"dismiss","uuid":"{p}"})" && !ui.popup_shown() && !ui.menus().open(),
          "the bottom button dismisses it and leaves");
    ui.update(s, clock_ms);
    check(!ui.popup_shown(), "the same alert does not come back by itself");
    s["routine"] = grind_routine(true, 4, 4, "grinding", 0, 0, "");
    s["popup"] = hopper;
    ui.update(s, clock_ms);
    check(!ui.popup_shown(), "while a grind is ongoing no pop-up shows");
    s["routine"] = grind_routine(false, 4, 4, "succeeded", 0, 0, "");
    ui.update(s, clock_ms);
    check(ui.popup_shown(), "after it, it does");
    s["popup"] = nullptr;
    s["popups"] = 0;
    s["alerts"] = nlohmann::json::array();
    s["alert_urgency"] = 0;
    ui.update(s, clock_ms);
    check(!ui.popup_shown(), "none left");

    // The menus' checks with the first four recipes, as they were written for.
    nlohmann::json four = recipes;
    four.erase(4);
    ui.set_recipes(four, true);
    ui.update(state(2, idle_grind, no_routine), clock_ms);
    settle();
    menus(ui, out);
    recipe_menus(ui, out);
    info_menus(ui, out);
    portafilter_menus(ui, out);
    update_screens(ui, out);
    // The checks of each area of the menus, each in its own file (test.hpp).
    editor_screens(ui, out);
    settings_menus(ui, out);
    service_menus(ui, out);
    connectivity_menus(ui, out);
    wizard_menus(ui, out);

    int px, py;
    Display::to_panel(0, 0, 320, px, py);
    check(px == 319 && py == 0, "the picture's top left is the panel's top right: a quarter turn clockwise");
    Display::to_panel(479, 319, 320, px, py);
    check(px == 0 && py == 479, "its bottom right the panel's bottom left");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return std::cerr << "usage: coffee-screen-test ART_DIR OUT_DIR\n", 2;
    setenv("TZ", "UTC0", 1);  // the alerts' times shown in local time: here UTC, wherever the checks run
    tzset();
    clicks();
    emergency_hold();
    screens(argv[1], argv[2]);
    return failures ? 1 : 0;
}
