// Edit Recipes and a recipe's screens, each ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]: RecipeMenuScreen.qml,
// RecipeSettingsScreen.qml, RecipeModeScreen.qml, RecipeTypeScreen.qml, RecipeIconScreen.qml, and from Components/
// RecipeSettingItem.qml, RecipeIcon.qml, RecipeValueScreen.qml with EditValueControl.qml, EditDigit.qml, Spinner.qml
// and SpinnerItem.qml; GbsEnableScreen.qml, GbsInfoScreen.qml and RecipeSettingsScreen's idGbsAutoGrindInfoScreen. What the QML asks of the stock's C++ (Recipe, RecipeMetrics) is read from
// the decompiled stock's application/by-namespace/Recipe.c and RecipeMetrics.c and from libNgxUi.so's data, its
// address named where it is used.
//
// Grind by Sync is the stock's StandardGbs with a Bookoo scale's brew times (../../research/bookoo-link.md): a recipe's
// recipeHasStandardGbs is the control program's "gbs" of it, and gbsAllowedForRecipe is Bookoo.GbsEnabled on.
// Left out, as their QML conditions make them so here: "Brew Time Input" (ManualGbs: the E64 WS's board has no
// gbsModeManualEnabled [open], and the scale gives the brew time), GbsEnableScreen's grouphead selection (no
// machine); the cloud ("Cloud Recipes", cloud-published recipes and their CprInfoScreen); "Assisted Dial-In"
// (visible: false in the stock).
// "Portafilter Management" and "PF Allocation" open the screens of portafilters.cpp.
#include <algorithm>
#include <cmath>

#include "editors.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

// ---- The stock's C++ that the QML calls. ----

// systemVariantManager.currentVariant.hasLoadCell: the E64 WS weighs.
constexpr bool has_load_cell = true;
// recipes.modeManualAllowed: RecipeManager::modeManualAllowed reads BoardConstants + 0x14 (RecipeManager.c 0x3eb6cc),
// a constant of the application binary: NgxUiApp's hsgBoardConstants (.data.rel.ro 0x399c4: board type 2, "HSG")
// has 0 there, its ng2BoardConstants 1. So the E64 WS offers no "Manual based", and setRecipeMode refuses it.
constexpr bool mode_manual_allowed = false;
// The board, DriverGlobal::BoardType: the E64 WS's is the HSG board, 2 (notes/hardware-layer.md).
constexpr int board_type = 2;

// The json of recipe INDEX, as the control program gives the recipes; null when it is not there.
const nlohmann::json* recipe_row(const MenuData& d, int index) {
    if (!d.recipes.is_array()) return nullptr;
    for (const auto& r : d.recipes)
        if (r.value("recipe_index", -1) == index) return &r;
    return nullptr;
}

std::string text_of(const nlohmann::json& r, const char* key) {
    const auto it = r.find(key);
    return it != r.end() && it->is_string() ? it->get<std::string>() : "";
}

// A number of the row; null, as an INTEGER column the stock reads into an int, is 0.
long number_of(const nlohmann::json& r, const char* key) {
    const auto it = r.find(key);
    return it != r.end() && it->is_number() ? std::lround(it->get<double>()) : 0;
}

bool active_of(const nlohmann::json& r) {
    const auto it = r.find("active");
    if (it == r.end()) return false;
    if (it->is_boolean()) return it->get<bool>();
    return it->is_number() && it->get<double>() != 0;
}

// GbsService::recipeHasStandardGbs: the control program's "gbs" of the recipe, its Grind by Sync on and the scale's.
bool gbs_of(const nlohmann::json& r) {
    const auto it = r.find("gbs");
    return it != r.end() && it->is_boolean() && it->get<bool>();
}

// GbsService::gbsAllowedForRecipe: the stock's by the recipe's mode, among the modes the application allows it
// [firmware, GbsService.c 0x352044; the modes set by the application binary, open]; here, Grind by Sync with the scale
// on, for any mode.
bool gbs_allowed(const MenuData& d) { return setting(d.settings, "Bookoo.GbsEnabled") == "true"; }

// GbsService::initializationValueString (GbsService.c 0x3593ec): the start value formatted by its metric without the
// unit, the control program's start_um in whole µm; with none, empty [open: the stock's own string for none].
std::string gbs_start_string(const nlohmann::json& r) {
    const auto it = r.find("gbs_data");
    if (it == r.end() || !it->is_string()) return "";
    const auto j = nlohmann::json::parse(it->get<std::string>(), nullptr, false);
    if (!j.is_object() || !j.contains("start_um") || !j["start_um"].is_number()) return "";
    return std::to_string(std::lround(j["start_um"].get<double>()));
}

// Recipe::getBrewTimeString (Recipe.c 0x3092c8): QString::number(brewTime × 0.001, 'f', 1).
std::string brew_time_string(const nlohmann::json& r) {
    char t[32];
    std::snprintf(t, sizeof t, "%.1f", static_cast<double>(number_of(r, "brew_time_ms")) * 0.001);
    return t;
}

// NgxSqliteTypes::RecipeType's values (the recipe_types table): 1 SingleShot, 2 DoubleShot, 3 Custom, 4 Filter,
// 5 SingleLongShot, 6 DoubleLongShot; RecipeIcon's (recipe_icons): 1 BottomlessCup, 3 DoubleCup, 4 DoublePortafilter,
// 5 SingleCup, 6 SinglePortafilter.
const std::vector<std::string> type_names{"", "SingleShot", "DoubleShot", "Custom", "Filter", "SingleLongShot", "DoubleLongShot"};
const std::vector<std::string> icon_names{"", "BottomlessCup", "", "DoubleCup", "DoublePortafilter", "SingleCup", "SinglePortafilter"};

int number_in(const std::vector<std::string>& names, const std::string& name) {
    for (std::size_t i = 1; i < names.size(); ++i)
        if (!name.empty() && names[i] == name) return static_cast<int>(i);
    return 0;
}

// RecipeMetrics::recipeModeName (RecipeMetrics.c 0x3f626c; its strings at 0x3f62b0 ff. of libNgxUi.so).
std::string mode_name(const std::string& mode) {
    if (mode == "ByWeight") return "Weight based";
    if (mode == "ByTime") return "Time based";
    return "Manual based";
}

// RecipeMetrics::recipeTypeName (RecipeMetrics.c 0x3f62e4; its strings at 0x3f6324 ff.): 6 and any other value
// "Double long shot".
std::string type_name(int type) {
    switch (type) {
        case 1: return "Single shot";
        case 2: return "Double shot";
        case 3: return "Custom";
        case 4: return "Filter";
        case 5: return "Single long shot";
        default: return "Double long shot";
    }
}

// Recipe::getValueString (Recipe.c 0x309214): the amount × 0.001 with one decimal by weight and by time, "0.0" by hand.
std::string value_string(const nlohmann::json& r) {
    const std::string mode = text_of(r, "mode");
    if (mode != "ByWeight" && mode != "ByTime") return "0.0";
    char s[32];
    std::snprintf(s, sizeof s, "%.1f", static_cast<double>(number_of(r, "amount")) * 0.001);
    return s;
}

// Recipe::getBrewWeightString (Recipe.c 0x309354): QString::number(brewWeight × 0.001, 'f', 0) (its "mov r2, #0").
std::string brew_weight_string(const nlohmann::json& r) {
    char s[32];
    std::snprintf(s, sizeof s, "%.0f", static_cast<double>(number_of(r, "brew_weight_mg")) * 0.001);
    return s;
}

// The ValueMetrics (RecipeMetrics.c 0x3f6108 valueMetricForRecipe): weightMetric by weight, timeMetric by time and by
// hand, else {1, 0, ""}; brewWeightMetric {1000, 0, "g"}.
constexpr Metric timeMetric{1000, 1, "s"};
constexpr Metric brewWeightMetric{1000, 0, "g"};
constexpr Metric noMetric{1, 0, ""};
const Metric& value_metric(const std::string& mode) {
    if (mode == "ByWeight") return weightMetric;
    if (mode == "ByTime" || mode == "Manually") return timeMetric;
    return noMetric;
}

// RecipeMetrics.weightRange and timeRange, its properties 4 and 2 (RecipeMetrics::qt_static_metacall @0x16757c): 5000
// to 30000 mg and 200 to 60000 ms, as valueRangeForRecipe (RecipeMetrics.c 0x3f61b8) gives them too.
constexpr long weight_least = 5000, weight_most = 30000, time_least = 200, time_most = 60000;
// Recipe::brewWeightRange (Recipe.c 0x309400): 10000 to 80000 mg whatever the base type.
// RecipeMetrics.brewTimeRange: 15000 to 50000 ms, as the control program takes it; brewTimeMetric as getBrewTimeString
// shows it, {1000, 1, "s"} [open: the metric's own values].
constexpr long brew_time_least = 15000, brew_time_most = 50000;
constexpr Metric brewTimeMetric{1000, 1, "s"};
constexpr long brew_weight_least = 10000, brew_weight_most = 80000;
// RecipeMetrics.ddRange, its property 6: 2 to 500 µm. withNewLimitsIfSmaller (QuantityRangeVariant @0x304ae8) narrows
// it to the agsa limits, the stock's (agsa_limits, menu.hpp).
constexpr long dd_least_um = 2, dd_most_um = 500;

// Recipe::listOfAvailableTypes(hasAnyGbs, boardType) (Recipe.c 0x309718, its tables at 0x4a4688 ff. of libNgxUi.so).
std::vector<int> available_types(bool gbs) {
    if (!gbs) return board_type == 2 ? std::vector<int>{1, 2, 3} : std::vector<int>{1, 2, 3, 5, 6};
    return board_type == 2 ? std::vector<int>{1, 2} : std::vector<int>{1, 2, 5, 6};
}

// Recipe::listOfAvailableIcons(hasAnyGbs) (Recipe.c 0x309504, its tables at 0x4a4654 ff.), by the recipe's type.
std::vector<int> available_icons(int type, bool gbs) {
    switch (type) {
        case 1: return gbs ? std::vector<int>{5} : std::vector<int>{5, 6};
        case 5: return {5};
        case 2: return gbs ? std::vector<int>{3} : std::vector<int>{3, 4};
        case 6: return {3};
        default: return {1, 3, 4, 5, 6};
    }
}

bool long_shot(int type) { return type == 5 || type == 6; }


// ---- Drawing. ----

int font_height(const Font& f) { return f.face->line_height; }
int font_ascent(const Font& f) { return f.face->line_height - f.face->base_line; }

// RecipeIcon.qml: 89 × 80 (the 80 px image and half an overlay); the image at x 9; the overlays 18 × 18 from x 80 − 18
// leftwards, each the next one's width further left, at y 10 for icons 4 and 6, 80 − 18 − 10 for 1, 3 and 5, else 0:
// the cloud's (none here), GbS's (link-blue) with GBS, then the mode's; each image painted in COLOUR ("/" + color).
// MODE "" draws no mode overlay, as RecipeIconScreen leaves it.
// Not normalSize: the image 50, the overlays 12, so 56 x 50, the image at x 6, the overlays from 50 - 12, at 10 or
// 50 - 12 - 10; the files, 80 and 18 px, scaled to it.
lv_obj_t* recipe_icon(lv_obj_t* parent, const Style& s, int icon, const std::string& mode, bool long_shot_, uint32_t colour,
                      int x, int y, bool normal = true, bool gbs = false) {
    const int size = normal ? 80 : 50, overlay_size = normal ? 18 : 12;
    auto sized = [&](lv_obj_t* img, int px) {
        if (normal) return;
        lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
        lv_obj_set_size(img, px, px);
    };
    lv_obj_t* o = box(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, size + overlay_size / 2, size);
    const char* plain = nullptr;
    switch (icon) {
        case 1: plain = icons::recipePlainBottomlessCup; break;
        case 3: plain = long_shot_ ? icons::recipePlainDoubleLongCup : icons::recipePlainDoubleCup; break;
        case 4: plain = icons::recipePlainDoublePortafilter; break;
        case 5: plain = long_shot_ ? icons::recipePlainSingleLongCup : icons::recipePlainSingleCup; break;
        case 6: plain = icons::recipePlainSinglePortafilter; break;
        default: break;
    }
    sized(image(o, s, plain, overlay_size / 2, 0, style::full, colour), size);
    std::vector<const char*> overlays;
    if (gbs) overlays.push_back(icons::recipeOverlayGbsBlue);
    if (mode == "ByTime") overlays.push_back(icons::recipeOverlayGbtWhite);
    else if (mode == "ByWeight") overlays.push_back(icons::recipeOverlayGbwWhite);
    else if (mode == "Manually") overlays.push_back(icons::recipeOverlayManualWhite);
    const int top = 10, bottom = size - overlay_size - 10;
    const int oy = icon == 1 || icon == 3 || icon == 5 ? bottom : icon == 4 || icon == 6 ? top : 0;
    for (std::size_t i = 0; i < overlays.size(); ++i)
        sized(image(o, s, overlays[i], size - overlay_size * static_cast<int>(i + 1), oy, style::full, colour), overlay_size);
    return o;
}

// RecipeSettingItem.qml: x 54, 372 wide (480 − 54 − 54), its height its row's + 24, the whole at half opacity unless
// selected. The row, centred, is the title (recipeSettingFont, wrapping within what the rest leaves, its own top at
// the row's), an icon (a 48 × 48 box, vertically centred, its 32 px image anchored both centerIn and top + 4, which
// Qt resolves to y 4 and a height of 2 × (24 − 4) = 40), the value (vertically centred) and its unit (its bottom
// valueUnitOffsetY above the value's), one after the other. The row's width leaves the title out and the title starts
// half its width left of the row, so title and rest together are centred. Its height takes each part's, the hidden
// ones' too: an empty Text is one line of its font high, the icon's box 48.
struct RecipeSettingItem : ListItem {
    struct Spec {
        std::string title;
        const char* icon = nullptr;
        std::string value;
        const Font* value_font = nullptr;  // recipeSettingFont
        std::string unit;
        const Font* unit_font = nullptr;  // recipeSettingUnitFont
        int unit_offset = 2;              // valueUnitOffsetY
        int pf = -1;                      // pfSelection, its PortafilterIcon shown (pfVisible) when not below 0
        static Spec titled(std::string t) {
            Spec s;
            s.title = std::move(t);
            return s;
        }
    };
    static constexpr int width = 480 - 54 - 54, spacing = 24;
    RecipeSettingItem(lv_obj_t* parent, const Style& s, Spec p) {
        obj = box(parent);
        lv_obj_set_x(obj, 54);
        const Font& tf = s.recipeSettingFont;
        const Font& vf = p.value_font ? *p.value_font : s.recipeSettingFont;
        const Font& uf = p.unit_font ? *p.unit_font : s.recipeSettingUnitFont;
        const bool has_title = !p.title.empty(), has_icon = p.icon && *p.icon, has_value = !p.value.empty(),
                   has_unit = !p.unit.empty(), has_pf = p.pf >= 0;
        const int icon_w = (has_icon ? 48 : 0) + (has_pf ? 48 : 0), value_w = has_value ? advance_width(vf, p.value) : 0,
                  unit_w = has_unit ? advance_width(uf, p.unit) : 0;
        const int row_w = icon_w + value_w + unit_w;
        const int label_w = std::max(1, width - row_w);  // maxLabelWidth
        lv_point_t title_size{0, font_height(tf)};
        if (has_title) lv_text_get_size(&title_size, p.title.c_str(), tf.face, tf.spacing, 0, label_w, LV_TEXT_FLAG_NONE);
        const int title_w = has_title ? title_size.x : 0;
        const int row_h = std::max({static_cast<int>(title_size.y), 48, font_height(vf), font_height(uf)});
        h = row_h + spacing;
        lv_obj_set_size(obj, width, h);
        const int row_x = (width - row_w) / 2, row_y = (h - row_h) / 2;
        int x = row_x;
        if (has_title) {
            lv_obj_t* t = coffee::text(obj, tf, p.title);
            lv_obj_set_width(t, label_w);
            lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_pos(t, row_x - title_w / 2, row_y);
            x = row_x - title_w / 2 + title_w;
        }
        if (has_icon) {
            lv_obj_t* i = image(obj, s, p.icon, x + 8, row_y + (row_h - 48) / 2 + 4);
            lv_obj_set_size(i, 32, 40);
            lv_image_set_inner_align(i, LV_IMAGE_ALIGN_STRETCH);
            x += 48;
        }
        if (has_pf) {
            // The PortafilterIcon, 48 × 80, after the icon or the title, vertically centred; its height not the row's.
            portafilter_icon(obj, s, static_cast<unsigned>(p.pf), style::activeColor, x, row_y + (row_h - 80) / 2);
            x += 48;
        }
        const int value_top = row_y + (row_h - font_height(vf)) / 2;
        if (has_value) {
            lv_obj_t* v = coffee::text(obj, vf, p.value);
            lv_obj_set_pos(v, x, value_top);
            x += value_w;
        }
        if (has_unit) {
            lv_obj_t* u = coffee::text(obj, uf, p.unit);
            lv_obj_set_pos(u, x, value_top + font_height(vf) - p.unit_offset - font_height(uf));
        }
        label = p.title + (has_icon ? " [" + std::string(p.icon) + "]" : "") +
                (has_pf ? " [" + portafilter_label(static_cast<unsigned>(p.pf)) + "]" : "") + (has_title && (has_value || has_unit) ? " " : "") +
                p.value + p.unit;
        set_selected(false);
    }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(obj, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override { return label; }
    std::string label;
};

// RecipeModeScreen's and RecipeTypeScreen's entry: an empty RecipeSettingItem with a Text centred in it,
// recipeSettingFont, in the selection colour when it is the value in use, else white.
struct EntryItem : RecipeSettingItem {
    EntryItem(lv_obj_t* parent, const Style& s, std::string name, bool old) : RecipeSettingItem(parent, s, Spec()), old(old) {
        lv_obj_t* t = coffee::text(obj, s.recipeSettingFont, name, old ? style::selectionColor : style::activeColor);
        lv_obj_center(t);
        label = name;
    }
    std::string text() const override { return label + (old ? " (current)" : ""); }
    bool old;
};

// RecipeIconScreen's entry: an empty RecipeSettingItem with a RecipeIcon centred in it, the one in use in the
// selection colour.
struct IconEntryItem : RecipeSettingItem {
    IconEntryItem(lv_obj_t* parent, const Style& s, int icon, bool long_shot_, bool old) : RecipeSettingItem(parent, s, Spec()), old(old) {
        lv_obj_t* i = recipe_icon(obj, s, icon, "", long_shot_, old ? style::selectionColor : style::activeColor, 0, 0);
        lv_obj_center(i);
        label = icon_names[static_cast<std::size_t>(icon)];
    }
    std::string text() const override { return label + (old ? " (current)" : ""); }
    bool old;
};

// RecipeSettingsScreen's "Show Recipe": an empty RecipeSettingItem with a Row centred in it, spacing 4, of the text
// (recipeSettingFont, white) and the toggle, each vertically centred.
// "Enable GbS" is the same, its height its label's and the spacing (LABEL_HIGH).
struct ToggleItem : RecipeSettingItem {
    ToggleItem(lv_obj_t* parent, const Style& s, std::string title, bool on, bool label_high = false)
        : RecipeSettingItem(parent, s, Spec()), on(on) {
        const Font& f = s.recipeSettingFont;
        if (label_high) {
            h = font_height(f) + spacing;
            lv_obj_set_height(obj, h);
        }
        const int w = advance_width(f, title) + 4 + 32, x = (width - w) / 2;
        lv_obj_t* t = coffee::text(obj, f, title);
        lv_obj_set_pos(t, x, (h - font_height(f)) / 2);
        image(obj, s, on ? icons::settingToggleActive : icons::settingToggleInactive, x + w - 32, (h - 32) / 2);
        label = title;
    }
    std::string text() const override { return label + (on ? " [on]" : " [off]"); }
    bool on;
};

// The icon row of RecipeSettingsScreen: a MenuListItem 480 × 80 with the recipe's RecipeIcon horizontally centred.
struct IconRowItem : ListItem {
    IconRowItem(lv_obj_t* parent, const Style& s, int icon, const std::string& mode, int type, bool gbs) : icon(icon), gbs(gbs) {
        obj = box(parent);
        h = 80;
        lv_obj_set_size(obj, 480, 80);
        recipe_icon(obj, s, icon, mode, long_shot(type), style::activeColor, (480 - 89) / 2, 0, true, gbs);
        set_selected(false);
    }
    void set_selected(bool sel) override { selected = sel; }  // the stock's dims nothing here
    std::string text() const override { return "icon " + icon_names[static_cast<std::size_t>(icon)] + (gbs ? " [gbs]" : ""); }
    int icon;
    bool gbs;
};

// RecipeSettingsScreen's "GbS start DD": an empty RecipeSettingItem with a Row centred in it of the label
// (recipeSettingFont, vertically centred), 12 px, the start value (recipeSettingFont) and " µm"
// (recipeSettingUnitFont), both on the label's baseline.
struct GbsStartItem : RecipeSettingItem {
    GbsStartItem(lv_obj_t* parent, const Style& s, const std::string& value) : RecipeSettingItem(parent, s, Spec()) {
        const Font& f = s.recipeSettingFont;
        const Font& uf = s.recipeSettingUnitFont;
        const std::string title = "GbS start DD", unit = " \xC2\xB5m";
        const int w = advance_width(f, title) + 12 + advance_width(f, value) + advance_width(uf, unit);
        const int x = (width - w) / 2, baseline = (h - font_height(f)) / 2 + font_ascent(f);
        place_by_baseline(coffee::text(obj, f, title), f, x, baseline);
        const int vx = x + advance_width(f, title) + 12;
        place_by_baseline(coffee::text(obj, f, value), f, vx, baseline);
        place_by_baseline(coffee::text(obj, uf, unit), uf, vx + advance_width(f, value), baseline);
        label = title + " " + value + unit;
    }
};

// GbsEnableScreen's dose type row: a RecipeSettingItem at x −80 (so 0 on the screen), with a Row at x 80, spacing
// 20, of the RecipeIcon (its mode's overlay and GbS's, in the selection colour when it is the current row) and the
// type's name at y 30 (settingsEntryFont, at half opacity unless selected).
struct DoseTypeItem : RecipeSettingItem {
    DoseTypeItem(lv_obj_t* parent, const Style& s, int icon, bool long_shot_, std::string mode, std::string name)
        : RecipeSettingItem(parent, s, Spec()), st(s), icon(icon), long_shot_(long_shot_), mode(std::move(mode)) {
        lv_obj_set_x(obj, -80);
        name_label = coffee::text(obj, s.settingsEntryFont, name);
        lv_obj_set_pos(name_label, 80 + 89 + 20, 30);
        label = std::move(name);
        set_selected(false);
    }
    void set_selected(bool sel) override {
        RecipeSettingItem::set_selected(sel);
        if (!name_label) return;  // RecipeSettingItem's constructor
        if (drawn) lv_obj_delete(drawn);
        drawn = recipe_icon(obj, st, icon, mode, long_shot_, sel ? style::selectionColor : style::activeColor, 80, 0, true, true);
        lv_obj_set_style_opa(name_label, sel ? style::full : style::inactiveOpacity, 0);
    }
    const Style& st;
    int icon;
    bool long_shot_;
    std::string mode;
    lv_obj_t* name_label = nullptr;
    lv_obj_t* drawn = nullptr;
};

// RecipeMenuScreen's row of a recipe: a MenuListItem 480 × 80, the whole at half opacity unless selected; the value
// (recipeSettingBigValueFont, vertically centred) ending where its unit begins; the unit (recipeSettingBigUnitFont)
// ending at x 220 on the value's baseline; the RecipeIcon at x 230; the shown or hidden indicator at (310, 28); a
// PortafilterIcon at x 334 when portafilters are assigned (PF_MASK).
struct RecipeRow : ListItem {
    RecipeRow(lv_obj_t* parent, const Style& s, const nlohmann::json& r, unsigned pf_mask) : pf_mask(pf_mask) {
        obj = box(parent);
        h = 80;
        lv_obj_set_size(obj, 480, 80);
        const std::string mode = text_of(r, "mode");
        value = value_string(r);
        unit = value_metric(mode).unit;  // qsTranslate(UnitNames.trContext, …unit): no other language here
        active = active_of(r);
        icon = number_in(icon_names, text_of(r, "icon"));
        const Font& vf = s.recipeSettingBigValueFont;
        const Font& uf = s.recipeSettingBigUnitFont;
        const int unit_w = advance_width(uf, unit), value_w = advance_width(vf, value);
        const int value_top = (80 - font_height(vf)) / 2, baseline = value_top + font_ascent(vf);
        place_by_baseline(coffee::text(obj, vf, value), vf, 220 - unit_w - value_w, baseline);
        place_by_baseline(coffee::text(obj, uf, unit), uf, 220 - unit_w, baseline);
        gbs = gbs_of(r);
        recipe_icon(obj, s, icon, mode, long_shot(number_in(type_names, text_of(r, "type"))), style::activeColor, 230, 0, true, gbs);
        image(obj, s, active ? icons::recipeEnabled : icons::recipeDisabled, 310, 28);
        if (pf_mask != 0) portafilter_icon(obj, s, pf_mask, style::activeColor, 334, 0);
        set_selected(false);
    }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(obj, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override {
        return value + unit + " " + (icon ? icon_names[static_cast<std::size_t>(icon)] : "no icon") + (gbs ? " [gbs]" : "") +
               (active ? " shown" : " hidden") +
               (pf_mask != 0 ? " [" + portafilter_label(pf_mask) + "]" : "");
    }
    unsigned pf_mask;
    std::string value, unit;
    bool active = false, gbs = false;
    int icon = 0;
};

// ---- The screens. ----

// What RecipeMenuScreen, RecipeSettingsScreen, RecipeModeScreen, RecipeTypeScreen and RecipeIconScreen share: a
// MenuList over the whole screen (anchors.fill), each row at its own x; the back and home icons; the ScrollIndicator
// with its oldIndex; the cursor first at CURRENT (MenuList.currentIndex). ITEMS makes the rows from the data, again
// when it changes. The knob's release clicks the selected row, if the press began on this screen when SAME_PRESS
// (pressInSameFocus). confirm_later() is the screens' leaveTimer: no input for menuConfirmationTimeout, then
// screenConfirmed and leaveScreen.
struct RecipeListScreen : ListPage {
    using Items = std::function<void(RecipeListScreen&)>;
    RecipeListScreen(Menus& m, Items items, bool same_press, int current = 0, int old = -1)
        : ListPage(m), items(std::move(items)), same_press(same_press), current(current) {
        old_index = old;
    }
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        fill(current);
    }
    void fill(int index) {
        if (holder) lv_obj_delete(holder);
        holder = box(root);
        lv_obj_set_size(holder, 480, 320);
        list = MenuList();
        list.build(holder, 0, 480);
        items(*this);
        list.positioned();
        list.select_absolute(std::clamp(index, 0, std::max(0, list.count() - 1)), false);
        scroll.set(list.current_index(), list.count(), old_index, false);
        lv_obj_move_to_index(holder, 0);
        shown = list.text();
    }
    template <class T, class... A>
    T& add(bool visible, A&&... a) {
        auto item = std::make_unique<T>(list.column(), s, std::forward<A>(a)...);
        item->visible = visible;
        T& t = *item;
        list.add(std::move(item));
        return t;
    }
    bool waiting() const { return leave_at >= 0; }
    void confirm_later(long now) { leave_at = now + style::menuConfirmationTimeout; }
    void rotated(int offset, long) override {
        if (!waiting()) select_relative(offset);
    }
    void released(bool same, long now) override {
        if (waiting() || (same_press && !same)) return;
        if (auto* i = list.current_item(); i && i->clicked) std::function<void(long)>(i->clicked)(now);
    }
    void top(long now) override {
        if (waiting()) return;
        if (left_without_input) {
            const auto left = left_without_input;
            left(now);
        }
        m.leave_screen(now);
    }
    void bottom(long now) override {
        if (waiting()) return;
        if (left_without_input) {
            const auto left = left_without_input;
            left(now);
        }
        m.leave_menu();
    }
    void refresh(long now) override {
        if (waiting()) {
            if (now >= leave_at) m.leave_screen(now);  // this screen is gone after
            return;
        }
        // Made again only when what the rows say would differ, so that an open screen does not flicker.
        lv_obj_t* probe = box(root);
        MenuList fresh;
        std::swap(list, fresh);
        list.build(probe, 0, 480);
        items(*this);
        list.positioned();
        list.select_absolute(std::clamp(fresh.current_index(), 0, std::max(0, list.count() - 1)), false);
        const std::string now_shown = list.text();
        std::swap(list, fresh);
        lv_obj_delete(probe);
        if (now_shown != shown) fill(list.current_index());
    }
    Items items;
    bool same_press;
    int current;
    lv_obj_t* holder = nullptr;
    std::string shown;
    long leave_at = -1;
    std::function<void(long)> left_without_input;  // RecipeIconScreen's signal
};

// Spinner.qml's y of an item REL (offset − its index) away from the current one, direction +1.
double spinner_y(double rel, int current_y, int current_h, int item_h) {
    if (rel < -1) return current_y + current_h - (rel + 1) * item_h;
    if (rel < 0) return current_y - rel * current_h;
    return current_y - rel * item_h;
}

// RecipeValueScreen.qml: no title; an optional icon at (80, 144), 32 × 32, at half opacity; its EditValueControl
// centred on the screen (anchors.centerIn wins over its x), its sizes as the icon decides: with one the current
// digit in recipeSettingBigUnitFont 40 high, the others recipeSettingUnitFont 40 high, digits 16 wide, the unit in
// recipeSettingUnitFont 8 after; without, recipeSettingBigValueFont 80 high, recipeSettingBigUnitFont 48 high, 32
// wide, the unit in recipeSettingBigUnitFont 16 after. The "." is 8 wide, right-aligned, vertically centred, at half
// opacity; the unit on its baseline at half opacity. Each digit is an EditDigit (a Spinner, clipped): only the last
// has the focus (Style.defaultValueEditorCursorControl is false), shows its neighbours, the greater below, and moves
// to a new value with Behavior on offset (OutBack, menuMoveDuration); the others show their own digit at half
// opacity, a leading zero empty. The knob's single click or long press confirms; the top button leaves; the bottom
// button leaves the menus.
struct RecipeValueScreen : Menus::Page {
    RecipeValueScreen(Menus& m, long raw, long min, long max, const Metric& q, const char* icon,
                      std::function<void(long, long)> edited)
        : Page(m), v(raw, min, max, q.resolution, q.decimals), unit(q.unit), icon(icon), edited(std::move(edited)) {}
    ~RecipeValueScreen() override { lv_anim_delete(this, animate); }
    bool has_icon() const { return icon && *icon; }
    const Font& value_font() const { return has_icon() ? s.recipeSettingBigUnitFont : s.recipeSettingBigValueFont; }
    const Font& inactive_font() const { return has_icon() ? s.recipeSettingUnitFont : s.recipeSettingBigUnitFont; }
    const Font& unit_font() const { return has_icon() ? s.recipeSettingUnitFont : s.recipeSettingBigUnitFont; }
    int value_height() const { return has_icon() ? 40 : 80; }
    int inactive_height() const { return has_icon() ? 40 : 48; }
    int value_width() const { return has_icon() ? 16 : 32; }
    int spacer() const { return has_icon() ? 8 : 16; }
    static constexpr int decimal_width = 8;

    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        scroll.set(v.digit_index(), v.digit_count_in_decade(), -1, false);  // currentDigitIndex, currentDigitCount
        if (has_icon()) image(root, s, icon, 80, 144, style::inactiveOpacity);
        const Font& vf = value_font();
        const int count = v.digit_count();
        const int unit_w = unit.empty() ? 0 : advance_width(unit_font(), unit);
        const int width = count * value_width() + (v.decimals > 0 ? decimal_width : 0) + spacer() + unit_w;
        // The "." Text is 320 high and centred: its baseline, and the unit's.
        const int baseline = (320 - font_height(vf)) / 2 + font_ascent(vf);
        int x = 240 - width / 2;
        for (int d = count - 1; d >= 0; --d) {
            lv_obj_t* digit = box(root);
            lv_obj_set_pos(digit, x, 0);
            lv_obj_set_size(digit, value_width(), 320);  // clip: true
            digit_boxes.push_back(digit);
            x += value_width();
            if (d == v.decimals && v.decimals > 0) {
                lv_obj_t* dot = coffee::text(root, vf, ".");
                lv_obj_set_style_opa(dot, style::inactiveOpacity, 0);
                place_by_baseline(dot, vf, x + decimal_width - advance_width(vf, "."), baseline);
                x += decimal_width;
            }
        }
        x += spacer();
        if (!unit.empty()) {
            lv_obj_t* u = coffee::text(root, unit_font(), unit);
            lv_obj_set_style_opa(u, style::inactiveOpacity, 0);
            place_by_baseline(u, unit_font(), x, baseline);
        }
        draw(static_cast<double>(v.shown()));
    }
    // OFFSET: the focused digit's value as its Behavior has it, in units of the last digit.
    void draw(double offset) {
        const Font& vf = value_font();
        const Font& inf = inactive_font();
        const int count = v.digit_count();
        const int current_h = value_height(), item_h = inactive_height(), current_y = (320 - current_h) / 2;
        for (int i = 0; i < count; ++i) {
            const int d = count - 1 - i;
            lv_obj_t* b = digit_boxes[static_cast<std::size_t>(i)];
            lv_obj_clean(b);
            auto cell = [&](long value, double y, bool current, bool focus) {
                const long digit = (value / power10(d)) % 10;
                // displayZero: the focused decimal, a digit within the value's own, the one before the dot.
                const bool display_zero = d == 0 || d < v.value_digit_count() || d == v.decimals;
                const Font& f = current ? vf : inf;
                const int hh = current ? current_h : item_h;
                lv_obj_t* l = coffee::text(b, f, digit != 0 || display_zero ? std::to_string(digit) : "");
                lv_obj_set_width(l, value_width());
                lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_pos(l, 0, static_cast<int>(std::lround(y)) + (hh - font_height(f)) / 2);
                lv_obj_set_style_opa(l, current && focus ? style::full : style::inactiveOpacity, 0);
            };
            if (d != 0) {
                cell(v.shown(), current_y, true, false);
                continue;
            }
            // Spinner: visibleItemCountAbove and Below around the current item.
            const int above = static_cast<int>(std::ceil(static_cast<double>(current_y) / item_h)) + 1;
            const int below = static_cast<int>(std::ceil(static_cast<double>(320 - current_y - current_h) / item_h));
            const long base = static_cast<long>(std::floor(offset));
            for (long w = base - above; w <= base + below + 1; ++w) {
                if (w < v.lo() || w > v.hi()) continue;
                const double rel = offset - static_cast<double>(w);
                cell(w, spinner_y(rel, current_y, current_h, item_h), std::lround(static_cast<double>(w) - offset) == 0, true);
            }
        }
    }
    static void animate(void* page, int32_t thousandths) {
        static_cast<RecipeValueScreen*>(page)->draw(static_cast<double>(thousandths) / 1000.0);
    }
    void rotated(int offset, long) override {
        const long from = v.shown();
        if (v.apply(style::defaultSpinnerDirection * offset) == 0) return;
        scroll.set(v.digit_index(), v.digit_count_in_decade(), -1, true);
        lv_anim_delete(this, animate);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, this);
        lv_anim_set_exec_cb(&a, animate);
        lv_anim_set_values(&a, static_cast<int32_t>(from * 1000), static_cast<int32_t>(v.shown() * 1000));
        lv_anim_set_duration(&a, style::menuMoveDuration);
        lv_anim_set_path_cb(&a, out_back);
        lv_anim_start(&a);
        draw(static_cast<double>(from));
    }
    void clicked(Click k, long now) override {
        if (k == Click::Single) confirm(now);
    }
    void long_pressed(long now) override { confirm(now); }
    void confirm(long now) {
        // valueEdited, screenConfirmed, leaveScreen: this screen is gone after, so what it needs is copied first.
        const auto done = edited;
        const long raw = v.raw;
        m.leave_screen(now);
        done(raw, now);
    }
    std::string text() const override { return (has_icon() ? "[" + std::string(icon) + "] " : "") + v.text() + unit; }
    ButtonConfiguration buttons;
    ScrollIndicator scroll;
    ValueEditor v;
    std::string unit;
    const char* icon;
    std::function<void(long, long)> edited;
    std::vector<lv_obj_t*> digit_boxes;
};

// ---- What the screens do. ----

void open_icons(Menus& m, int index, int type, int icon, long now);

bool recipe_gbs(const Menus& m, int index) {
    const auto* r = recipe_row(m.data(), index);
    return r && gbs_of(*r);
}

// RecipeSettingsScreen's checkAndFixRecipeIcon, after a change: the recipe's icon not among those its type offers
// (with its GbS, recipeHasAnyGbs),
// the icon screen opens in place of the screen in front when it offers more than one (REPLACE: that screen is a
// sub-screen of RecipeSettingsScreen), else the one is set. The stock runs it at every recipesChanged; here after the
// changes these screens make, with the values just set, as the data comes again only at the next ask.
void check_icon(Menus& m, int index, int type, int icon, bool replace, long now) {
    const auto list = available_icons(type, recipe_gbs(m, index));
    if (std::find(list.begin(), list.end(), icon) != list.end()) return;
    if (list.size() > 1) {
        if (replace) m.leave_screen(now);
        return open_icons(m, index, type, icon, now);
    }
    m.set_recipe(index, "icon", icon_names[static_cast<std::size_t>(list[0])], now);
}

// RecipeModeScreen.qml: "Manual based" when manual is allowed and no GbS, "Weight based" with a load cell and weight
// allowed (the load cell not disabled), "Time based" always; a release sets the mode and leaves 500 ms later.
void open_modes(Menus& m, int index, long now) {
    const auto* r = recipe_row(m.data(), index);
    if (!r) return;
    const bool weight_allowed = has_load_cell && setting(m.data().settings, "Grinding.LoadCell.Disabled") != "true";
    std::vector<std::string> entries;
    if (mode_manual_allowed) entries.push_back("Manually");
    if (has_load_cell && weight_allowed) entries.push_back("ByWeight");
    entries.push_back("ByTime");
    // oldEntryIndex: the mode in use, else 0.
    const auto at = std::find(entries.begin(), entries.end(), text_of(*r, "mode"));
    const int old_index = at == entries.end() ? 0 : static_cast<int>(at - entries.begin());
    m.push(std::make_unique<RecipeListScreen>(
               m,
               [entries, old_index, index](RecipeListScreen& p) {
                   for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
                       const std::string e = entries[static_cast<std::size_t>(i)];
                       p.add<EntryItem>(true, mode_name(e), i == old_index).clicked = [&p, e, index](long at) {
                           p.m.set_recipe(index, "mode", e, at);
                           p.confirm_later(at);
                       };
                   }
               },
               false, old_index, old_index),
           now);
}

// RecipeTypeScreen.qml: Recipe::listOfAvailableTypes; a release sets the type and leaves 500 ms later, unless the
// recipe's icon must be chosen again for it.
void open_types(Menus& m, int index, long now) {
    const auto* r = recipe_row(m.data(), index);
    if (!r) return;
    const auto entries = available_types(gbs_of(*r));  // RecipeTypeScreen's hasAnyGbs
    const int type = number_in(type_names, text_of(*r, "type")), icon = number_in(icon_names, text_of(*r, "icon"));
    const auto at = std::find(entries.begin(), entries.end(), type);
    const int old_index = at == entries.end() ? 0 : static_cast<int>(at - entries.begin());
    m.push(std::make_unique<RecipeListScreen>(
               m,
               [entries, old_index, index, icon](RecipeListScreen& p) {
                   for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
                       const int e = entries[static_cast<std::size_t>(i)];
                       p.add<EntryItem>(true, type_name(e), i == old_index).clicked = [&p, e, index, icon](long when) {
                           Menus& menus = p.m;
                           if (!menus.set_recipe(index, "type", type_names[static_cast<std::size_t>(e)], when)) return;
                           p.confirm_later(when);
                           check_icon(menus, index, e, icon, true, when);  // may take this screen away
                       };
                   }
               },
               false, old_index, old_index),
           now);
}

// RecipeIconScreen.qml: Recipe::listOfAvailableIcons for TYPE, each RecipeIcon without its mode's overlay; a release
// sets the icon and leaves 500 ms later; leaving by a button first sets the first icon offered when the one in use is
// not offered and more than one is (onLeftWithoutUserInput).
void open_icons(Menus& m, int index, int type, int icon, long now) {
    const auto entries = available_icons(type, recipe_gbs(m, index));  // RecipeIconScreen's hasAnyGbs
    const auto at = std::find(entries.begin(), entries.end(), icon);
    const int old_index = at == entries.end() ? 0 : static_cast<int>(at - entries.begin());
    auto screen = std::make_unique<RecipeListScreen>(
        m,
        [entries, old_index, index, type](RecipeListScreen& p) {
            for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
                const int e = entries[static_cast<std::size_t>(i)];
                p.add<IconEntryItem>(true, e, long_shot(type), i == old_index).clicked = [&p, e, index](long when) {
                    p.m.set_recipe(index, "icon", icon_names[static_cast<std::size_t>(e)], when);
                    p.confirm_later(when);
                };
            }
        },
        false, old_index, old_index);
    screen->left_without_input = [&m, entries, index, icon](long when) {
        if (std::find(entries.begin(), entries.end(), icon) == entries.end() && entries.size() > 1)
            m.set_recipe(index, "icon", icon_names[static_cast<std::size_t>(entries[0])], when);
    };
    m.push(std::move(screen), now);
}

std::unique_ptr<RecipeValueScreen> value_screen(Menus& m, long raw, long least, long most, const Metric& q, const char* icon,
                                                std::function<void(long, long)> edited) {
    return std::make_unique<RecipeValueScreen>(m, raw, least, most, q, icon, std::move(edited));
}

// The disc distance's value screen confirmed, as RecipeSettingsScreen.qml does it: service.recipeManager.setRecipeDd,
// or setRecipeDdWithTimeAdjustment (ADJUST: "Yes" in ddVolumePopup), then service.agsaMotionScheduler.changeRecipeDd.
// The control program does both: a by-time recipe's time scaled to the new distance (RecipeManager @0x3f0d10), and
// the discs moved only as the stock's AgsaMotionScheduler moves them (@0x259230) [firmware].
void set_recipe_dd(Menus& m, int index, long um, bool adjust, long now) {
    nlohmann::json request = {{"do", "recipe"}, {"recipe", index}, {"field", "coarseness"}, {"value", um}};
    if (adjust) request["adjust_time"] = true;
    const auto a = m.ask(request);
    if (!a.value("ok", false)) {
        m.fail(a.value("error", "refused"), now);
        return;
    }
    const auto moved = m.ask({{"do", "recipe_dd_changed"}, {"recipe", index}});
    if (m.changed) m.changed();
    if (!moved.value("ok", false)) m.fail(moved.value("error", "refused"), now);
}

// GbsInfoScreen.qml, with gbsMode StandardGbs: its text filling the screen within 60 px of the left and 30 of the right,
// in settingsEntryFont, wrapped at words, centred both ways. WHAT is what may not be adjusted: "the recipe"
// (c_DIALOG_TYPE_RECIPE_WARN) or "Recipe DD" (c_DIALOG_TYPE_RECIPE_DD_WARN). The knob's single click and the top
// button leave it, the bottom button the menus. Its custom DD dialog is the main screen's, not here.
struct GbsInfoScreen : Menus::Page {
    GbsInfoScreen(Menus& m, const std::string& what)
        : Page(m),
          msg("You are currently in GbS mode.\n\nIf you need to adjust " + what +
              ", you need to first disable GbS.\n\nNote that disabling GbS will stop the algorithm logic") {}
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        lv_obj_t* area = box(root);
        lv_obj_set_pos(area, 60, 0);
        lv_obj_set_size(area, 480 - 60 - 30, 320);
        lv_obj_t* l = coffee::text(area, s.settingsEntryFont, msg);
        lv_obj_set_width(l, 480 - 60 - 30);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
    }
    void clicked(Click k, long now) override {
        if (k == Click::Single) m.leave_screen(now);  // screenConfirmed, leaveScreen
    }
    std::string text() const override { return msg; }
    ButtonConfiguration buttons;
    std::string msg;
};

// RecipeSettingsScreen's gbsEnableScreen finished (onGbsEnableInputEntered), the GbsEnableScreen gone: the recipe's
// type and icon set, then recipes.gbsEnable with the start value (START, "recipe" for Recipe DD, "current" for Current
// DD), then on the HSG family (impl.processGbsEnabled, HNGX-457) idGbsAutoGrindInfoScreen: a SimpleInfoScreen with no
// check mark, confirmed by the knob's click, closing by itself after 10 s. checkAndFixRecipeIcon(true) has nothing to
// fix: the type and icon set are among those GbS offers.
void gbs_enable(Menus& m, int index, int type, int icon, const std::string& start, long now) {
    if (!m.set_recipe(index, "type", type_names[static_cast<std::size_t>(type)], now)) return;
    if (!m.set_recipe(index, "icon", icon_names[static_cast<std::size_t>(icon)], now)) return;
    const auto a = m.ask({{"do", "recipe"}, {"recipe", index}, {"field", "gbs"}, {"value", true}, {"start", start}});
    if (m.changed) m.changed();
    if (!a.value("ok", false)) return m.fail(a.value("error", "refused"), now);
    SimpleInfo i;
    i.info = "You activated GbS.\nThe system will self-adjust the grind time for you if needed to keep the ouput steady.";
    i.show_rotary_checkmark = false;
    i.confirm_on_jog_dial_click = true;
    i.auto_close = true;
    m.push(simple_info(m, std::move(i)), now);
}

// GbsEnableScreen.qml, for StandardGbs and no grouphead: a MenuList at x 80, 320 wide. First "Select Start Value",
// "Recipe DD" and "Current DD"; a choice enables GbS at once when the recipe's type and icon are among those GbS offers
// (listOfAvailableTypes and listOfAvailableIcons with GbS), else "Select Dose Type" follows, a row for each type GbS
// offers (1 and 2 on the HSG board) with its RecipeIcon (recipeIcons: 5, then 3, neither long), and its choice enables
// GbS with that type and icon. The knob's release clicks the selected row whatever screen the press began on; the top
// button goes back from the dose types to the start values, the selection at the chosen one's ddInitType − 1 (Recipe
// DD 2, Current DD 1), which in a list that counts its selectable rows only is the other one: the stock's, kept; or
// leaves; the bottom button leaves the menus.
struct GbsEnableScreen : SettingsScreen {
    GbsEnableScreen(Menus& m, int index)
        : SettingsScreen(m, [](SettingsScreen& p) { static_cast<GbsEnableScreen&>(p).rows(); }), index(index) {}
    void rows() {
        const auto* r = recipe_row(m.data(), index);
        if (!r) return;
        const int type = number_in(type_names, text_of(*r, "type")), icon = number_in(icon_names, text_of(*r, "icon"));
        if (state == start_values) {
            add<SettingsHeadline>("Select Start Value");
            add<SettingControl>("Recipe DD").clicked = [this, type, icon](long now) { choose("recipe", type, icon, now); };
            add<SettingControl>("Current DD").clicked = [this, type, icon](long now) { choose("current", type, icon, now); };
            return;
        }
        add<SettingsHeadline>("Select Dose Type");
        const auto types = available_types(true);
        static constexpr int recipe_icons[] = {5, 3, 5, 3};
        static constexpr bool long_shots[] = {false, false, true, true};
        for (std::size_t i = 0; i < types.size() && i < 4; ++i) {
            const int t = types[i], ic = recipe_icons[i];
            add<DoseTypeItem>(ic, long_shots[i], text_of(*r, "mode"), type_name(t)).clicked = [this, t, ic](long now) {
                Menus& menus = m;
                const int n = index;
                const std::string chosen = start;
                menus.leave_screen(now);  // screenConfirmed, leaveScreen: this screen is gone after
                gbs_enable(menus, n, t, ic, chosen, now);
            };
        }
    }
    // impl.selectDdInitType.
    void choose(const std::string& from, int type, int icon, long now) {
        start = from;
        const auto types = available_types(true);
        const auto icons_ = available_icons(type, true);
        const bool ready = std::find(types.begin(), types.end(), type) != types.end() &&
                           std::find(icons_.begin(), icons_.end(), icon) != icons_.end();
        if (!ready) {
            state = dose_types;
            return fill(0);
        }
        Menus& menus = m;
        const int n = index;
        menus.leave_screen(now);  // this screen is gone after
        gbs_enable(menus, n, type, icon, from, now);
    }
    void released(bool, long now) override {
        if (auto* i = list.current_item(); i && i->clicked) std::function<void(long)>(i->clicked)(now);
    }
    void top(long now) override {
        if (state != dose_types) return m.leave_screen(now);
        state = start_values;
        fill((start == "current" ? 1 : 2) - 1);
    }
    enum { start_values = 1, dose_types = 2 };
    int index;
    int state = start_values;
    std::string start = "recipe";
};

// RecipeSettingsScreen.qml's rows, for recipe INDEX.
void recipe_settings(RecipeListScreen& p, int index) {
    Menus& m = p.m;
    const auto* found = recipe_row(m.data(), index);
    if (!found) return;
    const nlohmann::json r = *found;
    const Style& s = p.s;
    const std::string mode = text_of(r, "mode");
    const int type = number_in(type_names, text_of(r, "type")), icon = number_in(icon_names, text_of(r, "icon"));
    const long amount = number_of(r, "amount");
    const bool weight_allowed = has_load_cell && setting(m.data().settings, "Grinding.LoadCell.Disabled") != "true";
    const bool gbs = gbs_of(r);  // hasAnyGbs and hasStandardGbs alike: StandardGbs is the only mode here

    // The mode, by its name; with GbS, the GbsInfoScreen says why not.
    p.add<RecipeSettingItem>(mode_manual_allowed || weight_allowed, RecipeSettingItem::Spec::titled(mode_name(mode))).clicked =
        [&m, index, gbs](long now) {
            if (gbs) return m.push(std::make_unique<GbsInfoScreen>(m, "the recipe"), now);
            open_modes(m, index, now);
        };
    // The weight, and the time: valueString with " " and the unit, in the big fonts, the unit 6 and 8 above the
    // value's bottom. RecipeMetrics.weightRange and timeRange as valueRangeForRecipe gives them.
    auto amount_row = [&](bool visible, const char* unit, int offset, const Metric& q, long least, long most) {
        RecipeSettingItem::Spec spec;
        spec.value = value_string(r);
        spec.value_font = &s.recipeSettingBigValueFont;
        spec.unit = std::string(" ") + unit;
        spec.unit_font = &s.recipeSettingBigUnitFont;
        spec.unit_offset = offset;
        const Metric* metric = &q;
        p.add<RecipeSettingItem>(visible, spec).clicked = [&m, index, amount, metric, least, most](long now) {
            m.push(value_screen(m, amount, least, most, *metric, nullptr,
                                [&m, index](long raw, long at) { m.set_recipe(index, "amount", raw, at); }),
                   now);
        };
    };
    amount_row(mode == "ByWeight", "g", 6, weightMetric, weight_least, weight_most);
    amount_row(mode == "ByTime", timeMetric.unit, 8, timeMetric, time_least, time_most);
    // The type, by its name.
    p.add<RecipeSettingItem>(true, RecipeSettingItem::Spec::titled(type_name(type))).clicked = [&m, index](long now) { open_types(m, index, now); };
    // The icon.
    p.add<IconRowItem>(true, icon, mode, type, gbs).clicked = [&m, index, type, icon](long now) { open_icons(m, index, type, icon, now); };
    // "PF Allocation": with portafilters, the load cell in use; its PortafilterIcon the recipe's mask.
    {
        RecipeSettingItem::Spec spec;
        spec.title = "PF Allocation";
        spec.pf = static_cast<int>(portafilter_mask(m.data(), index));
        const bool any = m.data().portafilters.is_array() && !m.data().portafilters.empty();
        p.add<RecipeSettingItem>(any && weight_allowed, spec).clicked = [&m, index](long now) { m.open_recipe_portafilters(index, now); };
    }
    // The disc distance: recipe.dd within the stock's agsa limits (5 to 391 µm), rounded to whole µm
    // (roundTo("LengthUm").rawValue): the recipe's own distance.
    const auto [lower, upper] = agsa_limits(m.data().state);
    const long dd = number_of(r, "coarseness_um");
    {
        RecipeSettingItem::Spec spec;
        spec.title = "Disc Distance";
        spec.icon = icons::menuDiscDistance;
        spec.value = std::to_string(std::min(std::max(lower, dd), upper));
        spec.unit = " \xC2\xB5m";
        // ddRange.withNewLimitsIfSmaller(lower, upper): the whole µm within both.
        const long least = std::max(dd_least_um, lower), most = std::min(dd_most_um, upper);
        p.add<RecipeSettingItem>(true, spec).clicked = [&m, index, dd, least, most, mode, gbs](long now) {
            if (gbs) return m.push(std::make_unique<GbsInfoScreen>(m, "Recipe DD"), now);
            m.push(value_screen(m, dd, least, most, ddMetric, icons::screenDiscDistance,
                                [&m, index, mode](long um, long at) {
                                    if (mode != "ByTime") {
                                        set_recipe_dd(m, index, um, false, at);
                                        return;
                                    }
                                    // ddVolumePopup, in place of the value screen.
                                    m.push(std::make_unique<ChoicePopUp>(
                                               m, "Coarseness influences grinding speed. Should time be adjusted for this?",
                                               std::vector<std::string>{"Yes", "No", "Cancel"}, -1,
                                               [&m, index, um](int option, long when) {
                                                   m.leave_screen(when);  // screenConfirmed, leaveScreen
                                                   // Yes: setRecipeDdWithTimeAdjustment. No: setRecipeDd.
                                                   // Cancel: nothing.
                                                   if (option != 2) set_recipe_dd(m, index, um, option == 0, when);
                                               }),
                                           at);
                                }),
                   now);
        };
    }
    // "Enable GbS": gbsAllowedForRecipe; on, a release turns it off (recipes.gbsDisable), off, it opens the
    // GbsEnableScreen.
    p.add<ToggleItem>(gbs_allowed(m.data()), "Enable GbS", gbs, true).clicked = [&m, index, gbs](long now) {
        if (gbs) {
            if (m.set_recipe(index, "gbs", false, now)) m.refresh(now);
            return;
        }
        m.push(std::make_unique<GbsEnableScreen>(m, index), now);
    };
    // "Brew Time": with GbS; the menuTime icon, brewTimeString with " s" in the small fonts; RecipeMetrics.brewTimeRange,
    // its value screen with the screenTime icon.
    {
        RecipeSettingItem::Spec spec;
        spec.title = "Brew Time";
        spec.icon = icons::menuTime;
        spec.value = brew_time_string(r);
        spec.unit = std::string(" ") + brewTimeMetric.unit;
        const long brew = number_of(r, "brew_time_ms");
        p.add<RecipeSettingItem>(gbs, spec).clicked = [&m, index, brew](long now) {
            m.push(value_screen(m, std::clamp(brew, brew_time_least, brew_time_most), brew_time_least, brew_time_most, brewTimeMetric,
                                icons::screenTime, [&m, index](long raw, long at) { m.set_recipe(index, "brew_time", raw, at); }),
                   now);
        };
    }
    // "Brew Weight ": visible always; brewWeightString with " g"; recipe.baseTypeBrewWeightRange.
    {
        RecipeSettingItem::Spec spec;
        spec.title = "Brew Weight ";
        spec.value = brew_weight_string(r);
        spec.unit = std::string(" ") + weightMetric.unit;
        const long brew = number_of(r, "brew_weight_mg");
        p.add<RecipeSettingItem>(true, spec).clicked = [&m, index, brew](long now) {
            m.push(value_screen(m, brew, brew_weight_least, brew_weight_most, brewWeightMetric, nullptr,
                                [&m, index](long raw, long at) { m.set_recipe(index, "brew_weight", raw, at); }),
                   now);
        };
    }
    // "GbS start DD": with GbS, passive.
    p.add<GbsStartItem>(gbs, gbs_start_string(r));
    // "Show Recipe": allowActivate and (more than one recipe shown or this one hidden), so that the last shown one
    // cannot be hidden; a release flips it where it is.
    int shown = 0;
    for (const auto& x : m.data().recipes) shown += active_of(x) ? 1 : 0;
    const bool on = active_of(r);
    p.add<ToggleItem>(shown > 1 || !on, "Show Recipe", on).clicked = [&m, index, on, gbs](long now) {
        // A recipe hidden loses its GbS first (recipes.gbsDisable).
        if (on && gbs && !m.set_recipe(index, "gbs", false, now)) return;
        if (m.set_recipe(index, "active", !on, now)) m.refresh(now);
    };
    // Ours, after the stock's rows so that they keep their places [my decision, 2026-12-06]: the recipe's name, titled as the
    // mode's and the type's rows are, by what it is ("Recipe N" while it has none). Its release opens the stock's
    // EditStringScreen, the keyboard of the Wi-Fi password, as Welcome Name opens it: at most recipe_name_most
    // characters; confirmed, the name is set, an empty one clearing it.
    const std::string name = text_of(r, "name");
    p.add<RecipeSettingItem>(true, RecipeSettingItem::Spec::titled(recipe_title(r, index))).clicked = [&m, index, name](long now) {
        EditString e;
        e.title = "Recipe Name";
        e.text = name;
        e.chars_max = recipe_name_most;
        e.edited = [&m, index](const std::string& t, long at) { m.set_recipe(index, "name", t, at); };
        m.push(edit_string(m, std::move(e)), now);
    };
}

// RecipeMenuScreen.qml's rows.
void recipe_menu(RecipeListScreen& p) {
    Menus& m = p.m;
    const auto& st = m.data().settings;
    // "Cloud Recipes" and its separator: the cloud is left out.
    if (m.data().recipes.is_array())
        for (const auto& r : m.data().recipes) {
            const int index = r.value("recipe_index", 0);
            p.add<RecipeRow>(true, r, portafilter_mask(m.data(), index)).clicked = [&m, index](long now) {
                m.push(std::make_unique<RecipeListScreen>(
                           m, [index](RecipeListScreen& q) { recipe_settings(q, index); }, true),
                       now);
            };
        }
    // With ChangeEnablePortaFilterDetectionMode and EnterPortaFilterManagementMenu (../access/access.hpp); the load cell
    // not disabled.
    const bool load_cell = has_load_cell && setting(st, "Grinding.LoadCell.Disabled") != "true";
    const bool detection = setting(st, "Grinding.Portafilter.DetectionEnabled") == "true";
    const bool toggle_shown = m.may(access::ChangeEnablePortaFilterDetectionMode) && load_cell;
    const bool management = detection && m.may(access::EnterPortaFilterManagementMenu) && load_cell;
    {
        auto separator = std::make_unique<SettingsSeparator>(p.list.column());
        separator->visible = toggle_shown || management;
        lv_obj_set_x(separator->obj, 80);
        p.list.add(std::move(separator));
    }
    auto& toggle = p.add<SettingToggle>(toggle_shown, "Portafilter Detection Mode", detection);
    lv_obj_set_x(toggle.obj, 80);
    toggle.clicked = [&m, detection](long now) {
        if (m.set_setting("Grinding.Portafilter.DetectionEnabled", !detection, now)) m.refresh(now);
    };
    // "Portafilter Management": its settingsScreen, PortafilterMenu.
    auto& pf = p.add<SettingControl>(management, "Portafilter Management", "", icons::menuSubMenuArrow);
    lv_obj_set_x(pf.obj, 80);
    pf.clicked = [&m](long now) { m.open_portafilters(now); };
}

}  // namespace

// RecipeMenuScreen.qml: the knob's release opens the selected row's screen whichever screen its press began on.
void Menus::open_recipes(long now_ms) { push(std::make_unique<RecipeListScreen>(*this, recipe_menu, false), now_ms); }

lv_obj_t* recipe_icon_of(lv_obj_t* parent, const Style& s, const nlohmann::json& recipe, bool normal, uint32_t colour, int x,
                         int y) {
    return recipe_icon(parent, s, number_in(icon_names, text_of(recipe, "icon")), text_of(recipe, "mode"),
                       long_shot(number_in(type_names, text_of(recipe, "type"))), colour, x, y, normal, gbs_of(recipe));
}

std::string recipe_icon_name(const nlohmann::json& recipe) {
    const int icon = number_in(icon_names, text_of(recipe, "icon"));
    return (icon ? icon_names[static_cast<std::size_t>(icon)] : std::string("none")) +
           (long_shot(number_in(type_names, text_of(recipe, "type"))) ? "-long" : "") + "/" + text_of(recipe, "mode") +
           (gbs_of(recipe) ? "+gbs" : "");
}

std::string recipe_title(const nlohmann::json& recipe, long number) {
    const std::string name = text_of(recipe, "name");
    return name.empty() ? "Recipe " + std::to_string(number) : name;
}

// MainScreen.qml's onJogDialDoubleClicked and quickAccessRecipeValue: the recipe's time by time, its weight by weight,
// nothing by hand; nothing without Access.EditRecipes, which the Owner holds (a cloud recipe's CprInfoScreen is left out
// with the cloud).
void Menus::open_recipe_value(int recipe, long now_ms) {
    if (!may(access::EditRecipes)) return;
    const auto* r = recipe_row(data(), recipe);
    if (!r) return;
    const std::string mode = text_of(*r, "mode");
    const long amount = number_of(*r, "amount");
    auto set = [this, recipe](long raw, long at) { set_recipe(recipe, "amount", raw, at); };
    if (mode == "ByTime") push(value_screen(*this, amount, time_least, time_most, timeMetric, nullptr, set), now_ms);
    else if (mode == "ByWeight") push(value_screen(*this, amount, weight_least, weight_most, weightMetric, nullptr, set), now_ms);
}

}  // namespace coffee
