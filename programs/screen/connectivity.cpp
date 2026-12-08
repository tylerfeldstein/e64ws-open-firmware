// The Connectivity entry of the main menu, each screen ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]: ConnectivityMenu, WifiSettingsMenu,
// ConnectivityDiagnosisMenu with its help screen, WifiConnectionWizard and QrCodeScreen. The cloud's screens
// (CloudSettingsMenu, CloudAcknowledgeTermsScreen, M2mSettingsMenu, the cloud type) are not ported: ours has no cloud,
// and their rows are left out (ConnectivityMenu's "Enable Cloud" and "Machine To Machine" would show on the E64 WS's
// panel by their own conditions; they open the cloud's screens only).
//
// The network is the control program's (../control/network.hpp): the screens ask it, one JSON object a line, as
// everything else. The contract, each request with the stock's function it stands for (ConnectivityManager,
// ConnectivityDiagnosis, ClockManager, FwuManager in libNgxUi.so, Ghidra addresses) [firmware]:
//
//   {"get":"network"}   ConnectivityManager's properties, as the screens bind them:
//     {"ok":true,
//      "enabled": bool            wifiEnabled: Wifi.Enabled, false when unset (ConfigManager::wifiEnabled @0x2ded60)
//      "mode": text               wifiMode as ConfigManager::wifiModeString (@0x2deef4) names Wifi.Mode: 0 "Off",
//                                 1 "Accesspoint" (unset), 2 "Station", 3 "AP/Station", else "unknown"
//      "state": 0..6              wifiState: 0 Off, 1 Disconnected, 2 Connecting, 3..6 Connected25/50/75/100 (by
//                                 the signal); wifiStateString (@0x2f344c) shows "Off", "Failed", "Connecting",
//                                 "Connected"
//      "connected": bool          wifiConnected: the interface up in its mode
//      "rssi": int                wifiRssi, dBm
//      "ap_ssid", "ap_ip", "ap_mac"      wifiApSsid, wifiApIp, wifiApMacAddress: the grinder's own access point
//      "sta_ssid", "sta_ip", "sta_mac"   wifiStaSsid, wifiStaIp, wifiStaMacAddress: the network it is a station of
//      "scan_running": bool, "scan": [{"ssid":S,"rssi":dBm},...]   wifiScanRunning, wifiScanList
//      "ip_eth0", "ip_eth_sta0", "ip_eth_ap0": text   NetworkConfiguration's addresses, "" for none
//      "wifi_certification": bool MachineConfig::wifiCertificationEnabled (false outside the factory: always false)
//      "quick_connect_url": text  quickConnectUrl (the vendor's app, through its cloud: "" in ours)}
//     A password is never in it.
//   {"get":"network_diagnosis"}   ConnectivityDiagnosis::updateLiveDiagnosis, asked every 2 s while the diagnosis is
//     open, and the clock's state: {"ok":true, "gateway_ip": text ("" none), "gateway_available": bool,
//     "internet_available": bool (googleServerAvailable), "clock": {"known": bool (isDateTimeKnown), "utc": "YYYY-MM-DDTHH:MM:SS" (dateTimeNowUtc),
//     "ntp": "Unknown"|"Off"|"Success"|"Ongoing"|"Failed" (ntpState), "from_user": bool (isDateTimeFromUser)}}
//   {"do":"wifi_enabled","on":B}   ConnectivityManager::setWifiEnabled (@0x2f443c): Wifi.Enabled, and the radio on
//     or off as it says
//   {"do":"wifi_scan","on":B}      startWifiScan (@0x2f5954) / stopWifiScan (@0x2f5920)
//   {"do":"wifi_connect","ssid":S,"password":P}   setWifiStaConfig (@0x2f44d0): Wifi.Mode 2 (Station), Wifi.StaSsid,
//     Wifi.StaPassword, and the Wi-Fi enabled when it was not. (The stock writes the password into its log; ours must
//     not.) The answer is ok once taken; the result shows in "state".
//   {"do":"wifi_reset"}            resetWifi (@0x2f3ca4): Wifi.Enabled false, Wifi.Mode 1 (Accesspoint), DHCP on,
//     the station's SSID and password emptied
//   {"do":"update"}                FwuManager::doManualUpdate, the update the state's update.available names
//     (updates.cpp's)
// The WiFi Certification's rows (Disable Auto ESP Flash, Enable and Disable ESP Bootmode) are the factory's, shown
// with wifiCertificationEnabled only, and ours never flashes the radio module: not ported.
//
// Every row shows as the stock shows it to the Owner: ours has no other role [my decision, 2026-12-03].
#include "menu.hpp"

#include <cstdio>
#include <cstdlib>

#include "editors.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

// The E64 WS's variant (SystemVariantManager) [firmware]: of the HSG family; not a development build.
constexpr bool is_hsg_family = true, is_ng2_family = false;

std::string str(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}
bool flag(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}
long number(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<long>() : 0;
}

// ConnectivityManager::wifiStateString (@0x2f344c): its tr() of the state, read from the strings it loads.
std::string state_string(long state) {
    switch (state) {
        case 0: return "Off";
        case 1: return "Failed";
        case 2: return "Connecting";
        case 3: case 4: case 5: case 6: return "Connected";
        default: return "";
    }
}

// SettingControl's rightTextColor: the right text's label is the last of what dims when the row has no right icon
// (list.cpp).
void right_color(SettingControl& c, uint32_t colour) {
    if (c.right_text.empty() || c.right_image || c.dimmed.empty()) return;
    lv_obj_set_style_text_color(c.dimmed.back(), lv_color_hex(colour), 0);
}

// A SettingsScreen whose rows read the control program's network state, asked when it opens and once a second
// after (the stock binds them to ConnectivityManager's properties); with DIAGNOSIS also ConnectivityDiagnosis's,
// every 2 s as its Timer asks updateLiveDiagnosis.
struct NetworkScreen : SettingsScreen {
    NetworkScreen(Menus& m, Items items, bool diagnosis = false) : SettingsScreen(m, std::move(items)), diagnosis(diagnosis) {}
    void poll(long now) {
        if (const auto a = m.ask({{"get", "network"}}); a.value("ok", false)) net = a;
        if (diagnosis && now >= next_diagnosis_ms) {
            next_diagnosis_ms = now + 2000;
            if (const auto a = m.ask({{"get", "network_diagnosis"}}); a.value("ok", false)) diag = a;
        }
        next_ms = now + 1000;
    }
    void build() override {
        poll(0);
        SettingsScreen::build();
    }
    void refresh(long now) override {
        if (now >= next_ms || (diagnosis && now >= next_diagnosis_ms)) poll(now);
        SettingsScreen::refresh(now);
    }
    bool diagnosis;
    nlohmann::json net = nlohmann::json::object(), diag = nlohmann::json::object();
    long next_ms = 0, next_diagnosis_ms = 0;
};

NetworkScreen& net_screen(SettingsScreen& p) { return static_cast<NetworkScreen&>(p); }

void separator(SettingsScreen& p) { p.list.add(std::make_unique<SettingsSeparator>(p.list.column())); }

// ConnectivityDiagnosisMenu.qml's idConnectivityHelpScreen: a SettingsScreen of its headline, the row's title with
// its value in its colour, and the help as a SettingScrollText.
void open_help(Menus& m, long now, std::string key, std::string value, uint32_t colour, std::string help) {
    struct Help : SettingsScreen {
        using SettingsScreen::SettingsScreen;
    };
    m.push(std::make_unique<Help>(m,
                                  [key, value, colour, help](SettingsScreen& p) {
                                      p.add<SettingsHeadline>("Connectivity Diagnosis");
                                      if (!key.empty()) right_color(p.add<SettingControl>(key, value), colour);
                                      add_scroll_text(p.list, p.s, help);
                                  }),
           now);
}

// ConnectivityDiagnosisMenu.qml.
void diagnosis_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& n = net_screen(p).net;
    const auto& d = net_screen(p).diag;
    const std::string mode = str(n, "mode");
    const bool ap = mode == "Accesspoint", sta = mode == "Station", none = !ap && !sta;
    const long state = number(n, "state");
    const std::string wifi_disabled = "WiFi is disabled. You can enable it in Connectivity / WiFi settings.";
    const std::string check_router = "If problem persists please check your WiFi router settings.";
    p.add<SettingsHeadline>("Connectivity Diagnosis");
    // A row whose click opens the help screen, when it has a help.
    auto row = [&](const std::string& title, const std::string& value, uint32_t colour, std::string help, const char* left = nullptr) {
        auto& c = p.add<SettingControl>(title, value, nullptr, left);
        right_color(c, colour);
        if (!help.empty())
            c.clicked = [&m, title, value, colour, help](long now) { open_help(m, now, title, value, colour, help); };
        return &c;
    };
    row("WiFi Mode", mode, none ? style::errorColor : sta ? style::successColor : style::hint1Color,
        none ? wifi_disabled : sta ? "" : "Please note that internet access would require WiFi station mode.");
    {
        const uint32_t colour = state <= 1 ? style::errorColor : state == 2 ? style::hint1Color : style::successColor;
        std::string help;
        if (state == 0) help = wifi_disabled;
        else if (state == 1) help = check_router;
        else if (state == 2)
            help = "Please wait some seconds until WiFi is connected.\nNext try connecting again entering the correct password\n" +
                   check_router;
        row("WiFi Status", state_string(state), colour, help);
    }
    {
        const std::string ip = sta ? str(n, "sta_ip") : str(n, "ap_ip");
        row("WiFi IP", ip.empty() ? "no IP" : ip, ip.empty() ? style::errorColor : sta ? style::successColor : style::hint1Color,
            ip.empty() ? "Please check WiFi Status and wait some seconds.\n" + check_router : "");
    }
    row("Field Strength (RSSI)", std::to_string(number(n, "rssi")) + "dBm",
        state >= 5 && state <= 6 ? style::successColor : state >= 2 && state <= 4 ? style::hint1Color : style::errorColor,
        "This value indicates the power of the received WiFi signal.\nAlways negative. The more close to zero the better\n"
        "Try selecting a stronger access point or relocating your grinder");
    if (const std::string lan = str(n, "ip_eth0"); !lan.empty()) row("LAN IP", lan, style::successColor, "");
    separator(p);
    {
        const std::string gw = str(d, "gateway_ip");
        // if(!gatewayIp||true): the help always.
        row("Gateway IP", gw.empty() ? "no IP" : gw, gw.empty() ? style::errorColor : style::successColor,
            "In Wifi access point mode, this entry is not used.\nUsually in WiFi station mode and DHCP, this matches your "
            "WiFi router's IP to get access to the internet.\nTry to disconnect and reconnect to your WiFi to fix it.\n" +
                check_router);
    }
    auto ok_row = [&](const char* title, bool good, const char* help) {
        row(title, good ? "Ok" : "Failed", good ? style::successColor : style::errorColor, good ? "" : help);
    };
    ok_row("Gateway Status", flag(d, "gateway_available"), "The gateway is not found. Check Gateway IP and your WiFi router.");
    separator(p);
    ok_row("Internet Status", flag(d, "internet_available"),
           "Please check the internet connnection of your WiFi router (router's internet cable, provider break-down).");
    separator(p);
    {
        const auto clock = d.contains("clock") && d["clock"].is_object() ? d["clock"] : nlohmann::json::object();
        const bool known = flag(clock, "known") || is_ng2_family;
        const std::string utc = str(clock, "utc");  // YYYY-MM-DDTHH:MM:SS
        std::string date = "Unknown", time = "Unknown";
        if (known && utc.size() >= 19) {
            date = utc.substr(8, 2) + "." + utc.substr(5, 2) + "." + utc.substr(0, 4);  // "dd.MM.yyyy"
            // Helpers.formatDateTimeAsTime with System.UseAmPm: "hh:mm:ss", or "h:mm:ss AP".
            const int h = std::atoi(utc.substr(11, 2).c_str());
            if (setting(m.data().settings, "System.UseAmPm") == "true") {
                char t[24];
                std::snprintf(t, sizeof t, "%d%s %s", h % 12 == 0 ? 12 : h % 12, utc.substr(13, 6).c_str(), h < 12 ? "AM" : "PM");
                time = t;
            } else {
                time = utc.substr(11, 8);
            }
        }
        right_color(p.add<SettingControl>("UTC Date", date, nullptr, icons::menuCalendar), known ? style::activeColor : style::errorColor);
        right_color(p.add<SettingControl>("UTC Time", time, nullptr, icons::menuTime),
                    flag(clock, "known") ? style::activeColor : style::errorColor);
        const std::string ntp = str(clock, "ntp");
        const bool off = ntp == "Off", success = ntp == "Success", ongoing = ntp == "Ongoing", failed = ntp == "Failed";
        right_color(p.add<SettingControl>("NTP Internet Time Sync", off || success || ongoing || failed ? ntp : "Unknown"),
                    success ? style::successColor : off || ongoing ? style::hint1Color : style::errorColor);
        p.add<SettingControl>("Time source", success ? "From Internet" : flag(clock, "from_user") ? "User Input" : "Unknown");
    }
    // The stock's last three rows, Cloud Access, Cloud Server and Cloud Communication, are left out: ours has no cloud.
}

// WifiSettingsMenu.qml.
void wifi_settings_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& n = net_screen(p).net;
    const bool enabled = flag(n, "enabled"), connected = flag(n, "connected");
    const std::string mode = str(n, "mode");
    const bool ap = mode == "Accesspoint", sta = mode == "Station";
    // "Mahlkönig Sync App" and its Quick Connect: Access.ViewQuickConnect, a key the stock's Privilege enum does not
    // have (access.hpp), so provides() never grants it: never shown.
    const bool enable_shown = m.may(access::ChangeEnableWifi);
    if (enable_shown || enabled) p.add<SettingsHeadline>("WiFi Settings");
    if (enable_shown)
        p.add<SettingToggle>("Enable WiFi", enabled).clicked = [&m, enabled](long now) {
            const auto a = m.ask({{"do", "wifi_enabled"}, {"on", !enabled}});
            if (!a.value("ok", false)) return m.fail(a.value("error", "refused"), now);
            m.refresh(now);
        };
    if (!enabled) return;
    sub_settings(p, "Select & Connect To WiFi", [&m](long now) { m.open_wifi_connection_wizard(now); });
    separator(p);
    p.add<SettingControl>("Status", state_string(number(n, "state")));
    p.add<SettingControl>("Mode", mode);
    auto group = [&](const char* title, const std::string& value) {
        auto g = std::make_unique<SettingsGroup>(p.list.column());
        g->add(std::make_unique<SettingControl>(g->obj, p.s, title));
        g->add(std::make_unique<SettingControl>(g->obj, p.s, "", value));
        p.list.add(std::move(g));
    };
    // Ours: the access point's own password, made once per grinder, shown while the access point is in the mode, so
    // that a phone can join it; the panel is trusted, and the web app never has it.
    if (ap || mode == "AP/Station") {
        const auto a = m.ask({{"get", "ap_password"}});
        if (const std::string pw = a.value("ok", false) ? str(a, "password") : ""; !pw.empty()) group("Grinder Password", pw);
    }
    if (ap && connected) {
        separator(p);
        group("Grinder SSID", str(n, "ap_ssid"));
        p.add<SettingControl>("IP address", str(n, "ap_ip"));
        p.add<SettingControl>("MAC Addr.", str(n, "ap_mac"));
    }
    if (sta && connected) {
        separator(p);
        group("Connected Network", str(n, "sta_ssid"));
        p.add<SettingControl>("IP Address", str(n, "sta_ip"));
        p.add<SettingControl>("MAC Addr.", str(n, "sta_mac"));
    }
    separator(p);
    sub_settings(p, "Reset WiFi", [&m](long now) {
        m.push(std::make_unique<ChoicePopUp>(m, "Execute Reset", std::vector<std::string>{"Cancel", "Confirm"}, -1,
                                             [&m](int i, long at) {
                                                 m.leave_screen(at);
                                                 if (i != 1) return;
                                                 if (const auto a = m.ask({{"do", "wifi_reset"}}); !a.value("ok", false))
                                                     m.fail(a.value("error", "refused"), at);
                                             },
                                             true),
               now);
    });
}

// ConnectivityMenu.qml.
void connectivity_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& n = net_screen(p).net;
    p.add<SettingsHeadline>("Connectivity");
    if (m.may(access::ChangeEnableWifi))
        sub_settings(p, "WiFi & Cloud Setup", [&m](long now) { m.open_connectivity_wizard(now); });
    // "Enable Cloud" and "Cloud Type": the cloud's (Cloud Type also only on a development build). Not ported.
    // "Changes Permitted for All": a lock on the other roles' changes, and ours has no roles but the Owner [my decision,
    // 2026-12-03]. Not ported.
    if (m.may(access::EnterWifiSettingsMenu))
        sub_settings(p, "WiFi Settings", [&m](long now) { m.push(std::make_unique<NetworkScreen>(m, wifi_settings_menu), now); });
    // "Cloud Settings": the NG2 family's only. "Machine To Machine" (M2mSettingsMenu): the cloud's and the coffee
    // machine's pairing, set aside; not ported.
    const auto& st = m.data().state;
    const std::string available = st.contains("update") && st["update"].is_object() ? str(st["update"], "available") : "";
    if (!available.empty() && m.may(access::ExecuteManualUpdate))
        sub_settings(p, "Manual Firmware Update to " + available, [&m](long now) {
            if (const auto a = m.ask({{"do", "update"}}); !a.value("ok", false)) m.fail(a.value("error", "refused"), now);
        });
    if (m.may(access::EnterConnectivityDiagnosisMenu))
        sub_settings(p, "Connectivity Diagnosis",
                     [&m](long now) { m.push(std::make_unique<NetworkScreen>(m, diagnosis_menu, true), now); });
    const std::string eth = str(n, "ip_eth0"), sta = str(n, "ip_eth_sta0"), ap = str(n, "ip_eth_ap0");
    separator(p);
    if (eth.empty() && sta.empty() && ap.empty()) p.add<SettingControl>("IP", "None");
    if (!eth.empty()) p.add<SettingControl>("LAN IP", eth);
    if (!sta.empty()) p.add<SettingControl>("Station IP", sta);
    if (!ap.empty()) p.add<SettingControl>("Access Point IP", ap);
}

// WifiConnectionWizard.qml: its Wizard's sequence, the network's choice, then, for a hidden network, its SSID, then
// the password. Each screen stands on the one before, so that a screen's top button goes back to the one before it,
// as goToPreviousScreen does; the last confirmed, the whole wizard leaves (finishWizard).
struct WifiWizard {
    Menus& m;
    std::function<void(bool, long)> done;
    int base = 0;              // the depth under the wizard
    bool hidden = false;       // impl.selectHiddenSsid
    std::string ssid, password;
    bool changed = false;      // wifiConfigChanged was emitted
    // finishWizard: every screen of the wizard leaves (the last owner of this wizard among them: what is needed after
    // is copied first).
    void finish(long now) {
        Menus& menus = m;
        const auto d = done;
        const bool c = changed;
        const int b = base;
        while (menus.depth() > b) menus.leave_screen(now);
        if (d) d(c, now);
    }
    // Takes away what stands above DEPTH: the editor that called, should it not have left by itself.
    void back_to(int depth, long now) {
        while (m.depth() > depth) m.leave_screen(now);
    }
    static void open_hidden(const std::shared_ptr<WifiWizard>& w, long now);
    static void open_password(const std::shared_ptr<WifiWizard>& w, long now);
};

// The wizard's first screen: the networks the scan found.
struct WifiSelectScreen : NetworkScreen {
    WifiSelectScreen(Menus& m, std::shared_ptr<WifiWizard> w)
        : NetworkScreen(m, [](SettingsScreen& p) { select_rows(p); }), w(std::move(w)) {}
    static void select_rows(SettingsScreen& p);
    void build() override {
        scan(true);  // Component.onCompleted
        NetworkScreen::build();
    }
    void scan(bool on) { m.ask({{"do", "wifi_scan"}, {"on", on}}); }
    // onAboutToLeaveScreen: the scan stopped when the wizard goes on or back; when it shows again it is made again,
    // and scans again.
    void refresh(long now) override {
        if (left) {
            left = false;
            scan(true);
        }
        NetworkScreen::refresh(now);
    }
    void top(long now) override {
        scan(false);
        m.leave_screen(now);  // goToPreviousScreen from the first: the wizard leaves
    }
    void next(long now) {
        scan(false);
        left = true;
        if (w->hidden) WifiWizard::open_hidden(w, now);
        else WifiWizard::open_password(w, now);
    }
    std::shared_ptr<WifiWizard> w;
    bool left = false;
};

void WifiSelectScreen::select_rows(SettingsScreen& p) {
    auto& self = static_cast<WifiSelectScreen&>(p);
    const auto& n = self.net;
    const bool running = flag(n, "scan_running");
    const auto scan = n.contains("scan") && n["scan"].is_array() ? n["scan"] : nlohmann::json::array();
    p.add<SettingsHeadline>("Local WiFi");
    if (!running) sub_settings(p, "Scan for WiFi", [&self](long) { self.scan(true); });
    else sub_settings(p, "Stop scanning", [&self](long) { self.scan(false); });
    separator(p);
    if (running) p.add<SettingControl>("Scan Running ...");
    if (!running && scan.empty()) p.add<SettingControl>("Scan result empty!");
    if (!running && !scan.empty()) p.add<SettingControl>("SSID", "Strength");
    // The Repeater's delegates, whatever its own visible says.
    for (const auto& r : scan) {
        const std::string ssid = str(r, "ssid");
        p.add<SettingControl>(ssid, std::to_string(number(r, "rssi")) + " " + "dBm").clicked = [&self, ssid](long now) {
            self.w->ssid = ssid;
            self.w->hidden = false;
            self.next(now);
        };
    }
    separator(p);
    p.add<SettingControl>("Connect to Hidden Networks").clicked = [&self](long now) {
        self.w->hidden = true;
        self.next(now);
    };
}

void WifiWizard::open_hidden(const std::shared_ptr<WifiWizard>& self, long now) {
    Menus& m = self->m;
    const int depth = m.depth();
    EditString e;
    e.title = "Enter Hidden Network SSID";
    e.with_headline = true;
    e.text = self->ssid;
    e.size_max = 32;
    e.edited = [self, depth](const std::string& t, long at) {
        self->ssid = t;
        self->back_to(depth, at);  // the editor, should it still be there
        if (t.empty()) return;     // leaveScreen: back to the networks
        open_password(self, at);
    };
    m.push(edit_string(m, std::move(e)), now);
}

void WifiWizard::open_password(const std::shared_ptr<WifiWizard>& self, long now) {
    Menus& m = self->m;
    const int depth = m.depth();
    EditString e;
    e.title = "Enter WiFi Password";
    e.with_headline = true;
    e.password_mode = true;
    e.text = self->password;
    e.edited = [self, depth](const std::string& t, long at) {
        self->password = t;
        self->back_to(depth, at);
        const auto a = self->m.ask({{"do", "wifi_connect"}, {"ssid", self->ssid}, {"password", t}});
        if (!a.value("ok", false)) return self->m.fail(a.value("error", "refused"), at);
        self->changed = true;
        self->finish(at);
    };
    // Its top button: goToPreviousScreen, back through the Conditional: the hidden network's SSID when it was asked.
    e.left = [self](long at) {
        if (self->hidden) open_hidden(self, at);
    };
    m.push(edit_string(m, std::move(e)), now);
}

// QrCodeScreen.qml's WrappableSettingControl: a SettingBase of a wrapping text, its first baseline at 34, its height
// the text's + 19, its offset 24, at half opacity unless selected.
struct WrappableText : ListItem {
    WrappableText(lv_obj_t* parent, const Style& s, std::string t, bool centred) : body(std::move(t)) {
        obj = box(parent);
        label = coffee::text(obj, s.settingsEntryFont, body);
        lv_obj_set_width(label, 320);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
        if (centred) lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        place_by_baseline(label, s.settingsEntryFont, 0, 34);
        lv_obj_update_layout(label);
        h = lv_obj_get_height(label) + 19;
        lv_obj_set_size(obj, 320, h);
        set_selected(false);
    }
    int offset() const override { return 24; }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(obj, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override { return body; }
    std::string body;
    lv_obj_t* label = nullptr;
};

// QrCodeScreen.qml's SettingBase with its QRCodeItem: the screen's height, white behind black.
struct QrCode : ListItem {
    QrCode(lv_obj_t* parent, const Style&, std::string content) : content(std::move(content)) {
        obj = box(parent);
        h = 320;
        lv_obj_set_size(obj, 320, h);
        lv_obj_t* q = lv_qrcode_create(obj);
        lv_qrcode_set_size(q, 320);
        lv_qrcode_set_dark_color(q, lv_color_hex(0x000000));
        lv_qrcode_set_light_color(q, lv_color_hex(0xFFFFFF));
        lv_qrcode_update(q, this->content.data(), static_cast<uint32_t>(this->content.size()));
    }
    std::string text() const override { return "[QR " + content + "]"; }
    std::string content;
};

}  // namespace

void Menus::open_connectivity(long now_ms) { push(std::make_unique<NetworkScreen>(*this, connectivity_menu), now_ms); }

void Menus::open_wifi_connection_wizard(long now_ms, std::function<void(bool, long)> done) {
    auto w = std::make_shared<WifiWizard>(WifiWizard{*this, std::move(done), depth(), false, "", "", false});
    push(std::make_unique<WifiSelectScreen>(*this, w), now_ms);
}

void Menus::open_qr_code(long now_ms, std::string title, std::string instructions, std::string content, std::string text) {
    auto rows = [title, instructions, content, text](SettingsScreen& p) {
        const auto& n = net_screen(p).net;
        if (!title.empty()) p.add<SettingsHeadline>(title);
        if (!instructions.empty()) p.add<WrappableText>(instructions, false);
        // Shown with a content, the Wi-Fi on and the cloud connection enabled: never in ours, which has no cloud.
        const bool shown = !content.empty() && flag(n, "enabled") && setting(p.m.data().settings, "Cloud.ConnectionEnabled") == "true";
        if (!shown) return;
        p.add<QrCode>(content);
        p.add<WrappableText>(text.empty() ? content : text, true);
    };
    push(std::make_unique<NetworkScreen>(*this, rows), now_ms);
}

}  // namespace coffee
