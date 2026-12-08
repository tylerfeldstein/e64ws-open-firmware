#include "list.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>


namespace coffee {

namespace {

lv_obj_t* rectangle(lv_obj_t* parent, int x, int y, int w, int h, uint32_t colour, lv_opa_t opa) {
    lv_obj_t* r = box(parent);
    lv_obj_set_pos(r, x, y);
    lv_obj_set_size(r, w, h);
    lv_obj_set_style_bg_color(r, lv_color_hex(colour), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(r, opa, 0);
    return r;
}

// Qt's Easing.OutBack, its overshoot 1.70158: what every Behavior on y of the stock's menus uses.
int32_t out_back(const lv_anim_t* a) {
    const double t = static_cast<double>(a->act_time) / a->duration - 1.0, s = 1.70158;
    const double p = t * t * ((s + 1) * t + s) + 1;
    return a->start_value + static_cast<int32_t>((a->end_value - a->start_value) * p);
}

void set_y(void* o, int32_t y) { lv_obj_set_y(static_cast<lv_obj_t*>(o), y); }

void move_y(lv_obj_t* o, int to, bool animate) {
    lv_anim_delete(o, set_y);
    if (!animate) return lv_obj_set_y(o, to);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, set_y);
    lv_anim_set_values(&a, lv_obj_get_y(o), to);
    lv_anim_set_duration(&a, style::menuMoveDuration);
    lv_anim_set_path_cb(&a, out_back);
    lv_anim_start(&a);
}

std::string upper(std::string s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            s[i] = static_cast<char>(std::toupper(c));
        } else if (c == 0xC3 && i + 1 < s.size()) {
            // Latin-1's small letters à to þ (UTF-8 C3 A0 to C3 BE, but ÷) as their capitals, for a name typed with them.
            const auto n = static_cast<unsigned char>(s[i + 1]);
            if (n >= 0xA0 && n <= 0xBE && n != 0xB7) s[i + 1] = static_cast<char>(n - 0x20);
            ++i;
        }
    }
    return s;
}

std::string one_line(std::string s) {
    std::replace(s.begin(), s.end(), '\n', ' ');
    return s;
}

// The line box of a Text with lineHeight 32 (Text.FixedHeight) starts 18 above its baseline: SettingControl's
// subtitle box at 16 + 32 × the title's lines holds its baseline at 18, its title's first at 34.
constexpr int line_pitch = 32, above_baseline = 18;

}  // namespace

void ButtonConfiguration::build(lv_obj_t* parent, const Style& s, const char* top_icon, const char* bottom_icon,
                                const char* rotary_icon) {
    top = image(parent, s, top_icon, 8, 60);
    // HierarchyIndicator.qml: its depth is always shown as the first (currentDepth = 0 whatever the depth, so in the
    // stock): one white line 40 × 2.
    rectangle(parent, 8, 159, 40, 2, style::activeColor, style::full);
    bottom = image(parent, s, bottom_icon, 8, 220);
    rotary = image(parent, s, rotary_icon, 480 - 20 - 20, 160 - 20);
}

void ButtonConfiguration::set_bottom(const Style& s, const char* icon) { set_image(bottom, s, icon); }

void ScrollIndicator::build(lv_obj_t* parent) {
    column = box(parent);
    lv_obj_set_pos(column, 480 - 48, 159);
    lv_obj_set_size(column, 48, LV_SIZE_CONTENT);
}

void ScrollIndicator::set(int current, int count, int old, bool animate) {
    lv_obj_clean(column);
    for (int i = 0; i < count; ++i) {
        const bool now = i == current;
        const uint32_t colour = now ? style::activeColor : i == old ? style::selectionColor : style::inactiveColor;
        rectangle(column, now ? 0 : 20, i * 6, now ? 40 : 20, 2, colour, now ? style::full : style::inactiveOpacity);
    }
    lv_obj_set_height(column, count * 6);
    move_y(column, 159 - current * 6, animate);
}

void MenuList::build(lv_obj_t* parent, int x, int width, int height) {
    height_ = height;
    box_ = box(parent);
    lv_obj_set_pos(box_, x, 0);
    lv_obj_set_size(box_, width, height);  // clip: true; LVGL clips children to their parent
    column_ = box(box_);
    lv_obj_set_size(column_, width, LV_SIZE_CONTENT);
    lv_obj_set_y(column_, height / 2);
}

void MenuList::add(std::unique_ptr<ListItem> item) {
    lv_obj_set_hidden(item->obj, !item->visible);
    items_.push_back(std::move(item));
}

void MenuList::positioned() {
    lookup_.clear();
    for (auto& i : items_)
        if (i->visible && !i->passive) lookup_.push_back(i.get());
    auto it = std::find(lookup_.begin(), lookup_.end(), current_item_);
    current_ = it == lookup_.end() ? 0 : static_cast<int>(it - lookup_.begin());
    ListItem* now = lookup_.empty() ? nullptr : lookup_[static_cast<std::size_t>(current_)];
    if (current_item_ && current_item_ != now) current_item_->set_selected(false);
    current_item_ = now;
    if (now) now->set_selected(true);
    layout(false);
}

void MenuList::select_relative(int offset) {
    if (lookup_.empty()) return;
    const int to = std::clamp(current_ + offset, 0, count() - 1);
    if (to != current_) select_absolute(to, true);
}

bool MenuList::select_absolute(int index, bool animate) {
    if (index < 0 || index >= count() || (index == current_ && current_item_)) return false;
    if (current_item_) current_item_->set_selected(false);
    current_ = index;
    current_item_ = lookup_[static_cast<std::size_t>(index)];
    current_item_->set_selected(true);
    layout(animate);
    return true;
}

ListItem* MenuList::current_item() const { return current_item_; }

void MenuList::layout(bool animate) {
    // Column: the visible items one under the other; the list's y keeps the selected item's offset at height / 2.
    int y = 0, selected_y = 0;
    for (auto& i : items_) {
        if (!i->visible) continue;
        lv_obj_set_y(i->obj, y);
        if (i.get() == current_item_) selected_y = y;
        y += i->height();
    }
    lv_obj_set_height(column_, y);
    move_y(column_, current_item_ ? height_ / 2 - (selected_y + current_item_->offset()) : height_ / 2, animate);
}

std::string MenuList::text() const {
    std::string s;
    for (auto& i : items_) {
        if (!i->visible) continue;
        s += (i.get() == current_item_ ? "> " : "  ") + i->text() + "\n";
    }
    return s;
}

SettingControl::SettingControl(lv_obj_t* parent, const Style& s, std::string title_, std::string right_text_,
                               const char* right_icon_, const char* left_icon, std::string sub_title_,
                               bool sub_title_active_, bool development_extra)
    : style(s), title(std::move(title_)), right_text(std::move(right_text_)), sub_title(std::move(sub_title_)),
      right_icon(right_icon_), sub_title_active(sub_title_active_) {
    obj = box(parent);
    const int width = 320, row_spacing = 8;
    const Font& f = s.settingsEntryFont;
    const bool has_left = left_icon && *left_icon, has_right_icon = right_icon && *right_icon;
    // SettingControl.qml's widths, as it reckons them.
    auto native = [&](const std::string& t) {
        int w = 0;
        std::size_t a = 0;
        while (true) {
            const std::size_t b = t.find('\n', a);
            w = std::max(w, advance_width(f, t.substr(a, b == std::string::npos ? std::string::npos : b - a)));
            if (b == std::string::npos) return w;
            a = b + 1;
        }
    };
    const int icons_group = (has_left ? 40 : 0) + (has_right_icon ? 40 : 0);
    const int right_native = native(right_text);
    // row0Width: title + icons + right text (the QML's "+ rowSpacing" stands after a semicolon, so is not added).
    const bool fits_row0 = native(title) + icons_group + right_native < width;
    const bool fits_row1 = native(sub_title) + right_native + row_spacing < width;
    const int right_w = right_text.empty() ? 0 : std::min(right_native + row_spacing, width);
    const int title_w = std::max(0, std::max(0, width - icons_group) - (fits_row0 ? right_w : 0));
    const int title_lines = std::max(1, line_count(f, title, std::max(1, title_w)));
    auto content_width = [&](const std::string& t, int w) {
        // The widest line of T wrapped within W: Qt's contentWidth.
        lv_point_t p;
        lv_text_get_size(&p, t.c_str(), f.face, f.spacing, 0, std::max(1, w), LV_TEXT_FLAG_NONE);
        return p.x;
    };
    int row = 2;
    if (fits_row0) row = 0;
    else if (content_width(title, title_w) + icons_group + right_w < width) row = 0;
    else if (fits_row1) row = 1;
    else if (content_width(sub_title, width) + right_w < width) row = 1;
    const int sub_w = width - (row == 1 ? right_w : 0);
    const int sub_lines = sub_title.empty() ? 0 : line_count(f, sub_title, sub_w);

    const int title_x = has_left ? 40 : 0;
    if (has_left) dimmed.push_back(image(obj, s, left_icon, 0, 8));
    lv_obj_t* t = coffee::text(obj, f, title, development_extra ? style::developmentExtraColor : style::activeColor);
    lv_obj_set_width(t, std::max(1, title_w));
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
    place_by_baseline(t, f, title_x, 34, line_pitch);
    dimmed.push_back(t);
    const int sub_y = 16 + line_pitch * title_lines;
    if (!sub_title.empty()) {
        sub_label = coffee::text(obj, f, sub_title);
        lv_obj_set_width(sub_label, std::max(1, sub_w));
        lv_label_set_long_mode(sub_label, LV_LABEL_LONG_MODE_WRAP);
        place_by_baseline(sub_label, f, title_x, sub_y + above_baseline, line_pitch);
    }
    const int sub_bottom = sub_title.empty() ? sub_y : sub_y + line_pitch * sub_lines;
    int right_bottom = 0;
    if (!right_text.empty()) {
        const int top = row == 0 ? 0 : row == 1 ? sub_y : sub_bottom;
        const int baseline = top + (row == 0 ? 34 : 18);
        lv_obj_t* r = coffee::text(obj, f, elide_left(f, right_text, right_w));
        lv_obj_set_width(r, right_w);
        lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_RIGHT, 0);
        place_by_baseline(r, f, width - right_w, baseline);
        dimmed.push_back(r);
        right_bottom = baseline + f.face->base_line;
    }
    if (has_right_icon) {
        right_image = image(obj, s, right_icon, width - right_w - 40 + 8, 8);
        dimmed.push_back(right_image);
    }
    // height: the largest of the boxes' bottoms.
    h = std::max({has_left ? 40 : 0, 16 + line_pitch * title_lines, sub_bottom, has_right_icon ? 40 : 0, right_bottom});
    lv_obj_set_size(obj, width, h);
    set_selected(false);
}

void SettingControl::set_selected(bool s) {
    selected = s;
    for (auto* o : dimmed) lv_obj_set_style_opa(o, s ? style::full : style::inactiveOpacity, 0);
    if (sub_label) lv_obj_set_style_opa(sub_label, s && sub_title_active ? style::full : style::inactiveOpacity, 0);
}

std::string SettingControl::text() const {
    std::string s = one_line(title);
    if (!sub_title.empty()) s += " / " + one_line(sub_title);
    if (!right_text.empty()) s += " = " + right_text;
    if (right_icon && std::string(right_icon) == icons::menuSubMenuArrow) s += " >";
    return s;
}

SettingToggle::SettingToggle(lv_obj_t* parent, const Style& s, std::string title_, bool active_)
    : SettingControl(parent, s, std::move(title_), "", active_ ? icons::settingToggleActive : icons::settingToggleInactive),
      active(active_) {}

void SettingToggle::set_active(bool a) {
    active = a;
    right_icon = a ? icons::settingToggleActive : icons::settingToggleInactive;
    set_image(right_image, style, right_icon);
}

std::string SettingToggle::text() const { return one_line(title) + (active ? " [on]" : " [off]"); }

SettingColour::SettingColour(lv_obj_t* parent, const Style& s, std::string title_, uint32_t rgb_)
    : SettingControl(parent, s, std::move(title_)), rgb(rgb_) {
    lv_obj_t* dot = rectangle(obj, 320 - 40 + 8, 8, 32, 32, rgb, style::full);
    lv_obj_set_style_radius(dot, 16, 0);
}

std::string SettingColour::text() const {
    char hex[8];
    std::snprintf(hex, sizeof hex, "#%06x", static_cast<unsigned>(rgb & 0xFFFFFF));
    return one_line(title) + " (" + hex + ")";
}

SettingsHeadline::SettingsHeadline(lv_obj_t* parent, const Style& s, std::string title_) : title(std::move(title_)) {
    passive = true;
    obj = box(parent);
    const Font& f = s.settingsHeadlineFont;
    const std::string caps = upper(title);  // the font's AllUppercase
    const int lines = line_count(f, caps, 320);
    h = 32 + 32 * lines;
    lv_obj_set_size(obj, 320, h);
    lv_obj_set_style_opa(obj, style::inactiveOpacity, 0);
    lv_obj_t* l = coffee::text(obj, f, caps);
    lv_obj_set_width(l, 320);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    place_by_baseline(l, f, 0, 48, line_pitch);
    rectangle(obj, 0, h - 10, 320, 2, style::activeColor, style::full);
}

std::string SettingsHeadline::text() const { return upper(one_line(title)); }

SettingsSeparator::SettingsSeparator(lv_obj_t* parent) {
    passive = true;
    obj = box(parent);
    h = 16;
    lv_obj_set_size(obj, 320, 16);
    rectangle(obj, 0, 7, 320, 2, style::inactiveColor, style::inactiveOpacity);
}

SettingsGroup::SettingsGroup(lv_obj_t* parent) {
    obj = box(parent);
    lv_obj_set_size(obj, 320, 0);
}

void SettingsGroup::add(std::unique_ptr<SettingControl> setting) {
    lv_obj_set_y(setting->obj, h);
    h += setting->height();
    lv_obj_set_height(obj, h);
    settings.push_back(std::move(setting));
}

void SettingsGroup::set_selected(bool s) {
    selected = s;
    for (auto& c : settings) c->set_selected(s);
}

std::string SettingsGroup::text() const {
    std::string s;
    for (auto& c : settings) s += (s.empty() ? "" : " | ") + c->text();
    return s;
}

SettingScrollText::SettingScrollText(lv_obj_t* parent, const Style& s, std::string t) : body(std::move(t)) {
    obj = box(parent);
    const Font& f = s.settingsEntryFont;
    label = coffee::text(obj, f, body);
    lv_obj_set_width(label, 320);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    place_by_baseline(label, f, 0, 26);
    lines = std::max(1, line_count(f, body, 320));
    h = f.face->line_height;
    // The list stacks it by h; its box holds the whole text, which LVGL would clip to a smaller one.
    lv_obj_set_size(obj, 320, h * lines);
    set_selected(false);
}

void SettingScrollText::set_selected(bool s) {
    selected = s;
    show();
}

void SettingScrollText::show() {
    bool any = selected;
    for (auto* d : helpers) any = any || d->selected;
    lv_obj_set_style_opa(label, any ? style::full : style::inactiveOpacity, 0);
}

SettingScrollTextHelper::SettingScrollTextHelper(lv_obj_t* parent, SettingScrollText& owner) : owner(owner) {
    obj = box(parent);
    h = owner.h;
    lv_obj_set_size(obj, 320, h);
}

void SettingScrollTextHelper::set_selected(bool s) {
    selected = s;
    owner.show();
}

SettingScrollText& add_scroll_text(MenuList& list, const Style& s, std::string text) {
    auto t = std::make_unique<SettingScrollText>(list.column(), s, std::move(text));
    SettingScrollText& out = *t;
    list.add(std::move(t));
    for (int i = 0; i < out.lines - 1; ++i) {
        auto helper = std::make_unique<SettingScrollTextHelper>(list.column(), out);
        out.helpers.push_back(helper.get());
        list.add(std::move(helper));
    }
    return out;
}

}  // namespace coffee
