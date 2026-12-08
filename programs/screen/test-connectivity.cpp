// The checks of connectivity.cpp's screens (test.hpp): ConnectivityMenu, WifiSettingsMenu, ConnectivityDiagnosisMenu
// with its help, WifiConnectionWizard and QrCodeScreen, on a made-up network as the control program would give it.
#include "test.hpp"

#include "screens.hpp"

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

bool asked(const Menus& m, const std::string& request) {
    for (const auto& a : m.asked)
        if (a == request) return true;
    return false;
}

}  // namespace

void connectivity_menus(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    const auto saved_settings = ui.menu_data().settings;
    const auto saved_state = ui.menu_data().state;
    const auto saved_answer = answer;
    clock_ms += 10000;

    // A grinder that is a station of a home network: the control program's {"get":"network"} and its diagnosis.
    nlohmann::json net = {{"ok", true}, {"enabled", true}, {"mode", "Station"}, {"state", 6}, {"connected", true}, {"rssi", -48},
                          {"ap_ssid", ""}, {"ap_ip", ""}, {"ap_mac", ""}, {"sta_ssid", "Home"}, {"sta_ip", "192.168.1.20"},
                          {"sta_mac", "00:11:22:33:44:55"}, {"scan_running", false},
                          {"scan", nlohmann::json::array({{{"ssid", "Home"}, {"rssi", -48}}, {{"ssid", "Cafe"}, {"rssi", -71}}})},
                          {"ip_eth0", ""}, {"ip_eth_sta0", "192.168.1.20"}, {"ip_eth_ap0", ""}, {"applying", false},
                          {"wifi_certification", false}, {"quick_connect_url", ""}};
    const nlohmann::json diag = {{"ok", true}, {"gateway_ip", "192.168.1.1"}, {"gateway_available", true}, {"internet_available", true},
                                 {"clock", {{"known", true}, {"utc", "2026-12-03T14:05:09"}, {"ntp", "Success"}, {"from_user", false}}}};
    bool refuse_connect = false;
    answer = [&](const nlohmann::json& r) -> nlohmann::json {
        if (r.value("get", "") == "network") return net;
        if (r.value("get", "") == "network_diagnosis") return diag;
        if (r.value("get", "") == "ap_password") return {{"ok", true}, {"password", "k7RmPq2wXy9ZtB4n"}};
        if (r.value("do", "") == "wifi_connect" && refuse_connect) return {{"ok", false}, {"error", "no such network"}};
        return nullptr;
    };
    ui.menu_data().settings = nlohmann::json::object();

    // The main menu has the entry.
    ui.control(Control::Bottom, Click::Pressed);
    check(has(m.text(), "Connectivity"), "the main menu has Connectivity for the Owner:\n" + m.text());
    m.leave_menu();

    // ConnectivityMenu as the stock shows it to the Owner, with no update: the wizard, WiFi Settings, the diagnosis.
    m.asked.clear();
    m.open_connectivity(clock_ms);
    const std::string menu = m.text();
    check(has(menu, "CONNECTIVITY\n> WiFi & Cloud Setup >\n  WiFi Settings >\n  Connectivity Diagnosis >\n  ---\n  Station IP = 192.168.1.20"),
          "ConnectivityMenu for the Owner: the wizard, WiFi Settings, the diagnosis, the station's IP:\n" + menu);
    check(!has(menu, "Changes Permitted") && !has(menu, "Enable Cloud") && !has(menu, "Cloud Settings") && !has(menu, "Machine To Machine") && !has(menu, "Manual Firmware"),
          "no Changes Permitted for All (no roles to lock), no cloud rows, no update without one:\n" + menu);
    check(asked(m, R"({"get":"network"})"), "it asks the network's state");
    snapshot(out + "/connectivity-menu.ppm");
    m.leave_menu();
    // An update offered (the control program's state, update.available): its row, between WiFi Settings and the
    // diagnosis.
    ui.menu_data().state["update"] = {{"available", "V00.02-20261203"}, {"state", nullptr}};
    m.open_connectivity(clock_ms);
    check(has(m.text(), "  WiFi Settings >\n  Manual Firmware Update to V00.02-20261203 >\n  Connectivity Diagnosis >"),
          "an update offered: Manual Firmware Update to its version:\n" + m.text());
    snapshot(out + "/connectivity-menu-update.ppm");
    m.asked.clear();
    check(go(ui, "Manual Firmware"), "the cursor onto the update");
    knob(ui);
    check(asked(m, R"({"do":"update"})"), "its click asks the update");
    m.leave_menu();
    ui.menu_data().state["update"] = {{"available", nullptr}, {"state", nullptr}};

    // WifiSettingsMenu, a station.
    m.open_connectivity(clock_ms);
    check(go(ui, "WiFi Settings"), "the cursor onto WiFi Settings");
    knob(ui);
    check(has(m.text(), "WIFI SETTINGS\n> Enable WiFi [on]\n  Select & Connect To WiFi >\n  ---\n  Status = Connected\n  Mode = Station\n  ---\n"
                        "  Connected Network |  = Home\n  IP Address = 192.168.1.20\n  MAC Addr. = 00:11:22:33:44:55\n  ---\n  Reset WiFi >"),
          "WifiSettingsMenu, a station connected:\n" + m.text());
    check(!has(m.text(), "Quick Connect"), "no Quick Connect: Access.ViewQuickConnect is no privilege of the stock's enum");
    snapshot(out + "/connectivity-wifi.ppm");
    m.asked.clear();
    knob(ui);
    check(asked(m, R"({"do":"wifi_enabled","on":false})"), "Enable WiFi's click asks it off");
    check(go(ui, "Reset WiFi"), "the cursor onto Reset WiFi");
    knob(ui);
    check(has(m.text(), "Execute Reset\n> Cancel\n  Confirm"), "Reset WiFi asks first:\n" + m.text());
    snapshot(out + "/connectivity-reset.ppm");
    m.asked.clear();
    knob(ui);
    check(!asked(m, R"({"do":"wifi_reset"})") && has(m.text(), "WIFI SETTINGS"), "Cancel resets nothing");
    check(go(ui, "Reset WiFi"), "again");
    knob(ui);
    ui.turn(+1);
    knob(ui);
    check(asked(m, R"({"do":"wifi_reset"})") && has(m.text(), "WIFI SETTINGS"), "Confirm resets the Wi-Fi");
    // The Wi-Fi off: only its toggle.
    net["enabled"] = false;
    m.refresh(clock_ms += 2000);
    check(has(m.text(), "WIFI SETTINGS\n> Enable WiFi [off]\n") && !has(m.text(), "Status") && !has(m.text(), "Reset WiFi"),
          "the Wi-Fi off: only Enable WiFi:\n" + m.text());
    net["enabled"] = true;
    // An access point: its SSID, IP and MAC.
    net["mode"] = "Accesspoint";
    net["ap_ssid"] = "E64WS-1234";
    net["ap_ip"] = "192.168.4.1";
    net["ap_mac"] = "00:11:22:33:44:56";
    m.refresh(clock_ms += 2000);
    check(has(m.text(), "Mode = Accesspoint") && has(m.text(), "Grinder SSID |  = E64WS-1234") && has(m.text(), "IP address = 192.168.4.1") &&
              !has(m.text(), "Connected Network"),
          "an access point: the grinder's own SSID:\n" + m.text());
    // Its own password, ours, shown on the panel alone.
    check(has(m.text(), "Grinder Password |  = k7RmPq2wXy9ZtB4n"), "and its own password, to join it:\n" + m.text());
    snapshot(out + "/connectivity-wifi-ap.ppm");
    net["mode"] = "Station";
    m.refresh(clock_ms += 2000);
    check(!has(m.text(), "Grinder Password"), "a station alone: no access point's password shown");

    // WifiConnectionWizard: the networks scanned, one chosen, its password, the connect asked; the wizard then leaves.
    m.refresh(clock_ms += 2000);
    m.asked.clear();
    check(go(ui, "Select & Connect"), "the cursor onto Select & Connect To WiFi");
    knob(ui);
    check(asked(m, R"({"do":"wifi_scan","on":true})"), "the wizard's first screen starts a scan");
    check(has(m.text(), "LOCAL WIFI\n> Scan for WiFi >\n  ---\n  SSID = Strength\n  Home = -48 dBm\n  Cafe = -71 dBm\n  ---\n  Connect to Hidden Networks"),
          "its networks:\n" + m.text());
    snapshot(out + "/connectivity-wizard-select.ppm");
    net["scan_running"] = true;
    m.refresh(clock_ms += 2000);
    check(has(m.text(), "Stop scanning >") && has(m.text(), "Scan Running ..."), "while it scans:\n" + m.text());
    snapshot(out + "/connectivity-wizard-scanning.ppm");
    net["scan_running"] = false;
    m.refresh(clock_ms += 2000);
    m.asked.clear();
    check(go(ui, "Cafe"), "the cursor onto Cafe");
    knob(ui);
    check(asked(m, R"({"do":"wifi_scan","on":false})") && has(m.text(), "Enter WiFi Password"), "Cafe chosen: the scan stops, its password asked: " + m.text());
    m.asked.clear();
    ui.control(Control::Knob, Click::Long);  // the string editor's long press confirms the empty password
    check(asked(m, R"({"do":"wifi_connect","password":"","ssid":"Cafe"})"), "the connect asked for Cafe");
    check(has(m.text(), "WIFI SETTINGS"), "and the wizard leaves for WiFi Settings:\n" + m.text());
    // A hidden network left empty: back to the networks.
    check(go(ui, "Select & Connect"), "the cursor onto Select & Connect To WiFi again");
    knob(ui);
    check(go(ui, "Connect to Hidden"), "the cursor onto Connect to Hidden Networks");
    knob(ui);
    check(has(m.text(), "Enter Hidden Network SSID"), "its SSID asked: " + m.text());
    ui.control(Control::Knob, Click::Long);
    check(has(m.text(), "LOCAL WIFI"), "an empty SSID goes back to the networks:\n" + m.text());
    // A connect the control program refuses: its ErrorPopup, the wizard still there under it.
    refuse_connect = true;
    check(go(ui, "Home"), "the cursor onto Home");
    knob(ui);
    ui.control(Control::Knob, Click::Long);
    check(has(m.text(), "no such network") && has(m.text(), "> Ok"), "a refused connect says why:\n" + m.text());
    snapshot(out + "/connectivity-wizard-refused.ppm");
    knob(ui);
    check(has(m.text(), "LOCAL WIFI"), "its Ok goes back to the networks");
    refuse_connect = false;
    m.asked.clear();
    ui.control(Control::Top, Click::Pressed);
    check(asked(m, R"({"do":"wifi_scan","on":false})") && has(m.text(), "WIFI SETTINGS"), "the top button leaves the wizard, its scan stopped");
    m.leave_menu();
    // Its done, as the ConnectivityWizard would take it.
    bool done = false, changed = false;
    m.open_wifi_connection_wizard(clock_ms, [&](bool c, long) { done = true, changed = c; });
    go(ui, "Home");
    knob(ui);
    ui.control(Control::Knob, Click::Long);
    check(done && changed && !m.open(), "the wizard done, the Wi-Fi's configuration changed, nothing left open");

    // ConnectivityDiagnosisMenu.
    m.asked.clear();
    m.open_connectivity(clock_ms);
    check(go(ui, "Connectivity Diagnosis"), "the cursor onto Connectivity Diagnosis");
    knob(ui);
    const std::string d = m.text();
    check(has(d, "CONNECTIVITY DIAGNOSIS\n> WiFi Mode = Station\n  WiFi Status = Connected\n  WiFi IP = 192.168.1.20\n"
                 "  Field Strength (RSSI) = -48dBm\n  ---\n  Gateway IP = 192.168.1.1\n  Gateway Status = Ok\n  ---\n  Internet Status = Ok\n  ---\n"
                 "  UTC Date = 03.12.2026\n  UTC Time = 14:05:09\n  NTP Internet Time Sync = Success\n  Time source = From Internet") &&
              !has(d, "Cloud"),
          "the diagnosis:\n" + d);
    check(asked(m, R"({"get":"network_diagnosis"})"), "it asks the diagnosis");
    snapshot(out + "/connectivity-diagnosis.ppm");
    knob(ui);
    check(has(m.text(), "CONNECTIVITY DIAGNOSIS\n> WiFi Mode"), "WiFi Mode in station mode has no help");
    check(go(ui, "Gateway IP"), "the cursor onto Gateway IP");
    knob(ui);
    check(has(m.text(), "CONNECTIVITY DIAGNOSIS\n> Gateway IP = 192.168.1.1\n") && has(m.text(), "In Wifi access point mode"),
          "Gateway IP's help, always:\n" + m.text());
    snapshot(out + "/connectivity-help.ppm");
    ui.control(Control::Top, Click::Pressed);
    m.asked.clear();
    m.refresh(clock_ms);
    m.asked.clear();
    m.refresh(clock_ms + 1999);
    check(!asked(m, R"({"get":"network_diagnosis"})"), "the diagnosis not asked again within 2 s");
    m.refresh(clock_ms + 2000);
    check(asked(m, R"({"get":"network_diagnosis"})"), "and asked again after (updateLiveDiagnosis every 2 s)");
    m.leave_menu();

    // QrCodeScreen: its code only with the cloud's connection enabled, never in ours; drawn when it is.
    m.open_qr_code(clock_ms, "Quick Connect", "Scan the QR code below to connect this grinder to our mobile app.", "https://example.org/x", "E64WS-1234");
    check(has(m.text(), "QUICK CONNECT") && has(m.text(), "Scan the QR code") && !has(m.text(), "[QR"),
          "QrCodeScreen without the cloud: no code:\n" + m.text());
    m.leave_menu();
    ui.menu_data().settings["Cloud.ConnectionEnabled"] = "true";
    m.open_qr_code(clock_ms, "Quick Connect", "Scan the QR code below to connect this grinder to our mobile app.", "https://example.org/x", "E64WS-1234");
    check(has(m.text(), "[QR https://example.org/x]") && has(m.text(), "E64WS-1234"), "with it, the code and its text:\n" + m.text());
    snapshot(out + "/connectivity-qr-top.ppm");
    m.leave_menu();
    // The code itself in view: the same screen with no headline and no instructions, the code its first row.
    m.open_qr_code(clock_ms, "", "", "https://example.org/x", "E64WS-1234");
    check(has(m.text(), "> [QR https://example.org/x]"), "with no title, the code first:\n" + m.text());
    snapshot(out + "/connectivity-qr.ppm");
    m.leave_menu();

    ui.menu_data().settings = saved_settings;
    ui.menu_data().state = saved_state;
    answer = saved_answer;
}

}  // namespace coffee::bench
