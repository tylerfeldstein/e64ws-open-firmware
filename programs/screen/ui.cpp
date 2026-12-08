#include "ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "../grinding/time-adjustment.hpp"
#include "screens.hpp"
#include "wizards.hpp"

namespace coffee {

namespace {

constexpr double pi = 3.14159265358979323846;
// MainScreen.qml's setupWizardReminderTimer: the setup wizard again 48 hours after a "Remind me" [firmware].
constexpr long setup_reminder_ms = 48L * 60 * 60 * 1000;

void set_font(lv_obj_t* label, const Font& f) {
    lv_obj_set_style_text_font(label, f.face, 0);
    lv_obj_set_style_text_letter_space(label, f.spacing, 0);
}

void set_text(lv_obj_t* label, const std::string& t) {
    if (std::string(lv_label_get_text(label)) != t) lv_label_set_text(label, t.c_str());
}

lv_obj_t* rect(lv_obj_t* parent, int x, int y, int w, int h, uint32_t colour) {
    lv_obj_t* r = box(parent);
    lv_obj_set_pos(r, x, y);
    lv_obj_set_size(r, w, h);
    lv_obj_set_style_bg_color(r, lv_color_hex(colour), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    return r;
}

// An Image whose width and height are set: the file scaled to them.
void stretch(lv_obj_t* img, int w, int h) {
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_set_size(img, w, h);
}

double number(const nlohmann::json& j, const char* key, double otherwise) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : otherwise;
}

std::string text_of(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}

bool active(const nlohmann::json& r) {
    const auto it = r.find("active");
    if (it == r.end()) return false;
    if (it->is_boolean()) return it->get<bool>();
    return it->is_number() && it->get<double>() != 0;
}

bool setting_on(const MenuData& d, const char* key) { return setting(d.settings, key) == "true"; }

// MainValue.qml's states: display.x and smallSize by "s" + the integer's digits + the fraction's; any other 248 and
// not small. A state that does not set smallSize leaves its default, false.
void display_state(std::size_t big, std::size_t fraction, int& x, bool& small) {
    struct S {
        std::size_t big, fraction;
        int x;
        bool small;
    };
    static constexpr S table[] = {{0, 0, 180, false}, {1, 0, 212, false}, {2, 0, 243, false}, {3, 0, 250, true},
                                  {2, 1, 276, false}, {3, 1, 290, true},  {1, 2, 226, false}, {2, 2, 263, true},
                                  {3, 2, 270, true},  {1, 3, 212, false}, {2, 3, 243, true},  {3, 3, 250, true}};
    x = 248, small = false;
    for (const auto& s : table)
        if (s.big == big && s.fraction == fraction) x = s.x, small = s.small;
}

// The rotary's path (RecipeRotary.qml's PathView): a PathAngleArc from 0° sweeping −360°, centred on (156, 160),
// 130 × 116; 8 items on it, the current one at 0.5 of it, the next ones after it. Item K away from the current one:
// its centre.
void path_point(double k, double& x, double& y) {
    const double angle = -2 * pi * (0.5 + k / 8);
    x = 156 + 130 * std::cos(angle);
    y = 160 + 116 * std::sin(angle);
}

void rotary_step(void* ui, int32_t v);

}  // namespace

// ---- MainValue. ----

void MainValueView::build(lv_obj_t* parent, const Style& s) {
    style = &s;
    big = coffee::text(parent, s.mainValueBigSize1Font, "", style::mainValueColor);
    fraction = coffee::text(parent, s.mainValueSmallSize1Font, "", style::mainValueColor);
    unit = coffee::text(parent, s.mainValueUnitSize1Font, "", style::mainValueColor);
    lv_obj_set_style_opa(unit, style::mainValueUnitOpacity, 0);
}

// impl.value: Math.round(initialValue / step) × step, step the resolution over 10^decimals; bigDecimals: the value over
// the resolution, floored (over ten times it with no decimals), "" when 0 with no decimals; smallDecimals: the rest
// over the step, padded to the decimals. The integer right-aligned at display.x on baseline 230 (210 small); the
// fraction "." + its digits at display.x + 14 on baseline 160; the unit at the fraction's left, or with no decimals
// right of the editing digit's place (display.x + 14 − 5 + the width of "8"), on the integer's baseline, at
// mainValueUnitOpacity.
void MainValueView::set(long initial, long resolution, int decimals, const std::string& unit_text) {
    const Style& s = *style;
    const long step = std::max(1L, resolution / power10(decimals));
    const long value = static_cast<long>(std::floor(static_cast<double>(initial) / static_cast<double>(step) + 0.5)) * step;
    const bool has = decimals > 0;
    const long whole = static_cast<long>(has ? std::floor(static_cast<double>(value) / static_cast<double>(resolution))
                                             : std::floor(static_cast<double>(value) / static_cast<double>(resolution) / 10));
    const std::string big_text = has || whole > 0 ? std::to_string(whole) : "";
    std::string small_text;
    if (has) {
        small_text = std::to_string(static_cast<long>(std::floor(std::fmod(static_cast<double>(value), static_cast<double>(resolution)) / step)));
        while (static_cast<int>(small_text.size()) < decimals) small_text = "0" + small_text;
    }
    display_state(big_text.size(), small_text.size(), x, small);
    const Font& bf = small ? s.mainValueBigSize2Font : s.mainValueBigSize1Font;
    const Font& ff = small ? s.mainValueSmallSize2Font : s.mainValueSmallSize1Font;
    const Font& uf = small ? s.mainValueUnitSize2Font : s.mainValueUnitSize1Font;
    const int baseline = small ? 210 : 230;
    set_font(big, bf);
    set_text(big, big_text);
    place_by_baseline(big, bf, x - advance_width(bf, big_text), baseline);
    set_font(fraction, ff);
    set_text(fraction, "." + small_text);
    place_by_baseline(fraction, ff, x + 14, 160);
    lv_obj_set_hidden(fraction, !has);
    set_font(unit, uf);
    set_text(unit, unit_text);
    place_by_baseline(unit, uf, has ? x + 14 : x + 14 - 5 + advance_width(bf, "8"), baseline);
    shown = big_text + (has ? "." + small_text : "") + unit_text;
}

void MainValueView::set_hidden(bool hidden) {
    for (auto* o : {big, fraction, unit}) lv_obj_set_hidden(o, hidden);
    if (!hidden) lv_obj_set_hidden(fraction, shown.find('.') == std::string::npos);
}

// ---- The screen. ----

nlohmann::json Ui::ask(const nlohmann::json& request) {
    asked.push_back(request.dump());
    return ask_ ? ask_(request) : nlohmann::json{{"ok", false}};
}

// What a press asks of the grinding service. A refusal shows nothing, as the stock's grinding service shows nothing;
// its alerts pop up instead (AlertManager::grindAttempt).
void Ui::button(const char* name, const char* event) { ask({{"do", "button"}, {"name", name}, {"event", event}}); }

int Ui::count() const { return active_count() + (detection_entry_ ? 1 : 0); }

int Ui::selected() const {
    const auto it = state_.find("selected_recipe");
    return it != state_.end() && it->is_number_integer() ? it->get<int>() : -1;
}

const nlohmann::json* Ui::recipe(int index) const {
    if (!data_.recipes.is_array()) return nullptr;
    for (const auto& r : data_.recipes)
        if (r.is_object() && number(r, "recipe_index", -1) == index) return &r;
    return nullptr;
}

// pfDetectionIndicator's: a recipe detected (detectedRecipeIndex ≥ 0) with the detection selected; a known portafilter
// (detectedPortafilterIndex ≥ 0); hasUnknownPortafilter.
bool Ui::recipe_detected() const {
    const auto pf = state_.find("portafilter");
    if (pf == state_.end() || !pf->is_object()) return false;
    return selected() == -1 && text_of(*pf, "state") == "Recipe" && number(*pf, "recipe", -1) >= 0;
}

bool Ui::known_portafilter() const {
    const auto pf = state_.find("portafilter");
    return pf != state_.end() && pf->is_object() && number(*pf, "index", -1) >= 0;
}

bool Ui::unknown_portafilter() const {
    const auto pf = state_.find("portafilter");
    return pf != state_.end() && pf->is_object() && text_of(*pf, "state") == "Unknown";
}

int Ui::focus() const {
    if (popups_->open()) return 1000000 + popups_->focus();
    if (menus_->open()) return menus_->focus();
    return grind_shown_ ? 1 : 0;
}

bool Ui::grind_start_allowed() const {
    if (popups_->open()) return (popup_flags_ & 0x80u) != 0;  // AlertDetailsScreen's StateInterface: AllowsGrindTrigger
    return popups_count_ == 0 && !menus_->open();
}

void Ui::build(lv_obj_t* screen) {
    lv_obj_set_style_bg_color(screen, lv_color_hex(style::backgroundColor), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    const Style& s = style_;

    // MainScreen.qml's content, in its order.
    buttons_.build(screen, s, nullptr, icons::buttonMenu, nullptr);
    button_icons_ = {nullptr, icons::buttonMenu, nullptr};
    value_.build(screen, s);

    // pfDetectionIndicator: x 56, 368 × 320; the images centred, PFDetection-320 being 110 × 320.
    pf_ = box(screen);
    lv_obj_set_pos(pf_, 56, 0);
    lv_obj_set_size(pf_, 368, 320);
    pf_blurred_ = image(pf_, s, icons::portafilterDetectionBlurred, (368 - 110) / 2, 0);
    pf_plain_ = image(pf_, s, icons::portafilterDetection, (368 - 110) / 2, 0);
    pf_tinted_ = image(pf_, s, icons::portafilterDetection, (368 - 110) / 2, 0, style::full, style::pfDetectResultColor);
    pf_title_ = coffee::text(pf_, s.recipeSettingBigUnitFont, "Portafilter\nDetection");
    lv_obj_set_width(pf_title_, 368);
    lv_obj_set_style_text_align(pf_title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(pf_title_, LV_ALIGN_LEFT_MID, 0, 0);
    pf_number_ = coffee::text(pf_, s.mainBigPortafilterFont, "");
    lv_obj_set_width(pf_number_, 368);
    lv_obj_set_style_text_align(pf_number_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(pf_number_, LV_ALIGN_LEFT_MID, 0, 0);
    // The unknown one's Column, centred 19 above the middle: the warning in warningColor, "Unknown" under it.
    pf_unknown_ = box(pf_);
    lv_obj_set_flex_flow(pf_unknown_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(pf_unknown_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_size(pf_unknown_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_t* warning = image(pf_unknown_, s, icons::warning, 0, 0, style::full, style::warningColor);
    lv_obj_set_size(warning, 80, 80);
    coffee::text(pf_unknown_, s.recipeSettingBigUnitFont, "Unknown", style::warningColor);
    lv_obj_align(pf_unknown_, LV_ALIGN_CENTER, 0, -19);

    // DiscDistanceBar, 480 × 16 at the top.
    bar_back_ = image(screen, s, icons::mainMenuDddBarBackground, 0, 0);
    bar_front_clip_ = box(screen);
    lv_obj_set_pos(bar_front_clip_, 0, 0);
    lv_obj_set_size(bar_front_clip_, 0, 16);
    image(bar_front_clip_, s, icons::mainMenuDddBarForeground, 0, 0);
    bar_target_ = rect(screen, 0, 0, 2, 16, style::agsaTargetDdColor);
    bar_current_ = rect(screen, 0, 0, 2, 16, style::agsaCurrentDdColor);
    bar_left_ = image(screen, s, icons::mainMenuDddBarLeftOvershoot, 0, 0);
    bar_right_ = image(screen, s, icons::mainMenuDddBarRightOvershoot, 480 - 14, 0);
    // moveAnimationArrows: barNum (480 / 25 + 2, an int: 21) chevrons 25 apart, each a Canvas 16 × 16, its stroke 2 px
    // in discBarForeground, growing with its index, all moving 25 px a second along the move, at opacity 0 while still.
    arrows_ = box(screen);
    lv_obj_set_size(arrows_, 480, 16);
    lv_obj_set_overflow_visible(arrows_, true);
    lv_obj_set_style_opa(arrows_, LV_OPA_TRANSP, 0);
    constexpr int bars = 480 / 25 + 2;
    arrow_points_.resize(bars);
    for (int i = 0; i < bars; ++i) {
        lv_obj_t* l = lv_line_create(arrows_);
        lv_obj_set_pos(l, i * 25, 0);
        lv_obj_set_size(l, 16, 16);
        lv_obj_set_style_line_width(l, 2, 0);
        lv_obj_set_style_line_color(l, lv_color_hex(style::discBarForeground), 0);
        arrow_lines_.push_back(l);
    }

    // DiscDistanceInformation, 480 × 56 under the bar.
    lv_obj_t* info = box(screen);
    lv_obj_set_pos(info, 0, 16);
    lv_obj_set_size(info, 480, 56);
    dd_icon_ = image(info, s, icons::discDistanceSymbol, 196, 12);
    dd_value_ = coffee::text(info, s.mainHeaderFooterValueFont, "", style::agsaCurrentDdColor);
    dd_unit_ = coffee::text(info, s.mainHeaderFooterUnitFont, " \xC2\xB5m", style::agsaCurrentDdColor);
    dd_target_value_ = coffee::text(info, s.mainHeaderFooterValueFont, "", style::agsaTargetDdColor);
    dd_target_unit_ = coffee::text(info, s.mainHeaderFooterUnitFont, " \xC2\xB5m", style::agsaTargetDdColor);

    // selectableRecipes: the rotary at the right, 128 wide, and its rounded indicator.
    selectable_ = box(screen);
    lv_obj_set_size(selectable_, 480, 320);
    lv_obj_set_overflow_visible(selectable_, true);
    rotary_ = box(selectable_);
    lv_obj_set_pos(rotary_, 480 - 128, 0);
    lv_obj_set_size(rotary_, 128, 320);
    lv_obj_set_overflow_visible(rotary_, true);
    // portafilterDetectionResultRecipe: the detected recipe alone, in pfDetectResultColor.
    detected_ = box(screen);
    lv_obj_set_size(detected_, 480, 320);
    lv_obj_set_hidden(detected_, true);

    // StatusIndicator, 56 high at the bottom: its centred Row (draw_status); of the stock's, only the load cell's.
    status_ = box(screen);
    lv_obj_set_pos(status_, 0, 320 - 56);
    lv_obj_set_size(status_, 480, 56);
    load_cell_ = image(status_, s, icons::loadCellDisabled, (480 - 32 - 10) / 2, (56 - 32) / 2, style::inactiveOpacity);
    stretch(load_cell_, 32, 32);
    // Ours, not the stock's: the Wendougee Data S's link (../ares/), with the stock's icon of its own machine link,
    // Connected-32px, as M2mLinkProgressIndicator.qml tints it [firmware]; and the adjustment the machine last asked
    // after a shot, MoveDiscsClose finer or MoveDiscsOpen coarser, and the change in µm, as the header shows a
    // distance, not the machine's steps [my decision, 2026-12-05].
    link_icon_ = image(status_, s, icons::recipeConnectedWhite, 0, (56 - 32) / 2, style::inactiveOpacity);
    stretch(link_icon_, 32, 32);
    adjust_icon_ = image(status_, s, icons::moveDiscsCloseSymbol, 0, (56 - 32) / 2);
    stretch(adjust_icon_, 32, 32);
    adjust_size_ = coffee::text(status_, s.mainHeaderFooterValueFont, "");
    adjust_unit_ = coffee::text(status_, s.mainHeaderFooterUnitFont, " \xC2\xB5m");

    // Ours, not the stock's [my decision, 2026-12-06]: the selected recipe's name (recipe_title) on one line in the strip under
    // MainRecipeValue, which the stock leaves empty, in the stock's settingsEntrySmallFont and the value's unit's colour
    // and opacity; right-aligned to end name_gap left of the next recipe's RecipeIcon in the rotary, so that 16 wide
    // characters (231 px) fit between the screen's left buttons and it, and above the StatusIndicator's icons.
    name_ = coffee::text(screen, s.settingsEntrySmallFont, "", style::mainValueColor);
    lv_obj_set_style_opa(name_, style::mainValueUnitOpacity, 0);
    lv_obj_set_hidden(name_, true);

    // GrindScreen.qml, a screen of its own over the main screen.
    grind_ = box(screen);
    lv_obj_set_size(grind_, 480, 320);
    lv_obj_set_style_bg_color(grind_, lv_color_hex(style::backgroundColor), 0);
    lv_obj_set_style_bg_opa(grind_, LV_OPA_COVER, 0);
    circle_ = box(grind_);
    lv_obj_set_style_radius(circle_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(circle_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(circle_, lv_color_hex(style::grindingProcessColor), 0);
    grind_buttons_.build(grind_, s, nullptr, icons::buttonHome, nullptr);
    grind_icons_ = {nullptr, icons::buttonHome, nullptr};
    grind_value_.build(grind_, s);
    // greenNote: 96 narrower than the screen, centred, wrapping, 4 above the bottom.
    green_note_ = coffee::text(grind_, s.settingsEntryFont, "Remove portafilter only when screen is green");
    lv_obj_set_width(green_note_, 480 - 96);
    lv_obj_set_style_text_align(green_note_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(green_note_, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_set_hidden(grind_, true);

    menus_->build(screen);   // the menus: a screen of the main screen's, in front of it
    popups_->build(screen);  // PopupScreen, in front of everything
    draw_rotary_items();
    draw_main();
    draw_header();
    draw_detection();

    // PopupScreen.qml's standby pop-up, of the highest priority, over the alert pop-ups too: black, the whole panel,
    // the text "Standby Screen" in white, recipeSettingBigUnitFont, centred [firmware] (application-and-screens.md 5.1).
    standby_screen_ = box(screen);
    lv_obj_set_size(standby_screen_, 480, 320);
    lv_obj_set_style_bg_color(standby_screen_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(standby_screen_, LV_OPA_COVER, 0);
    lv_obj_center(coffee::text(standby_screen_, style_.recipeSettingBigUnitFont, "Standby Screen", 0xFFFFFF));
    lv_obj_set_hidden(standby_screen_, true);
    // setActive's effects: the backlight out (setPowerEnabled(!on)), the nozzle light's standby pattern (startStandby,
    // stopStandby: the control program's, which owns the radio module), the pop-up.
    standby_.changed = [this](bool on) {
        lv_obj_set_hidden(standby_screen_, !on);
        if (on) lv_obj_move_foreground(standby_screen_);
        if (backlight_on) backlight_on(!on);
        ask({{"do", "light"}, {"action", on ? "standby_start" : "standby_stop"}});
    };
    // BrightnessManager for the Display Brightness screen (settings.cpp): a level shown at once, the stored one again,
    // a level stored.
    menus_->set_brightness = [this](int level) {
        if (brightness) brightness(level);
    };
    menus_->reload_brightness = [this] {
        if (brightness) brightness(stored_level_ < 0 ? backlight_most : stored_level_);
    };
    menus_->store_brightness = [this](int level) { stored_level_ = level; };
}

bool Ui::standby_shown() const { return standby_screen_ && !lv_obj_is_hidden(standby_screen_); }

// What the screen program takes from the settings itself: the backlight's stored level (reloadBrightness, at the
// start and whenever another changes it), the standby time (setStandbyTime), the time zone (TZ, for the clock the
// screens show), and MainScreen's start of the setup wizard.
void Ui::follow_settings(long now_ms) {
    const auto& s = data_.settings;
    if (!s.is_object() || s.empty()) return;
    const std::string level = setting(s, "System.Brightness.Backlight");
    if (const int l = stored_brightness(level.empty() ? std::nullopt : std::optional<std::string>(level)); l != stored_level_) {
        stored_level_ = l;
        if (brightness) brightness(l);
    }
    if (const long t = setting_ms(s, "Standby.ActivationTimeSec"); t > 0 && t != standby_.time_s()) standby_.set_time(t, now_ms);
    std::string zone = setting(s, "timezoneId");
    if (zone.empty()) zone = "UTC";
    if (zone != zone_) {
        zone_ = zone;
        setenv("TZ", (":" + zone).c_str(), 1);
        tzset();
    }
    // Component.onCompleted: the setup wizard while System.SetupWizard.State is NotRun (unset reads NotRun); the
    // production line test before it is the factory's, done on every grinder that left it [firmware].
    const std::string wizard = setting(s, "System.SetupWizard.State");
    if (!wizard_checked_) {
        wizard_checked_ = true;
        if ((wizard.empty() || wizard == "NotRun") && !menus_->open() && !grind_shown_)
            open_setup_wizard(*menus_, now_ms, false, [this](long at) { remind_ms_ = at + setup_reminder_ms; });
    }
    // reminderNeededAndPossible: once the 48 hours are over, with no screen open.
    if (remind_ms_ >= 0 && now_ms >= remind_ms_ && !menus_->open() && !grind_shown_) {
        remind_ms_ = -1;
        open_setup_wizard(*menus_, now_ms, false, [this](long at) { remind_ms_ = at + setup_reminder_ms; });
    }
}

void Ui::set_recipes(const nlohmann::json& recipes, bool detection_entry) {
    data_.recipes = recipes;
    // RecipeRotary.activeRecipes: the active ones of the recipe list, in its order.
    active_.clear();
    std::string sig = detection_entry ? "d" : "-";
    if (recipes.is_array())
        for (const auto& r : recipes)
            if (r.is_object() && active(r)) {
                active_.push_back(r);
                sig += "|" + std::to_string(static_cast<long>(number(r, "recipe_index", -1))) + recipe_icon_name(r) + "|" + text_of(r, "name");
            }
    const bool lost_detection = detection_entry_ && !detection_entry;
    detection_entry_ = detection_entry;
    // onPortafilterDetectionChanged: the detection gone while selected, the first entry.
    if (lost_detection && selected() < 0 && !active_.empty()) {
        index_ = 0;
        ask({{"do", "select"}, {"recipe", static_cast<long>(number(active_[0], "recipe_index", -1))}});
    }
    if (sig != drawn_recipes_ && rotary_) {
        drawn_recipes_ = sig;
        follow_selection();
        draw_rotary_items();
        draw_main();
    }
}

// onRecipeIndexChanged: the entry of the selected recipe; −1 the detection's place, after the recipes.
void Ui::follow_selection() {
    int index = active_count();
    if (const int sel = selected(); sel >= 0)
        for (int i = 0; i < active_count(); ++i)
            if (number(active_[static_cast<std::size_t>(i)], "recipe_index", -1) == sel) index = i;
    if (index != index_) rotate_to(index, true);
}

namespace {

void rotary_step(void* ui, int32_t v) { static_cast<Ui*>(ui)->turn_step(v); }

}  // namespace

void Ui::rotate_to(int index, bool animate) {
    index_ = index;
    lv_anim_delete(this, rotary_step);
    if (selectable_) draw_rounded_indicator(selectable_, arcs_, index_, count());
    if (!animate || !rotary_) {
        place_rotary(index);
        return;
    }
    // Behavior on offset: 300 ms, Easing.OutBack.
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, this);
    lv_anim_set_exec_cb(&a, rotary_step);
    lv_anim_set_values(&a, static_cast<int32_t>(std::lround(position_ * 1000)), index * 1000);
    lv_anim_set_duration(&a, 300);
    lv_anim_set_path_cb(&a, out_back);
    lv_anim_start(&a);
}

void Ui::turn_step(int32_t v) { place_rotary(v / 1000.0); }

// The rotary's items, each a RecipeIcon or the detection's image, normalSize the current one, the others shrunk and at
// inactiveOpacity, in the rotary's colour.
void Ui::draw_rotary_items() {
    if (!rotary_) return;
    for (auto* o : items_) lv_obj_delete(o);
    items_.clear();
    drawn_current_ = static_cast<int>(std::lround(position_));
    for (int i = 0; i < count(); ++i) {
        const bool current = i == drawn_current_;
        lv_obj_t* item = box(rotary_);
        lv_obj_set_overflow_visible(item, true);
        if (i < active_count()) {
            recipe_icon_of(item, style_, active_[static_cast<std::size_t>(i)], current, style::activeColor, 0, 0);
            lv_obj_set_size(item, current ? 89 : 56, current ? 80 : 50);
        } else {
            lv_obj_t* img = image(item, style_, icons::recipePortafilterDetection, 0, 0);
            stretch(img, current ? 80 : 50, current ? 80 : 50);
            lv_obj_set_size(item, current ? 80 : 50, current ? 80 : 50);
        }
        lv_obj_set_style_opa(item, current ? style::full : style::inactiveOpacity, 0);
        items_.push_back(item);
    }
    place_rotary(position_);
    draw_rounded_indicator(selectable_, arcs_, index_, count());
}

void Ui::place_rotary(double position) {
    position_ = position;
    if (static_cast<int>(std::lround(position)) != drawn_current_ && rotary_) return draw_rotary_items();
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const double k = i - position;
        lv_obj_t* item = items_[static_cast<std::size_t>(i)];
        // pathItemCount 8: the items from 4 before the current one to 3 after it.
        if (k < -4 || k >= 4) {
            lv_obj_set_hidden(item, true);
            continue;
        }
        double x, y;
        path_point(k, x, y);
        // Its size as drawn (LVGL's own is known only after its layout): RecipeIcon's 89 × 80 or 56 × 50, the
        // detection's image 80 or 50 square.
        const bool normal = i == drawn_current_;
        const int w = i < active_count() ? (normal ? 89 : 56) : (normal ? 80 : 50), h = normal ? 80 : 50;
        lv_obj_set_pos(item, static_cast<int>(std::lround(x - w / 2.0)), static_cast<int>(std::lround(y - h / 2.0)));
        lv_obj_set_hidden(item, false);
    }
}

// ScrollIndicator.qml's circularIndicator: arcs of radius 55, 2 wide, centred on the indicator's right edge, the
// screen's (480, 160); a segment an entry, 17° with 5° between, from the inverted index (count − current − 1), the
// active one centred on 180° and whole, the others at inactiveOpacity; at most 10, from 5 before the active one.
// Qt's canvas angles run clockwise from 3 o'clock, as LVGL's; LVGL's are whole degrees, so the half degree of
// activeSegmentOffset is rounded.
void Ui::draw_rounded_indicator(lv_obj_t* parent, std::vector<lv_obj_t*>& arcs, int current, int n) {
    for (auto* a : arcs) lv_obj_delete(a);
    arcs.clear();
    const int active_segment = n - current - 1;
    const int min_offset = std::max(active_segment - 5, 0);
    const int max_offset = std::min(n, min_offset + 10);
    const double offset = 180 - (active_segment - min_offset) * 22 - 22 / 2.0 + 5 / 2.0;
    for (int i = min_offset; i < max_offset; ++i) {
        const double start = offset + (i - min_offset) * 22;
        lv_obj_t* a = lv_arc_create(parent);
        lv_obj_remove_style_all(a);
        lv_obj_set_clickable(a, false);
        lv_obj_set_size(a, 2 * 55 + 2, 2 * 55 + 2);
        lv_obj_set_pos(a, 480 - 56, 160 - 56);
        lv_arc_set_bg_angles(a, static_cast<lv_value_precise_t>(std::lround(start)), static_cast<lv_value_precise_t>(std::lround(start + 17)));
        lv_obj_set_style_arc_width(a, 2, LV_PART_MAIN);
        lv_obj_set_style_arc_color(a, lv_color_hex(style::activeColor), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(a, i == active_segment ? style::full : style::inactiveOpacity, LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(a, false, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_INDICATOR);
        arcs.push_back(a);
    }
}

// MainScreen.qml's ButtonConfiguration, MainRecipeValue, the StatusIndicator and the detected recipe's rotary.
void Ui::draw_main() {
    if (!rotary_) return;
    const int sel = selected();
    const nlohmann::json* r = recipe(sel);
    // topButtonSource: grind by hand with a recipe selected, else add the unknown portafilter; bottomButtonSource by
    // the alerts' urgency; rotaryButtonSource: Edit with a recipe selected.
    const int urgency = static_cast<int>(number(state_, "alert_urgency", 0));
    const std::array<const char*, 3> want{sel >= 0 ? icons::buttonGrindManually : unknown_portafilter() ? icons::buttonAddPortafilter : nullptr,
                                          urgency == 1   ? icons::buttonMenuWarnWhite
                                          : urgency == 2 ? icons::buttonMenuWarnOrange
                                          : urgency >= 3 ? icons::buttonMenuWarnRed
                                                         : icons::buttonMenu,
                                          sel >= 0 ? icons::buttonEdit : nullptr};
    if (want != button_icons_) {
        button_icons_ = want;
        set_image(buttons_.top, style_, want[0]);
        set_image(buttons_.bottom, style_, want[1]);
        set_image(buttons_.rotary, style_, want[2]);
    }

    // MainRecipeValue: visible with a recipe selected. initialValue: 0 by hand, the weight by weight, the time by time
    // (adjusted to the disc distance with config.adjustGrindTimeForCustomDd: gtaService.adjustedTimeOrZero of
    // fakeTargetedDdValue in tenths of a µm); valueRange's metric: by hand the weight's when
    // manualGrindDisplaysWeightNotTime and the load cell is in use, else the time's; else the recipe's mode's; none
    // there, the time's.
    value_.set_hidden(sel < 0);
    if (sel >= 0) {
        const std::string mode = r ? text_of(*r, "mode") : "";
        long initial = 0;
        bool weight = false;
        if (mode == "ByWeight") initial = static_cast<long>(number(*r, "amount", 0)), weight = true;
        if (mode == "ByTime") {
            initial = static_cast<long>(number(*r, "amount", 0));
            if (setting_on(data_, "Grinding.AdjustTimeForCustomDd") && r->contains("coarseness_um") && (*r)["coarseness_um"].is_number())
                initial = adjusted_time_ms(initial, std::lround(number(*r, "coarseness_um", 0)), fake_targeted_dd(state_) * 10);
        }
        if (mode == "Manually")
            weight = setting(data_.settings, "Grinding.ManualGrind.DisplayedVariable") == "weight" &&
                     !setting_on(data_, "Grinding.LoadCell.Disabled");
        value_.set(initial, 1000, 1, weight ? "g" : "s");
    }

    draw_name(sel >= 0 && r ? recipe_title(*r, sel) : "");

    draw_status();

    // selectableRecipes, unless a recipe was detected; then the detected recipe alone.
    const bool detected = recipe_detected();
    lv_obj_set_hidden(selectable_, detected);
    lv_obj_set_hidden(detected_, !detected);
    std::string shown;
    const nlohmann::json* dr = nullptr;
    if (detected) {
        const auto& pf = state_["portafilter"];
        dr = recipe(static_cast<int>(number(pf, "recipe", -1)));
        if (!dr) dr = recipe(0);
        shown = dr ? recipe_icon_name(*dr) : "none";
    }
    if (shown != detected_shown_) {
        detected_shown_ = shown;
        lv_obj_clean(detected_);
        detected_arcs_.clear();
        if (detected && dr) {
            double x, y;
            path_point(0, x, y);
            recipe_icon_of(detected_, style_, *dr, true, style::pfDetectResultColor, 480 - 128 + static_cast<int>(std::lround(x)) - 89 / 2,
                           static_cast<int>(std::lround(y)) - 80 / 2);
        }
        if (detected) draw_rounded_indicator(detected_, detected_arcs_, 0, 1);
    }
}

// Ours: the name line, its right edge name_gap left of the left edge of the rotary's next item (path_point(1), shrunk to
// 56 wide), its baseline name_baseline: under MainRecipeValue's unit's descender, above the StatusIndicator (y 264).
void Ui::draw_name(const std::string& name) {
    if (!name_ || name == name_shown_) return;
    name_shown_ = name;
    lv_obj_set_hidden(name_, name.empty());
    if (name.empty()) return;
    constexpr int name_gap = 4, name_baseline = 266;
    double x, y;
    path_point(1, x, y);
    const int right = 480 - 128 + static_cast<int>(std::lround(x)) - 56 / 2 - name_gap;
    set_text(name_, name);
    name_left_ = right - advance_width(style_.settingsEntrySmallFont, name);
    place_by_baseline(name_, style_.settingsEntrySmallFont, name_left_, name_baseline);
}

// The StatusIndicator's Row, centred: the load cell's icon when it is disabled; Wi-Fi, the cloud and the temperature
// are not shown [open]. Then ours: the Wendougee link's icon, white while the machine is connected and not yet linked,
// the stock's recipeConnectedGreen once it took the station id, none while no machine is connected or the link is
// disabled; and the machine's last adjustment, which the control program keeps until a user changes a distance, its
// size green once applied to the recipe. Each 32 wide, 10 between them,
// the adjustment's size 4 after its icon, its baseline 28 below the icons' top, as the temperature's.
void Ui::draw_status() {
    if (!status_) return;
    const nlohmann::json none = nlohmann::json::object();
    const nlohmann::json& ares = state_.contains("ares") && state_["ares"].is_object() ? state_["ares"] : none;
    const std::string link = text_of(ares, "link");
    const bool linked = link == "linked", link_shown = linked || link == "connected";
    const nlohmann::json& a = ares.contains("adjustment") && ares["adjustment"].is_object() ? ares["adjustment"] : none;
    const long direction = static_cast<long>(number(a, "direction", 2)), size = static_cast<long>(number(a, "size", 0));
    const bool adjust_shown = !a.empty() && (direction == 0 || direction == 1) && size > 0;
    const bool applied = text_of(a, "state") == "applied";
    // The change in µm: the recipe's, from where to where, once the control program has worked it out; else what the
    // size comes to at Wendougee.StepTenthsUm, before the largest change cuts it.
    long um = 0;
    if (a.contains("change") && a["change"].is_object())
        um = std::labs(static_cast<long>(number(a["change"], "to_um", 0)) - static_cast<long>(number(a["change"], "from_um", 0)));
    else {
        const long step = setting(data_.settings, "Wendougee.StepTenthsUm").empty() ? 10 : setting_ms(data_.settings, "Wendougee.StepTenthsUm");
        um = std::lround(static_cast<double>(size * step) / 10.0);
    }
    const bool load_cell_shown = setting_on(data_, "Grinding.LoadCell.Disabled");

    std::string shown = load_cell_shown ? "NoScale" : "";
    const auto add = [&](const std::string& part) { shown += (shown.empty() ? "" : " ") + part; };
    if (link_shown) add(link);
    if (adjust_shown) add(std::string(direction == 0 ? "finer " : "coarser ") + std::to_string(um) + "um" + (applied ? " applied" : ""));
    if (shown == status_shown_) return;
    status_shown_ = shown;

    const Font& vf = style_.mainHeaderFooterValueFont;
    const Font& uf = style_.mainHeaderFooterUnitFont;
    const std::string size_text = std::to_string(um);
    lv_obj_set_hidden(load_cell_, !load_cell_shown);
    lv_obj_set_hidden(link_icon_, !link_shown);
    lv_obj_set_style_image_recolor(link_icon_, lv_color_hex(style::activeElementColor), 0);
    lv_obj_set_style_image_recolor_opa(link_icon_, linked ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_opa(link_icon_, linked ? style::full : style::inactiveOpacity, 0);
    if (adjust_shown) set_image(adjust_icon_, style_, direction == 0 ? icons::moveDiscsCloseSymbol : icons::moveDiscsOpenSymbol);
    lv_obj_set_hidden(adjust_icon_, !adjust_shown);
    lv_obj_set_hidden(adjust_size_, !adjust_shown);
    lv_obj_set_hidden(adjust_unit_, !adjust_shown);
    set_text(adjust_size_, size_text);
    // Applied to the recipe: the change in the link's green; else white, what the machine asked, still to be done.
    lv_obj_set_style_text_color(adjust_size_, lv_color_hex(applied ? style::activeElementColor : style::activeColor), 0);
    lv_obj_set_style_text_color(adjust_unit_, lv_color_hex(applied ? style::activeElementColor : style::activeColor), 0);

    // The Row's width, then each in turn from its centred start.
    const int adjust_w = 32 + 4 + advance_width(vf, size_text) + advance_width(uf, " \xC2\xB5m");
    std::vector<int> widths;
    if (load_cell_shown) widths.push_back(32);
    if (link_shown) widths.push_back(32);
    if (adjust_shown) widths.push_back(adjust_w);
    int total = 0;
    for (const int w : widths) total += w;
    if (!widths.empty()) total += 10 * static_cast<int>(widths.size() - 1);
    // The load cell's icon alone keeps the place the stock's Row gives it, with its spacer.
    int x = widths.size() == 1 && load_cell_shown ? (480 - 32 - 10) / 2 : (480 - total) / 2;
    if (load_cell_shown) lv_obj_set_x(load_cell_, x), x += 32 + 10;
    if (link_shown) lv_obj_set_x(link_icon_, x), x += 32 + 10;
    if (adjust_shown) {
        lv_obj_set_x(adjust_icon_, x);
        place_by_baseline(adjust_size_, vf, x + 32 + 4, (56 - 32) / 2 + 28);
        place_by_baseline(adjust_unit_, uf, x + 32 + 4 + advance_width(vf, size_text), (56 - 32) / 2 + 28);
    }
}

// The portafilter detection indicator, visible with the detection selected.
void Ui::draw_detection() {
    if (!pf_) return;
    const bool show = selected() == -1;
    lv_obj_set_hidden(pf_, !show);
    if (!show) return;
    const bool known = known_portafilter(), detected = recipe_detected(), unknown = unknown_portafilter();
    lv_obj_set_hidden(pf_blurred_, known);
    lv_obj_set_hidden(pf_plain_, !(known && !detected));
    lv_obj_set_hidden(pf_tinted_, !(known && detected));
    lv_obj_set_hidden(pf_title_, known || unknown);
    lv_obj_set_hidden(pf_number_, !known);
    if (known) {
        set_text(pf_number_, "PF" + std::to_string(static_cast<long>(number(state_["portafilter"], "index", -1)) + 1));
        lv_obj_set_style_text_color(pf_number_, lv_color_hex(detected ? style::pfDetectResultColor : style::activeColor), 0);
        lv_obj_align(pf_number_, LV_ALIGN_LEFT_MID, 0, 0);
    }
    lv_obj_set_hidden(pf_unknown_, !unknown);
}

namespace {

void set_x(void* o, int32_t x) { lv_obj_set_x(static_cast<lv_obj_t*>(o), x); }
void blink(void* o, int32_t v) { lv_obj_set_hidden(static_cast<lv_obj_t*>(o), v >= 250); }

}  // namespace

// DiscDistanceBar and DiscDistanceInformation.
void Ui::draw_header() {
    if (!bar_back_) return;
    const Style& s = style_;
    const bool failed = !state_.contains("distance_um") || !state_["distance_um"].is_number();  // ddSensorValid
    const long current = failed ? 0 : fake_targeted_dd(state_);
    const bool moving = state_.value("moving", false);  // agsaController.busy
    const int sel = selected();
    const nlohmann::json* r = recipe(sel);
    const bool has_target = r && r->contains("coarseness_um") && (*r)["coarseness_um"].is_number();
    const long target = has_target ? std::lround((*r)["coarseness_um"].get<double>()) : 0;
    // showRecipeTarget: a recipe selected and Agsa.ShowRecipeDdEnabled (default off).
    const bool show_target = sel != -1 && setting_on(data_, "Agsa.ShowRecipeDdEnabled");

    if (moving && !moving_) {
        // onMoveAnimationChanged: the direction fixed as the move begins, the distance read under the one sent to;
        // startDistance frozen.
        direction_right_ = number(state_, "distance_um", 0) < number(state_, "target_um", 0);
        start_um_ = current;
        constexpr int bars = 480 / 25 + 2;
        for (int i = 0; i < bars; ++i) {
            const double h = 16.0 * std::max(0, i - 1) / bars, w = (16.0 * std::max(0, i) / bars) / 2;
            auto& p = arrow_points_[static_cast<std::size_t>(i)];
            auto pt = [](double x, double y) { return lv_point_precise_t{static_cast<lv_value_precise_t>(std::lround(x)), static_cast<lv_value_precise_t>(std::lround(y))}; };
            if (direction_right_) p = {pt(3, 8 - h / 2), pt(3 + w, 8), pt(3, 8 + h / 2)};
            else p = {pt(3 + w, 8 - h / 2), pt(3, 8), pt(3 + w, 8 + h / 2)};
            lv_line_set_points(arrow_lines_[static_cast<std::size_t>(i)], p.data(), 3);
            lv_obj_set_hidden(arrow_lines_[static_cast<std::size_t>(i)], h == 0);
        }
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, arrows_);
        lv_anim_set_exec_cb(&a, set_x);
        lv_anim_set_values(&a, 0, direction_right_ ? 25 : -25);
        lv_anim_set_duration(&a, 1000);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
        lv_obj_fade_in(arrows_, 500, 0);
        lv_anim_t b;
        lv_anim_init(&b);
        lv_anim_set_var(&b, dd_icon_);
        lv_anim_set_exec_cb(&b, blink);
        lv_anim_set_values(&b, 0, 499);
        lv_anim_set_duration(&b, 500);
        lv_anim_set_repeat_count(&b, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&b);
    } else if (!moving && moving_) {
        lv_anim_delete(arrows_, set_x);
        lv_obj_fade_out(arrows_, 500, 0);
        lv_anim_delete(dd_icon_, blink);
        lv_obj_set_hidden(dd_icon_, false);
    }
    moving_ = moving;
    if (!moving) start_um_ = current;  // onCurrentDistanceChanged, not moving

    // The bar: currentDistancePos and recipeTargetPos, an int property each, the µm × 480 / 300.
    const int current_pos = static_cast<int>(current * 480 / 300);
    const int target_pos = static_cast<int>(target * 480 / 300);
    lv_obj_set_width(bar_front_clip_, std::max(0, current_pos - 4));
    lv_obj_set_hidden(bar_front_clip_, failed || moving);
    lv_obj_set_x(bar_target_, target_pos);
    lv_obj_set_hidden(bar_target_, !show_target || moving);
    lv_obj_set_x(bar_current_, current_pos);
    lv_obj_set_hidden(bar_current_, failed || moving);
    lv_obj_set_hidden(bar_left_, !(current < 0 && !moving));
    lv_obj_set_hidden(bar_right_, !(current > 300 && !moving));

    // The information: the state toSmall (the target to the right) or toBig (to the left), with the target shown and
    // more than 5 µm from the start; else the icon at 196 and the value at 232.
    const long diff = std::labs(start_um_ - (has_target ? target : 0));
    const std::string state = !show_target || diff <= 5 ? "" : start_um_ < target ? "toSmall" : "toBig";
    const int icon_x = state == "toSmall" ? 140 : state == "toBig" ? 226 : 196;
    const int value_x = state == "toSmall" ? 178 : state == "toBig" ? 264 : 232;
    lv_obj_set_x(dd_icon_, icon_x);
    const Font& vf = s.mainHeaderFooterValueFont;
    const Font& uf = s.mainHeaderFooterUnitFont;
    const std::string unit = " \xC2\xB5m";
    const std::string value = std::to_string(failed ? 0 : start_um_);
    set_text(dd_value_, value);
    place_by_baseline(dd_value_, vf, value_x, 40);
    place_by_baseline(dd_unit_, uf, value_x + advance_width(vf, value), 40);
    const std::string t = std::to_string(target);
    set_text(dd_target_value_, t);
    lv_obj_set_hidden(dd_target_value_, state.empty());
    lv_obj_set_hidden(dd_target_unit_, state.empty());
    if (state == "toSmall") {
        place_by_baseline(dd_target_value_, vf, 262, 40);
        place_by_baseline(dd_target_unit_, uf, 262 + advance_width(vf, t), 40);
    } else if (state == "toBig") {
        const int unit_x = 218 - advance_width(uf, unit);
        place_by_baseline(dd_target_unit_, uf, unit_x, 40);
        place_by_baseline(dd_target_value_, vf, unit_x - advance_width(vf, t), 40);
    }
    distance_shown_ = value + " \xC2\xB5m" + (state.empty() ? "" : " | target " + t + " \xC2\xB5m " + (state == "toSmall" ? "right" : "left")) +
                      " | bar " + std::to_string(current_pos) + (show_target ? " target " + std::to_string(target_pos) : "") +
                      (moving ? std::string(" | moving ") + (direction_right_ ? "right" : "left") : "") + (failed ? " | failed" : "");
}

// GrindScreen.qml: opened at grindingStarted when no screen is over the main screen; left at grindingFinished.
void Ui::open_grind(bool open) {
    if (open == grind_shown_) return;
    grind_shown_ = open;
    lv_obj_set_hidden(grind_, !open);
}

void Ui::draw_grind() {
    if (!grind_shown_) return;
    const auto& routine = state_["routine"];
    const nlohmann::json screen = routine.is_object() && routine.contains("screen") ? routine["screen"] : nlohmann::json::object();
    // Its state: grinding, then succeeded (grindingSucceeded) or failed (grindingFailed).
    grind_state_ = text_of(screen, "state");
    if (grind_state_.empty()) grind_state_ = "grinding";
    progress_ = static_cast<int>(number(screen, "progress", 0));
    // maxSize: the screen's diagonal, rounded up, 577; the circle progress × it, centred, or all of it when it
    // succeeded or failed.
    constexpr int max_size = 577;
    const int size = grind_state_ == "grinding" ? static_cast<int>(std::lround(max_size * std::clamp(progress_, 0, 1000) / 1000.0)) : max_size;
    lv_obj_set_size(circle_, size, size);
    lv_obj_set_pos(circle_, (480 - size) / 2, (320 - size) / 2);
    const uint32_t colour = grind_state_ == "succeeded" ? style::grindingSucceededColor
                            : grind_state_ == "failed"  ? style::grindingFailedColor
                                                        : style::grindingProcessColor;
    lv_obj_set_style_bg_color(circle_, lv_color_hex(colour), 0);
    // The buttons: grind by hand while the grinding service uses the top button (none once it failed); Home; the
    // knob's pause or start by the pause state.
    const std::string pause = routine.is_object() ? text_of(routine, "pause") : "";
    const std::array<const char*, 3> want{
        routine.is_object() && routine.value("uses_top_button", false) && grind_state_ != "failed" ? icons::buttonGrindManually : nullptr,
        icons::buttonHome, pause == "CanPause" ? icons::buttonPause : pause == "Paused" ? icons::buttonStart : nullptr};
    if (want != grind_icons_) {
        grind_icons_ = want;
        set_image(grind_buttons_.top, style_, want[0]);
        set_image(grind_buttons_.rotary, style_, want[2]);
    }
    // MainValue of progressValue: its raw value in its metric, timeValueMetric or weightValueMetric, {1000, 1} each.
    grind_value_.set(static_cast<long>(number(screen, "value", 0)), 1000, 1, text_of(screen, "unit") == "g" ? "g" : "s");
    lv_obj_set_hidden(green_note_, grind_state_ != "grinding");
}

// PopupScreen.qml's alert pop-up: the alert manager's popupAlert, while no grind is ongoing; a new pop-up alert, its
// screen anew.
void Ui::update_popup() {
    const auto& popup = state_["popup"];
    const auto& routine = state_["routine"];
    const bool ongoing = routine.is_object() && routine.value("running", false);
    // Ours, after the alerts: the Wendougee machine's change that asks (ares.asking).
    const auto ares = state_.find("ares");
    const nlohmann::json* asking = ares != state_.end() && ares->is_object() && (*ares)["asking"].is_object() ? &(*ares)["asking"] : nullptr;
    if (ongoing || (!popup.is_object() && !asking)) {
        if (popups_->open()) popups_->leave_menu();
        popup_uuid_.clear();
        return;
    }
    if (!popup.is_object()) {
        const std::string id = "wendougee-" + std::to_string(static_cast<long>(number(*asking, "id", 0)));
        popup_flags_ = 0;
        if (id == popup_uuid_) return;
        popups_->leave_menu();
        popups_->open_wendougee_question(*asking, now_ms_);
        popup_uuid_ = id;
        return;
    }
    const std::string uuid = text_of(popup, "uuid");
    popup_flags_ = static_cast<unsigned>(number(popup, "flags", 0));
    // The same alert: still shown, or left with the bottom button, which dismissed it.
    if (uuid == popup_uuid_) return;
    popups_->leave_menu();
    popups_->open_alert_popup(popup, now_ms_);
    popup_uuid_ = uuid;
}

void Ui::update(const nlohmann::json& state, long now_ms) {
    if (!state.is_object() || !state.value("ok", false)) return;
    const int was_selected = selected();
    state_ = state;
    now_ms_ = now_ms;
    data_.state = state;
    popups_count_ = static_cast<int>(number(state, "popups", 0));
    menus_->refresh(now_ms);
    popups_->refresh(now_ms);

    // grindingStarted and grindingFinished, counted by the control program.
    const auto& routine = state["routine"];
    if (routine.is_object() && routine.contains("screen") && routine["screen"].is_object()) {
        const long started = static_cast<long>(number(routine["screen"], "started", 0));
        const long finished = static_cast<long>(number(routine["screen"], "finished", 0));
        if (!counters_known_) counters_known_ = true, started_ = started, finished_ = finished;
        if (started != started_) {
            started_ = started;
            if (!menus_->open()) open_grind(true);
        }
        if (finished != finished_) {
            finished_ = finished;
            open_grind(false);
        }
    }
    if (selected() != was_selected) follow_selection();
    draw_header();
    draw_main();
    draw_detection();
    draw_grind();
    update_popup();

    follow_settings(now_ms);
    // StandbyController's blocked states: a grind, the disc drive moving, the disc calibration's grind motor, a
    // firmware update under way [firmware] (application-and-screens.md 5.1). The radio module's flash, the stock's
    // other, ours never does (research/parts.md, "The control program's devices").
    const auto disc = state.find("disc_calibration");
    const bool blocked = state.value("grinding", false) || state.value("moving", false) ||
                         (disc != state.end() && disc->is_object() && disc->value("motor", false)) || update_running(state);
    standby_.block(blocked, now_ms);
    standby_.tick(now_ms);
}

void Ui::turn(int offset) {
    if (standby_.active()) return;  // a turn does not wake it, and the pop-up has the focus [firmware] 5.1
    if (popups_->open()) return popups_->turn(offset, now_ms_);
    if (menus_->open()) return menus_->turn(offset, now_ms_);
    if (grind_shown_) return;  // turns move the discs in its purge mode alone, not ported
    if (recipe_detected() || count() == 0) return;
    // rotate: clamped at both ends; onCurrentIndexChanged: recipeIndexUpdate, the recipe's index or −1.
    const int next = std::clamp(index_ + offset, 0, count() - 1);
    if (next == index_) return;
    rotate_to(next, true);
    const long recipe_index = next < active_count() ? static_cast<long>(number(active_[static_cast<std::size_t>(next)], "recipe_index", -1)) : -1;
    ask({{"do", "select"}, {"recipe", recipe_index}});
    state_["selected_recipe"] = recipe_index;
    draw_main();
    draw_header();
    draw_detection();
}

void Ui::control(Control c, Click k) {
    // StandbyController::processUiButton: a press of any control wakes it [firmware]. The press that woke it does
    // nothing else, the top button's included, and so through its release, its click and its long press: the stock
    // passes that one to the grinding service, which grinds from a grinder that was asleep; ours never does [my
    // decision, 2026-12-06]. A grind needs the grinder awake.
    const auto ci = static_cast<std::size_t>(c);
    if (k == Click::Pressed) {
        woken_[ci] = standby_.active();
        standby_.press(now_ms_);
    }
    if (woken_[ci]) return;
    if (popups_->open()) return popups_->control(c, k, now_ms_);
    if (menus_->open()) return menus_->control(c, k, now_ms_);
    if (grind_shown_) {
        // GrindScreen.qml's InputFocus.
        if (c == Control::Top && k == Click::Pressed && grind_state_ != "failed") button("top", "pressed");
        if (c == Control::Top && (k == Click::Released || k == Click::ReleasedLong)) button("top", "released");
        if (c == Control::Bottom && k == Click::Pressed) button("home", "click");
        if (c == Control::Knob && k == Click::Single) button("jog", "click");
        return;
    }
    // MainScreen.qml's InputFocus.
    const int sel = selected();
    const bool detected = recipe_detected();
    if (c == Control::Knob) {
        if (k == Click::Single && sel >= 0 && !detected) return menus_->open_direct_distance(sel, now_ms_);
        if (k == Click::Double && sel >= 0 && !detected) return menus_->open_recipe_value(sel, now_ms_);
        if (k == Click::Long) return button("jog", "long");
        return;
    }
    if (c == Control::Top) {
        if (k == Click::Pressed) {
            if (sel >= 0) return button("top", "pressed");
            // unknownPortafilterWeight: the rise the detection took, to the mg.
            if (unknown_portafilter())
                return menus_->add_unknown_portafilter(std::lround(number(state_["portafilter"], "jump_g", 0) * 1000), now_ms_);
            return;
        }
        if (k == Click::Released || k == Click::ReleasedLong) return button("top", "released");
        if (k == Click::Single) return button("top", "click");
        if (k == Click::Long) return button("top", "long");
        return;
    }
    if (c == Control::Bottom && k == Click::Pressed && !detected) menus_->open_main_menu(now_ms_);
}

// ---- For the checks. ----

std::string Ui::value_text() const { return lv_obj_is_hidden(value_.big) ? "" : value_.shown; }

std::string Ui::distance_text() const { return distance_shown_; }

std::string Ui::buttons_text() const {
    auto n = [](const char* s) { return std::string(s ? s : "-"); };
    return n(button_icons_[0]) + "|" + n(button_icons_[1]) + "|" + n(button_icons_[2]);
}

std::string Ui::rotary_text() const {
    if (recipe_detected()) return "detected " + detected_shown_;
    std::string t;
    for (int i = 0; i < count(); ++i) {
        const std::string name = i < active_count() ? recipe_icon_name(active_[static_cast<std::size_t>(i)]) : "PFDetection";
        t += (t.empty() ? "" : " ") + (i == index_ ? "[" + name + "]" : name);
    }
    return t + " (" + std::to_string(arcs_.size()) + " arcs)";
}

std::string Ui::detection_text() const {
    if (lv_obj_is_hidden(pf_)) return "";
    std::string t = !lv_obj_is_hidden(pf_blurred_) ? "blurred" : !lv_obj_is_hidden(pf_tinted_) ? "tinted" : "plain";
    if (!lv_obj_is_hidden(pf_title_)) t += "|Portafilter Detection";
    if (!lv_obj_is_hidden(pf_number_)) t += std::string("|") + lv_label_get_text(pf_number_);
    if (!lv_obj_is_hidden(pf_unknown_)) t += "|Unknown";
    return t;
}

std::string Ui::status_text() const { return status_shown_; }

std::string Ui::name_text() const {
    if (!name_ || lv_obj_is_hidden(name_)) return "";
    return name_shown_ + " " + std::to_string(name_left_) + ".." + std::to_string(name_left_ + advance_width(style_.settingsEntrySmallFont, name_shown_));
}

std::string Ui::grind_text() const {
    if (!grind_shown_) return "";
    auto n = [](const char* s) { return std::string(s ? s : "-"); };
    return grind_state_ + " | " + grind_value_.shown + " | " + std::to_string(progress_) + "\xE2\x80\xB0 | " + n(grind_icons_[0]) + "|" +
           n(grind_icons_[2]) + (lv_obj_is_hidden(green_note_) ? "" : " | note");
}

}  // namespace coffee
