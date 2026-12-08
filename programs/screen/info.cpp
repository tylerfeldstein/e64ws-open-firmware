// Info: InfoMenu.qml with BurrHealtBar.qml on SettingHealthBar.qml, and its release notes' screen on
// SettingScrollText.qml and SettingScrollTextHelper.qml, which list.hpp ports
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware], its rows as the E64 WS shows them: it is not
// of the NG2 family, so Statistics, Shot log and Service log are hidden and the Burr Health bar shown in their place
// (InfoMenu.qml). What it shows the control program gives, {"get":"info"} (control.cpp, Control::info).
#include "screens.hpp"

namespace coffee {

namespace {

// SettingHealthBar.qml: 80 high, offset 24; the title at x 0, its baseline at 34; the bar in a row at y 40 as high as
// the font, 16 high, radius 8, centred in it and filling the row's width (the bar's text, empty here, takes no room):
// highlightColor up to currentValue, then highlightColor at inactiveElement2Opacity, a hard stop between, as its
// gradient draws it with no critical threshold and no indicator. Title and bar at half opacity unless selected.
struct SettingHealthBar : ListItem {
    SettingHealthBar(lv_obj_t* parent, const Style& s, std::string title, double value) : title(std::move(title)), value(value) {
        obj = box(parent);
        h = 80;
        lv_obj_set_size(obj, 320, h);
        const Font& f = s.settingsEntryFont;
        label = coffee::text(obj, f, this->title);
        place_by_baseline(label, f, 0, 34);
        bar = box(obj);
        lv_obj_set_size(bar, 320, 16);
        lv_obj_set_pos(bar, 0, 40 + (f.face->line_height - 16) / 2);
        lv_obj_set_style_radius(bar, 8, 0);
        lv_obj_set_style_clip_corner(bar, true, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(style::healthBarGoodColor), 0);
        lv_obj_set_style_bg_opa(bar, style::inactiveElement2Opacity, 0);
        lv_obj_t* glow = box(bar);
        lv_obj_set_size(glow, static_cast<int>(std::lround(320 * value)), 16);
        lv_obj_set_style_bg_color(glow, lv_color_hex(style::healthBarGoodColor), 0);
        lv_obj_set_style_bg_opa(glow, LV_OPA_COVER, 0);
        set_selected(false);
    }
    int offset() const override { return 24; }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(label, sel ? style::full : style::inactiveOpacity, 0);
        lv_obj_set_style_opa(bar, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override {
        char v[16];
        std::snprintf(v, sizeof v, "%.4f", value);
        return title + " [bar " + v + "]";
    }
    std::string title;
    double value;
    lv_obj_t* label = nullptr;
    lv_obj_t* bar = nullptr;
};

// BurrHealtBar.qml's burrHealthBarValue: the discs' use over 250 hours, within 0.01 and 1.0.
double burr_health(double age_100ms) {
    const double age_max_100ms = 250.0 * 60 * 60 * 10;
    return std::min(std::max(0.01, age_100ms / age_max_100ms), 1.0);
}

std::string info_text(const MenuData& d, const char* key) {
    const auto it = d.info.find(key);
    return it != d.info.end() && it->is_string() ? it->get<std::string>() : "";
}

// InfoMenu.qml's releaseNotesScreen: a SettingsScreen of the headline, the Software Version, and the notes.
void release_notes(SettingsScreen& p) {
    const MenuData& d = p.m.data();
    p.add<SettingsHeadline>("Release Notes");
    p.add<SettingControl>("Software Version", info_text(d, "software_version"));
    add_scroll_text(p.list, p.s, info_text(d, "release_notes"));
}

// Ours: the web app's HTTPS certificate's SHA-256 fingerprint, for checking the certificate a browser is first shown
// against the grinder's own: its 32 pairs in four lines of eight, as a browser shows them, a stop a line.
void web_certificate(SettingsScreen& p) {
    const std::string f = info_text(p.m.data(), "certificate_sha256");
    p.add<SettingsHeadline>("Web Certificate");
    std::string lines = "SHA-256 fingerprint:";
    for (size_t i = 0; i < f.size(); i += 24) lines += "\n" + f.substr(i, 23);
    add_scroll_text(p.list, p.s, lines);
}

double number(const nlohmann::json& v) {
    if (v.is_number()) return v.get<double>();
    if (v.is_string()) try {
            return std::stod(v.get<std::string>());
        } catch (const std::exception&) {
        }
    return 0;
}

void info_menu(SettingsScreen& p) {
    const MenuData& d = p.m.data();
    p.add<SettingsHeadline>("Machine Info");
    // One SettingsGroup, one stop of the cursor: Grinder SN, HMI SN (at24c16Driver.serialNo, the board's serial number
    // with its colons taken out) and Software Version (packageVersionReader.fullVersion); HMI HW Version is
    // visible: false in the stock.
    auto group = std::make_unique<SettingsGroup>(p.list.column());
    const std::string sn = info_text(d, "grinder_sn");
    group->add(std::make_unique<SettingControl>(group->obj, p.s, "Grinder SN", sn.empty() ? "Invalid" : sn));
    group->add(std::make_unique<SettingControl>(group->obj, p.s, "HMI SN", info_text(d, "hmi_sn")));
    group->add(std::make_unique<SettingControl>(group->obj, p.s, "Software Version", info_text(d, "software_version")));
    p.list.add(std::move(group));
    // Release Notes: shown when the release notes are not empty, opening their screen.
    Menus& m = p.m;
    auto notes = std::make_unique<SettingControl>(p.list.column(), p.s, "Release Notes", "", icons::menuSubMenuArrow);
    notes->visible = !info_text(d, "release_notes").empty();
    notes->clicked = [&m](long now) { m.push(std::make_unique<SettingsScreen>(m, release_notes), now); };
    p.list.add(std::move(notes));
    // Ours: Web Certificate, shown when the web app has a certificate, opening its fingerprint.
    auto certificate = std::make_unique<SettingControl>(p.list.column(), p.s, "Web Certificate", "", icons::menuSubMenuArrow);
    certificate->visible = !info_text(d, "certificate_sha256").empty();
    certificate->clicked = [&m](long now) { m.push(std::make_unique<SettingsScreen>(m, web_certificate), now); };
    p.list.add(std::move(certificate));
    // Production Dates with Assembly Date: visible: false in the stock. Statistics, Machine Logs: NG2 only.
    p.add<SettingsHeadline>("Burr Health");
    const auto c = d.counters.find("discUsageTime100ms");
    p.add<SettingHealthBar>("Burr Health", burr_health(c != d.counters.end() ? number(*c) : 0));
}

}  // namespace

void Menus::open_info(long now_ms) { push(std::make_unique<SettingsScreen>(*this, info_menu), now_ms); }

}  // namespace coffee
