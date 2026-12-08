// The checks of service.cpp's screens (test.hpp): ServiceMenuHsgService as the stock shows it to the Owner, its rows'
// requests, the load cell's and the discs' calibration screens driven by a made-up control program, the resets.
#include "test.hpp"

#include "screens.hpp"

namespace coffee::bench {

namespace {

// The cursor to the row whose text begins with ROW: to the top, then down one at a time.
bool go(Ui& ui, const std::string& row) {
    ui.turn(-30);
    for (int i = 0; i < 30; ++i) {
        if (has(ui.menus().text(), "> " + row)) return true;
        ui.turn(+1);
    }
    return false;
}

std::string last(const Menus& m) { return m.asked.empty() ? "" : m.asked.back(); }
bool asked(const Menus& m, const std::string& r) {
    for (const auto& a : m.asked)
        if (a == r) return true;
    return false;
}

}  // namespace

void service_menus(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    const auto saved_settings = ui.menu_data().settings;
    const auto saved_answer = answer;
    clock_ms += 10000;
    nlohmann::json s = state(2, idle_grind, no_routine);
    ui.menu_data().settings = nlohmann::json::object();
    ui.update(s, clock_ms);

    // Main menu → Service.
    ui.control(Control::Bottom, Click::Pressed);
    check(go(ui, "Service"), "the main menu has Service for the Owner:\n" + m.text());
    knob(ui);
    const std::string def = m.text();
    check(has(def, "LOAD CELL\n") && has(def, "Use custom weight [off]") && has(def, "Calibrate >") &&
              has(def, "GbW Resolution = Low") && has(def, "Disable Load Cell [off]") && has(def, "GRINDSIZE ADJUSTMENT") &&
              has(def, "Calibrate Disc Distance >") && has(def, "DD lower Limit = 5µm") && has(def, "RESET") &&
              has(def, "Factory Reset >") && has(def, "Reset Disc Usage >"),
          "ServiceMenuHsgService for the Owner: its Load Cell, Grindsize Adjustment and Reset rows:\n" + def);
    check(!has(def, "Custom weight =") && !has(def, "Current Weight") && !has(def, "Flash Chip") && !has(def, "WIFI CHIP"),
          "no Custom weight while it is off, no Current Weight (development only), no Flash Chip (ours never flashes "
          "the radio module):\n" + def);
    snapshot(out + "/service-menu.ppm");
    ui.control(Control::Bottom, Click::Pressed);

    // With the custom weight on, its value.
    ui.menu_data().settings = {{"Gbw.CalibrationCustomWeightEnable", "true"}, {"Gbw.Sensitivity", "Medium"},
                               {"Grinding.Agsa.LimitLower1um", "12"}};
    m.open_service(clock_ms);
    const std::string own = m.text();
    check(has(own, "Custom weight = 1000.0g") && has(own, "Use custom weight [on]") && has(own, "GbW Resolution = Medium") &&
              has(own, "DD lower Limit = 12µm"),
          "the custom weight's 1000 g when unset; Medium; 12 µm:\n" + own);
    snapshot(out + "/service-menu-custom-weight.ppm");
    // Its value: the info screen, then the editor in its place.
    go(ui, "Custom weight");
    knob(ui);
    check(has(m.text(), "1. Your custom weight should be 400g .. 1100g"), "Custom weight's info screen:\n" + m.text());
    snapshot(out + "/service-custom-weight-info.ppm");
    knob(ui);
    check(m.text() == "Custom calibration weight: 1000.0g", "its knob opens the editor: " + m.text());
    ui.turn(+5);
    m.asked.clear();
    knob(ui);
    check(last(m) == R"({"do":"setting","key":"Gbw.CalibrationCustomWeight","value":1000500})" && has(m.text(), "LOAD CELL"),
          "the editor sets Gbw.CalibrationCustomWeight in mg, and the menu shows again: " + last(m));
    ui.control(Control::Bottom, Click::Pressed);
    ui.menu_data().settings = nlohmann::json::object();

    m.open_service(clock_ms);
    // GbW Resolution: the three, Low in use; Medium chosen.
    go(ui, "GbW Resolution");
    knob(ui);
    check(has(m.text(), "> Low (current)") && has(m.text(), "Medium") && has(m.text(), "High"), "GbW Resolution's choice:\n" + m.text());
    snapshot(out + "/service-gbw-resolution.ppm");
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(last(m) == R"({"do":"setting","key":"Gbw.Sensitivity","value":"Medium"})", "Medium stored by its key: " + last(m));

    // Disable Load Cell: a warning first; No changes nothing, Yes asks load_cell.
    go(ui, "Disable Load Cell");
    knob(ui);
    check(has(m.text(), "Disabling the load cell will remove GbW recipe data. Do you want to continue?"), "its warning:\n" + m.text());
    snapshot(out + "/service-load-cell-disable.ppm");
    m.asked.clear();
    knob(ui);
    check(m.asked.empty() && has(m.text(), "Disable Load Cell"), "No: nothing asked");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(last(m) == R"({"disabled":true,"do":"load_cell"})", "Yes: load_cell disabled: " + last(m));
    ui.menu_data().settings["Grinding.LoadCell.Disabled"] = "true";
    m.refresh(clock_ms);
    check(has(m.text(), "Disable Load Cell [on]") && has(m.text(), "Calibrate >") && has(m.text(), "Use custom weight"),
          "disabled: its toggle on, and Calibrate and Use custom weight still shown, as the QML's loadcellDisabled is no "
          "property:\n" + m.text());
    go(ui, "Disable Load Cell");
    knob(ui);
    check(last(m) == R"({"disabled":false,"do":"load_cell"})", "a click enables it at once: " + last(m));
    ui.menu_data().settings.erase("Grinding.LoadCell.Disabled");
    m.refresh(clock_ms);

    // Load cell calibration: IDLE, the start refused → Calibration failed; Retry; started → TARA; the control
    // program's states; DONE; the knob leaves, its stop asked.
    go(ui, "Calibrate >");
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "[IDLE] Please remove"), "Calibrate opens LoadCellCalibrationScreen:\n" + m.text());
    snapshot(out + "/service-load-cell-idle.ppm");
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("do", "") == "loadcell_calibration" && r.value("action", "") == "start") return {{"ok", false}, {"error", "busy"}};
        return nullptr;
    };
    knob(ui);
    check(has(m.text(), "Calibration failed") && has(m.text(), "> Retry"), "a start refused: Calibration failed:\n" + m.text());
    snapshot(out + "/service-load-cell-failed.ppm");
    knob(ui);
    check(has(m.text(), "[IDLE]"), "Retry: the screen again, IDLE");
    answer = saved_answer;
    knob(ui);
    check(asked(m, R"({"action":"start","do":"loadcell_calibration"})") && has(m.text(), "[TARA] Please wait"), "started: Please wait:\n" + m.text());
    s["loadcell_calibration"] = {{"state", "WaitInsertWeight"}, {"reference_mg", 1000000}};
    ui.update(s, clock_ms);
    m.refresh(clock_ms);
    check(has(m.text(), "Please place the reference weight\n(1000.0g)"), "the reference asked:\n" + m.text());
    snapshot(out + "/service-load-cell-reference.ppm");
    s["loadcell_calibration"]["state"] = "Done";
    ui.update(s, clock_ms);
    m.refresh(clock_ms);
    check(has(m.text(), "[DONE] Calibration complete"), "done:\n" + m.text());
    snapshot(out + "/service-load-cell-done.ppm");
    m.asked.clear();
    knob(ui);
    check(has(m.text(), "LOAD CELL") && asked(m, R"({"action":"stop","do":"loadcell_calibration"})"), "its knob leaves, stopping the calibration");
    s.erase("loadcell_calibration");
    ui.update(s, clock_ms);

    // Disc calibration: the instructions; a turn with the motor off says so; the top button starts; turns step;
    // Back asks whether to store; Yes asks store, which the made-up control program refuses here.
    go(ui, "Calibrate Disc Distance");
    knob(ui);
    check(has(m.text(), "[Idle] 1. Close hopper slide") && has(m.text(), "69µm"), "DiscCalibrationScreen:\n" + m.text());
    snapshot(out + "/service-disc-calibration.ppm");
    ui.turn(+1);
    check(has(m.text(), "[MotorOff] Start motor before actuating AGSA!"), "a turn with the motor off:\n" + m.text());
    snapshot(out + "/service-disc-calibration-motor-off.ppm");
    clock_ms += 2000;
    m.refresh(clock_ms);
    check(has(m.text(), "[Idle]"), "2 s later Idle again");
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(last(m) == R"({"action":"start","do":"disc_calibration"})", "the top button starts the motor and the calibration: " + last(m));
    s["disc_calibration"] = {{"motor", true}};
    ui.update(s, clock_ms);
    ui.turn(-1);
    ui.turn(+1);
    check(m.asked.size() >= 3 && m.asked[1] == R"({"action":"step","close":true,"do":"disc_calibration"})" &&
              m.asked[2] == R"({"action":"step","close":false,"do":"disc_calibration"})" && has(m.text(), "turned 2"),
          "a turn down closes the discs one step, up opens:\n" + m.text());
    snapshot(out + "/service-disc-calibration-step.ppm");
    // Held, as the calibration is: the release comes after a long press. Either release stops the motor.
    for (const Click release : {Click::ReleasedLong, Click::Released}) {
        m.asked.clear();
        ui.control(Control::Top, release);
        check(last(m) == R"({"action":"stop","do":"disc_calibration"})",
              std::string("the top button let go (") + (release == Click::Released ? "a click" : "after a long press") + ") stops the motor: " + last(m));
        ui.control(Control::Top, Click::Pressed);
    }
    m.refresh(clock_ms + leave_menu_ms + 1);
    check(m.open(), "the menus stay open while the motor runs");
    s["disc_calibration"] = {{"motor", true}, {"overcurrent", true}};
    ui.update(s, clock_ms);
    ui.turn(+1);
    check(has(m.text(), "[OvercurrentActive] Not possible!"), "an overcurrent stops the steps:\n" + m.text());
    s["disc_calibration"] = {{"motor", true}};
    ui.update(s, clock_ms);
    clock_ms += 2000;
    m.refresh(clock_ms);
    ui.turn(+1);
    m.asked.clear();
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("action", "") == "store") return {{"ok", false}, {"error", "the zero is not rewritten without me"}};
        if (r.value("action", "") == "back") return {{"ok", true}, {"disc_calibration", {{"ask_store", true}}}};
        return nullptr;
    };
    ui.control(Control::Bottom, Click::Pressed);
    check(m.asked.size() == 2 && m.asked[0] == R"({"action":"stop","do":"disc_calibration"})" &&
              m.asked[1] == R"({"action":"back","do":"disc_calibration"})" && has(m.text(), "Store modified calibration value?"),
          "Back stops, and with steps taken asks whether to store:\n" + m.text());
    snapshot(out + "/service-disc-calibration-store.ppm");
    ui.turn(+1);
    knob(ui);
    check(asked(m, R"({"action":"store","do":"disc_calibration"})") && has(m.text(), "the zero is not rewritten without me"),
          "Yes asks store; refused, an ErrorPopup says why:\n" + m.text());
    answer = saved_answer;
    knob(ui);
    check(asked(m, R"({"action":"discard","do":"disc_calibration"})") && has(m.text(), "[CalibrationAborted]"),
          "and the calibration is discarded, left unchanged:\n" + m.text());
    clock_ms += 2000;
    m.refresh(clock_ms);
    check(has(m.text(), "GRINDSIZE ADJUSTMENT"), "2 s later the service menu again");
    // Stored, the zero moved 8 µm: whether every recipe moves with it [my decision, 2026-12-04]. Yes, then once more left
    // by the top button, which is No.
    for (const bool yes : {true, false}) {
        go(ui, "Calibrate Disc Distance");
        knob(ui);
        ui.control(Control::Top, Click::Pressed);
        s["disc_calibration"] = {{"motor", true}};
        ui.update(s, clock_ms);
        ui.turn(-1);
        ui.control(Control::Top, Click::ReleasedLong);
        answer = [](const nlohmann::json& r) -> nlohmann::json {
            if (r.value("action", "") == "back") return {{"ok", true}, {"disc_calibration", {{"ask_store", true}}}};
            if (r.value("get", "") == "state") return {{"ok", true}, {"disc_calibration", {{"ask_shift", true}, {"shift_um", 8}}}};
            return nullptr;
        };
        ui.control(Control::Bottom, Click::Pressed);
        ui.turn(+1);
        knob(ui);
        check(asked(m, R"({"action":"store","do":"disc_calibration"})") && has(m.text(), "Adjust all recipes by -8 µm to align with the new zero?"),
              "stored, the zero moved 8 µm: the recipes' question:\n" + m.text());
        if (yes) snapshot(out + "/service-disc-calibration-recipes.ppm");
        m.asked.clear();
        if (yes) {
            ui.turn(+1);
            knob(ui);
            check(asked(m, R"({"action":"shift_recipes","do":"disc_calibration"})") && !asked(m, R"({"action":"keep_recipes","do":"disc_calibration"})") &&
                      has(m.text(), "[CalibrationConfirmed]"),
                  "Yes moves every recipe, then the calibration is done:\n" + m.text());
        } else {
            ui.control(Control::Top, Click::Pressed);
            check(asked(m, R"({"action":"keep_recipes","do":"disc_calibration"})") && !asked(m, R"({"action":"shift_recipes","do":"disc_calibration"})"),
                  "left by the top button: No, the recipes kept, the discs still sent on");
        }
        answer = saved_answer;
        s.erase("disc_calibration");
        ui.update(s, clock_ms);
        clock_ms += 2000;
        m.refresh(clock_ms);
        if (!has(m.text(), "GRINDSIZE ADJUSTMENT")) m.open_service(clock_ms);
    }
    // The grind motor stopped by its maximum run time: the screen says so.
    go(ui, "Calibrate Disc Distance");
    knob(ui);
    s["disc_calibration"] = {{"motor", false}, {"max_run_timeout", true}};
    ui.update(s, clock_ms);
    m.refresh(clock_ms);
    check(has(m.text(), "[MaxMotorRunTimeout] Maximum motor runtime"), "max_run_timeout: MaxMotorRunTimeout:\n" + m.text());
    snapshot(out + "/service-disc-calibration-timeout.ppm");
    clock_ms += 2000;
    m.refresh(clock_ms);
    ui.control(Control::Bottom, Click::Pressed);
    s.erase("disc_calibration");
    ui.update(s, clock_ms);
    if (!has(m.text(), "GRINDSIZE ADJUSTMENT")) m.open_service(clock_ms);

    // DD lower Limit: its editor; the value set as Grinding.Agsa.LimitLower1um.
    go(ui, "DD lower Limit");
    knob(ui);
    check(m.text() == "DD lower Limit: 5µm", "DD lower Limit's editor: " + m.text());
    ui.turn(+3);
    m.asked.clear();
    knob(ui);
    check(last(m) == R"({"do":"setting","key":"Grinding.Agsa.LimitLower1um","value":8})", "8 µm set: " + last(m));

    // Reset Disc Usage: Yes resets, then its done screen for 2 s.
    go(ui, "Reset Disc Usage");
    knob(ui);
    check(has(m.text(), "Reset Disc Usage?"), "its question:\n" + m.text());
    ui.turn(+1);
    m.asked.clear();
    knob(ui);
    check(last(m) == R"({"do":"disc_usage_reset"})" && m.text() == "Reset of disc usage counter was done!",
          "Yes resets and says so: " + m.text());
    snapshot(out + "/service-disc-usage-done.ppm");
    m.refresh(clock_ms + 1);
    m.refresh(clock_ms + 2001);
    check(has(m.text(), "> Reset Disc Usage"), "gone after 2 s");

    // Factory Reset: main's FactoryResetWizard, checked in test.cpp (updates.cpp); here only that it is the row's.
    go(ui, "Factory Reset");
    knob(ui);
    check(has(m.text(), "Factory Reset?\n> No\n  Yes\n"), "its question:\n" + m.text());
    snapshot(out + "/service-factory-reset.ppm");
    knob(ui);

    // A refused request shows why.
    ui.control(Control::Bottom, Click::Pressed);
    m.open_service(clock_ms);
    answer = [](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("do", "") == "disc_usage_reset") return {{"ok", false}, {"error", "refused at 0"}};
        return nullptr;
    };
    go(ui, "Reset Disc Usage");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "refused at 0") && has(m.text(), "> Ok"), "a refused reset: an ErrorPopup:\n" + m.text());
    answer = saved_answer;
    ui.control(Control::Bottom, Click::Pressed);
    check(!m.open(), "the menus closed");
    ui.menu_data().settings = saved_settings;
    ui.update(state(2, idle_grind, no_routine), clock_ms);
}

}  // namespace coffee::bench
