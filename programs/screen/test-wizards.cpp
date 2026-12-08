// The checks of wizards.cpp's screens (test.hpp): WizardsMenu, SetupWizard, ConnectivityWizard and DialInWizard, each
// driven by the knob and the buttons on a made-up control program, its requests checked in order.
#include "test.hpp"

#include "screens.hpp"
#include "wizards.hpp"

namespace coffee::bench {

namespace {

// The cursor onto the row whose text starts with TITLE: from the top, a detent at a time, at most 60.
bool go(Ui& ui, const std::string& title) {
    Menus& m = ui.menus();
    ui.turn(-60);
    for (int i = 0; i < 60; ++i) {
        if (has(m.text(), "> " + title)) return true;
        ui.turn(+1);
    }
    return false;
}

// The changes asked since the last clear, in order, one a line: every request but the "get"s.
std::string changes(const Menus& m) {
    std::string s;
    for (const auto& a : m.asked)
        if (a.rfind("{\"get\"", 0) != 0) s += a + "\n";
    return s;
}

bool asked(const Menus& m, const std::string& request) {
    for (const auto& a : m.asked)
        if (a == request) return true;
    return false;
}

}  // namespace

void wizard_menus(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    const auto saved_settings = ui.menu_data().settings;
    const auto saved_state = ui.menu_data().state;
    const auto saved_answer = answer;
    clock_ms += 10000;
    m.leave_menu();

    nlohmann::json net = {{"ok", true}, {"enabled", false}, {"mode", "Accesspoint"}, {"state", 0}, {"connected", false}};
    nlohmann::json diag = {{"ok", true}, {"internet_available", true}, {"clock", {{"utc", "2026-12-03T14:05:09"}, {"ntp", "Success"}}}};
    std::string refuse;  // the "do" the made-up control program refuses
    answer = [&](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("get", "") == "network") return net;
        if (r.value("get", "") == "network_diagnosis") return diag;
        if (r.value("get", "") == "time_zones")
            return {{"ok", true}, {"ids", {"Europe/Berlin", "Europe/Zurich", "America/New_York", "UTC"}}};
        if (!refuse.empty() && r.value("do", "") == refuse) return {{"ok", false}, {"error", "the distance is outside the stock's limits"}};
        return nullptr;
    };
    nlohmann::json st = saved_state;
    st["ok"] = true;
    ui.update(st, clock_ms);
    ui.menu_data().settings = {{"System.WelcomeName", ""}};

    // proposedDdCalculate for the E64 WS.
    check(proposed_dd_um(30000, 1) == 105 && proposed_dd_um(25000, 0) == 68 && proposed_dd_um(30000, 2) == 125 &&
              proposed_dd_um(10000, 0) == 15 && proposed_dd_um(30000, 3) == -1,
          "the proposed distance: 105, 68, 125, 15 µm, none for an unknown roast");

    // WizardsMenu, as the stock shows it to the Owner.
    check(m.wizards_count() == 3, "three entries: Startup Wizard, WiFi & Cloud Setup, Assisted Dial-In");
    m.open_wizards(clock_ms);
    const std::string menu = m.text();
    check(has(menu, "SETUP ASSISTANCE") && has(menu, "> Startup Wizard") && has(menu, "WiFi & Cloud Setup") && has(menu, "Assisted Dial-In") &&
              !has(menu, "Xenia"),
          "the menu:\n" + menu);
    snapshot(out + "/wizard-menu.ppm");
    m.leave_menu();

    // SetupWizard from the menu: the welcome name, back, connectivity with no Wi-Fi, no dial-in, done.
    ui.menu_data().settings = {{"System.WelcomeName", ""}};
    m.asked.clear();
    m.open_wizards(clock_ms);
    knob(ui);
    check(has(m.text(), "Do you want to set a welcome name for your grinder?\n> Yes\n  No"), "the welcome name's question first:\n" + m.text());
    snapshot(out + "/wizard-setup-welcome-choice.ppm");
    knob(ui);
    check(has(m.text(), "Welcome Name"), "Yes: the welcome name's editor:\n" + m.text());
    snapshot(out + "/wizard-setup-welcome-name.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "Do you want to set a welcome name for your grinder?"), "its top button goes back to the question:\n" + m.text());
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "Do you want to configure connectivity?\n> Yes\n  No"), "No: the connectivity's question:\n" + m.text());
    snapshot(out + "/wizard-setup-connectivity-choice.ppm");
    ui.control(Control::Top, Click::Pressed);
    check(has(m.text(), "Do you want to set a welcome name for your grinder?"), "back again, past the skipped editor:\n" + m.text());
    ui.turn(+1);
    knob(ui);
    knob(ui);  // Yes: the ConnectivityWizard, its finish not shown
    check(has(m.text(), "Do you want to connect the grinder to wifi to benefit from synchronized clock?"),
          "the Wi-Fi isn't set up: the wifi question:\n" + m.text());
    check(!has(m.text(), "cloud"), "no cloud question");
    snapshot(out + "/wizard-connectivity-wifi-choice.ppm");
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "Do you want to dial in the first recipe?"), "No Wi-Fi, no date: the dial-in's question:\n" + m.text());
    snapshot(out + "/wizard-setup-dial-in-choice.ppm");
    ui.turn(+1);
    knob(ui);
    check(m.text() == "Setup completed!\n", "No: done:\n" + m.text());
    snapshot(out + "/wizard-setup-finished.ppm");
    m.refresh(clock_ms);
    m.refresh(clock_ms + 2000);
    check(has(m.text(), "SETUP ASSISTANCE"), "after 2 s back in the menu:\n" + m.text());
    check(changes(m) == R"({"do":"wifi_enabled","on":false})" "\n"
                        R"({"do":"setting","key":"System.SetupWizard.State","value":"Completed"})" "\n"
                        R"({"do":"setting","key":"System.SetupWizard.State","value":"Completed"})" "\n",
          "the Wi-Fi off, then the connectivity's and the setup's Completed, in order:\n" + changes(m));
    m.leave_menu();

    // SetupWizard by itself at first start: the reminder, Disabled, and on with Yes.
    bool reminded = false;
    m.asked.clear();
    open_setup_wizard(m, clock_ms, false, [&](long) { reminded = true; });
    check(has(m.text(), "Do you want to run the setup wizard or get a reminder after 48 hours?\n> Yes\n  No\n  Remind me"),
          "first start asks:\n" + m.text());
    snapshot(out + "/wizard-setup-first-start.ppm");
    ui.turn(+2);
    knob(ui);
    check(reminded && !m.open() && changes(m) == R"({"do":"setting","key":"System.SetupWizard.State","value":"NotRun"})" "\n",
          "Remind me: NotRun, the reminder asked for, gone:\n" + changes(m));
    m.asked.clear();
    open_setup_wizard(m, clock_ms, false);
    ui.turn(+1);
    knob(ui);
    check(!m.open() && changes(m) == R"({"do":"setting","key":"System.SetupWizard.State","value":"Disabled"})" "\n",
          "No: Disabled, gone:\n" + changes(m));
    refuse_setting = true;
    open_setup_wizard(m, clock_ms, false);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "no\n> Ok"), "a refused setting shows its refusal:\n" + m.text());
    knob(ui);
    check(has(m.text(), "Do you want to run the setup wizard"), "and the question again after it:\n" + m.text());
    refuse_setting = false;
    m.leave_menu();
    open_setup_wizard(m, clock_ms, false);
    knob(ui);
    check(has(m.text(), "Do you want to set a welcome name for your grinder?"), "Yes: the setup runs:\n" + m.text());
    m.leave_menu();

    // ConnectivityWizard: a Wi-Fi already connected kept, the time zone chosen.
    net = {{"ok", true}, {"enabled", true}, {"mode", "Station"}, {"state", 6}, {"connected", true}};
    ui.menu_data().settings = {{"timezoneId", "Europe/Berlin"}};
    bool done = false;
    m.asked.clear();
    m.open_connectivity_wizard(clock_ms, true, [&](long) { done = true; });
    check(has(m.text(), "WiFi is already configured. Keep this setup?\n\nWiFi connected!\n> Yes\n  No"), "the Wi-Fi kept?\n" + m.text());
    snapshot(out + "/wizard-connectivity-reuse.ppm");
    knob(ui);
    check(has(m.text(), "Timezone\n> Europe (current)\n  America"), "the time zone's category, the current one marked:\n" + m.text());
    snapshot(out + "/wizard-connectivity-timezone.ppm");
    knob(ui);
    check(has(m.text(), "Timezone\n> Berlin (current)\n  Zurich"), "its regions:\n" + m.text());
    ui.turn(+1);
    knob(ui);
    check(m.text() == "Connectivity wizard completed!\n", "NTP has the time: done:\n" + m.text());
    snapshot(out + "/wizard-connectivity-finished.ppm");
    m.refresh(clock_ms);
    m.refresh(clock_ms + 2000);
    check(done && !m.open(), "its done, nothing left open");
    check(changes(m) == R"({"do":"setting","key":"timezoneId","value":"Europe/Zurich"})" "\n"
                        R"({"do":"setting","key":"System.SetupWizard.State","value":"Completed"})" "\n",
          "the zone, then Completed:\n" + changes(m));

    // The zone entered before: no zone, no date asked.
    ui.menu_data().settings = {{"timezoneIdWasEntered", "true"}};
    m.asked.clear();
    m.open_connectivity_wizard(clock_ms, false);
    knob(ui);  // keep the Wi-Fi
    check(!m.open() && changes(m) == R"({"do":"setting","key":"System.SetupWizard.State","value":"Completed"})" "\n",
          "the zone entered before: nothing more asked:\n" + changes(m));

    // The date and the time when NTP has none.
    diag["clock"]["ntp"] = "Failed";
    ui.menu_data().settings = nlohmann::json::object();
    m.asked.clear();
    m.open_connectivity_wizard(clock_ms, false);
    knob(ui);  // keep the Wi-Fi
    knob(ui);  // Europe
    knob(ui);  // Berlin
    check(has(m.text(), "Date: 03.12.2026"), "the date's editor, today:\n" + m.text());
    snapshot(out + "/wizard-connectivity-date.ppm");
    knob(ui);
    check(has(m.text(), "Time: 14:05"), "the time's editor:\n" + m.text());
    knob(ui);
    check(!m.open() && changes(m) == R"({"do":"setting","key":"timezoneId","value":"Europe/Berlin"})" "\n"
                                     R"({"datetime":"2026-12-03T14:05","do":"clock"})" "\n"
                                     R"({"do":"setting","key":"System.SetupWizard.State","value":"Completed"})" "\n",
          "the clock set, Completed, no finish shown:\n" + changes(m));
    diag["clock"]["ntp"] = "Success";

    // Manually: the Wi-Fi on, then the WifiConnectionWizard; a refused Wi-Fi ends the wizard with the refusal.
    net = {{"ok", true}, {"enabled", false}, {"mode", "Accesspoint"}, {"state", 0}, {"connected", false}};
    ui.menu_data().settings = nlohmann::json::object();
    m.asked.clear();
    m.open_connectivity_wizard(clock_ms);
    knob(ui);
    check(asked(m, R"({"do":"wifi_enabled","on":true})") && (has(m.text(), "LOCAL WIFI") || has(m.text(), "Wi-Fi: to be ported")),
          "Yes: the Wi-Fi on, the Wi-Fi's own wizard:\n" + m.text());
    m.leave_menu();
    refuse = "wifi_enabled";
    m.open_connectivity_wizard(clock_ms);
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "the distance is outside the stock's limits\n> Ok"), "a refused Wi-Fi shows its refusal:\n" + m.text());
    knob(ui);
    check(!m.open(), "and the wizard is gone after it");
    refuse.clear();

    // DialInWizard from the menu: Light, a double, 25 g brewed, three rounds, saved to recipe 2.
    auto grind = [&](bool ok) {
        st["routine"] = {{"running", true}, {"pause", "NoPause"}, {"uses_top_button", false}};
        ui.update(st, clock_ms);
        st["routine"]["running"] = false;
        st["last_grind"] = {{"ok", ok}};
        ui.update(st, clock_ms);
    };
    st["moving"] = true;
    st["distance_um"] = 68.8;
    st["move"] = "";
    st["target_um"] = nullptr;
    ui.update(st, clock_ms);
    m.asked.clear();
    m.open_wizards(clock_ms);
    check(go(ui, "Assisted Dial-In"), "the cursor onto Assisted Dial-In");
    knob(ui);
    check(has(m.text(), "Pick a color that best matches your coffee bean roast degree.\n  Light\n> Medium\n  Dark"), "the roast degree:\n" + m.text());
    snapshot(out + "/wizard-dial-in-roast.ppm");
    ui.turn(-1);
    knob(ui);
    check(has(m.text(), "Do you want to set up a single shot, or a double shot espresso?\n  Single\n> Double"), "the shot:\n" + m.text());
    snapshot(out + "/wizard-dial-in-shot.ppm");
    knob(ui);
    check(has(m.text(), "Here\xE2\x80\x99s the suggested grind weight. Adjust if needed!: 18.0g"), "the grind weight:\n" + m.text());
    snapshot(out + "/wizard-dial-in-weight.ppm");
    knob(ui);
    check(has(m.text(), "brew weight. Adjust if needed!: 36g"), "the brew weight, twice the grind weight:\n" + m.text());
    ui.turn(-11);
    check(has(m.text(), ": 25g"), "turned to 25 g:\n" + m.text());
    snapshot(out + "/wizard-dial-in-brew-weight.ppm");
    knob(ui);
    check(has(m.text(), "brew time. Adjust if needed!: 25s"), "the brew time:\n" + m.text());
    snapshot(out + "/wizard-dial-in-brew-time.ppm");
    knob(ui);
    check(has(m.text(), "Based on previous settings, we've derived an initial grinding degree to begin the dial-in.\n\nPress rotary knob to proceed."),
          "the distance's note:\n" + m.text());
    snapshot(out + "/wizard-dial-in-info.ppm");
    ui.control(Control::Knob, Click::Single);
    check(changes(m) == R"({"do":"distance","um":68})" "\n", "the discs to 68 µm, Light at 25 g:\n" + changes(m));
    check(has(m.text(), "Disc distance 69\xC2\xB5m"), "the discs on their way:\n" + m.text());
    snapshot(out + "/wizard-dial-in-discs.ppm");
    st["moving"] = false;
    st["move"] = "there";
    st["target_um"] = 68;
    st["distance_um"] = 68.1;
    ui.update(st, clock_ms);
    check(has(m.text(), "Place the portafilter to grind"), "there: the grind:\n" + m.text());
    snapshot(out + "/wizard-dial-in-grind.ppm");
    grind(true);
    check(has(m.text(), "Please brew now and enter the brew time here.: 25s"), "ground: the brew time asked:\n" + m.text());
    snapshot(out + "/wizard-dial-in-brewed.ppm");
    knob(ui);
    check(has(m.text(), "Happy with your shot?\n> No\n  Yes"), "the shot's quality:\n" + m.text());
    snapshot(out + "/wizard-dial-in-happy.ppm");
    knob(ui);
    check(has(m.text(), "Place the portafilter to grind"), "No, brewed as suggested: no move, the next grind:\n" + m.text());
    grind(false);
    check(has(m.text(), "Grind failed. Do you want to repeat the grind?\n> Repeat\n  Cancel"), "a failed grind:\n" + m.text());
    snapshot(out + "/wizard-dial-in-grind-failed.ppm");
    knob(ui);
    check(has(m.text(), "Place the portafilter to grind"), "Repeat: the grind again:\n" + m.text());
    grind(true);
    ui.turn(+3);
    knob(ui);
    knob(ui);  // No
    check(has(m.text(), "Disc distance 68"), "28 s and No: the discs to the distance again:\n" + m.text());
    ui.update(st, clock_ms);
    check(has(m.text(), "Place the portafilter to grind"), "28 s and No: the discs where they are, the next grind:\n" + m.text());
    grind(true);
    knob(ui);
    ui.turn(+1);
    const nlohmann::json saved_recipes = ui.menu_data().recipes;
    ui.menu_data().recipes[2]["name"] = "Ristretto";  // ours: a named recipe by its name
    knob(ui);  // Yes
    check(has(m.text(), "Pick a slot to save it.\n> Recipe 1\n  Recipe 2\n  Ristretto\n  Recipe 4"), "happy: the slot, a named one by its name:\n" + m.text());
    check(!has(m.text(), "Recipe 3"), "and must fail if the named one showed its number");
    ui.menu_data().recipes = saved_recipes;
    snapshot(out + "/wizard-dial-in-slot.ppm");
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "Recipe saved to slot 2!\n\nFine-tune with GbS?\nEnable Sync (Xenia/Scale/Brew Time).\nProceed?\n> Yes\n  No"),
          "saved: GbS?\n" + m.text());
    snapshot(out + "/wizard-dial-in-saved.ppm");
    ui.turn(+1);
    knob(ui);
    check(!m.open(), "No: the menus left");
    check(changes(m) == R"({"do":"distance","um":68})" "\n"
                        R"({"coarseness_um":68,"do":"special_recipe","mode":"ByWeight","weight_mg":18000})" "\n"
                        R"({"do":"distance","um":68})" "\n"
                        R"({"do":"recipe","field":"mode","recipe":2,"value":"ByWeight"})" "\n"
                        R"({"do":"recipe","field":"amount","recipe":2,"value":18000})" "\n"
                        R"({"do":"recipe","field":"type","recipe":2,"value":"DoubleShot"})" "\n"
                        R"({"do":"recipe","field":"icon","recipe":2,"value":"DoubleCup"})" "\n"
                        R"({"do":"recipe","field":"coarseness","recipe":2,"value":68})" "\n"
                        R"({"do":"recipe","field":"brew_time","recipe":2,"value":25000})" "\n"
                        R"({"do":"recipe","field":"brew_weight","recipe":2,"value":25000})" "\n"
                        R"({"do":"recipe","field":"active","recipe":2,"value":true})" "\n"
                        R"({"do":"select","recipe":2})" "\n"
                        R"({"clear":true,"do":"special_recipe"})" "\n",
          "the dial-in's requests in order:\n" + changes(m));

    // A refused disc move: its refusal shown, then the wizard gone, nothing ground or saved.
    refuse = "distance";
    m.asked.clear();
    m.open_wizards(clock_ms);
    go(ui, "Assisted Dial-In");
    knob(ui);
    for (int i = 0; i < 5; ++i) knob(ui);
    ui.control(Control::Knob, Click::Single);
    check(has(m.text(), "the distance is outside the stock's limits\n> Ok"), "the refusal:\n" + m.text());
    snapshot(out + "/wizard-dial-in-refused.ppm");
    knob(ui);
    check(has(m.text(), "SETUP ASSISTANCE"), "Ok: back in the menu:\n" + m.text());
    check(changes(m) == R"({"do":"distance","um":126})" "\n", "only the refused move, Medium at 36 g's 126 µm:\n" + changes(m));
    refuse.clear();
    m.leave_menu();

    answer = saved_answer;
    ui.menu_data().settings = saved_settings;
    ui.update(saved_state, clock_ms);
    m.leave_menu();
}

}  // namespace coffee::bench
