// Notifications: ActiveAlertsMenu.qml with SettingAlertControl.qml, AlertDetailsScreen.qml, the ChoicePopUp of its
// Acknowledge All, AlertsHistoryMenu.qml and AlertsHistorySubMenu.qml
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]. Each alert's title, subtitle and urgency
// are the stock's C++ table's (../control/alert-types.hpp); the alerts, their times and their history are the
// control program's, which keeps them as the stock's AlertManager and AlertHistory do (../control/alerts.hpp).
#include <ctime>

#include "../control/alert-types.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

struct Alert {
    std::string type, title, sub_title, uuid, time;
    Urgency urgency = Urgency::Normal;
    bool acknowledged = false;
};

// An alert as the control program gives it, {"type", "uuid", "time", "acknowledged"}: its title, subtitle and urgency
// by its type, as Alert::title, subTitle and urgency look them up in the stock's table; a type with no record has its
// name as its title, no subtitle, and Normal.
Alert alert(const nlohmann::json& j) {
    Alert a;
    if (!j.is_object()) return a;
    a.type = j.value("type", "");
    const AlertType* t = alert_type(a.type);
    const AlertType d = t ? *t : unlisted_alert(0, a.type.c_str());
    a.title = d.title;
    a.sub_title = d.sub_title;
    a.urgency = d.urgency;
    a.uuid = j.value("uuid", "");
    a.time = j.value("time", "");
    a.acknowledged = j.value("acknowledged", false);
    return a;
}

// AlertManager::alerts: the active alerts, the newest first.
std::vector<Alert> active_alerts(const MenuData& data) {
    std::vector<Alert> out;
    const auto it = data.state.find("alerts");
    if (it != data.state.end() && it->is_array())
        for (const auto& a : *it)
            if (a.is_object()) out.push_back(alert(a));
    return out;
}

// AlertManager::canAcknowledge @0x25fad0 [firmware]: the Owner may (the screen is always the Owner's), and the alert,
// by its uuid, is active and not yet acknowledged.
bool can_acknowledge(const MenuData& data, const std::string& uuid) {
    for (const auto& a : active_alerts(data))
        if (a.uuid == uuid) return !a.acknowledged;
    return false;
}

}  // namespace

// alert.timeStamp.toLocaleString(locale, Locale.ShortFormat) in en_US, the grinder's language [live] 2026-12-03: Qt
// 5.15's "M/d/yy h:mm AP" [firmware], in local time, as QML gives a QDateTime to JavaScript; empty when the time is
// not known (the stock logs "" while its clock is not set). The control program's time is UTC, "2026-11-26T00:29:11Z".
// Our system sets no time zone yet, so local time is UTC [open].
std::string short_format(const std::string& iso) {
    std::tm t{};
    if (iso.size() != 20 || std::sscanf(iso.c_str(), "%4d-%2d-%2dT%2d:%2d:%2dZ", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour,
                                        &t.tm_min, &t.tm_sec) != 6)
        return "";
    t.tm_year -= 1900;
    t.tm_mon -= 1;
    const std::time_t s = timegm(&t);
    std::tm l{};
    if (!localtime_r(&s, &l)) return "";
    const int h = l.tm_hour % 12 == 0 ? 12 : l.tm_hour % 12;
    char out[40];
    std::snprintf(out, sizeof out, "%d/%d/%02d %d:%02d %s", l.tm_mon + 1, l.tm_mday, l.tm_year % 100, h, l.tm_min,
                  l.tm_hour < 12 ? "AM" : "PM");
    return out;
}

namespace {

// Text.ElideRight on one line: the end dropped for "…" until it fits WIDTH. A line break counts as a space [open].
std::string elide_right(const Font& font, std::string t, int width) {
    for (auto& c : t)
        if (c == '\n') c = ' ';
    if (advance_width(font, t) <= width) return t;
    const std::string dots = "…";
    for (std::size_t n = t.size() - 1; n > 0; --n) {
        if ((static_cast<unsigned char>(t[n]) & 0xC0) == 0x80) continue;  // not inside a UTF-8 character
        const std::string s = t.substr(0, n) + dots;
        if (advance_width(font, s) <= width) return s;
    }
    return dots;
}

const char* urgency_name(Urgency u) {
    switch (u) {
        case Urgency::NoUrgency: return "none";
        case Urgency::Low: return "info";
        case Urgency::Normal: return "warning";
        default: return "error";
    }
}

// What SettingAlertControl shows of an alert: ActiveAlertsMenu its title row alone; the history the timestamp, the
// title row with the group's counter, and the subtitle trimmed to one line.
struct Shown {
    bool time = false, sub_title = false, trimmed = false;
    int count = -1;  // groupCountShown: none when negative
    bool exceeds = false;
};

// SettingAlertControl.qml, 320 wide. The timestamp, when shown: in settingsEntrySmallFont, right-aligned, at the top
// (its anchors.fill leaves the baseline's anchor without effect), one line high even when empty. Under it the title
// row: the urgency's icon, 32 × 32 at its left (Low: menuInfo; Normal: menuWarning in warningColor; High, Highest: in
// errorColor; none for NoUrgency); the title 8 right of it (or at 0), its baseline 26 below the row's top, wrapping, to
// the counter or the right edge; the counter, when shown, at the right, 32 high and at least 32 wide (its text + 12),
// a 2 px white border with radius 16, "N" or "N+" centred in settingsEntryFont. The row's height the larger of the
// icon's and the title's. Under it the subtitle, when shown and not empty: its baseline 26 below the row, 320 wide,
// always at half opacity, elided to one line when trimmed. The rest at half opacity unless selected; offset 24.
// PAD is the history's SettingBase around it, 20 higher, its offset its height / 2.
struct SettingAlertControl : ListItem {
    SettingAlertControl(lv_obj_t* parent, const Style& s, Alert a, Shown shown = {}, int pad = 0)
        : a(std::move(a)), shown(shown), pad(pad) {
        obj = box(parent);
        const Font& f = s.settingsEntryFont;
        int y = 0;
        if (shown.time) {
            const Font& small = s.settingsEntrySmallFont;
            time_text = short_format(this->a.time);
            if (!time_text.empty()) {
                lv_obj_t* t = coffee::text(obj, small, time_text);
                lv_obj_set_width(t, 320);
                lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_RIGHT, 0);
                lv_obj_set_pos(t, 0, 0);
                dimmed.push_back(t);
            }
            y = small.face->line_height;
        }
        const char* source = nullptr;
        uint32_t tint = style::activeColor;
        switch (this->a.urgency) {
            case Urgency::NoUrgency: break;
            case Urgency::Low: source = icons::menuInfo; break;
            case Urgency::Normal: source = icons::menuWarning, tint = style::warningColor; break;
            case Urgency::High:
            case Urgency::Highest: source = icons::menuWarning, tint = style::errorColor; break;
        }
        if (source) dimmed.push_back(image(obj, s, source, 0, y, style::full, tint));
        int right = 320;
        if (shown.count >= 0) {
            counter = std::to_string(shown.count) + (shown.exceeds ? "+" : "");
            const int w = std::max(32, advance_width(f, counter) + 12);
            lv_obj_t* ring = box(obj);
            lv_obj_set_pos(ring, 320 - w, y);
            lv_obj_set_size(ring, w, 32);
            lv_obj_set_style_border_color(ring, lv_color_hex(style::activeColor), 0);
            lv_obj_set_style_border_width(ring, 2, 0);
            lv_obj_set_style_border_opa(ring, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(ring, 16, 0);
            lv_obj_t* n = coffee::text(ring, f, counter);
            lv_obj_center(n);
            dimmed.push_back(ring);
            right = 320 - w - 8;
        }
        const int x = source ? 32 + 8 : 0;
        lv_obj_t* title = coffee::text(obj, f, this->a.title);
        lv_obj_set_width(title, right - x);
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_WRAP);
        place_by_baseline(title, f, x, y + 26);
        dimmed.push_back(title);
        const int row = std::max(source ? 32 : 0, line_count(f, this->a.title, right - x) * f.face->line_height);
        int sub_h = 0;
        if (shown.sub_title && !this->a.sub_title.empty()) {
            sub_text = shown.trimmed ? elide_right(f, this->a.sub_title, 320) : this->a.sub_title;
            lv_obj_t* sub = coffee::text(obj, f, sub_text);
            lv_obj_set_width(sub, 320);
            lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_style_opa(sub, style::inactiveOpacity, 0);
            place_by_baseline(sub, f, 0, y + row + 26);
            sub_h = line_count(f, sub_text, 320) * f.face->line_height;
        }
        h = y + row + sub_h + pad;
        lv_obj_set_size(obj, 320, h);
        set_selected(false);
    }
    int offset() const override { return pad > 0 ? height() / 2 : 24; }
    void set_selected(bool sel) override {
        selected = sel;
        for (auto* o : dimmed) lv_obj_set_style_opa(o, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override {
        std::string t = std::string("[") + urgency_name(a.urgency) + "] " + a.title;
        if (!counter.empty()) t += " (" + counter + ")";
        if (shown.time) t += " | " + time_text;
        if (!sub_text.empty()) t += " | " + sub_text;
        return t;
    }
    Alert a;
    Shown shown;
    int pad;
    std::string time_text, counter, sub_text;
    std::vector<lv_obj_t*> dimmed;
};

// AlertDetailsScreen.qml's first row, passive: the urgency's icon at (0, 0), 80 × 80 (Low and NoUrgency: menuInfo,
// stretched; Normal: warning in warningColor; High, Highest: in errorColor), the title 8 right of it to the right
// edge, wrapping, in white, warningColor or errorColor by the urgency; on more than two lines its baseline at 26, else
// centred on the icon. Its height the larger of the icon's and the title's.
struct AlertTitle : ListItem {
    AlertTitle(lv_obj_t* parent, const Style& s, const Alert& a) : title(a.title) {
        passive = true;
        obj = box(parent);
        const Font& f = s.settingsEntryFont;
        const bool info = a.urgency == Urgency::NoUrgency || a.urgency == Urgency::Low;
        const uint32_t tint = a.urgency == Urgency::Normal ? style::warningColor : style::errorColor;
        lv_obj_t* icon = image(obj, s, info ? icons::menuInfo : icons::warning, 0, 0, style::full, info ? style::activeColor : tint);
        lv_obj_set_size(icon, 80, 80);
        lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_STRETCH);
        const uint32_t colour = a.urgency == Urgency::Low || a.urgency == Urgency::NoUrgency ? style::activeColor : tint;
        lv_obj_t* t = coffee::text(obj, f, a.title, colour);
        lv_obj_set_width(t, 320 - 80 - 8);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        const int lines = line_count(f, a.title, 320 - 80 - 8);
        const int height = lines * f.face->line_height;
        if (lines > 2) place_by_baseline(t, f, 80 + 8, 26);
        else lv_obj_set_pos(t, 80 + 8, 40 - height / 2);
        h = std::max(80, height);
        lv_obj_set_size(obj, 320, h);
    }
    std::string text() const override { return title; }
    std::string title;
};

constexpr const char* internet_popup_accepted = "Cloud.InternetAlertPopupAccepted";  // ConfigManager @0x2e7b84, false

// FirmwareUpdateManager::availableVersion: the version the control program has staged, empty when none.
std::string available_update(const MenuData& d) {
    const auto it = d.state.find("update");
    if (it == d.state.end() || !it->is_object()) return "";
    const auto v = it->find("available");
    return v != it->end() && v->is_string() ? v->get<std::string>() : "";
}

// AlertDetailsScreen.qml, not as a popup: the buttons back and home; the ScrollIndicator when there is more than one
// stop; the MenuList at x 80, 320 wide; the knob's release clicks the selected row, wherever the press began. Its rows
// bind to canAcknowledge and to the setting; here the screen is made again when either changes.
//
// As PopupScreen.qml's pop-up (isPopup, menuObserverEnabled false): no timestamp; the top button's press dismisses the
// alert (dismissVariant) and stays, the bottom button's dismisses it and leaves; Acknowledge acknowledges and stays.
// What shows next is the control program's next pop-up, the Ui's to open.
struct AlertDetailsScreen : ListPage {
    AlertDetailsScreen(Menus& m, Alert a, bool popup = false) : ListPage(m), a(std::move(a)), popup(popup) {}
    std::string signature() const {
        return std::string(can_acknowledge(m.data(), a.uuid) ? "a" : "-") +
               (setting(m.data().settings, internet_popup_accepted) == "true" ? "t" : "-") +
               (setting(m.data().settings, "Connectivity.ChangesPermitted") == "false" ? "-" : "c") + available_update(m.data());
    }
    void build() override {
        make_root();
        shown = signature();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        list.build(root, 80, 320);
        list.add(std::make_unique<AlertTitle>(list.column(), s, a));
        // The subtitle (idSubTitle) with its idDummyLines: SettingScrollText with its helpers, written out.
        add_scroll_text(list, s, a.sub_title);
        // The timestamp: a passive SettingControl, alert.timeStamp in the short format; not in a pop-up.
        list.add(std::make_unique<SettingControl>(list.column(), s, short_format(a.time)));
        list.items().back()->passive = true;
        list.items().back()->visible = !popup;
        lv_obj_set_hidden(list.items().back()->obj, popup);
        // The helpful action: every record's is empty, so its row never shows.
        Menus& menus = m;
        // Acknowledge, when canAcknowledge: this alert alone (AlertManager::acknowledge @0x265908).
        if (shown[0] == 'a') {
            const std::string uuid = a.uuid;
            const bool in_popup = popup;
            list.add(std::make_unique<SettingControl>(list.column(), s, "Acknowledge"));
            list.items().back()->clicked = [&menus, uuid, in_popup](long now) {
                const auto answer = menus.ask({{"do", "acknowledge"}, {"uuid", uuid}});
                if (!in_popup) menus.leave_screen(now);  // screenConfirmed(); leaveScreen()
                if (!answer.value("ok", false)) menus.fail(answer.value("error", "refused"), now);
            };
        }
        // Do not show again, for InternetConnectionFailed alone: the setting internetAlertPopupAccepted, turned.
        if (a.type == "InternetConnectionFailed") {
            const bool on = shown[1] == 't';
            list.add(std::make_unique<SettingToggle>(list.column(), s, "Do not show again", on));
            list.items().back()->clicked = [&menus, on](long now) {
                if (menus.set_setting(internet_popup_accepted, !on, now)) menus.refresh(now);
            };
        }
        // Manual Firmware Update to the version available, for NewFirmwareUpdateAvailable with canAcknowledge, while
        // the update manager has one (the control program's staged package), and the token provides
        // ExecuteManualUpdate (50, in m_hsgOwnerPrivileges: the panel is always the Owner's, menu.hpp) or, the E64 WS
        // being of the HSG family, Connectivity.ChangesPermitted, true when unset (ConfigManager @0x2dee44)
        // [firmware]: doManualUpdate, the control program's "update".
        if (const std::string version = available_update(m.data());
            shown[0] == 'a' && a.type == "NewFirmwareUpdateAvailable" && !version.empty() &&
            (m.may(access::ExecuteManualUpdate) || setting(m.data().settings, "Connectivity.ChangesPermitted") != "false")) {
            list.add(std::make_unique<SettingControl>(list.column(), s, "Manual Firmware Update to " + version));
            list.items().back()->clicked = [&menus](long now) {
                const auto answer = menus.ask({{"do", "update"}});
                if (!answer.value("ok", false)) menus.fail(answer.value("error", "refused"), now);
            };
        }
        // The other rows for particular types open what is not ours yet, and none of their types is raised by ours
        // [open]: Configure Date and Time (DateTimeInvalid),
        // Diagnosis (InternetConnectionFailed, WifiConnectionFailed, ConnectivityDiagnosisProblem), Configure WiFi
        // (WifiConnectionFailed, ConnectivityDiagnosisProblem), Calibrate Disc Distance (DiscCalibrationMissing),
        // Calibrate Loadcell (LoadCellCalibrationReminder).
        positioned();
        lv_obj_set_hidden(scroll.column, list.count() <= 1);
    }
    void refresh(long) override {
        if (signature() == shown) return;
        const int index = list.current_index();
        lv_obj_delete(root);
        root = nullptr;
        list = MenuList();
        scroll = ScrollIndicator();
        buttons = ButtonConfiguration();
        build();
        list.select_absolute(std::clamp(index, 0, std::max(0, list.count() - 1)), false);
        scroll.set(list.current_index(), list.count(), old_index, false);
    }
    void released(bool, long now) override {
        if (auto* i = list.current_item(); i && i->clicked) std::function<void(long)>(i->clicked)(now);
    }
    void dismiss() { m.ask({{"do", "dismiss"}, {"uuid", a.uuid}}); }
    void top(long now) override {
        if (popup) return dismiss();
        m.leave_screen(now);
    }
    void bottom(long) override {
        if (popup) dismiss();
        m.leave_menu();
    }
    bool menu_observer() const override { return !popup; }
    Alert a;
    bool popup;
    std::string shown;
};

void open_details(Menus& m, Alert a, long now) { m.push(std::make_unique<AlertDetailsScreen>(m, std::move(a)), now); }

constexpr Shown history_shown{true, true, true};

// AlertsHistorySubMenu.qml: "Alert History Group", the group's alerts, the newest first, each in a SettingBase 20
// higher, opening its AlertDetailsScreen; "No active alerts" when there are none.
void history_group(SettingsScreen& p, const nlohmann::json& alerts) {
    Menus& m = p.m;
    p.add<SettingsHeadline>("Alert History Group");
    if (alerts.empty()) p.add<SettingControl>("No active alerts", "", nullptr, icons::menuInfo).passive = true;
    for (const auto& j : alerts) {
        const Alert a = alert(j);
        p.add<SettingAlertControl>(a, history_shown, 20).clicked = [&m, a](long now) { open_details(m, a, now); };
    }
}

// AlertsHistoryMenu.qml: "Alert History", a row a group (AlertHistory: the raises in alert_log by type, the newest
// group first), each the group's newest alert with its count, "99+" past 99, in a SettingBase 20 higher; a group of
// one opens its AlertDetailsScreen, of more AlertsHistorySubMenu; "No active alerts" when the log has none. The
// history is the control program's when the screen opens, as AlertHistory is made when it is.
void history(SettingsScreen& p, const nlohmann::json& groups) {
    Menus& m = p.m;
    p.add<SettingsHeadline>("Alert History");
    if (groups.empty()) p.add<SettingControl>("No active alerts", "", nullptr, icons::menuInfo).passive = true;
    for (const auto& g : groups) {
        const nlohmann::json alerts = g.value("alerts", nlohmann::json::array());
        if (alerts.empty()) continue;
        Shown shown = history_shown;
        shown.count = static_cast<int>(alerts.size());
        shown.exceeds = g.value("skipped", false);
        p.add<SettingAlertControl>(alert(alerts[0]), shown, 20).clicked = [&m, alerts](long now) {
            if (alerts.size() == 1) return open_details(m, alert(alerts[0]), now);
            m.push(std::make_unique<SettingsScreen>(m, [alerts](SettingsScreen& q) { history_group(q, alerts); }), now);
        };
    }
}

void notifications(SettingsScreen& p) {
    Menus& m = p.m;
    const auto active = active_alerts(m.data());
    p.add<SettingsHeadline>("Notifications");
    if (active.empty()) p.add<SettingControl>("No active alerts", "", nullptr, icons::menuInfo).passive = true;
    for (const auto& a : active) p.add<SettingAlertControl>(a).clicked = [&m, a](long now) { open_details(m, a, now); };
    p.list.add(std::make_unique<SettingsSeparator>(p.list.column()));
    // Acknowledge All: with alerts, and the Owner's token provides CanAcknowledgeAlert.
    if (!active.empty()) {
        p.add<SettingControl>("Acknowledge All", "", icons::menuSubMenuArrow).clicked = [&m](long now) {
            static const std::vector<std::string> options{"No", "Yes"};
            m.push(std::make_unique<ChoicePopUp>(m, "Acknowledge all alerts?", options, -1,
                                                 [&m](int i, long at) {
                                                     nlohmann::json answer = {{"ok", true}};
                                                     if (i == 1) answer = m.ask({{"do", "acknowledge"}});
                                                     m.leave_screen(at);  // screenConfirmed(); leaveScreen()
                                                     if (!answer.value("ok", false)) m.fail(answer.value("error", "refused"), at);
                                                 },
                                                 true),
                   now);
        };
    }
    // Historic Alerts: always.
    p.add<SettingControl>("Historic Alerts", "", icons::menuSubMenuArrow).clicked = [&m](long now) {
        const auto answer = m.ask({{"get", "alert_history"}});
        if (!answer.value("ok", false)) return m.fail(answer.value("error", "refused"), now);
        const nlohmann::json groups = answer.value("groups", nlohmann::json::array());
        m.push(std::make_unique<SettingsScreen>(m, [groups](SettingsScreen& q) { history(q, groups); }), now);
    };
}

}  // namespace

void Menus::open_alert_popup(const nlohmann::json& a, long now_ms) {
    push(std::make_unique<AlertDetailsScreen>(*this, alert(a), true), now_ms);
}

void Menus::open_notifications(long now_ms) { push(std::make_unique<SettingsScreen>(*this, notifications), now_ms); }

}  // namespace coffee
