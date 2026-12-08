// The stock's screen types that the menus are made of, each ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]: Screen (Menus::Page), MainMenuScreen,
// SettingsScreen, EditValueScreen with EditQuantityScreen, ChoicePopUp and ErrorPopup, with the stock's ValueMetrics.
// The menus' contents are in menu.cpp, recipes.cpp and info.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "list.hpp"
#include "menu.hpp"

namespace coffee {

constexpr long leave_menu_ms = 240000;  // LeaveMenuObserver.qml: 4 minutes, as its comment says the maker's manual gives

inline std::string setting(const nlohmann::json& settings, const std::string& key) {
    const auto it = settings.find(key);
    return it != settings.end() && it->is_string() ? it->get<std::string>() : "";
}

inline long setting_ms(const nlohmann::json& settings, const std::string& key) {
    try {
        return std::stol(setting(settings, key));
    } catch (const std::exception&) {
        return 0;
    }
}

// A ValueMetric of the stock's (ValueMetric.c, its constants read from libNgxUi.so's .data.rel.ro) [firmware]: the
// raw value's resolution, the decimals shown, the unit. Its format() is QString::number(raw / resolution, 'f',
// decimals) followed by the unit with no space between, as every quantity's asString calls it.
struct Metric {
    long resolution;
    int decimals;
    const char* unit;
};
constexpr Metric timeoutMetric{1000, 1, "s"};  // Data::timeoutMetric: doseTimeout, breakDuringShot, raw in ms
constexpr Metric weightMetric{1000, 1, "g"};   // Data::weightMetric, raw in mg
constexpr Metric ddMetric{1, 0, "\xC2\xB5m"};  // Data::ddMetric, raw in µm

inline std::string format(long raw, const Metric& m) {
    char s[32];
    std::snprintf(s, sizeof s, "%.*f%s", m.decimals, static_cast<double>(raw) / static_cast<double>(m.resolution), m.unit);
    return s;
}

inline long power10(int n) {
    long p = 1;
    while (n-- > 0) p *= 10;
    return p;
}

// Screen.qml: one screen of the menus, 480 × 320, what it draws and its InputFocus's handlers.
struct Menus::Page {
    explicit Page(Menus& m) : m(m), s(m.style()) {}
    virtual ~Page() {
        if (root) lv_obj_delete(root);
    }
    virtual void build() = 0;
    // InputFocus: onJogDialRotated, onJogDialReleased (with pressInSameFocus), onJogDialLongPressed, the knob's
    // clicks, onTopButtonPressed, onBottomButtonPressed.
    virtual void rotated(int, long) {}
    virtual void released(bool, long) {}
    virtual void long_pressed(long) {}
    virtual void clicked(Click, long) {}
    virtual void top(long now) { m.leave_screen(now); }
    virtual void top_released(long) {}  // InputFocus's onTopButtonReleased
    virtual void bottom(long) { m.leave_menu(); }
    // The data changed.
    virtual void refresh(long) {}
    virtual bool menu_observer() const { return true; }  // menuObserverEnabled
    virtual std::string text() const = 0;

    void make_root() {
        root = box(m.layer_);
        lv_obj_set_size(root, 480, 320);
        lv_obj_set_style_bg_color(root, lv_color_hex(style::backgroundColor), 0);
        lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    }
    Menus& m;
    const Style& s;
    lv_obj_t* root = nullptr;
};

// Qt's Easing.OutBack, overshoot 1.70158.
inline int32_t out_back(const lv_anim_t* a) {
    const double t = static_cast<double>(a->act_time) / a->duration - 1.0, s = 1.70158;
    return a->start_value + static_cast<int32_t>((a->end_value - a->start_value) * (t * t * ((s + 1) * t + s) + 1));
}

// A screen whose content is a MenuList with a ScrollIndicator: what MainMenuScreen, SettingsScreen, ChoicePopUp and
// ErrorPopup share. The indicator follows the list.
struct ListPage : Menus::Page {
    using Page::Page;
    ButtonConfiguration buttons;
    ScrollIndicator scroll;
    MenuList list;
    int old_index = -1;  // ScrollIndicator.oldIndex
    void select_relative(int offset) {
        list.select_relative(offset);
        scroll.set(list.current_index(), list.count(), old_index, true);
    }
    void positioned() {
        list.positioned();
        scroll.set(list.current_index(), list.count(), old_index, false);
    }
    void rotated(int offset, long) override { select_relative(offset); }
    std::string text() const override { return list.text(); }
};

// MainMenuScreen.qml's delegate: the entry's icon, 96 or 72 px as it is selected or not, at x 0 or 12, and its title
// at x 96, 240 wide, wrapping, centred on the item's height, scaled to 0.75 from its left when not selected.
struct MainMenuEntry : ListItem {
    MainMenuEntry(lv_obj_t* parent, const Style& s, std::string title, const char* small, const char* big)
        : s(s), title(std::move(title)), small(small), big(big) {
        obj = box(parent);
        icon = image(obj, s, small, 12, 0);
        label = coffee::text(obj, s.mainMenuBigFont, this->title);
        lv_obj_set_width(label, 240);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
        set_selected(false);
    }
    int height() const override { return selected ? 96 : 72; }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_size(obj, 384, height());
        set_image(icon, s, sel ? big : small);
        lv_obj_set_x(icon, sel ? 0 : 12);
        lv_obj_set_style_opa(icon, sel ? style::full : style::inactiveOpacity, 0);
        lv_obj_set_style_opa(label, sel ? style::full : style::inactiveOpacity, 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 96, 0);
        lv_obj_update_layout(label);
        lv_obj_set_style_transform_pivot_x(label, 0, 0);
        lv_obj_set_style_transform_pivot_y(label, lv_obj_get_height(label) / 2, 0);
        lv_obj_set_style_transform_scale(label, sel ? 256 : 192, 0);
    }
    std::string text() const override { return title; }
    const Style& s;
    std::string title;
    const char* small;
    const char* big;
    lv_obj_t* icon = nullptr;
    lv_obj_t* label = nullptr;
};

// MainMenu.qml on MainMenuScreen.qml: the entries the Owner may enter, one icon and title each; the list at x 90,
// 330 wide; the knob's release opens the selected entry's screen; the bottom button leaves the menus; no top button.
struct MainMenuScreen : ListPage {
    struct Entry {
        std::string title;
        const char* small;
        const char* big;
        std::function<void(long)> screen;
    };
    MainMenuScreen(Menus& m, std::vector<Entry> entries) : ListPage(m), entries(std::move(entries)) {}
    void build() override {
        make_root();
        buttons.build(root, s, nullptr, icons::buttonHome);
        scroll.build(root);
        list.build(root, 90, 330);
        for (auto& e : entries) {
            auto item = std::make_unique<MainMenuEntry>(list.column(), s, e.title, e.small, e.big);
            item->clicked = e.screen;
            list.add(std::move(item));
        }
        positioned();
    }
    void released(bool, long now) override {
        // A copy: what it opens or changes may take this screen's rows away while it runs.
        if (auto* i = list.current_item(); i && i->clicked) std::function<void(long)>(i->clicked)(now);
    }
    void top(long) override {}
    std::vector<Entry> entries;
};

// SettingsScreen.qml: a MenuList at x 80, 320 wide; the knob's release clicks the selected row if the press began on
// this screen; the bottom button is the selected row's own when it gives one, else leaves the menus. ITEMS makes the
// rows: the stock binds them to the data, here they are made again when the data changes.
struct SettingsScreen : ListPage {
    using Items = std::function<void(SettingsScreen&)>;
    SettingsScreen(Menus& m, Items items) : ListPage(m), items(std::move(items)) {}
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        fill(0);
    }
    void fill(int index) {
        if (holder) lv_obj_delete(holder);
        holder = box(root);
        lv_obj_set_size(holder, 480, 320);
        list = MenuList();
        list.build(holder, 80, 320);
        items(*this);
        list.positioned();
        list.select_absolute(std::clamp(index, 0, std::max(0, list.count() - 1)), false);
        scroll.set(list.current_index(), list.count(), old_index, false);
        lv_obj_move_to_index(holder, 0);
        shown = list.text();
        bottom_icon();
    }
    void bottom_icon() {
        auto* i = list.current_item();
        buttons.set_bottom(s, i && i->bottom_icon ? i->bottom_icon : icons::buttonHome);
    }
    void rotated(int offset, long) override {
        select_relative(offset);
        bottom_icon();
    }
    void released(bool same, long now) override {
        if (auto* i = list.current_item(); same && i && i->clicked) std::function<void(long)>(i->clicked)(now);
    }
    void bottom(long now) override {
        if (auto* i = list.current_item(); i && i->bottom_icon && i->bottom_pressed)
            return std::function<void(long)>(i->bottom_pressed)(now);
        m.leave_menu();
    }
    void refresh(long) override {
        // Made again only when what the rows say would differ, so that an open screen does not flicker.
        lv_obj_t* probe = box(root);
        MenuList fresh;
        std::swap(list, fresh);
        list.build(probe, 80, 320);
        items(*this);
        const std::string now_shown = [&] {
            list.positioned();
            list.select_absolute(std::clamp(fresh.current_index(), 0, std::max(0, list.count() - 1)), false);
            return list.text();
        }();
        std::swap(list, fresh);
        lv_obj_delete(probe);
        if (now_shown != shown) fill(list.current_index());
    }
    template <class T, class... A>
    T& add(A&&... a) {
        auto item = std::make_unique<T>(list.column(), s, std::forward<A>(a)...);
        T& t = *item;
        list.add(std::move(item));
        return t;
    }
    Items items;
    lv_obj_t* holder = nullptr;
    std::string shown;
};

// SettingSubSettings.qml: a SettingControl with the submenu arrow on the right; its click opens its screen.
inline SettingControl& sub_settings(SettingsScreen& p, std::string title, std::function<void(long)> open) {
    auto& c = p.add<SettingControl>(std::move(title), "", icons::menuSubMenuArrow);
    c.clicked = std::move(open);
    return c;
}

// EditValueControl.qml's ValueEditor, the stock's C++ (libNgxUi.so, ValueEditor.c and its qt_static_metacall @0x17d5b4,
// clampDigits false) [firmware]. It holds the raw value, its range and metric, and a state: the value in units of the
// last digit, toDigits(raw) = (10^(decimals + 1) × raw / resolution + 5) / 10, rounded. The screens bind value, min,
// max, then resolution and decimals, in that order (Qt 5.15 sets them so, seen on a bench [bench]), and setMinimum and
// setMaximum clamp the raw value: one outside the range opens clamped. A turn (applyOffset on the last digit) moves
// the state within toDigits(min) to toDigits(max) and sets the raw value from it, (resolution × state × 10 /
// 10^decimals + 5) / 10 within min and max; a value confirmed with no turn is the raw value as it opened. Only the last
// digit has the focus (Style.defaultValueEditorCursorControl is false): its Spinner shows every value that fits in its
// 320 px, the smaller above; the others only their own digit.
struct ValueEditor {
    long raw = 0, min = 0, max = 0, resolution = 1;
    int decimals = 0;
    long state = 0;
    ValueEditor(long value, long least, long most, long resolution_, int decimals_)
        : raw(std::min(std::max(value, least), most)), min(least), max(most), resolution(resolution_), decimals(decimals_),
          state(to_digits(raw)) {}
    long to_digits(long x) const { return (power10(decimals + 1) * x / resolution + 5) / 10; }
    long lo() const { return to_digits(min); }
    long hi() const { return to_digits(max); }
    // digitValue's value: the state within the range.
    long shown() const { return std::min(std::max(state, lo()), hi()); }
    // digitCount and valueDigitCount: floor(log10(toDigits(x))) + 1, 0 for 0.
    static int digits(long v) {
        int n = 0;
        for (; v > 0; v /= 10) ++n;
        return n;
    }
    int digit_count() const { return digits(hi()); }
    int value_digit_count() const { return digits(to_digits(raw)); }
    // applyOffset(0, offset): the step taken, 0 when at an end.
    long apply(long offset) {
        offset = offset < 0 ? std::max(offset, lo() - state) : std::min(offset, hi() - state);
        if (offset == 0) return 0;
        state += offset;
        raw = std::min(std::max((resolution * state * 10 / power10(decimals) + 5) / 10, min), max);
        return offset;
    }
    // decimalDigitIndex(0) and decimalDigitCount(0), the ScrollIndicator's: the place of the value among the values
    // of its ten, those within the range.
    long decade() const { return state / 10 * 10; }
    int digit_index() const { return static_cast<int>(state - std::max(lo(), decade())); }
    int digit_count_in_decade() const { return static_cast<int>(std::min(hi(), decade() + 9) + 1 - std::max(lo(), decade())); }
    // For the checks: the value shown, its decimals after a dot.
    std::string text() const {
        std::string digits = std::to_string(shown());
        if (decimals > 0) {
            while (static_cast<int>(digits.size()) <= decimals) digits = "0" + digits;
            digits.insert(digits.size() - static_cast<std::size_t>(decimals), ".");
        }
        return digits;
    }
};

// EditValueScreen.qml (EditQuantityScreen.qml on it): the title at x 80, centred on the height, at half opacity,
// wrapping within what the editor leaves; the editor's right edge at 480 − 80, its digits 16 wide and 40 high in
// settingsNumberFont, "." 8 wide, then the unit on the same baseline; the knob's release or long press confirms; the
// top button leaves; the bottom button leaves the menus.
struct EditValueScreen : Menus::Page {
    EditValueScreen(Menus& m, std::string title, ValueEditor v, std::string unit, std::function<void(long, long)> edited)
        : Page(m), title(std::move(title)), v(v), unit(std::move(unit)), edited(std::move(edited)) {}
    static constexpr int value_width = 16, decimal_width = 8, value_height = 40;
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        scroll.set(v.digit_index(), v.digit_count_in_decade(), -1, false);  // currentDigitIndex, currentDigitCount
        const Font& vf = s.settingsNumberFont;
        const Font& uf = s.settingsEntryFont;
        const int count = v.digit_count();
        const int unit_w = unit.empty() ? 0 : advance_width(uf, unit);
        const int editor_w = count * value_width + (v.decimals > 0 ? decimal_width : 0) + unit_w;
        lv_obj_t* t = coffee::text(root, uf, title);
        lv_obj_set_width(t, std::max(1, 480 - 80 - 80 - editor_w - 10));
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 80, 0);
        // The decimal label is centred on the height; the unit takes its baseline.
        const int baseline = 160 - vf.face->line_height / 2 + vf.face->line_height - vf.face->base_line;
        int x = 480 - 80 - editor_w;
        for (int d = count - 1; d >= 0; --d) {
            lv_obj_t* digit = box(root);
            lv_obj_set_pos(digit, x, 0);
            lv_obj_set_size(digit, value_width, 320);  // the Spinner clips
            digit_boxes.push_back(digit);
            x += value_width;
            if (d == v.decimals && v.decimals > 0) {
                lv_obj_t* dot = coffee::text(root, vf, ".");
                lv_obj_set_width(dot, decimal_width);
                lv_obj_set_style_text_align(dot, LV_TEXT_ALIGN_RIGHT, 0);
                lv_obj_set_style_opa(dot, style::inactiveOpacity, 0);
                place_by_baseline(dot, vf, x, baseline);
                x += decimal_width;
            }
        }
        if (!unit.empty()) {
            lv_obj_t* u = coffee::text(root, uf, unit);
            lv_obj_set_style_opa(u, style::inactiveOpacity, 0);
            place_by_baseline(u, uf, x, baseline);
        }
        draw(0);
    }
    // Each digit's Spinner; the focused last one moves its column by the step, as Behavior on offset does.
    void draw(long step) {
        const Font& vf = s.settingsNumberFont;
        const int count = v.digit_count();
        const int current_y = (320 - value_height) / 2;
        for (int i = 0; i < count; ++i) {
            const int d = count - 1 - i;
            lv_obj_t* b = digit_boxes[static_cast<std::size_t>(i)];
            lv_obj_clean(b);
            lv_obj_t* column = box(b);
            lv_obj_set_size(column, value_width, 320);
            const long p = power10(d);
            auto cell = [&](long value, int y, bool current) {
                const long digit = (value / p) % 10;
                const bool display_zero = d == 0 || d < v.value_digit_count() || d == v.decimals;
                lv_obj_t* l = coffee::text(column, vf, digit != 0 || display_zero ? std::to_string(digit) : "");
                lv_obj_set_width(l, value_width);
                lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_pos(l, 0, y + (value_height - vf.face->line_height) / 2);
                lv_obj_set_style_opa(l, current && d == 0 ? style::full : style::inactiveOpacity, 0);
            };
            if (d != 0) {
                cell(v.shown(), current_y, true);
                continue;
            }
            for (long k = -4; k <= 4; ++k) {
                const long value = v.shown() + k;
                if (value >= v.lo() && value <= v.hi()) cell(value, current_y + static_cast<int>(k) * value_height, k == 0);
            }
            if (step != 0) {
                lv_anim_t a;
                lv_anim_init(&a);
                lv_anim_set_var(&a, column);
                lv_anim_set_exec_cb(&a, [](void* o, int32_t y) { lv_obj_set_y(static_cast<lv_obj_t*>(o), y); });
                lv_anim_set_values(&a, static_cast<int32_t>(step * value_height), 0);
                lv_anim_set_duration(&a, style::menuMoveDuration);
                lv_anim_set_path_cb(&a, out_back);
                lv_anim_start(&a);
            }
        }
    }
    void rotated(int offset, long) override {
        const long step = v.apply(style::defaultSpinnerDirection * offset);
        scroll.set(v.digit_index(), v.digit_count_in_decade(), -1, true);
        draw(step);
    }
    void released(bool, long now) override { confirm(now); }
    void long_pressed(long now) override { confirm(now); }
    void confirm(long now) {
        // screenConfirmed(); leaveScreen(): this screen is gone after, so what it needs is copied first.
        const auto done = edited;
        const long value = v.raw;
        m.leave_screen(now);
        done(value, now);
    }
    std::string text() const override { return title + ": " + v.text() + unit; }
    ButtonConfiguration buttons;
    ScrollIndicator scroll;
    std::string title;
    ValueEditor v;
    std::string unit;
    std::function<void(long, long)> edited;
    std::vector<lv_obj_t*> digit_boxes;
};

// EditQuantityScreen.qml: an EditValueScreen of a quantity, in its metric; what is edited goes back as a raw value.
inline std::unique_ptr<EditValueScreen> edit_quantity(Menus& m, std::string title, long raw, long min, long max,
                                               const Metric& q, std::function<void(long, long)> edited) {
    return std::make_unique<EditValueScreen>(m, std::move(title), ValueEditor(raw, min, max, q.resolution, q.decimals), q.unit,
                                             std::move(edited));
}

// ChoicePopUp.qml's option: 280 × 40, its text right-aligned and centred on the height; white when selected, the
// selection colour when it is the value in use, else white at half opacity.
struct ChoiceOption : ListItem {
    ChoiceOption(lv_obj_t* parent, const Style&, std::string t, bool is_selected_index, const Font& font)
        : option(std::move(t)), is_selected_index(is_selected_index) {
        obj = box(parent);
        h = 40;
        lv_obj_set_size(obj, 280, 40);
        label = coffee::text(obj, font, option);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);
        set_selected(false);
    }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(label, sel || is_selected_index ? style::full : style::inactiveOpacity, 0);
        lv_obj_set_style_text_color(
            label, lv_color_hex(sel ? style::activeColor : is_selected_index ? style::selectionColor : style::inactiveColor), 0);
    }
    std::string text() const override { return option + (is_selected_index ? " (current)" : ""); }
    std::string option;
    bool is_selected_index;
    lv_obj_t* label = nullptr;
};

// ChoicePopUp.qml: the question at (80, 140), its baseline 30 below, at half opacity (orange and whole when a warning, with the warning icon at (64, 56)); with an icon (iconSource), its Row
// puts the icon first, 32 × 32 at y 4 and half opacity, the question 8 after it; the options right-aligned to
// 480 − 80; the cursor on the first option unless initialIndex says otherwise; the knob's release selects; the top
// button cancels and leaves; the bottom button leaves the menus. The question's width is impl.questionWidthMax,
// max(480 − the widest option's advanceWidth − 80 − 80 − the icon's 32 when shown − 10, 0) (the Row's spacing of 8
// left out, as there), Text.Wrap, no elide: it wraps at a word, else within one, and runs on below for as many lines
// as it takes. Here at least 1, LVGL's least.
struct ChoicePopUp : ListPage {
    ChoicePopUp(Menus& m, std::string title, std::vector<std::string> options, int selected_index,
                std::function<void(int, long)> selected, bool warning = false, int initial_index = -1)
        : ListPage(m), title(std::move(title)), options(std::move(options)), selected_index(selected_index),
          initial_index(initial_index), warning(warning), on_selected(std::move(selected)) {
        old_index = selected_index;
    }
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        if (warning) image(root, s, icons::warning, 64, 56, style::full, style::warningColor);
        const Font& f = s.settingsEntryFont;
        int widest = 0;
        for (auto& o : options) widest = std::max(widest, advance_width(f, o));
        if (icon) image(root, s, icon, 80, 140 + 4, style::inactiveOpacity);
        lv_obj_t* t = coffee::text(root, f, title, warning ? style::warningColor : style::activeColor);
        lv_obj_set_width(t, std::max(1, 480 - widest - 80 - 80 - (icon ? 32 : 0) - 10));
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_opa(t, warning ? style::full : style::inactiveOpacity, 0);
        place_by_baseline(t, f, 80 + (icon ? 32 + 8 : 0), 140 + 30);
        list.build(root, 480 - 80 - 280, 280);
        for (int i = 0; i < static_cast<int>(options.size()); ++i)
            list.add(std::make_unique<ChoiceOption>(list.column(), s, options[static_cast<std::size_t>(i)], i == selected_index, f));
        positioned();
        if (initial_index >= 0) {
            list.select_absolute(initial_index, false);
            scroll.set(list.current_index(), list.count(), old_index, false);
        }
        if (current_changed && list.current_index() != 0) current_changed(list.current_index());
    }
    ~ChoicePopUp() override {
        if (about_to_leave) about_to_leave();
    }
    void rotated(int offset, long now) override {
        const int before = list.current_index();
        ListPage::rotated(offset, now);
        if (current_changed && list.current_index() != before) current_changed(list.current_index());
    }
    void top(long now) override {
        const auto c = canceled;  // dialogCanceled, then it leaves
        if (c) c(now);
        m.leave_screen(now);
    }
    void released(bool, long now) override {
        const auto selected = on_selected;  // it leaves this screen
        selected(list.current_index(), now);
    }
    std::string text() const override { return title + "\n" + list.text(); }
    std::string title;
    std::vector<std::string> options;
    int selected_index, initial_index;
    bool warning;
    std::function<void(int, long)> on_selected;
    const char* icon = nullptr;  // iconSource
    // onCurrentIndexChanged (from 0, where the list starts, as Qt's currentIndex does), onDialogCanceled (the top
    // button) and onAboutToLeaveScreen (however it goes).
    std::function<void(int)> current_changed;
    std::function<void(long)> canceled;
    std::function<void()> about_to_leave;
};

// SettingChoiceValue.qml: a SettingControl whose right text is the name of its value among NAMES (INDEX), else the
// value as text (UNNAMED); its click opens a ChoicePopUp of the title, the names and, for a value not named, the value
// as one more option, the cursor on the value (initialIndex); a named option's selection calls SELECTED with its
// index, and the popup leaves (here first, so that a refusal's ErrorPopup stays).
inline SettingControl& choice_value(SettingsScreen& p, std::string title, std::vector<std::string> names, int index,
                                    std::string unnamed, std::function<void(int, long)> selected) {
    const bool named = index >= 0 && index < static_cast<int>(names.size());
    auto& c = p.add<SettingControl>(title, named ? names[static_cast<std::size_t>(index)] : unnamed);
    Menus& m = p.m;
    c.clicked = [&m, title, names, index, named, unnamed, selected](long now) {
        auto options = names;
        if (!named) options.push_back(unnamed);
        const int n = static_cast<int>(names.size());
        m.push(std::make_unique<ChoicePopUp>(
                   m, title, options, -1,
                   [&m, n, selected](int i, long at) {
                       m.leave_screen(at);
                       if (i >= 0 && i < n) selected(i, at);
                   },
                   false, named ? index : n),
               now);
    };
    return c;
}

// ErrorPopup.qml: the warning icon at (64, 56) in orange, the title at (80, 140), its baseline 30 below, in orange;
// one option, "Ok", in a 280 wide row right-aligned to 480 − 80; the knob's release confirms and leaves; no 4
// minutes' leave. Its titleLabel has no width, no wrapMode and no elide, unlike ChoicePopUp's: each line of the title,
// broken only where the text says \n, is as long as it is, and a long one runs on under "Ok", which shares the first
// line's row, as the stock draws it.
struct ErrorPopup : ListPage {
    ErrorPopup(Menus& m, std::string title) : ListPage(m), title(std::move(title)) {}
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        image(root, s, icons::warning, 64, 56, style::full, style::warningColor);
        lv_obj_t* t = coffee::text(root, s.settingsEntryFont, title, style::warningColor);
        place_by_baseline(t, s.settingsEntryFont, 80, 140 + 30);
        list.build(root, 480 - 80 - 280, 280);
        list.add(std::make_unique<ChoiceOption>(list.column(), s, "Ok", false, s.settingsEntryFont));
        positioned();
    }
    void released(bool, long now) override { m.leave_screen(now); }
    bool menu_observer() const override { return false; }
    std::string text() const override { return title + "\n" + list.text(); }
    std::string title;
};

// FactoryResetWizard.qml and, with EMERGENCY, FactoryResetScreen.qml (updates.cpp): the question, the reset asked of
// the control program, its done screen.
void factory_reset(Menus& m, long now, bool emergency);
// Whether a firmware update is under way, as the FirmwareUpdateScreen shows it (updates.cpp): a StandbyController's
// blocked state.
bool update_running(const nlohmann::json& state);

}  // namespace coffee
