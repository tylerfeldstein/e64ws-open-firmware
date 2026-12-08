// SettingsMenu.qml and StandbySettingsScreen.qml (the decompiled stock's application/resources/Qml/NgxUi/)
// [firmware], every section in the QML's order, each row shown as its `visible` says for the panel's role
// (Menus::may, ../access/access.hpp) and the E64 WS's variant: isHsgFamily, hasLoadCell and hasWelcomeScreen; no
// NTC (hasNtc1 0), no portafilter switch, not the NG2 family, not a development build. What that leaves on the panel:
//
//   GENERAL SETTINGS     Welcome Name, Date, Time Display Format, Time and Timezone. The stock shows the
//                        last four only in station mode with the cloud's connection on (Cloud.ConnectionEnabled);
//                        ours has no cloud and shows them always [my decision, 2026-12-03]
//   GRINDING SETTINGS    Adjust grind time if DD is adjusted (Break Function, Break During Shot, Dose Timeout and
//                        Manual Grind Display want privileges neither panel role holds)
//   CUSTOMIZATION        Display Brightness, Permanent LED Lighting, Enable Color Fading and Permanent LED Color with
//                        it on, Standby Mode
//   AGSA MOTOR SETTINGS  Auto Adjust to Recipe DD, Show Recipe DD (Drive to Recipe DD on Startup and AGSA Blockage
//                        Warning Threshold want privileges neither role holds)
//
// Grind by Sync, ours, is a menu of its own, the main menu's entry after Settings (GrindBySyncScreen below). The
// stock's GBS SETTINGS, whose one row on the panel is GbS Brew Time Tolerance, is there, in its Bookoo Scale section.
//
// The nozzle light's colour preview while a colour dialog is open (espNozzleLightDriver's startColorAdjust,
// adjustColor, stopColorAdjust) is the control program's {"do":"light","action":"adjust_start"},
// {"do":"light","action":"adjust_color","color":"#rrggbb"} and {"do":"light","action":"adjust_stop"}
// (../../research/parts.md, "The control program's devices"); a refusal changes nothing here.
#include "menu.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <memory>

#include "editors.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

// The E64 WS's board and variant (BoardConstants of hsgBoardConstants, SystemVariantManager's E64WS) [firmware].
constexpr bool has_welcome_screen = true, has_ntc1 = false, has_portafilter_switch = false, is_ng2_family = false,
               is_hsg_family = true, has_load_cell = true, is_dev_version = false;

bool on(const nlohmann::json& st, const char* key) { return setting(st, key) == "true"; }

// "#rrggbb" as 0xRRGGBB; FALLBACK when it is not one.
uint32_t colour_of(const std::string& s, uint32_t fallback) {
    unsigned v = 0;
    return s.size() == 7 && s[0] == '#' && std::sscanf(s.c_str() + 1, "%6x", &v) == 1 ? v : fallback;
}

std::string hex(uint32_t rgb) {
    char s[8];
    std::snprintf(s, sizeof s, "#%06x", static_cast<unsigned>(rgb & 0xFFFFFF));
    return s;
}

// The nozzle light's colour preview (see above): best effort, no ErrorPopup.
void nozzle_light(Menus& m, const char* adjust, uint32_t rgb = 0) {
    nlohmann::json r{{"do", "light"}, {"action", std::string("adjust_") + adjust}};
    if (std::string(adjust) == "color") r["color"] = hex(rgb);
    m.ask(r);
}

// The Permanent LED's and the Standby LED's ColorDialogSpecial, as both QMLs open it: the light previews the colour
// while it is open (onDialogEntered, onPreviewColorChanged), stops on accepting, cancelling or leaving otherwise;
// accepted, the colour is stored in KEY.
std::unique_ptr<Menus::Page> led_colour_dialog(Menus& m, const char* title, const char* key, uint32_t colour) {
    ColorDialog d;
    d.title = title;
    d.config_color = colour;
    d.entered = [&m] { nozzle_light(m, "start"); };
    d.preview = [&m](uint32_t c) { nozzle_light(m, "color", c); };
    d.accepted = [&m, key](uint32_t c, long now) {
        nozzle_light(m, "stop");
        m.set_setting(key, hex(c), now);
    };
    d.canceled = [&m](long) { nozzle_light(m, "stop"); };
    d.about_to_leave = [&m] { nozzle_light(m, "stop"); };
    return color_dialog_special(m, std::move(d));
}

// Display Brightness's optionStrings and its two mappings: options Low, Medium, High as the backlight's 5, 6, 7;
// a level of 5 or below reads Low, 6 Medium, anything else High, an unset one High (optionIdxFromBrightness's
// typeof check); an option within the driver's 1 to 7 (BacklightDriver, application-and-screens.md).
const std::vector<std::string> brightness_options{"Low", "Medium", "High"};
int brightness_option(const nlohmann::json& st) {
    const std::string v = setting(st, "System.Brightness.Backlight");
    if (v.empty()) return 2;
    const long b = setting_ms(st, "System.Brightness.Backlight");
    return b <= 5 ? 0 : b == 6 ? 1 : 2;
}
int brightness_level(int option) { return std::clamp(option == 0 ? 5 : option == 1 ? 6 : 7, 1, 7); }

// ConfigManager's standbyActivationTime choices (@0x2ea2bc) and their strings: Data::standbyTimeMetric, seconds in
// whole minutes, "5min" [firmware]. A stored value off the list reads as the nearest choice
// (standbyActivationTimeChoice @0x2e37e4), within 180 to 1800 s.
const std::vector<long> standby_seconds{180, 300, 600, 1200, 1800};
std::string standby_string(long s) { return std::to_string(s / 60) + "min"; }
int standby_choice(const nlohmann::json& st) {
    long s = setting(st, "Standby.ActivationTimeSec").empty() ? 300 : setting_ms(st, "Standby.ActivationTimeSec");
    s = std::clamp(s, 180L, 1800L);
    int best = 0;
    for (int i = 0; i < static_cast<int>(standby_seconds.size()); ++i)
        if (std::labs(standby_seconds[static_cast<std::size_t>(i)] - s) < std::labs(standby_seconds[static_cast<std::size_t>(best)] - s)) best = i;
    return best;
}

// Helpers.formatDateTimeAsTime and the date's "dd.MM.yyyy", in the local time of timezoneId.
std::string local(const char* format) {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char s[32];
    std::strftime(s, sizeof s, format, &tm);
    return s;
}

// TimezoneUi's two lists, its categories and a category's regions, from the control program's {"get":"time_zones"}:
// a category is a zone's part before its first "/", a region the rest; a zone with no "/" is in none.
std::vector<std::string> zones(Menus& m) {
    std::vector<std::string> out;
    const auto a = m.ask({{"get", "time_zones"}});
    if (a.value("ok", false) && a.contains("ids") && a["ids"].is_array())
        for (const auto& id : a["ids"])
            if (id.is_string() && id.get<std::string>().find('/') != std::string::npos) out.push_back(id.get<std::string>());
    return out;
}

void timezone_choice(Menus& m, long now) {
    const auto all = zones(m);
    std::vector<std::string> categories;
    for (const auto& z : all)
        if (const auto c = z.substr(0, z.find('/')); std::find(categories.begin(), categories.end(), c) == categories.end())
            categories.push_back(c);
    const std::string current = setting(m.data().settings, "timezoneId");
    const std::string old_category = current.substr(0, current.find('/'));
    const int old_index = static_cast<int>(std::find(categories.begin(), categories.end(), old_category) - categories.begin());
    const int shown = old_index < static_cast<int>(categories.size()) ? old_index : -1;
    m.push(std::make_unique<ChoicePopUp>(
               m, "Timezone", categories, shown,
               [&m, all, categories, current, old_category](int i, long at) {
                   const std::string category = categories[static_cast<std::size_t>(i)];
                   std::vector<std::string> regions, ids;
                   for (const auto& z : all)
                       if (z.substr(0, z.find('/')) == category) {
                           regions.push_back(z.substr(z.find('/') + 1));
                           ids.push_back(z);
                       }
                   int region = 0;
                   if (category == old_category)
                       region = std::max(0, static_cast<int>(std::find(ids.begin(), ids.end(), current) - ids.begin()) % std::max<int>(1, static_cast<int>(ids.size())));
                   m.leave_screen(at);
                   m.push(std::make_unique<ChoicePopUp>(m, "Timezone", regions, region,
                                                        [&m, ids](int r, long t) {
                                                            m.leave_screen(t);
                                                            m.set_setting("timezoneId", ids[static_cast<std::size_t>(r)], t);
                                                        },
                                                        false, region),
                          at);
               },
               false, shown),
           now);
}

void settings_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& st = m.data().settings;
    const auto may = [&m](access::Privilege x) { return m.may(x); };

    // ---- General Settings.
    const bool welcome = has_welcome_screen && may(access::ChangeWelcomeName);
    // timeCtrl.visible: on the HSG family, in station mode (Wifi.Mode 2, the stock's "Station"), with the cloud's
    // connection on and ChangeDateTime. Ours has no cloud, sets its clock by ntpd or by hand, and shows them on the
    // HSG family with ChangeDateTime alone [my decision, 2026-12-03].
    const bool time_rows = is_hsg_family && may(access::ChangeDateTime);
    const bool system_name = is_ng2_family && may(access::ChangeSystemName);
    // The stock's Language row is left out: ours is in English alone [my decision, 2026-12-06].
    if (welcome || time_rows || system_name) p.add<SettingsHeadline>("General Settings");
    if (welcome) p.add<SettingControl>("Welcome Name", setting(st, "System.WelcomeName")).clicked = [&m](long now) { m.open_welcome_name(now); };
    if (time_rows) {
        const bool am_pm = on(st, "System.UseAmPm");
        p.add<SettingControl>("Date", local("%d.%m.%Y"), nullptr, icons::menuCalendar).clicked = [&m](long now) {
            const std::time_t t = std::time(nullptr);
            std::tm tm{};
            localtime_r(&t, &tm);
            const int hour = tm.tm_hour, minute = tm.tm_min;
            m.push(edit_date(m, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                             [&m, hour, minute](int y, int mo, int d, long at) {
                                 char dt[32];
                                 std::snprintf(dt, sizeof dt, "%04d-%02d-%02dT%02d:%02d", y, mo, d, hour, minute);
                                 const auto a = m.ask({{"do", "clock"}, {"datetime", dt}});
                                 if (!a.value("ok", false)) m.fail(a.value("error", "refused"), at);
                             }),
                   now);
        };
        p.add<SettingControl>("Time Display Format", am_pm ? "12 H" : "24 H", nullptr, icons::menuTimezone).clicked =
            [&m, am_pm](long now) { m.set_setting("System.UseAmPm", !am_pm, now); };
        p.add<SettingControl>("Time", local(am_pm ? "%I:%M:%S %p" : "%H:%M:%S"), nullptr, icons::menuTime).clicked = [&m, am_pm](long now) {
            const std::time_t t = std::time(nullptr);
            std::tm tm{};
            localtime_r(&t, &tm);
            const int y = tm.tm_year + 1900, mo = tm.tm_mon + 1, d = tm.tm_mday;
            m.push(edit_time(m, tm.tm_hour, tm.tm_min, am_pm,
                             [&m, y, mo, d](int h, int mi, long at) {
                                 char dt[32];
                                 std::snprintf(dt, sizeof dt, "%04d-%02d-%02dT%02d:%02d", y, mo, d, h, mi);
                                 const auto a = m.ask({{"do", "clock"}, {"datetime", dt}});
                                 if (!a.value("ok", false)) m.fail(a.value("error", "refused"), at);
                             }),
                   now);
        };
        p.add<SettingControl>("Timezone", setting(st, "timezoneId"), nullptr, icons::menuTimezone).clicked = [&m](long now) {
            timezone_choice(m, now);
        };
    }

    // ---- Grinding Settings.
    const bool break_function = may(access::ChangeBreakFunction), break_during = may(access::ChangeBreakBetweenShots),
               dose_timeout = may(access::ChangeDoseTimeout), adjust = may(access::ChangeAdjustGrindTimeForCustomDD),
               manual_display = may(access::ChangeGrindDisplaysWeightNotTime) && has_load_cell && !on(st, "Grinding.LoadCell.Disabled");
    // "Disable Edit Recipe for Barista" locks a role: ours has no roles [my decision, 2026-12-03].
    if (break_function || break_during || dose_timeout || adjust || manual_display) p.add<SettingsHeadline>("Grinding Settings");
    if (break_function) {
        const bool v = on(st, "Grinding.BreakFunctionEnabled");
        p.add<SettingToggle>("Break Function", v).clicked = [&m, v](long now) { m.set_setting("Grinding.BreakFunctionEnabled", !v, now); };
    }
    auto quantity = [&](const char* title, const char* screen_title, const char* key) {
        const long ms = setting_ms(st, key);
        // The range is the control program's: 0 to 59.9 s.
        p.add<SettingControl>(title, format(ms, timeoutMetric)).clicked = [&m, screen_title, key, ms](long now) {
            m.push(edit_quantity(m, screen_title, ms, 0, 59999, timeoutMetric, [&m, key](long raw, long at) { m.set_setting(key, raw, at); }), now);
        };
    };
    if (break_during) quantity("Break During Shot\n(Time-based mode only)", "Break During Shot", "Grinding.BreakDuringShot1ms");
    if (dose_timeout) quantity("Dose Timeout", "Dose Timeout", "Grinding.DoseTimeout1ms");
    // adjustGrindTimeForCustomDd (HNGX-530): ConfigManager::adjustGrindTimeForCustomDd, Grinding.AdjustTimeForCustomDd,
    // false when unset (@0x2e0784) [firmware]. With it on, a recipe by time grinds, and the main screen shows, its
    // time adjusted to the distance the discs are at (GrindingService::recipeMainGrind, MainRecipeValue.qml).
    if (adjust) {
        const bool v = on(st, "Grinding.AdjustTimeForCustomDd");
        p.add<SettingToggle>("Adjust grind time if DD is adjusted", v).clicked = [&m, v](long now) {
            m.set_setting("Grinding.AdjustTimeForCustomDd", !v, now);
        };
    }
    if (manual_display) {
        static const std::vector<std::string> options{"Time", "Weight"};
        const int index = setting(st, "Grinding.ManualGrind.DisplayedVariable") == "weight" ? 1 : 0;
        p.add<SettingControl>("Manual Grind\nDisplay", options[static_cast<std::size_t>(index)]).clicked = [&m, index](long now) {
            m.push(std::make_unique<ChoicePopUp>(m, "Manual Grind\nDisplay", options, index,
                                                 [&m](int i, long at) {
                                                     m.leave_screen(at);
                                                     m.set_setting("Grinding.ManualGrind.DisplayedVariable", i == 1 ? "weight" : "time", at);
                                                 },
                                                 false, index),
                   now);
        };
    }

    // ---- GbS Settings: its one row the panel shows, GbS Brew Time Tolerance, is the Bookoo scale's alone, so it is in
    // Grind by Sync's Bookoo Scale section, ours, as No Change Within [my decision, 2026-12-06]; the rest are a
    // development build's.

    // ---- GbW Settings: Show Actual Weight is the NG2 family's or a development build's.
    if ((is_ng2_family && may(access::ChangeGrindSnapWeightToTarget)) || is_dev_version) {
        p.add<SettingsHeadline>("GbW Settings");
        const bool snap = on(st, "Grinding.Gbw.SnapWeightToTarget");
        auto& t = p.add<SettingToggle>("Show Actual Weight", !snap);
        t.clicked = [&m, snap](long now) { m.set_setting("Grinding.Gbw.SnapWeightToTarget", !snap, now); };
    }
    // ---- GbT Settings: Disable Portafilter Switch wants a portafilter switch.
    if (may(access::ChangeDisablePortafilterSwitch) && has_portafilter_switch) {
        p.add<SettingsHeadline>("GbT Settings");
        const bool v = on(st, "Grinding.PortafilterSwitch.Disabled");
        p.add<SettingToggle>("Disable Portafilter Switch", v).clicked = [&m, v](long now) {
            m.set_setting("Grinding.PortafilterSwitch.Disabled", !v, now);
        };
    }

    // ---- Customization. Standby Mode has no `visible` of its own: the headline always shows.
    p.add<SettingsHeadline>("Customization");
    if (may(access::ChangeBrightness)) {
        const int option = brightness_option(st);
        p.add<SettingControl>("Display Brightness", brightness_options[static_cast<std::size_t>(option)]).clicked = [&m, option](long now) {
            // brightnessScreen: the cursor on the level in use; each move shows its level at once
            // (onCurrentIndexChanged); the selection stores it (storeBacklightBrightness); a cancel or any other leave
            // reloads the stored one (reloadBrightness).
            auto popup = std::make_unique<ChoicePopUp>(m, "Display Brightness", brightness_options, -1,
                                                       [&m](int i, long at) {
                                                           const int level = brightness_level(i);
                                                           if (m.set_brightness) m.set_brightness(level);
                                                           if (m.store_brightness) m.store_brightness(level);
                                                           m.leave_screen(at);
                                                           m.set_setting("System.Brightness.Backlight", level, at);
                                                       },
                                                       false, option);
            popup->current_changed = [&m](int i) {
                if (m.set_brightness) m.set_brightness(brightness_level(i));
            };
            popup->about_to_leave = [&m] {
                if (m.reload_brightness) m.reload_brightness();
            };
            m.push(std::move(popup), now);
        };
    }
    if (may(access::ChangeShowTemperatureOnScreen) && has_ntc1) {
        const bool v = on(st, "Temperature.ShowOnMainScreen");
        auto& t = p.add<SettingToggle>("Temperature", v);
        t.clicked = [&m, v](long now) { m.set_setting("Temperature.ShowOnMainScreen", !v, now); };
    }
    if (may(access::ChangeTemperatureUnit) && has_ntc1) {
        const bool v = setting(st, "Temperature.Unit") == "Fahrenheit";
        p.add<SettingToggle>("Temperature in Fahrenheit", v).clicked = [&m, v](long now) {
            m.set_setting("Temperature.Unit", v ? "Celsius" : "Fahrenheit", now);
        };
    }
    if (may(access::ChangePermanentLedLighting)) {
        const bool lighting = on(st, "System.PermanentLedLightingEnabled"), fading = on(st, "System.PermanentLedColorFadingEnabled");
        p.add<SettingToggle>("Permanent LED Lighting", lighting).clicked = [&m, lighting](long now) {
            m.set_setting("System.PermanentLedLightingEnabled", !lighting, now);
        };
        if (lighting)
            p.add<SettingToggle>("Enable Color Fading", fading).clicked = [&m, fading](long now) {
                m.set_setting("System.PermanentLedColorFadingEnabled", !fading, now);
            };
        if (lighting && !fading) {
            const uint32_t c = colour_of(setting(st, "System.PermanentLedColorRgb"), 0x7F7F7F);
            p.add<SettingColour>("Permanent LED Color", c).clicked = [&m, c](long now) {
                m.push(led_colour_dialog(m, "Permanent LED\nColor", "System.PermanentLedColorRgb", c), now);
            };
        }
    }
    sub_settings(p, "Standby Mode", [&m](long now) { m.open_standby_settings(now); });

    // ---- AGSA Motor Settings.
    const bool upon = may(access::ChangeAgsaUponRecipeChange), startup = may(access::ChangeAgsaOnStartup),
               blockage = may(access::ChangeAgsaBlockageWarningThreshold), show = may(access::ChangeAgsaShowRecipeDd);
    if (upon || startup || blockage || show) p.add<SettingsHeadline>("AGSA Motor Settings");
    auto toggle = [&](bool visible, const char* title, const char* key) {
        if (!visible) return;
        const bool v = on(st, key);
        p.add<SettingToggle>(title, v).clicked = [&m, key, v](long now) { m.set_setting(key, !v, now); };
    };
    toggle(upon, "Auto Adjust to Recipe DD", "Agsa.AgsaUponRecipeChange");
    toggle(startup, "Drive to Recipe DD on Startup", "Agsa.AgsaStartWithRecipeDd");
    if (blockage) {
        // Agsa.BlockageWarningThreshold, in µm, 50 to 99 (settings-calibration-storage.md).
        const long v = setting_ms(st, "Agsa.BlockageWarningThreshold");
        p.add<SettingControl>("AGSA Blockage Warning Threshold", format(v, ddMetric)).clicked = [&m, v](long now) {
            m.push(edit_quantity(m, "AGSA Blockage Warning Threshold", v, 50, 99, ddMetric,
                                 [&m](long raw, long at) { m.set_setting("Agsa.BlockageWarningThreshold", raw, at); }),
                   now);
        };
    }
    toggle(show, "Show Recipe DD", "Agsa.ShowRecipeDdEnabled");
}

// StandbySettingsScreen.qml: Standby After and the standby LED with their privileges, the HSG panel's both;
// Enable Shift Times, Shift Begin and Shift End want ChangeShiftTimes, which neither panel role holds.
void standby_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& st = m.data().settings;
    const bool time = m.may(access::ChangeStandbyTime), led = m.may(access::ChangeStandbyLedColor);
    const bool led_enabled = setting(st, "Standby.LedEnabled") != "false";  // true when unset
    if (time || (led && led_enabled)) p.add<SettingsHeadline>("Standby Settings");
    if (time) {
        const int choice = standby_choice(st);
        std::vector<std::string> options;
        for (const long s : standby_seconds) options.push_back(standby_string(s));
        p.add<SettingControl>("Standby After", options[static_cast<std::size_t>(choice)]).clicked = [&m, options, choice](long now) {
            m.push(std::make_unique<ChoicePopUp>(m, "Standby After", options, choice,
                                                 [&m](int i, long at) {
                                                     m.leave_screen(at);
                                                     m.set_setting("Standby.ActivationTimeSec", standby_seconds[static_cast<std::size_t>(i)], at);
                                                 },
                                                 false, choice),
                   now);
        };
    }
    if (led) {
        p.add<SettingToggle>("Enable LED", led_enabled).clicked = [&m, led_enabled](long now) {
            m.set_setting("Standby.LedEnabled", !led_enabled, now);
        };
        if (led_enabled) {
            const uint32_t c = colour_of(setting(st, "Standby.LedColorRgb"), 0x7F7F7F);
            p.add<SettingColour>("Standby LED Color", c).clicked = [&m, c](long now) {
                m.push(led_colour_dialog(m, "Standby LED\nColor", "Standby.LedColorRgb", c), now);
            };
        }
    }
}

// Ours, not the stock's [my decision, 2026-12-06]: Grind by Sync, an entry of the main menu, built of the stock's rows as its
// settings screens are, its sections, their order and the rows' names the web app's too, agreed with it:
//   WENDOUGEE DATA S  Status (the link as coffee-ares says it, no click); Data S (the machine paired, Wendougee.Peer,
//                     by its Bluetooth address, else "Not paired": its click asks to pair the machine connected now,
//                     or to forget the one paired; only the paired machine's adjustments are taken,
//                     ../../research/wendougee-link.md, "On the grinder's side"); Last Request (what the machine asked after
//                     its last shot, and what became of it); Request History (the requests, newest first). The web
//                     app's Question row has no place here: on the panel the question is a pop-up in front of every
//                     screen, menus too, while it waits (Ui::update_popup).
//   DATA S SETTINGS   Bluetooth Link (Wendougee.LinkEnabled); Apply to Recipe (Wendougee.ApplyAdjustments); with it
//                     on, µm per Step (Wendougee.StepTenthsUm, 0.1 to 10.0 µm), Ask Above (Wendougee.AskAboveUm, 0 to
//                     50 µm, 0 asking always) and Largest Change (Wendougee.MaxChangeUm, 1 to 50 µm)
// The control program applies an adjustment to the recipe of the last dose, a recipe's grind, never a purge; one
// larger than Ask Above waits for the main screen's question. The Bookoo
// scale's section follows the Data S's (bookoo_section below).
constexpr Metric stepMetric{10, 1, "\xC2\xB5m"};
// The history's rows: the newest requests the control program keeps ({"get":"ares_requests"}), each with its answer.
constexpr int history_rows = 20;

std::string link_status(const nlohmann::json& state) {
    const auto a = state.find("ares");
    const std::string l = a != state.end() && a->is_object() ? a->value("link", "off") : "off";
    // Off: the link set off; Not running: coffee-ares not heard from.
    return l == "linked" ? "Linked" : l == "connected" ? "Connected" : l == "advertising" ? "Searching" : l == "disabled" ? "Off" : "Not running";
}

// The Data S row: the machine paired, by its address; a click asks to forget it, or, with none paired and a machine
// connected, to pair that one, or says how to pair one.
void data_s_row(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& state = m.data().state;
    const auto a = state.find("ares");
    const nlohmann::json ares = a != state.end() && a->is_object() ? *a : nlohmann::json::object();
    const std::string paired = ares.value("paired", ""), peer = ares.value("peer", ""), link = ares.value("link", "off");
    const bool connected = !peer.empty() && (link == "connected" || link == "linked");
    p.add<SettingControl>("Data S", paired.empty() ? "Not paired" : paired).clicked = [&m, paired, peer, connected](long now) {
        const auto asked = [&m](nlohmann::json request) {
            return [&m, request](int i, long at) {
                m.leave_screen(at);
                if (i != 1) return;
                const auto r = m.ask(request);
                if (!r.value("ok", false)) m.fail(r.value("error", "refused"), at);
                else if (m.changed) m.changed();
            };
        };
        if (!paired.empty())
            m.push(std::make_unique<ChoicePopUp>(m, "Forget the Data S\n" + paired + "?", std::vector<std::string>{"No", "Yes"}, -1,
                                                 asked({{"do", "ares"}, {"forget", true}})),
                   now);
        else if (connected)
            m.push(std::make_unique<ChoicePopUp>(m, "Pair the Data S\n" + peer + "?", std::vector<std::string>{"No", "Yes"}, -1,
                                                 asked({{"do", "ares"}, {"pair", true}})),
                   now);
        else {
            SimpleInfo i;
            i.info = "Turn the Data S on near the grinder. Once it connects, pair it here.";
            i.confirmed = [](long) {};
            m.push(simple_info(m, std::move(i)), now);
        }
    };
}

// What became of a request, by its "state": the control program's word in the words both screens use.
std::string outcome(const std::string& state) {
    if (state == "applied") return "Applied";
    if (state == "asking") return "Asking";
    if (state == "declined") return "Skipped";
    if (state == "lapsed") return "Lapsed";
    if (state == "failed") return "Failed";
    return "Shown";  // Apply to Recipe off, or nothing to change
}

std::string last_adjustment(const nlohmann::json& state) {
    const auto a = state.find("ares");
    if (a == state.end() || !a->is_object() || !(*a)["adjustment"].is_object()) return "None";
    const auto& j = (*a)["adjustment"];
    const long direction = j.value("direction", 2L), size = j.value("size", 0L);
    std::string t = direction == 0 ? "Finer " + std::to_string(size) : direction == 1 ? "Coarser " + std::to_string(size) : "None";
    const std::string st = j.value("state", "");
    if (!st.empty() && st != "shown") {
        std::string o = outcome(st);
        o[0] = static_cast<char>(o[0] - 'A' + 'a');  // its word within the line: "Finer 5, applied"
        t += ", " + o;
    }
    return t;
}

// The shot's error the machine's size says (../../research/wendougee-link.md, "How the machine works out an adjustment"): the error less two thirds
// of the dead band, which is not counted here, in whole seconds, at most 16, which says only "far off". Finer: the
// shot ran fast; coarser: slow.
std::string shot_error(long direction, long size) {
    if (direction == 2 || size == 0) return "On target";
    const std::string way = direction == 0 ? "fast" : "slow";
    if (size >= 16) return "Far off, " + way;
    return std::to_string(size) + " s " + way;
}

// A request as both screens show it: from its line in the requests and the answer to it, if one came.
struct Request {
    std::string at, recipe, direction, error, change, outcome, why;
};

std::vector<Request> requests(const nlohmann::json& lines, const nlohmann::json& recipes) {
    std::vector<Request> out;
    if (!lines.is_array()) return out;
    std::vector<std::pair<long, std::size_t>> asked;  // a change's id, the request it is in
    for (const auto& l : lines) {
        if (!l.is_object()) continue;
        if (l.contains("answer")) {
            for (const auto& [id, i] : asked)
                if (l["answer"].is_number_integer() && l["answer"].get<long>() == id) {
                    out[i].outcome = outcome(l.value("state", ""));
                    out[i].why = l.value("why", "");
                }
            continue;
        }
        if (!l.contains("direction")) continue;
        Request r;
        r.at = short_format(l.value("at", ""));
        const long n = l.value("recipe", 0L), direction = l.value("direction", 2L), size = l.value("size", 0L);
        nlohmann::json row = nlohmann::json::object();
        if (recipes.is_array())
            for (const auto& x : recipes)
                if (x.is_object() && x.value("recipe_index", -1L) == n) row = x;
        r.recipe = n > 0 ? recipe_title(row, n) : "No recipe";
        r.direction = direction == 0 ? "Finer" : direction == 1 ? "Coarser" : "None";  // the web's words too
        r.error = shot_error(direction, size);
        if (const auto c = l.find("change"); c != l.end() && c->is_object())
            r.change = std::to_string(c->value("from_um", 0L)) + " to " + std::to_string(c->value("to_um", 0L)) + " \xC2\xB5m";
        r.outcome = direction == 2 ? "No change" : outcome(l.value("state", ""));  // the machine asked none
        r.why = l.value("why", "");
        if (const auto c = l.find("change"); c != l.end() && c->is_object() && (*c)["id"].is_number_integer())
            asked.emplace_back((*c)["id"].get<long>(), out.size());
        out.push_back(std::move(r));
    }
    std::reverse(out.begin(), out.end());  // newest first
    if (out.size() > static_cast<std::size_t>(history_rows)) out.resize(history_rows);
    return out;
}

// One request in full, as SimpleInfoScreen shows a text: when, the recipe, the direction and the shot's error, the
// distance from and to, what became of it and why.
std::string request_details(const Request& r) {
    std::string t = (r.at.empty() ? std::string() : r.at + "\n") + r.recipe + "\n" + r.direction + ": " + r.error;
    if (!r.change.empty()) t += "\n" + r.change;
    t += "\n" + r.outcome;
    if (!r.why.empty()) t += ": " + r.why;
    return t;
}

// Request History: a row a request, newest first, its recipe and its direction on the left, what became of it on the
// right; its click the request in full. None: one passive row.
void request_history(SettingsScreen& p, const std::shared_ptr<std::vector<Request>>& list) {
    Menus& m = p.m;
    p.add<SettingsHeadline>("Request History");
    if (list->empty()) {
        p.add<SettingControl>("No Requests Yet");
        return;
    }
    for (const auto& r : *list) {
        auto& c = p.add<SettingControl>(r.recipe + " " + r.direction, r.outcome, nullptr, nullptr, r.at);
        const std::string details = request_details(r);
        c.clicked = [&m, details](long now) {
            SimpleInfo i;
            i.info = details;
            i.confirmed = [](long) {};
            m.push(simple_info(m, std::move(i)), now);
        };
    }
}

// Grind by Sync's second section, ours, built of the stock's rows: a Bookoo scale's (../../research/bookoo-link.md), its rows'
// names and order the web app's too, agreed with it [my decision, 2026-12-06]:
//   BOOKOO SCALE  Grind by Sync (Bookoo.GbsEnabled: on, the Data S's Apply to Recipe is turned off, and the other way
//                 round); with it on, before it Status (as coffee-bookoo says it, with the scale's weight and battery
//                 under it while connected, no click) and Scale (the one paired; its click the scale's screen: Search,
//                 each scale found, a click pairing it, Forget Scale), and after it Largest Change (Bookoo.MaxChangeUm,
//                 1 to 50 µm), No Change Within (the stock's GbS Brew Time Tolerance, Gbs.Algo.PreventAgsaBrewtimeRange_ms:
//                 a shot that far from the recipe's brew time leaves the discs; the stock's Small, Medium, Large and
//                 Off as Off, 2 s, 4 s, 6 s, the web app's words too, a value not named in seconds) and Last Shot (what
//                 became of the scale's last shot; its click the shot in full)
// Off, coffee-bookoo leaves the radio alone, so there is nothing to search for or to show of a scale: the toggle alone.
// Each recipe's own GbS stays in the recipe's editor, as the stock has it (recipes.cpp).
nlohmann::json bookoo_of(const nlohmann::json& state) {
    const auto b = state.find("bookoo");
    return b != state.end() && b->is_object() ? *b : nlohmann::json::object();
}

std::string bookoo_status(const nlohmann::json& b) {
    const std::string l = b.value("link", "off");
    return l == "connected" ? "Connected" : l == "connecting" ? "Connecting" : l == "away" ? "Not found" : l == "searching" ? "Searching"
           : l == "none" ? "No scale" : l == "disabled" ? "Off" : "Not running";
}

// A number of grams or seconds with one decimal.
std::string tenths(double v, const char* unit) {
    char s[32];
    std::snprintf(s, sizeof s, "%.1f %s", v, unit);
    return s;
}

// The scale's screen: Search (10 s), each scale found (the paired one said), a click pairing it; Forget Scale with one
// paired.
void bookoo_scale(SettingsScreen& p) {
    Menus& m = p.m;
    const auto b = bookoo_of(m.data().state);
    const std::string scale = b.value("scale", "");
    p.add<SettingsHeadline>("Scale");
    const bool searching = b.value("search", false) || b.value("searching", false);
    p.add<SettingControl>(searching ? "Searching" : "Search").clicked = [&m, searching](long now) {
        if (searching) return;
        const auto a = m.ask({{"do", "bookoo"}, {"search", true}});
        if (!a.value("ok", false)) m.fail(a.value("error", "refused"), now);
    };
    if (b.contains("found") && b["found"].is_array())
        for (const auto& f : b["found"]) {
            const std::string address = f.value("address", "");
            const bool paired = !scale.empty() && scale.rfind(address, 0) == 0;
            p.add<SettingControl>(f.value("name", address), paired ? "Paired" : "").clicked = [&m, f](long now) {
                const auto a = m.ask({{"do", "bookoo"}, {"pair", {{"address", f["address"]}, {"type", f["type"]}, {"name", f["name"]}}}});
                if (!a.value("ok", false)) m.fail(a.value("error", "refused"), now);
                else if (m.changed) m.changed();
            };
        }
    if (!scale.empty())
        p.add<SettingControl>("Forget Scale").clicked = [&m](long now) {
            const auto a = m.ask({{"do", "bookoo"}, {"forget", true}});
            if (!a.value("ok", false)) m.fail(a.value("error", "refused"), now);
            else if (m.changed) m.changed();
        };
}

// The scale's last shot in full: when, the recipe, its brew time against the target and its weight, the distance from
// and to, what became of it and why.
std::string shot_details(const nlohmann::json& s, const nlohmann::json& recipes) {
    std::string t = short_format(s.value("at", ""));
    if (const long n = s.value("recipe", 0L); n > 0) {
        nlohmann::json row = nlohmann::json::object();
        if (recipes.is_array())
            for (const auto& x : recipes)
                if (x.is_object() && x.value("recipe_index", -1L) == n) row = x;
        t += (t.empty() ? "" : "\n") + recipe_title(row, n);
    }
    t += (t.empty() ? "" : "\n") + tenths(s.value("brew_s", 0.0), "s");
    if (s.contains("target_s") && s["target_s"].is_number()) t += " of " + tenths(s["target_s"].get<double>(), "s");
    t += ", " + tenths(s.value("weight_g", 0.0), "g");
    if (s.contains("to_um") && s["to_um"].is_number())
        t += "\n" + std::to_string(s.value("from_um", 0L)) + " to " + std::to_string(s["to_um"].get<long>()) + " \xC2\xB5m";
    const std::string st = s.value("state", "");
    t += "\n" + std::string(st == "applied" ? "Applied" : st == "kept" ? "Kept" : "Ignored");
    if (s.contains("why") && s["why"].is_string()) t += ": " + s["why"].get<std::string>();
    return t;
}

void bookoo_section(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& st = m.data().settings;
    const bool gbs = on(st, "Bookoo.GbsEnabled");
    const auto b = bookoo_of(m.data().state);
    p.add<SettingsHeadline>("Bookoo Scale");
    if (gbs) {
        std::string under;
        if (b.value("link", "") == "connected") {
            if (b.contains("weight_g") && b["weight_g"].is_number()) under = tenths(b["weight_g"].get<double>(), "g");
            if (b.contains("battery") && b["battery"].is_number())
                under += (under.empty() ? "" : ", ") + std::string("battery ") + std::to_string(b["battery"].get<int>()) + " %";
        }
        p.add<SettingControl>("Status", bookoo_status(b), nullptr, nullptr, under);
        // The setting is "ADDRESS TYPE NAME": the name shown.
        const std::string scale = b.value("scale", "");
        const std::string name = scale.size() > 20 ? scale.substr(20) : scale.empty() ? "None" : scale.substr(0, 17);
        p.add<SettingControl>("Scale", name, icons::menuSubMenuArrow).clicked = [&m](long now) {
            m.push(std::make_unique<SettingsScreen>(m, bookoo_scale), now);
        };
    }
    p.add<SettingToggle>("Grind by Sync", gbs).clicked = [&m, gbs](long now) { m.set_setting("Bookoo.GbsEnabled", !gbs, now); };
    if (!gbs) return;
    const long most = setting(st, "Bookoo.MaxChangeUm").empty() ? 10 : setting_ms(st, "Bookoo.MaxChangeUm");
    p.add<SettingControl>("Largest Change", format(most, ddMetric)).clicked = [&m, most](long now) {
        m.push(edit_quantity(m, "Largest Change", most, 1, 50, ddMetric,
                             [&m](long raw, long at) { m.set_setting("Bookoo.MaxChangeUm", raw, at); }),
               now);
    };
    {
        static const std::vector<long> values{0, 2000, 4000, 6000};
        static const std::vector<std::string> names{"Off", "2 s", "4 s", "6 s"};
        const long v = setting(st, "Gbs.Algo.PreventAgsaBrewtimeRange_ms").empty() ? 0 : setting_ms(st, "Gbs.Algo.PreventAgsaBrewtimeRange_ms");
        const int index = static_cast<int>(std::find(values.begin(), values.end(), v) - values.begin());
        choice_value(p, "No Change Within", names, index, tenths(static_cast<double>(v) / 1000.0, "s"), [&m](int i, long at) {
            m.set_setting("Gbs.Algo.PreventAgsaBrewtimeRange_ms", values[static_cast<std::size_t>(i)], at);
        });
    }
    const auto shot = b.find("last_shot");
    if (shot == b.end() || !shot->is_object()) {
        p.add<SettingControl>("Last Shot", "None");
        return;
    }
    const std::string state = shot->value("state", "");
    std::string under = tenths(shot->value("brew_s", 0.0), "s");
    if (shot->contains("target_s") && (*shot)["target_s"].is_number()) under += " of " + tenths((*shot)["target_s"].get<double>(), "s");
    const std::string details = shot_details(*shot, m.data().recipes);
    p.add<SettingControl>("Last Shot", state == "applied" ? "Applied" : state == "kept" ? "Kept" : "Ignored", nullptr, nullptr, under)
        .clicked = [&m, details](long now) {
        SimpleInfo i;
        i.info = details;
        i.confirmed = [](long) {};
        m.push(simple_info(m, std::move(i)), now);
    };
}

void grind_by_sync_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const auto& st = m.data().settings;
    const bool link = setting(st, "Wendougee.LinkEnabled") != "false", apply = on(st, "Wendougee.ApplyAdjustments");
    p.add<SettingsHeadline>("Wendougee Data S");
    p.add<SettingControl>("Status", link_status(m.data().state));
    data_s_row(p);
    p.add<SettingControl>("Last Request", last_adjustment(m.data().state));
    sub_settings(p, "Request History", [&m](long now) {
        const auto answer = m.ask({{"get", "ares_requests"}, {"n", history_rows * 3}});
        if (!answer.value("ok", false)) return m.fail(answer.value("error", "refused"), now);
        auto list = std::make_shared<std::vector<Request>>(requests(answer["requests"], m.data().recipes));
        m.push(std::make_unique<SettingsScreen>(m, [list](SettingsScreen& q) { request_history(q, list); }), now);
    });
    p.add<SettingsHeadline>("Data S Settings");
    p.add<SettingToggle>("Bluetooth Link", link).clicked = [&m, link](long now) { m.set_setting("Wendougee.LinkEnabled", !link, now); };
    p.add<SettingToggle>("Apply to Recipe", apply).clicked = [&m, apply](long now) {
        m.set_setting("Wendougee.ApplyAdjustments", !apply, now);
    };
    if (apply) {
        const long step = setting(st, "Wendougee.StepTenthsUm").empty() ? 10 : setting_ms(st, "Wendougee.StepTenthsUm");
        p.add<SettingControl>("\xC2\xB5m per Step", format(step, stepMetric)).clicked = [&m, step](long now) {
            m.push(edit_quantity(m, "\xC2\xB5m per Step", step, 1, 100, stepMetric,
                                 [&m](long raw, long at) { m.set_setting("Wendougee.StepTenthsUm", raw, at); }),
                   now);
        };
        const long above = setting(st, "Wendougee.AskAboveUm").empty() ? 5 : setting_ms(st, "Wendougee.AskAboveUm");
        p.add<SettingControl>("Ask Above", above == 0 ? std::string("Always") : format(above, ddMetric)).clicked = [&m, above](long now) {
            m.push(edit_quantity(m, "Ask Above", above, 0, 50, ddMetric,
                                 [&m](long raw, long at) { m.set_setting("Wendougee.AskAboveUm", raw, at); }),
                   now);
        };
        const long most = setting(st, "Wendougee.MaxChangeUm").empty() ? 10 : setting_ms(st, "Wendougee.MaxChangeUm");
        p.add<SettingControl>("Largest Change", format(most, ddMetric)).clicked = [&m, most](long now) {
            m.push(edit_quantity(m, "Largest Change", most, 1, 50, ddMetric,
                                 [&m](long raw, long at) { m.set_setting("Wendougee.MaxChangeUm", raw, at); }),
                   now);
        };
    }
    // A Bookoo scale's Grind by Sync, after the Data S's [my decision, 2026-12-05].
    bookoo_section(p);
}

struct GrindBySyncScreen : SettingsScreen {
    using SettingsScreen::SettingsScreen;
};

struct SettingsMenu : SettingsScreen {
    using SettingsScreen::SettingsScreen;
};
struct StandbySettingsScreen : SettingsScreen {
    using SettingsScreen::SettingsScreen;
};

}  // namespace

void Menus::open_settings(long now_ms) { push(std::make_unique<SettingsMenu>(*this, settings_menu), now_ms); }

void Menus::open_standby_settings(long now_ms) { push(std::make_unique<StandbySettingsScreen>(*this, standby_menu), now_ms); }

// The Data S's question, as I drew it [2026-12-06]: the stock's ChoicePopUp (No, Yes) whose question is four short
// lines, "Data S Request:", "Modify" and the recipe by its name (recipe_title), the distance from and to in µm with
// between them the main screen's MoveDiscsClose (finer) or MoveDiscsOpen (coarser), and "Accept?". A shot far off (the
// machine's size at its most) says it with the stock's warning, orange with its icon, and No first, without more
// words.
struct DataSQuestion : ChoicePopUp {
    DataSQuestion(Menus& m, std::string recipe, long from, long to, bool finer, bool warn, std::function<void(int, long)> chosen)
        : ChoicePopUp(m, "Data S Request:\nModify " + recipe + "\n\nAccept?", {"No", "Yes"}, -1, std::move(chosen), warn),
          from(std::to_string(from)), to(std::to_string(to) + " \xC2\xB5m"), finer(finer) {}
    void build() override {
        ChoicePopUp::build();
        // The question's first baseline is 140 + 30 (ChoicePopUp); its third line, left empty, takes the distances, each
        // in the question's font and colour, the icon between them a space either side, centred on the line.
        const Font& f = s.settingsEntryFont;
        const uint32_t colour = warning ? style::warningColor : style::activeColor;
        const lv_opa_t opa = warning ? style::full : style::inactiveOpacity;
        const int line = f.face->line_height, baseline = 140 + 30 + 2 * line;
        int x = 80;
        for (const std::string* t : {&from, &to}) {
            lv_obj_t* l = coffee::text(root, f, *t, colour);
            lv_obj_set_style_opa(l, opa, 0);
            place_by_baseline(l, f, x, baseline);
            x += advance_width(f, *t);
            if (t == &to) break;
            const int top = baseline - (line - f.face->base_line) + (line - icon_size) / 2;
            image(root, s, finer ? icons::moveDiscsCloseSymbol : icons::moveDiscsOpenSymbol, x + icon_margin, top, opa, colour);
            x += icon_size + 2 * icon_margin;
        }
    }
    std::string text() const override {
        std::string t = title;
        t.replace(t.find("\n\n"), 2, "\n" + from + (finer ? " [finer] " : " [coarser] ") + to + "\n");
        return t + "\n" + list.text();
    }
    static constexpr int icon_size = 32, icon_margin = 8;
    std::string from, to;
    bool finer;
};

void Menus::open_wendougee_question(const nlohmann::json& change, long now_ms) {
    const long id = change.value("id", 0L), recipe = change.value("recipe", 0L), from = change.value("from_um", 0L),
               to = change.value("to_um", 0L);
    const bool finer = change.value("direction", 0L) == 0, maxed = change.value("maxed", false);
    // The recipe by its name, else "Recipe N" (recipe_title).
    nlohmann::json row = nlohmann::json::object();
    if (data_.recipes.is_array())
        for (const auto& r : data_.recipes)
            if (r.is_object() && r.value("recipe_index", -1L) == recipe) row = r;
    auto answered = std::make_shared<bool>(false);
    auto popup = std::make_unique<DataSQuestion>(*this, recipe_title(row, recipe), from, to, finer, maxed,
                                               [this, id, answered](int i, long at) {
                                                   *answered = true;
                                                   leave_screen(at);
                                                   const auto a = ask({{"do", "ares"}, {"answer", id}, {"apply", i == 1}});
                                                   if (!a.value("ok", false)) fail(a.value("error", "refused"), at);
                                               });
    popup->about_to_leave = [this, id, answered] {
        if (!*answered) ask({{"do", "ares"}, {"answer", id}, {"apply", false}});
    };
    push(std::move(popup), now_ms);
}

void Menus::open_grind_by_sync(long now_ms) { push(std::make_unique<GrindBySyncScreen>(*this, grind_by_sync_menu), now_ms); }

// welcomeNameEditScreen: an EditStringScreen of System.WelcomeName, titled "Welcome Name" with the grinder's icon.
void Menus::open_welcome_name(long now_ms, std::function<void(long)> done) {
    EditString e;
    e.title = "Welcome Name";
    e.text = setting(data_.settings, "System.WelcomeName");
    e.title_icon = icons::screenGrinder;
    e.edited = [this, done](const std::string& t, long at) {
        if (set_setting("System.WelcomeName", t, at) && done) done(at);
    };
    push(edit_string(*this, std::move(e)), now_ms);
}

}  // namespace coffee
