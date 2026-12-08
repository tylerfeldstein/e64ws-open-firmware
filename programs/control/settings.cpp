#include "settings.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace coffee::settings {

namespace {

// Device: checked by the control program's device_setting (devices.cpp) alone, before this table; here for its default.
enum class Kind { Bool, Whole, Names, Wholes, Colour, Text, Zone, Device, Scale, Address };

struct Entry {
    const char* key;
    Kind kind;
    long least = 0, most = 0;              // Whole; Text: most is the bytes allowed
    std::vector<std::string> names = {};   // Names, and Wholes as their numbers
    const char* fallback = nullptr;        // what the stock reads while it is not stored
};


const std::vector<Entry>& table() {
    static const std::vector<Entry> t{
        // ---- Grinding Settings (SettingsMenu.qml) and the grinding service's own.
        {"Grinding.BreakFunctionEnabled", Kind::Bool},
        {"Grinding.BreakDuringShot1ms", Kind::Whole, 0, a_minute_ms - 1},
        {"Grinding.DoseTimeout1ms", Kind::Whole, 0, a_minute_ms - 1},
        {"Grinding.PurgeValueMs", Kind::Whole, purge_least_ms, purge_most_ms},
        // ConfigManager::adjustGrindTimeForCustomDd @0x2e0784: false when unset.
        {"Grinding.AdjustTimeForCustomDd", Kind::Bool, 0, 0, {}, "false"},
        {"Grinding.ManualGrind.DisplayedVariable", Kind::Names, 0, 0, {"time", "weight"}},
        {"Grinding.Portafilter.DetectionEnabled", Kind::Bool},
        // AlertDetailsScreen's "Do not show again" (ConfigManager @0x2e7b84, false when unset).
        {"Cloud.InternetAlertPopupAccepted", Kind::Bool, 0, 0, {}, "false"},
        // ---- General Settings.
        // The stock's System.Language is left out: ours is in English alone [my decision, 2026-12-06].
        // ConfigManager::welcomeName @0x2de700: a constant when unset, taken as empty [open]. EditStringScreen sets no
        // stringSizeMax for it; 255 bytes is ours, so that a row stays a row.
        {"System.WelcomeName", Kind::Text, 0, 255, {}, ""},
        // ConfigManager::useAmPm @0x2dd854: false when unset.
        {"System.UseAmPm", Kind::Bool, 0, 0, {}, "false"},
        // ConfigManager::timezoneId @0x2e4d80: "UTC" when unset (its 3-character constant at 0x4a2718).
        {"timezoneId", Kind::Zone, 0, 0, {}, "UTC"},
        // ConfigManager::setupWizardState: NotRun when unset (@0x2e6b08).
        {"System.SetupWizard.State", Kind::Names, 0, 0, {"NotRun", "Disabled", "Completed"}, "NotRun"},
        // ---- Customization.
        // BrightnessManager: the backlight driver's 1 to 7 (BacklightDriver::setBrightness clamps); the panel's
        // options are 5, 6 and 7. Unset, the driver's value at its start, 7.
        {"System.Brightness.Backlight", Kind::Whole, 1, 7, {}, "7"},
        // The nozzle light's (radio-module.md): false, false, #7F7F7F when unset.
        {"System.PermanentLedLightingEnabled", Kind::Device, 0, 0, {}, "false"},
        {"System.PermanentLedColorFadingEnabled", Kind::Device, 0, 0, {}, "false"},
        {"System.PermanentLedColorRgb", Kind::Device, 0, 0, {}, "#7f7f7f"},
        // ---- Standby (StandbySettingsScreen.qml). ConfigManager::standbyActivationTime @0x2e36c8: 300 s when unset;
        // the choices of standbyActivationTimeUiStringList @0x2ea2bc. Standby.LedEnabled true, its colour #7F7F7F.
        {"Standby.ActivationTimeSec", Kind::Wholes, 0, 0, {"180", "300", "600", "1200", "1800"}, "300"},
        {"Standby.LedEnabled", Kind::Device, 0, 0, {}, "true"},
        {"Standby.LedColorRgb", Kind::Device, 0, 0, {}, "#7f7f7f"},
        // ---- AGSA Motor Settings. ConfigManager::agsaUponRecipeChange @0x2e06a4, agsaShowRecipeDdEnabled @0x2e02f8:
        // false when unset.
        {"Agsa.AgsaUponRecipeChange", Kind::Bool, 0, 0, {}, "false"},
        {"Agsa.ShowRecipeDdEnabled", Kind::Bool, 0, 0, {}, "false"},
        // ---- GbS Settings: "GbS Brew Time Tolerance", its four options (SettingsMenu.qml); ConfigManager
        // gbsAlgoPreventAgsaBrewtimeRangeMs @0x2e7d44, 0 when unset, its range 0 to 10000 (@0x2ea254, @0x2ea25c).
        {"Gbs.Algo.PreventAgsaBrewtimeRange_ms", Kind::Wholes, 0, 0, {"2000", "4000", "6000", "0"}, "0"},
        // ---- Grind by Sync with the Wendougee Data S: ours, not the stock's (../ares/, ../../research/wendougee-link.md). The
        // link on; the machine's adjustments applied to the recipe of the last dose; how many tenths of a µm one of
        // the machine's steps is, 0.1 to 10.0 µm, 1.0 µm until I set it [open]; and the largest change in µm
        // applied without asking, 0 asking always [my decision, 2026-12-04].
        {"Wendougee.LinkEnabled", Kind::Bool, 0, 0, {}, "true"},
        {"Wendougee.ApplyAdjustments", Kind::Bool, 0, 0, {}, "false"},
        {"Wendougee.StepTenthsUm", Kind::Whole, 1, 100, {}, "10"},
        {"Wendougee.AskAboveUm", Kind::Whole, 0, 50, {}, "5"},
        // The largest change one request makes, 1 to 50 µm, 10 µm unless set: a larger one is cut to it.
        {"Wendougee.MaxChangeUm", Kind::Whole, 1, 50, {}, "10"},
        // The Data S paired, its Bluetooth address "AA:BB:CC:DD:EE:FF", empty when none: paired with the machine
        // connected ({"do":"ares","pair":true}), on the panel or in the web app, and forgotten there. coffee-ares
        // refuses any other address, and an adjustment from any other, or with none paired, is refused
        // (../../research/wendougee-link.md, "On the grinder's side").
        {"Wendougee.Peer", Kind::Address, 0, 0, {}, ""},
        // ---- Grind by Sync with a Bookoo scale: ours, not the stock's (../bookoo/, ../../research/bookoo-link.md), the
        // espresso machine knowing nothing of it [my decision, 2026-12-05]. The scale paired, "AA:BB:CC:DD:EE:FF T NAME"
        // with T its address's type, 1 public or 2 random, empty when none; Grind by Sync with it on; the largest
        // change one shot makes to a recipe's distance, 1 to 50 µm, 10 µm unless set.
        {"Bookoo.Scale", Kind::Scale, 0, 0, {}, ""},
        {"Bookoo.GbsEnabled", Kind::Bool, 0, 0, {}, "false"},
        {"Bookoo.MaxChangeUm", Kind::Whole, 1, 50, {}, "10"},
        // ---- Service (ServiceMenuHsgService.qml). Gbw.CalibrationCustomWeight: setter @0x2e55d4 clamps to 400 to
        // 1100 g, 1000 g when unset. Gbw.Sensitivity: gbwSensitivityString @0x2e5f9c's names, Low when unset (@0x2e5c04).
        {"Gbw.CalibrationCustomWeightEnable", Kind::Device, 0, 0, {}, "false"},
        {"Gbw.CalibrationCustomWeight", Kind::Device, 0, 0, {}, "1000000"},
        {"Gbw.Sensitivity", Kind::Device, 0, 0, {}, "Low"},
    };
    return t;
}

const Entry* find(const std::string& key) {
    for (const auto& e : table())
        if (key == e.key) return &e;
    return nullptr;
}

std::string list(const std::vector<std::string>& names) {
    std::string s;
    for (std::size_t i = 0; i < names.size(); ++i) s += (i == 0 ? "" : i + 1 == names.size() ? " or " : ", ") + names[i];
    return s;
}

// A zone of the tz database by its name: letters, digits, "_", "+", "-", in parts joined by "/", none of them "..".
bool zone_name(const std::string& z) {
    if (z.empty() || z.size() > 64 || z.front() == '/' || z.back() == '/' || z.find("..") != std::string::npos) return false;
    return std::all_of(z.begin(), z.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '+' || c == '-' || c == '/';
    });
}

}  // namespace

std::string check(const std::string& key, const nlohmann::json& v, std::string& text) {
    const Entry* e = find(key);
    if (!e) return "the setting " + key + " is not one the screen changes";
    switch (e->kind) {
        case Kind::Bool:
            if (!v.is_boolean()) return key + " takes true or false";
            text = v.get<bool>() ? "true" : "false";
            return "";
        case Kind::Whole:
            if (!v.is_number_integer() || v.get<long>() < e->least || v.get<long>() > e->most)
                return key + " takes a whole number from " + std::to_string(e->least) + " to " + std::to_string(e->most);
            text = std::to_string(v.get<long>());
            return "";
        case Kind::Names:
            if (!v.is_string() || std::find(e->names.begin(), e->names.end(), v.get<std::string>()) == e->names.end())
                return key + " takes " + list(e->names);
            text = v.get<std::string>();
            return "";
        case Kind::Wholes:
            if (!v.is_number_integer() || std::find(e->names.begin(), e->names.end(), std::to_string(v.get<long>())) == e->names.end())
                return key + " takes " + list(e->names);
            text = std::to_string(v.get<long>());
            return "";
        case Kind::Colour: {
            const std::string s = v.is_string() ? v.get<std::string>() : "";
            if (s.size() != 7 || s[0] != '#' || !std::all_of(s.begin() + 1, s.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); }))
                return key + " takes a colour, #rrggbb";
            text = s;
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return "";
        }
        case Kind::Text: {
            if (!v.is_string()) return key + " takes a text";
            const std::string s = v.get<std::string>();
            if (static_cast<long>(s.size()) > e->most || s.find_first_of("\n\r") != std::string::npos)
                return key + " takes one line of at most " + std::to_string(e->most) + " bytes";
            text = s;
            return "";
        }
        case Kind::Scale: {
            const std::string s = v.is_string() ? v.get<std::string>() : "-";
            const auto hex_pair = [&](size_t i) { return std::isxdigit(static_cast<unsigned char>(s[i])) && std::isxdigit(static_cast<unsigned char>(s[i + 1])); };
            bool good = s.empty() || (s.size() >= 19 && s.size() <= 64 && s[17] == ' ' && (s[18] == '1' || s[18] == '2') &&
                                      (s.size() == 19 || s[19] == ' ') && s.find_first_of("\n\r") == std::string::npos);
            for (size_t i = 0; good && !s.empty() && i < 6; ++i) good = hex_pair(i * 3) && (i == 5 || s[i * 3 + 2] == ':');
            if (!good) return key + " takes a scale, \"AA:BB:CC:DD:EE:FF 1 NAME\", or nothing";
            text = s;
            std::transform(text.begin(), text.begin() + std::min<size_t>(17, text.size()), text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return "";
        }
        case Kind::Address: {
            const std::string s = v.is_string() ? v.get<std::string>() : "-";
            bool good = s.empty() || s.size() == 17;
            for (size_t i = 0; good && !s.empty() && i < 17; ++i)
                good = i % 3 == 2 ? s[i] == ':' : std::isxdigit(static_cast<unsigned char>(s[i])) != 0;
            if (!good) return key + " takes a Bluetooth address, \"AA:BB:CC:DD:EE:FF\", or nothing";
            text = s;
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return "";
        }
        case Kind::Device:
            return key + " is the control program's device setting";
        case Kind::Zone:
            if (!v.is_string() || !zone_name(v.get<std::string>())) return key + " takes a time zone's name, such as Europe/Zurich";
            text = v.get<std::string>();
            return "";
    }
    return key + ": no kind";
}

std::optional<std::string> default_of(const std::string& key) {
    const Entry* e = find(key);
    if (!e || !e->fallback) return std::nullopt;
    return std::string(e->fallback);
}

nlohmann::json with_defaults(nlohmann::json stored) {
    if (!stored.is_object()) stored = nlohmann::json::object();
    for (const auto& e : table())
        if (e.fallback && !stored.contains(e.key)) stored[e.key] = e.fallback;
    return stored;
}

}  // namespace coffee::settings
