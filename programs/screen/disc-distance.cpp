// The disc distance straight from the main screen: DirectAgsaScreen.qml with MainValue.qml in editing mode, its
// EditDigit.qml on Spinner.qml and SpinnerItem.qml, and the SettingsScreen its bottom button opens
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware].
//
// Its range is the stock's, RecipeMetrics.ddRange.withNewLimitsIfSmaller(agsaLimitLower, agsaLimitUpper): 5 to 391 µm
// here. A drive the control program refuses shows its reason on an ErrorPopup.
#include "screens.hpp"

namespace coffee {

// A tenth of a µm to whole µm as the stock rounds it: (dum ± 5) / 10, half away from zero.
static long round_dum(long dum) { return (dum + (dum < 0 ? -5 : 5)) / 10; }

// AbstractAgsaDdSensor::updateFakeTargetedDdValue (libNgxUi.so @0x1b3a90): the distance read, in whole µm; the distance
// the discs were last sent to instead when the read one is within 2 µm of it. AgsaDdSensorConfig::fakeTargetedDdValue
// gives 0 while the sensor has nothing valid, which the range then takes to its least [firmware].
long fake_targeted_dd(const nlohmann::json& st) {
    const auto d = st.find("distance_um");
    if (d == st.end() || !d->is_number()) return 0;
    const long um = round_dum(std::lround(d->get<double>() * 10));
    if (const auto t = st.find("target_um"); t != st.end() && t->is_number()) {
        const long target = round_dum(std::lround(t->get<double>() * 10));
        if (std::labs(um - target) <= 2) return target;
    }
    return um;
}

std::pair<long, long> agsa_limits(const nlohmann::json& st) {
    const auto it = st.find("dd_limits_um");
    if (it != st.end() && it->is_array() && it->size() == 2 && (*it)[0].is_number() && (*it)[1].is_number())
        return {std::lround((*it)[0].get<double>()), std::lround((*it)[1].get<double>())};
    return {5, 391};
}

namespace {

// RecipeMetrics.ddRange, its property 6 (RecipeMetrics::qt_static_metacall @0x16757c of libNgxUi.so): 2 to 500 µm.
constexpr long dd_least_um = 2, dd_most_um = 500;

double number(const nlohmann::json& j, const char* key, double otherwise) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : otherwise;
}

// A recipe's distance in µm, as the control program gives the recipes.
long recipe_dd(const MenuData& d, int recipe) {
    for (const auto& r : d.recipes)
        if (r.value("recipe_index", 0) == recipe) return std::lround(number(r, "coarseness_um", 0));
    return 0;
}

// A drive refused: an ErrorPopup with its reason.
void refused(Menus& m, const nlohmann::json& answer, long now) {
    if (!answer.value("ok", false)) m.fail(answer.value("error", "refused"), now);
}

// MainValue.qml's display.x, the right edge of its integer part, and smallSize, by its state "s<integer digits>
// <fraction digits>": with ddMetric's no decimals, s00, s10, s20, s30.
struct DisplayState {
    int x;
    bool small;
};
DisplayState display_state(std::size_t big_digits) {
    switch (big_digits) {
        case 0: return {180, false};
        case 1: return {212, false};
        case 2: return {243, false};
        default: return {250, true};
    }
}

// DirectAgsaScreen.qml: ButtonConfiguration (back; the menu icon below; no knob's icon), and MainValue editing the
// distance in ddMetric (raw µm, no decimals, step 1): the integer text, everything but the last digit (value / 10,
// empty when 0), right-aligned to display.x with its baseline at 230 in mainValueBigSize1Font (210 and
// mainValueBigSize2Font when small); the last digit an EditDigit at display.x + 14 − 5, as wide as "8" in that font,
// 320 high; then the unit, which DirectAgsaScreen's unitVisible: true shows while editing, at its right, its baseline
// at 230, in mainValueUnitSize1Font at mainValueUnitOpacity.
struct DirectAgsaScreen : Menus::Page {
    DirectAgsaScreen(Menus& m, int recipe) : Page(m), recipe(recipe) {
        const auto& st = m.data().state;
        // ddRange.withNewLimitsIfSmaller(agsaLimitLower, agsaLimitUpper).
        const auto [lower, upper] = agsa_limits(st);
        min = std::max(dd_least_um, lower), max = std::min(dd_most_um, upper);
        // initialValue: agsaDdSensorConfig.fakeTargetedDdValue, clamped to the range [firmware].
        value = std::clamp(fake_targeted_dd(st), min, std::max(min, max));
        shown_offset = static_cast<double>(value - min);
    }
    ~DirectAgsaScreen() override { lv_anim_delete(this, nullptr); }

    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonMenu);
        big = coffee::text(root, s.mainValueBigSize1Font, "");
        spinner = box(root);
        unit = coffee::text(root, s.mainValueUnitSize1Font, ddMetric.unit);
        lv_obj_set_style_opa(unit, style::mainValueUnitOpacity, 0);
        draw();
    }

    // The integer part, the digit's place and the unit, for the value now.
    void draw() {
        const long whole = value / 10;
        const std::string big_text = whole > 0 ? std::to_string(whole) : "";
        const DisplayState d = display_state(big_text.size());
        small = d.small;
        const Font& bf = small ? s.mainValueBigSize2Font : s.mainValueBigSize1Font;
        const Font& uf = small ? s.mainValueUnitSize2Font : s.mainValueUnitSize1Font;
        const int baseline = small ? 210 : 230;
        lv_obj_set_style_text_font(big, bf.face, 0);
        lv_obj_set_style_text_letter_space(big, bf.spacing, 0);
        lv_label_set_text(big, big_text.c_str());
        place_by_baseline(big, bf, d.x - advance_width(bf, big_text), baseline);
        // bigValue's box: its top and its height, for the spinner's current item.
        big_top = baseline - (bf.face->line_height - bf.face->base_line);
        big_height = bf.face->line_height;
        const int x = d.x + 14 - 5;
        digit_width = advance_width(bf, "8");
        lv_obj_set_pos(spinner, x, 0);
        lv_obj_set_size(spinner, digit_width, 320);  // clip: true
        lv_obj_set_style_text_font(unit, uf.face, 0);
        place_by_baseline(unit, uf, x + digit_width, baseline);
        place(shown_offset);
    }

    // Spinner.qml at OFFSET (value − min, animated): each item's y as its delegate Loader reckons it, direction +1, the
    // current item 150 high (100 when small) in the integer's font, centred on the integer's text, 10 apart from its
    // neighbours; the others 48 high in recipeSettingBigUnitFont at half opacity, the higher values below. Every item
    // shows its value's last digit, right-aligned and centred on its height.
    void place(double offset) {
        shown_offset = offset;
        lv_obj_clean(spinner);
        const Font& cf = small ? s.mainValueBigSize2Font : s.mainValueBigSize1Font;
        const Font& of = s.recipeSettingBigUnitFont;
        const int current_h = small ? 100 : 150, item_h = 48, current_spacing = 10, spacing = 0;
        const int current_y = big_top - (current_h - big_height) / 2;
        const long count = max - min + 1;
        for (long k = 0; k < count; ++k) {
            const double rel = offset - static_cast<double>(k);
            double y;
            if (rel < -1) y = current_y + current_h + current_spacing - (rel + 1) * (item_h + spacing);
            else if (rel < 0) y = current_y - rel * (current_h + current_spacing);
            else if (rel < 1) y = current_y - rel * (item_h + current_spacing);
            else y = current_y - rel * (item_h + spacing) + spacing - current_spacing;
            const bool current = std::lround(static_cast<double>(k) - offset) == 0;
            const int hgt = current ? current_h : item_h;
            if (y + hgt <= 0 || y >= 320) continue;
            const Font& f = current ? cf : of;
            lv_obj_t* l = coffee::text(spinner, f, std::to_string((min + k) % 10));
            lv_obj_set_width(l, digit_width);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
            lv_obj_set_pos(l, 0, static_cast<int>(std::lround(y)) + (hgt - f.face->line_height) / 2);
            lv_obj_set_style_opa(l, current ? style::full : style::inactiveOpacity, 0);
        }
    }

    void rotated(int offset, long) override {
        // adjustValue(direction × offset): one step a detent, within the range.
        const long to = std::clamp(value + style::defaultSpinnerDirection * offset, min, max);
        if (to == value) return;
        value = to;
        const double from = shown_offset;
        draw();  // at the offset shown now; the animation takes it on
        // Behavior on offset: OutBack, menuMoveDuration, from where it is now.
        lv_anim_delete(this, nullptr);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, this);
        lv_anim_set_exec_cb(&a, [](void* p, int32_t v) { static_cast<DirectAgsaScreen*>(p)->place(v / 1000.0); });
        lv_anim_set_values(&a, static_cast<int32_t>(std::lround(from * 1000)), static_cast<int32_t>((value - min) * 1000));
        lv_anim_set_duration(&a, style::menuMoveDuration);
        lv_anim_set_path_cb(&a, out_back);
        lv_anim_start(&a);
    }
    // The knob's release: storeValue(), screenConfirmed(), leaveMenu(). Its long press: storeValue(), leaveMenu()
    // (its release after is not taken: Menus gives a long press's release to no screen).
    void released(bool, long now) override { store_and_leave(now); }
    void long_pressed(long now) override { store_and_leave(now); }
    void store_and_leave(long now) {
        Menus& menus = m;  // this screen is gone after leave_menu
        const long um = value;
        const auto answer = menus.ask({{"do", "distance"}, {"um", um}});  // moveToCustomDd
        menus.leave_menu();
        refused(menus, answer, now);
    }
    // The bottom button: ddEditMenu, unless opened from the GbS warning (not ours: fromGbsDdWarning is false).
    void bottom(long now) override {
        Menus& menus = m;
        const int n = recipe;
        const long dd = value;
        m.push(std::make_unique<SettingsScreen>(menus, [&menus, n, dd](SettingsScreen& p) { dd_edit_menu(p, menus, n, dd); }), now);
    }
    // ddEditMenu: two rows; each leaves it and this screen.
    static void dd_edit_menu(SettingsScreen& p, Menus& m, int n, long dd) {
        // "Adjust to %1 and save as Recipe DD", with EditRecipes (DefaultHsg and OwnerHsg, the panel's roles, both hold it): setRecipeDd, then
        // moveToSelectedRecipeDd(true).
        p.add<SettingControl>("Adjust to " + format(dd, ddMetric) + " and save as Recipe DD").clicked = [&m, n, dd](long now) {
            const bool saved = m.set_recipe(n, "coarseness", dd, now);
            if (!saved) return;  // set_recipe has said why on an ErrorPopup
            const auto answer = m.ask({{"do", "distance"}, {"um", dd}});
            m.leave_screen(now);
            m.leave_screen(now);
            refused(m, answer, now);
        };
        // "Use Recipe DD %1": moveToSelectedRecipeDd(true). Its title's binding is a block with no return; Qt 5.15 takes
        // a block's completion value, the qsTr(...).arg(...) it ends on, so the row reads "Use Recipe DD 68µm" [bench].
        p.add<SettingControl>("Use Recipe DD " + format(recipe_dd(m.data(), n), ddMetric)).clicked = [&m, n](long now) {
            const long dd = recipe_dd(m.data(), n);
            const auto answer = m.ask({{"do", "distance"}, {"um", dd}});
            m.leave_screen(now);
            m.leave_screen(now);
            refused(m, answer, now);
        };
    }
    std::string text() const override {
        return "Disc distance: " + format(value, ddMetric) + " (" + std::to_string(min) + " to " + std::to_string(max) + ")";
    }

    ButtonConfiguration buttons;
    int recipe;
    long value = 0, min = 0, max = 0;
    double shown_offset = 0;
    bool small = false;
    int big_top = 0, big_height = 0, digit_width = 0;
    lv_obj_t* big = nullptr;
    lv_obj_t* spinner = nullptr;
    lv_obj_t* unit = nullptr;
};

}  // namespace

void Menus::open_direct_distance(int recipe, long now_ms) { push(std::make_unique<DirectAgsaScreen>(*this, recipe), now_ms); }

}  // namespace coffee
