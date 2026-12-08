// Service: MainMenu.qml's Service entry as the E64 WS shows it, ServiceMenuHsgService.qml (the HSG family once its
// production line test is completed, which HsgConfig.json says on this grinder [live]), with the rows it is made of
// (ServiceDiagnosis/*.qml) and the screens they open: LoadCellCalibrationScreen.qml, DiscCalibrationScreen.qml,
// Components/FactoryResetWizard.qml (the decompiled stock's application/resources/Qml/NgxUi/) [firmware].
// ServiceMenu.qml (the factory's, before the production line test), ServiceDiagnosisMenu.qml, ButtonTestMenu.qml and
// FactoryResetScreen.qml are not reached from it and are not ported.
//
// What the rows hold and do is the control program's, asked as ../../research/parts.md, "The control program's devices", says:
//   {"do":"setting","key":K,"value":V} (Menus::set_setting): Gbw.CalibrationCustomWeightEnable ("Use custom weight"),
//     Gbw.CalibrationCustomWeight in mg ("Custom weight", the control program's 400000 to 1099999),
//     Gbw.Sensitivity Low, Medium or High ("GbW Resolution"), Grinding.Agsa.LimitLower1um 5 to 99 ("DD lower Limit",
//     the stock's [5, 100) µm; the discs are taken within it on leaving the menus, as the control program does it).
//   {"do":"load_cell","disabled":B}   ServiceDiagLoadCellDisable: the load cell disabled or enabled again.
//   {"do":"loadcell_calibration","action":"start"|"stop"}   LoadCellCalibrationScreen; its progress in the state's
//     loadcell_calibration.state: WaitTara, WaitInsertWeight, WaitStableReference, Done, Failed.
//   {"do":"disc_calibration","action":A}   DiscCalibrationScreen: start and stop with the top button, step with close
//     at a turn, back, store and discard; its state in the state's disc_calibration (motor, overcurrent,
//     max_run_timeout, ask_store).
//   {"do":"disc_usage_reset"}   ServiceDiagDiscUsageTimeReset.
//   {"do":"factory_reset"}   FactoryResetWizard (updates.cpp).
// Read from the settings: Grinding.LoadCell.Disabled, Grinding.Agsa.LimitLower1um (µm, 5 when unset or outside
// [5, 100): ConfigManager::agsaLimitLower @0x2e679c, notes/burr-distance-2.md), System.Gbw3PointCalibrationEnabled;
// from the state: distance_um (its presence is agsaDdSensorConfig.ddSensorValid). A refusal shows on an ErrorPopup.
#include "menu.hpp"

#include <cstdio>

#include "editors.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

// The E64 WS's variant (SystemVariantManager): it has a load cell; isDevVersion is false on a release.
constexpr bool has_load_cell = true, is_dev_version = false;

const nlohmann::json& state_object(const MenuData& d, const char* key) {
    static const nlohmann::json none = nlohmann::json::object();
    const auto it = d.state.find(key);
    return it != d.state.end() && it->is_object() ? *it : none;
}

bool flag(const nlohmann::json& o, const char* key) { return o.value(key, false); }

// ConfigManager::gbwCalibrationCustomWeight: 1000000 mg unset, else within the control program's 400000 to 1099999.
constexpr long custom_least_mg = 400000, custom_most_mg = 1099999;
long custom_weight_mg(const nlohmann::json& st) {
    const std::string v = setting(st, "Gbw.CalibrationCustomWeight");
    if (v.empty()) return 1000000;
    return std::clamp(setting_ms(st, "Gbw.CalibrationCustomWeight"), custom_least_mg, custom_most_mg);
}

// ConfigManager::gbwSensitivity: the enum's key stored, Low (0) when unset or unknown.
int gbw_sensitivity(const nlohmann::json& st) {
    const std::string v = setting(st, "Gbw.Sensitivity");
    return v == "Medium" ? 1 : v == "High" ? 2 : 0;
}
const char* gbw_sensitivity_name(int i) { return i == 0 ? "Low" : i == 1 ? "Medium" : i == 2 ? "High" : "Unknown"; }

// ConfigManager::agsaLimitLower: Grinding.Agsa.LimitLower1um within [5, 100) µm, else 5.
long agsa_limit_lower(const nlohmann::json& st) {
    const long v = setting_ms(st, "Grinding.Agsa.LimitLower1um");
    return v >= 5 && v < 100 ? v : 5;
}

// A request the control program may refuse: false with an ErrorPopup saying why.
bool request(Menus& m, const nlohmann::json& r, long now) {
    const auto a = m.ask(r);
    if (a.value("ok", false)) {
        if (m.changed) m.changed();
        return true;
    }
    m.fail(a.value("error", "refused"), now);
    return false;
}

// A Text filling the screen within MARGINS, centred both ways, word-wrapped, as the service screens' labels are.
lv_obj_t* centred_text(lv_obj_t* root, const Font& f, const std::string& t, uint32_t colour, int margins) {
    lv_obj_t* l = coffee::text(root, f, t, colour);
    lv_obj_set_width(l, 480 - 2 * margins);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
    return l;
}

struct ServiceScreen : SettingsScreen {
    using SettingsScreen::SettingsScreen;
};

// ServiceDiagLoadCellCustomWeight.qml's info screen: three lines, each settingsEntryFont, centred, wrapping within
// 480 − 54 − 54, in a Column 10 apart centred on the screen; the knob's release opens the editor in its place; the top
// button leaves; the bottom button leaves the menus. Its range's ends floorTo("WeightG"): whole grams.
struct CustomWeightInfo : Menus::Page {
    using Page::Page;
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        lv_obj_t* column = box(root);
        lv_obj_set_size(column, 480 - 54 - 54, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(column, 10, 0);
        for (const auto& t : lines()) {
            lv_obj_t* l = coffee::text(column, s.settingsEntryFont, t);
            lv_obj_set_width(l, 480 - 54 - 54);
            lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        }
        lv_obj_align(column, LV_ALIGN_CENTER, 0, 0);
    }
    static std::vector<std::string> lines() {
        return {"1. Your custom weight should be 400g .. 1100g", "2. Weigh the custom weight on a calibrated scale",
                "3. Use the weighed value as your custom calib weight"};
    }
    void released(bool, long now) override {
        Menus& menus = m;
        const long mg = custom_weight_mg(menus.data().settings);
        menus.leave_screen(now);
        // EditQuantityScreen with cursorControl (HNG2-1650): every digit editable in the stock; here the last only,
        // as EditValueScreen ports it.
        menus.push(edit_quantity(menus, "Custom calibration weight", mg, custom_least_mg, custom_most_mg, weightMetric,
                                 [&menus](long raw, long at) { menus.set_setting("Gbw.CalibrationCustomWeight", raw, at); }),
                   now);
    }
    std::string text() const override {
        std::string t;
        for (const auto& l : lines()) t += l + "\n";
        return t;
    }
    ButtonConfiguration buttons;
};

// LoadCellCalibrationScreen.qml: one label centred on the screen right of a 50 px margin, its text and font by the
// state; the knob's release moves on from IDLE (to MOUNT_ADAPTER with System.Gbw3PointCalibrationEnabled, else
// startCalibration and TARA), from MOUNT_ADAPTER (startCalibration), and from DONE leaves; the control program's
// calibration state moves it on; the top button leaves (stopCalibration); the bottom button leaves the menus.
struct LoadCellCalibrationScreen : Menus::Page {
    using Page::Page;
    // onAboutToLeaveScreen (stopCalibration) and Component.onDestruction (setGbwAdcToWeightParamsToDefault(false)),
    // however it is left: the control program's stop does both.
    ~LoadCellCalibrationScreen() override { m.ask({{"do", "loadcell_calibration"}, {"action", "stop"}}); }
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        holder = box(root);
        lv_obj_set_pos(holder, 50, 0);
        lv_obj_set_size(holder, 430, 320);
        draw();
    }
    std::string label() const {
        if (state == "IDLE") return "Please remove\nportafilter from holder and\npress the rotary knob";
        if (state == "MOUNT_ADAPTER") return "Please mount\ncalibration adapter and\npress the rotary knob";
        if (state == "WAIT_FOR_REFERENCE") {
            char g[32];
            std::snprintf(g, sizeof g, "%.1fg", reference_mg / 1000.0);  // Helpers.toString_g(…, 1)
            return std::string("Please place the reference weight\n(") + g + ")";
        }
        if (state == "DONE") return "Calibration complete";
        return "Please wait";  // PLEASE_WAIT, TARA, GOT_REFERENCE
    }
    void draw() {
        lv_obj_clean(holder);
        const bool big = state != "IDLE" && state != "MOUNT_ADAPTER" && state != "WAIT_FOR_REFERENCE";
        lv_obj_t* l = coffee::text(holder, big ? s.mainMenuBigFont : s.settingsEntryFont, label(),
                                   state == "DONE" ? style::grindingSucceededColor : style::activeColor);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
        shown = state;
    }
    void start(long now) {
        // startCalibration: the control program weighs with the stock's default pair from then until the stop.
        if (m.ask({{"do", "loadcell_calibration"}, {"action", "start"}}).value("ok", false)) {
            state = "TARA";
            draw();
        } else {
            failed(now);
        }
    }
    void failed(long now) {
        state = "IDLE";
        draw();
        Menus& menus = m;
        menus.push(std::make_unique<ChoicePopUp>(menus, "Calibration failed", std::vector<std::string>{"Retry", "Cancel"}, -1,
                                                 [&menus](int i, long at) {
                                                     menus.leave_screen(at);
                                                     if (i == 1) menus.leave_screen(at);
                                                 },
                                                 true),
                   now);
    }
    void released(bool, long now) override {
        if (state == "IDLE") {
            if (setting(m.data().settings, "System.Gbw3PointCalibrationEnabled") == "true") {
                state = "MOUNT_ADAPTER";
                draw();
            } else {
                start(now);
            }
        } else if (state == "MOUNT_ADAPTER") {
            start(now);
        } else if (state == "DONE") {
            m.leave_screen(now);
        }
    }
    // The GrindingService's signals, as the control program's state gives them: calibrationWaitStableReference
    // (WaitInsertWeight, the reference to put on), calibrationGotStableReference (WaitStableReference, it lies
    // still), calibrationFinished (Done), calibrationFailed (Failed).
    void refresh(long now) override {
        const auto& c = state_object(m.data(), "loadcell_calibration");
        reference_mg = c.value("reference_mg", 0L);
        const std::string got = c.value("state", "");
        if (got != last) {
            last = got;
            if (got == "WaitInsertWeight") state = "WAIT_FOR_REFERENCE";
            else if (got == "WaitStableReference") state = "GOT_REFERENCE";
            else if (got == "Done") state = "DONE";
            else if (got == "Failed" && state != "IDLE" && state != "MOUNT_ADAPTER") return failed(now);
        }
        if (state != shown || state == "WAIT_FOR_REFERENCE") draw();
    }
    std::string text() const override { return "[" + state + "] " + label(); }
    ButtonConfiguration buttons;
    lv_obj_t* holder = nullptr;
    std::string state = "IDLE", shown, last;
    long reference_mg = 0;
};

// DiscCalibrationScreen.qml: the instructions (description), the distance at the bottom (ddDisplay), the calibration
// hint picture on the right, or a label in their place by the state; the top button grinds while held and drives the
// calibration's motor; a turn moves the discs one calibration step, closer for a turn up (offset < 0); the bottom
// button (Back) stops, then asks whether to store the calibration when the knob was turned, else leaves; a state
// other than Idle goes after 2 s (infoTimer), back to Idle, or leaves after a stored or aborted calibration. The menus
// stay open while the motor runs (menuObserverEnabled false).
//
// The top button's release (onTopButtonReleased, Menus::Page::top_released) stops the motor.
struct DiscCalibrationScreen : Menus::Page {
    using Page::Page;
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonGrindManually, icons::buttonBack);
        content = box(root);
        lv_obj_set_size(content, 480, 320);
        mover = image(root, s, icons::moveDiscsCloseSymbol, 12, 12);
        lv_obj_set_hidden(mover, true);
        draw();
    }
    const nlohmann::json& calib() const { return state_object(m.data(), "disc_calibration"); }
    struct Look {
        const char* label;
        uint32_t colour;
        bool description, dd, hint;
        const char* top;
    };
    Look look() const {
        const char* grind = icons::buttonGrindManually;
        if (state == "MaxMotorRunTimeout")
            return {"Maximum motor runtime exeeded!\nPlease restart after a short break.", style::errorColor, false, false, false, grind};
        if (state == "MotorOff") return {"Start motor before actuating AGSA!", style::warningColor, false, false, false, grind};
        if (state == "CalibrationConfirmed") return {"Disc distance calibration done!", style::activeColor, false, true, false, ""};
        if (state == "CalibrationAborted") return {"Calibration aborted and left unchanged!", style::activeColor, false, false, false, ""};
        if (state == "OvercurrentActive")
            return {"Not possible!\nOvercurrent detected!\nRestart motor and turn other direction!", style::errorColor, false, false, false, grind};
        return {nullptr, style::activeColor, true, true, true, grind};  // Idle
    }
    void draw() {
        lv_obj_clean(content);
        const Look l = look();
        set_image(buttons.top, s, l.top);
        if (l.label) centred_text(content, s.settingsEntryFont, l.label, l.colour, 55);
        if (l.description) {
            // The Column of Rows, centred in the screen less 55 all round; an icon 22 high after some lines.
            lv_obj_t* column = box(content);
            lv_obj_set_size(column, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
            const std::pair<const char*, const char*> lines[] = {
                {"1. Close hopper slide", nullptr},
                {"2. Grind until empty", icons::buttonGrindManually},
                {"3. Grind during step 4", icons::buttonGrindManually},
                {"4. Adjust until disc touch/noise", icons::moveDiscsCloseSymbol},
                {"5. Stop grinding & DD adjustment", nullptr},
                {"6. Press Back to set Calibration", icons::buttonBack}};
            for (const auto& [t, icon] : lines) {
                lv_obj_t* row = box(column);
                lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
                lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
                lv_obj_set_style_pad_column(row, 10, 0);
                coffee::text(row, s.settingsDiscCalibrationFont, t);
                if (icon) {
                    lv_obj_t* i = image(row, s, icon, 0, 0);
                    // height 22, PreserveAspectFit, from the 40 or 32 px icon
                    lv_image_set_scale(i, static_cast<uint32_t>(256 * 22 / (icon == icons::moveDiscsCloseSymbol ? 32 : 40)));
                    lv_obj_set_size(i, 22, 22);
                    lv_image_set_inner_align(i, LV_IMAGE_ALIGN_CENTER);
                }
            }
            lv_obj_align(column, LV_ALIGN_CENTER, 0, 0);
        }
        if (l.dd) {
            // ddDisplay: the disc distance icon at half opacity and the distance 5 after it, centred, 20 above the
            // bottom; Helpers.toString_um.
            const auto it = m.data().state.find("distance_um");
            char v[32];
            std::snprintf(v, sizeof v, "%.0f\xC2\xB5m", it != m.data().state.end() && it->is_number() ? it->get<double>() : 0.0);
            dd_text = v;
            lv_obj_t* row = box(content);
            lv_obj_set_size(row, LV_SIZE_CONTENT, 32);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(row, 5, 0);
            image(row, s, icons::screenDiscDistance, 0, 0, style::inactiveOpacity);
            coffee::text(row, s.settingsEntryFont, dd_text);
            lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -20);
        }
        if (l.hint) {
            lv_obj_t* hint = image(content, s, icons::discCalibration, 0, 0);
            lv_obj_align(hint, LV_ALIGN_RIGHT_MID, -10, 0);
        }
        shown = state;
    }
    void info(const std::string& st, long now) {
        state = st;
        info_until = now + 2000;
        if (st == "OvercurrentActive") rotate_counter = 0;
        draw();
    }
    void stop() { m.ask({{"do", "disc_calibration"}, {"action", "stop"}}); }
    void top(long now) override {
        if (look().top == icons::buttonGrindManually) {
            if (!request(m, {{"do", "disc_calibration"}, {"action", "start"}}, now)) return;
            running = true;
        }
    }
    void top_released(long) override {
        stop();
        running = false;
    }
    // Back: the motor stopped; with the knob turned (the control program's rotate_counter), "Store modified
    // calibration value?", else the screen goes. Yes stores (calibrateDdSensor), No discards.
    void bottom(long now) override {
        stop();
        running = false;
        const auto a = m.ask({{"do", "disc_calibration"}, {"action", "back"}});
        if (!a.value("ok", false) || !a.contains("disc_calibration") || !a["disc_calibration"].value("ask_store", false))
            return m.leave_screen(now);
        Menus& menus = m;
        DiscCalibrationScreen* self = this;
        menus.push(std::make_unique<ChoicePopUp>(menus, "Store modified calibration value?", std::vector<std::string>{"No", "Yes"}, -1,
                                                 [&menus, self](int i, long at) {
                                                     menus.leave_screen(at);
                                                     const bool stored = i == 1 && request(menus, {{"do", "disc_calibration"}, {"action", "store"}}, at);
                                                     if (!stored) menus.ask({{"do", "disc_calibration"}, {"action", "discard"}});
                                                     if (stored && self->ask_shift(at)) return;
                                                     self->info(stored ? "CalibrationConfirmed" : "CalibrationAborted", at);
                                                 },
                                                 true),
                   now);
    }
    // Ours, after a store that moved the zero [my decision, 2026-12-04]: whether every recipe moves with it, so that each
    // grinds where it did. Yes moves them (shift_recipes), No leaves them (keep_recipes); either way the discs then go
    // to the selected recipe's distance, and the calibration's done message shows. False when there is nothing to ask.
    bool ask_shift(long now) {
        const auto st = m.ask({{"get", "state"}});
        const auto& c = st.contains("disc_calibration") ? st["disc_calibration"] : nlohmann::json::object();
        if (!c.value("ask_shift", false)) return false;
        const int shift = c.value("shift_um", 0);
        const std::string by = (shift > 0 ? "-" : "+") + std::to_string(std::abs(shift)) + " µm";
        Menus& menus = m;
        DiscCalibrationScreen* self = this;
        auto answered = std::make_shared<bool>(false);
        auto popup = std::make_unique<ChoicePopUp>(menus, "Adjust all recipes by " + by + " to align with the new zero?", std::vector<std::string>{"No", "Yes"}, -1,
                                                   [&menus, self, answered](int i, long at) {
                                                       *answered = true;
                                                       menus.leave_screen(at);
                                                       request(menus, {{"do", "disc_calibration"}, {"action", i == 1 ? "shift_recipes" : "keep_recipes"}}, at);
                                                       self->info("CalibrationConfirmed", at);
                                                   },
                                                   true);
        // Left without an answer, by the top or the bottom button: No, so that the discs still go to the recipe.
        popup->about_to_leave = [&menus, answered] {
            if (!*answered) menus.ask({{"do", "disc_calibration"}, {"action", "keep_recipes"}});
        };
        menus.push(std::move(popup), now);
        return true;
    }
    // A turn: refused with the motor off and after an overcurrent, as the control program refuses it too. The
    // stock's configFailed (the AGSA's driver not configured) and grindingService.locked (the hopper off, "Motor
    // locked!") have no counterpart in our control program's state [open].
    void rotated(int offset, long now) override {
        const auto& c = calib();
        if (!flag(c, "motor")) return info("MotorOff", now);
        if (flag(c, "overcurrent")) return info("OvercurrentActive", now);
        ++rotate_counter;
        const bool close = offset < 0;
        set_image(mover, s, close ? icons::moveDiscsCloseSymbol : icons::moveDiscsOpenSymbol);
        lv_obj_set_hidden(mover, false);
        mover_until = now + 1000;  // agsaAnimationTimer
        const auto a = m.ask({{"do", "disc_calibration"}, {"action", "step"}, {"close", close}});
        // A step still running takes no other, and says nothing, as the stock's driveCalibrateStep restarts its own;
        // any other refusal is said in an ErrorPopup.
        if (!a.value("ok", false) && a.value("error", "") != "a step is running") m.fail(a.value("error", "refused"), now);
    }
    void refresh(long now) override {
        const auto& c = calib();
        const bool timeout = flag(c, "max_run_timeout");
        if (timeout && !was_timeout) {
            stop();
            running = false;
            info("MaxMotorRunTimeout", now);
            rotate_counter = 0;
        }
        was_timeout = timeout;
        if (mover_until >= 0 && now >= mover_until) {
            lv_obj_set_hidden(mover, true);
            mover_until = -1;
        }
        if (info_until >= 0 && now >= info_until) {
            info_until = -1;
            if (state == "CalibrationConfirmed" || state == "CalibrationAborted") return m.leave_screen(now);
            state = "Idle";
        }
        if (state != shown || look().dd) draw();
    }
    bool menu_observer() const override { return !running; }
    std::string text() const override {
        const Look l = look();
        return "[" + state + "] " + (l.label ? l.label : "1. Close hopper slide ... 6. Press Back to set Calibration") +
               (l.dd ? " | " + dd_text : "") + (rotate_counter ? " | turned " + std::to_string(rotate_counter) : "");
    }
    ButtonConfiguration buttons;
    lv_obj_t* content = nullptr;
    lv_obj_t* mover = nullptr;
    std::string state = "Idle", shown, dd_text;
    int rotate_counter = 0;
    bool running = false, was_timeout = false;
    long info_until = -1, mover_until = -1;
};

// ServiceDiagDiscUsageTimeReset.qml's done screen: its label alone, Back and Home; the knob's release or the top
// button leaves, the bottom button leaves the menus; it goes by itself after Style.successPopUpTimeout.
struct TimedLabel : Menus::Page {
    TimedLabel(Menus& m, std::string label, bool buttons_shown, const Font* font, std::function<void(long)> then, const char* ctx)
        : Page(m), label(std::move(label)), buttons_shown(buttons_shown), font(font), then(std::move(then)), ctx(ctx) {}
    void build() override {
        make_root();
        if (buttons_shown) buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        centred_text(root, font ? *font : s.settingsEntryFont, label, style::activeColor, 55);
    }
    void refresh(long now) override {
        if (start < 0) start = now;
        if (now - start >= style::successPopUpTimeout) finish(now);
    }
    void finish(long now) {
        const auto t = then;
        m.leave_screen(now);
        if (t) t(now);
    }
    void released(bool, long now) override {
        if (buttons_shown) m.leave_screen(now);
    }
    void top(long now) override {
        if (buttons_shown) m.leave_screen(now);
    }
    void bottom(long) override {
        if (buttons_shown) m.leave_menu();
    }
    std::string text() const override { return label; }
    ButtonConfiguration buttons;
    std::string label;
    bool buttons_shown;
    const Font* font;
    std::function<void(long)> then;
    const char* ctx;
    long start = -1;
};

void service_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const MenuData& d = m.data();
    const auto& st = d.settings;
    const bool load_cell_disabled = setting(st, "Grinding.LoadCell.Disabled") == "true";
    // ServiceMenuHsgService.qml asks config.loadcellDisabled, a property ConfigManager does not have (its metadata
    // names loadCellDisabled): undefined, so "Use custom weight", "Calibrate" and "GbW Resolution" show whatever the
    // setting; ServiceDiagLoadCellCustomWeight.qml asks loadCellDisabled, rightly.
    const bool custom_enable = m.may(access::CalibrateLoadCell) && has_load_cell;
    const bool custom_enabled = setting(st, "Gbw.CalibrationCustomWeightEnable") == "true";
    const bool custom_value = m.may(access::CalibrateLoadCell) && custom_enabled && !load_cell_disabled && has_load_cell;
    const bool calibrate = has_load_cell && m.may(access::CalibrateLoadCell);
    const bool resolution = m.may(access::ChangeGbwSensitivity) && has_load_cell;
    const bool disable = m.may(access::ChangeDisableLoadCell) && has_load_cell;
    const bool current_weight = is_dev_version && has_load_cell;
    if (custom_enable || custom_value || calibrate || resolution || disable || current_weight) p.add<SettingsHeadline>("Load Cell");
    if (custom_enable)
        p.add<SettingToggle>("Use custom weight", custom_enabled).clicked = [&m, custom_enabled](long now) {
            if (m.set_setting("Gbw.CalibrationCustomWeightEnable", !custom_enabled, now)) m.refresh(now);
        };
    if (custom_value)
        p.add<SettingControl>("Custom weight", format(custom_weight_mg(st), weightMetric)).clicked = [&m](long now) {
            m.push(std::make_unique<CustomWeightInfo>(m), now);
        };
    if (calibrate)
        p.add<SettingControl>("Calibrate", "", icons::menuSubMenuArrow).clicked = [&m](long now) {
            m.push(std::make_unique<LoadCellCalibrationScreen>(m), now);
        };
    if (resolution) {
        const int sens = gbw_sensitivity(st);
        p.add<SettingControl>("GbW Resolution", gbw_sensitivity_name(sens)).clicked = [&m, sens](long now) {
            m.push(std::make_unique<ChoicePopUp>(
                       m, "GbW Resolution", std::vector<std::string>{"Low", "Medium", "High"}, sens,
                       [&m](int i, long at) {
                           m.leave_screen(at);
                           m.set_setting("Gbw.Sensitivity", gbw_sensitivity_name(i), at);
                       },
                       false, sens),
                   now);
        };
    }
    if (disable)
        p.add<SettingToggle>("Disable Load Cell", load_cell_disabled).clicked = [&m, load_cell_disabled](long now) {
            if (load_cell_disabled) {
                if (request(m, {{"do", "load_cell"}, {"disabled", false}}, now)) m.refresh(now);
                return;
            }
            m.push(std::make_unique<ChoicePopUp>(
                       m, "Disabling the load cell will remove GbW recipe data. Do you want to continue?",
                       std::vector<std::string>{"No", "Yes"}, -1,
                       [&m](int i, long at) {
                           m.leave_screen(at);
                           if (i == 1) request(m, {{"do", "load_cell"}, {"disabled", true}}, at);
                       },
                       true),
                   now);
        };
    // Current Weight: isDevVersion only.

    const bool dd_sensor_valid = d.state.contains("distance_um") && d.state["distance_um"].is_number();
    const bool dd_calibrate = dd_sensor_valid && m.may(access::CalibrateDiscDistance);
    const bool limit_lower = m.may(access::CalibrateDiscDistance);
    if (dd_calibrate || limit_lower) p.add<SettingsHeadline>("Grindsize Adjustment");
    if (dd_calibrate)
        p.add<SettingControl>("Calibrate Disc Distance", "", icons::menuSubMenuArrow).clicked = [&m](long now) {
            m.push(std::make_unique<DiscCalibrationScreen>(m), now);
        };
    if (limit_lower) {
        const long lower = agsa_limit_lower(st);
        // RecipeValueScreen with the disc distance icon, in the stock; here EditQuantityScreen, the menus' editor of a
        // quantity, until recipes.cpp's RecipeValueScreen is shared. Its range: [5, 100) µm.
        p.add<SettingControl>("DD lower Limit", format(lower, ddMetric)).clicked = [&m, lower](long now) {
            m.push(edit_quantity(m, "DD lower Limit", lower, 5, 99, ddMetric,
                                 [&m](long raw, long at) { m.set_setting("Grinding.Agsa.LimitLower1um", raw, at); }),
                   now);
        };
    }

    const bool reset = m.may(access::FactoryReset), disc_usage = m.may(access::ResetDiscUsageTime);
    if (reset || disc_usage) p.add<SettingsHeadline>("Reset");
    if (reset)
        p.add<SettingControl>("Factory Reset", "", icons::menuSubMenuArrow).clicked = [&m](long now) { factory_reset(m, now, false); };
    if (disc_usage)
        p.add<SettingControl>("Reset Disc Usage", "", icons::menuSubMenuArrow).clicked = [&m](long now) {
            m.push(std::make_unique<ChoicePopUp>(
                       m, "Reset Disc Usage?", std::vector<std::string>{"No", "Yes"}, -1,
                       [&m](int i, long at) {
                           m.leave_screen(at);
                           if (i != 1 || !request(m, {{"do", "disc_usage_reset"}}, at)) return;
                           m.push(std::make_unique<TimedLabel>(m, "Reset of disc usage counter was done!", true, nullptr, nullptr,
                                                               "ServiceMenu"),
                                  at);
                       },
                       true),
                   now);
        };

    // WiFi chip status, its Flash Chip, shows while espFlashHandler.flashBlocked: the radio module's automatic flash
    // failed more than twice (notes/radio-module.md). Ours never flashes the module (../../research/parts.md, "The control
    // program's devices"), so it never shows.
}

}  // namespace

void Menus::open_service(long now_ms) { push(std::make_unique<ServiceScreen>(*this, service_menu), now_ms); }

}  // namespace coffee
