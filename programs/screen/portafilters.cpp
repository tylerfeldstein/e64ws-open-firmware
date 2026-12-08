// Portafilter Management and a recipe's PF Allocation, each ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]: PortafilterMenu.qml, PortafilterScan.qml,
// PortafilterSettings.qml, RecipePortafilterScreen.qml, and from Components/ PortafilterIcon.qml,
// SettingPortafilter.qml and PortafilterOverlapErrorPopup.qml. What they ask of the stock's PortafilterManager and
// PortafilterDetection the control program does ({"do":"portafilter_scan"}, {"do":"portafilter"},
// {"do":"portafilter_mask"}, the state's portafilter.index and portafilter.scan: control.hpp).
#include "screens.hpp"

namespace coffee {

namespace {

// PortafilterIcon.qml's table, a row for each selection of bits: [first line, second line, a, b, c, d], each line 0
// "PFa", 1 "a", 2 "a/b", 3 "a-b"; the second line takes c and d and is left out when 0; no a: "PF".
constexpr int icon_table[64][6] = {
    {0, 0, 0, 0, 0, 0},  //  0:
    {0, 0, 1, 0, 0, 0},  //  1: 1
    {0, 0, 2, 0, 0, 0},  //  2:   2
    {2, 0, 1, 2, 0, 0},  //  3: 1 2
    {0, 0, 3, 0, 0, 0},  //  4:     3
    {2, 0, 1, 3, 0, 0},  //  5: 1   3
    {2, 0, 2, 3, 0, 0},  //  6:   2 3
    {3, 0, 1, 3, 0, 0},  //  7: 1 2 3
    {0, 0, 4, 0, 0, 0},  //  8:       4
    {2, 0, 1, 4, 0, 0},  //  9: 1     4
    {2, 0, 2, 4, 0, 0},  // 10:   2   4
    {2, 1, 1, 2, 4, 0},  // 11: 1 2   4
    {2, 0, 3, 4, 0, 0},  // 12:     3 4
    {1, 2, 1, 0, 3, 4},  // 13: 1   3 4
    {3, 0, 2, 4, 0, 0},  // 14:   2 3 4
    {3, 0, 1, 4, 0, 0},  // 15: 1 2 3 4
    {0, 0, 5, 0, 0, 0},  // 16:         5
    {2, 0, 1, 5, 0, 0},  // 17: 1       5
    {2, 0, 2, 5, 0, 0},  // 18:   2     5
    {2, 1, 1, 2, 5, 0},  // 19: 1 2     5
    {2, 0, 3, 5, 0, 0},  // 20:     3   5
    {2, 1, 1, 3, 5, 0},  // 21: 1   3   5
    {2, 1, 2, 3, 5, 0},  // 22:   2 3   5
    {3, 1, 1, 3, 5, 0},  // 23: 1 2 3   5
    {2, 0, 4, 5, 0, 0},  // 24:       4 5
    {1, 2, 1, 0, 4, 5},  // 25: 1     4 5
    {1, 2, 2, 0, 4, 5},  // 26:   2   4 5
    {2, 2, 1, 2, 4, 5},  // 27: 1 2   4 5
    {3, 0, 3, 5, 0, 0},  // 28:     3 4 5
    {1, 3, 1, 0, 3, 5},  // 29: 1   3 4 5
    {3, 0, 2, 5, 0, 0},  // 30:   2 3 4 5
    {3, 0, 1, 5, 0, 0},  // 31: 1 2 3 4 5
    {0, 0, 6, 0, 0, 0},  // 32:           6
    {2, 0, 1, 6, 0, 0},  // 33: 1         6
    {2, 0, 2, 6, 0, 0},  // 34:   2       6
    {2, 1, 1, 2, 6, 0},  // 35: 1 2       6
    {2, 0, 3, 6, 0, 0},  // 36:     3     6
    {2, 1, 1, 3, 6, 0},  // 37: 1   3     6
    {2, 1, 2, 3, 6, 0},  // 38:   2 3     6
    {3, 1, 1, 3, 6, 0},  // 39: 1 2 3     6
    {2, 0, 4, 6, 0, 0},  // 40:       4   6
    {2, 1, 1, 4, 6, 0},  // 41: 1     4   6
    {2, 1, 2, 4, 6, 0},  // 42:   2   4   6
    {2, 2, 1, 2, 4, 6},  // 43: 1 2   4   6
    {2, 1, 3, 4, 6, 0},  // 44:     3 4   6
    {2, 2, 1, 3, 4, 6},  // 45: 1   3 4   6
    {3, 1, 2, 4, 6, 0},  // 46:   2 3 4   6
    {3, 1, 1, 4, 6, 0},  // 47: 1 2 3 4   6
    {2, 0, 5, 6, 0, 0},  // 48:         5 6
    {1, 2, 1, 0, 5, 6},  // 49: 1       5 6
    {1, 2, 2, 0, 5, 6},  // 50:   2     5 6
    {2, 2, 1, 2, 5, 6},  // 51: 1 2     5 6
    {1, 2, 3, 0, 5, 6},  // 52:     3   5 6
    {2, 2, 1, 3, 5, 6},  // 53: 1   3   5 6
    {2, 2, 2, 3, 5, 6},  // 54:   2 3   5 6
    {3, 2, 1, 3, 5, 6},  // 55: 1 2 3   5 6
    {3, 0, 4, 6, 0, 0},  // 56:       4 5 6
    {1, 3, 1, 0, 4, 6},  // 57: 1     4 5 6
    {1, 3, 2, 0, 4, 6},  // 58:   2   4 5 6
    {2, 3, 1, 2, 4, 6},  // 59: 1 2   4 5 6
    {3, 0, 3, 6, 0, 0},  // 60:     3 4 5 6
    {1, 3, 1, 0, 3, 6},  // 61: 1   3 4 5 6
    {3, 0, 2, 6, 0, 0},  // 62:   2 3 4 5 6
    {3, 0, 1, 6, 0, 0},  // 63: 1 2 3 4 5 6
};

}  // namespace

std::string portafilter_label(unsigned selection) {
    const int* e = icon_table[selection & 63u];
    if (e[2] == 0) return "PF";
    auto line = [](int form, int a, int b) {
        const std::string sa = std::to_string(a), sb = std::to_string(b);
        switch (form) {
            case 0: return "PF" + sa;
            case 1: return sa;
            case 2: return sa + "/" + sb;
            default: return sa + "-" + sb;
        }
    };
    return line(e[0], e[2], e[3]) + (e[1] == 0 ? "" : "\n" + line(e[1], e[4], e[5]));
}

// 48 × 80: the multi-line base when there is a second line, else the single-line one, painted in COLOUR; the label
// centred on it in portafilterIconFont, centre-aligned, in COLOUR.
lv_obj_t* portafilter_icon(lv_obj_t* parent, const Style& s, unsigned selection, uint32_t colour, int x, int y) {
    lv_obj_t* o = box(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, 48, 80);
    lv_obj_set_overflow_visible(o, true);
    image(o, s, icon_table[selection & 63u][1] != 0 ? icons::portafilterMultiLine : icons::portafilterSingleLine, 0, 0,
          style::full, colour);
    lv_obj_t* l = text(o, s.portafilterIconFont, portafilter_label(selection), colour);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return o;
}

// RecipeManager::getPortafilterMask on PortafilterManager::getMaskForRecipe: bit i for the i-th portafilter, in the
// stock's order, when it is assigned to RECIPE.
unsigned portafilter_mask(const MenuData& d, int recipe) {
    unsigned mask = 0;
    if (!d.portafilters.is_array()) return 0;
    for (std::size_t i = 0; i < d.portafilters.size() && i < 32; ++i) {
        const auto& r = d.portafilters[i]["recipe_index"];
        if (r.is_number_integer() && r.get<int>() == recipe) mask |= 1u << i;
    }
    return mask;
}

namespace {

constexpr const char* gbw_disabled = "Scan for PF not\npossible while\nGbW is disabled";  // ErrorStrings.js
constexpr const char* weight_overlaps = "Portafilter weight overlaps\nwith existing portafilter";
constexpr const char* tolerance_overlaps = "Portafilter tolerance overlaps\nwith existing portafilter";
// RecipeMetrics.portafilterWeightToleranceRange, 0.5 to 10.0 g, in mg (RecipeMetrics.c, its property 12).
constexpr long least_tolerance_mg = 500, most_tolerance_mg = 10000;

int count(const MenuData& d) { return d.portafilters.is_array() ? static_cast<int>(d.portafilters.size()) : 0; }

nlohmann::json portafilter(const MenuData& d, int index) {
    return index >= 0 && index < count(d) ? d.portafilters[static_cast<std::size_t>(index)] : nlohmann::json::object();
}

// Helpers.toString_g(mg, 1): grams with one decimal and "g"; nothing when there is no such portafilter.
std::string grams(const nlohmann::json& pf, const char* key) {
    const auto it = pf.find(key);
    return it != pf.end() && it->is_number() ? format(it->get<long>(), weightMetric) : "";
}

// PortafilterDetection.detectedPortafilterIndex: -1 for none.
int detected(const MenuData& d) {
    const auto pf = d.state.find("portafilter");
    if (pf == d.state.end() || !pf->is_object()) return -1;
    const auto it = pf->find("index");
    return it != pf->end() && it->is_number_integer() ? it->get<int>() : -1;
}

bool load_cell_disabled(const MenuData& d) { return setting(d.settings, "Grinding.LoadCell.Disabled") == "true"; }

// PortafilterOverlapErrorPopup.qml: an ErrorPopup with the overlapped portafilters' icon beside its warning icon,
// at (64 + 80 + 16, 56).
struct PortafilterOverlapErrorPopup : ErrorPopup {
    PortafilterOverlapErrorPopup(Menus& m, std::string title, unsigned mask) : ErrorPopup(m, std::move(title)), mask(mask) {}
    void build() override {
        ErrorPopup::build();
        portafilter_icon(root, s, mask, style::activeColor, 64 + 80 + 16, 56);
    }
    std::string text() const override { return "[" + portafilter_label(mask) + "] " + ErrorPopup::text(); }
    unsigned mask;
};

// A PortafilterManager edit asked of the control program; its RangeOverlap answered with OVERLAP_TITLE's popup, as
// PortafilterMenu.qml and PortafilterSettings.qml switch on the result; any other result shows nothing.
void edit(Menus& m, nlohmann::json request, const char* overlap_title, long now) {
    request["do"] = "portafilter";
    const auto a = m.ask(request);
    if (a.value("ok", false) && m.changed) m.changed();
    if (a.value("result", "") == "RangeOverlap")
        m.push(std::make_unique<PortafilterOverlapErrorPopup>(m, overlap_title, a.value("overlap_mask", 0u)), now);
}

// PortafilterScan.qml: "Please insert Portafilter" at y 90 and the weight centred, both in settingsEntryFont; the
// scan started as it opens and stopped as it is left, whichever way (onAboutToLeaveScreen). The control program's
// scan as its state gives it: the weight while it scans; Succeeded turns the weight activeElementColor and, 1 s later,
// the screen leaves and SUCCEEDED has the weight; Failed opens "PF scan failed" with Retry and Cancel. A state from
// before this scan began is passed over until the scan is seen.
struct PortafilterScan : Menus::Page {
    using Succeeded = std::function<void(long weight_mg, long now)>;
    PortafilterScan(Menus& m, Succeeded succeeded) : Page(m), succeeded(std::move(succeeded)) {}
    ~PortafilterScan() override { m.ask({{"do", "portafilter_scan"}, {"on", false}}); }
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        scroll.set(0, 1, -1, false);
        const Font& f = s.settingsEntryFont;
        lv_obj_align(coffee::text(root, f, "Please insert Portafilter"), LV_ALIGN_TOP_MID, 0, 90);
        value = coffee::text(root, f, "0.000g");
        lv_obj_align(value, LV_ALIGN_CENTER, 0, 0);
        start();
    }
    void start() {
        seen = false;
        success_at = -1;
        lv_obj_set_style_text_color(value, lv_color_hex(style::activeColor), 0);
        const auto a = m.ask({{"do", "portafilter_scan"}, {"on", true}});
        if (!a.value("ok", false)) refused = a.value("error", "refused");
    }
    void refresh(long now) override {
        if (!refused.empty()) {
            // Ours refuses a scan while it grinds: the scan goes, and an ErrorPopup says why.
            const std::string why = refused;
            Menus& menus = m;
            menus.leave_screen(now);
            return menus.fail(why, now);
        }
        if (success_at >= 0) {
            if (now < success_at) return;
            // successTimer: stopWeightScan, scanSucceeded, leaveScreen; this screen is gone after.
            const auto done = succeeded;
            const long weight = final_mg;
            Menus& menus = m;
            menus.leave_screen(now);
            return done(weight, now);
        }
        const auto pf = m.data().state.find("portafilter");
        if (pf == m.data().state.end() || !pf->is_object() || !pf->contains("scan")) return;
        const auto& scan = (*pf)["scan"];
        const std::string st = scan.value("state", "");
        const long weight = scan.value("weight_mg", 0L);
        if (st == "Scanning") {
            seen = true;
            lv_label_set_text(value, format(weight, weightMetric).c_str());
        } else if (seen && st == "Succeeded") {
            lv_label_set_text(value, format(weight, weightMetric).c_str());
            lv_obj_set_style_text_color(value, lv_color_hex(style::activeElementColor), 0);
            final_mg = weight;
            success_at = now + 1000;
        } else if (seen && st == "Failed") {
            seen = false;
            auto popup = std::make_unique<ChoicePopUp>(
                m, "PF scan failed", std::vector<std::string>{"Retry", "Cancel"}, -1,
                [this](int option, long at) {
                    Menus& menus = m;
                    menus.ask({{"do", "portafilter_scan"}, {"on", false}});
                    menus.leave_screen(at);  // the popup
                    if (option == 0) start();
                    else menus.leave_screen(at);  // and the scan
                },
                true);
            m.push(std::move(popup), now);
        }
    }
    std::string text() const override {
        return std::string("Please insert Portafilter\n") + lv_label_get_text(value) + (success_at >= 0 ? " (succeeded)" : "");
    }
    ButtonConfiguration buttons;
    ScrollIndicator scroll;
    Succeeded succeeded;
    lv_obj_t* value = nullptr;
    bool seen = false;
    long success_at = -1, final_mg = 0;
    std::string refused;
};

// The way to a scan from a row: ErrorStrings' ErrorPopup while the load cell is disabled.
void open_scan(Menus& m, PortafilterScan::Succeeded succeeded, long now) {
    if (load_cell_disabled(m.data())) return m.push(std::make_unique<ErrorPopup>(m, gbw_disabled), now);
    m.push(std::make_unique<PortafilterScan>(m, std::move(succeeded)), now);
}

// PortafilterSettings.qml's rows, for the INDEX-th portafilter.
void portafilter_settings(SettingsScreen& p, int index) {
    Menus& m = p.m;
    const nlohmann::json pf = portafilter(m.data(), index);
    const std::string number = std::to_string(index + 1);
    p.add<SettingsHeadline>("Portafilter " + number);
    p.add<SettingControl>("Weight", grams(pf, "weight_mg"), nullptr, nullptr, "Click to rescan").clicked = [&m, index](long now) {
        open_scan(
            m,
            [&m, index](long weight, long at) {
                edit(m, {{"action", "weight"}, {"index", index}, {"weight_mg", weight}}, weight_overlaps, at);
            },
            now);
    };
    const long tolerance = pf.value("weight_tolerance_mg", 2000L);
    p.add<SettingControl>("Tolerance +/-", grams(pf, "weight_tolerance_mg")).clicked = [&m, index, tolerance](long now) {
        m.push(edit_quantity(m, "Tolerance +/-", tolerance, least_tolerance_mg, most_tolerance_mg, weightMetric,
                             [&m, index](long raw, long at) {
                                 edit(m, {{"action", "tolerance"}, {"index", index}, {"tolerance_mg", raw}}, tolerance_overlaps, at);
                             }),
               now);
    };
    p.add<SettingControl>("Delete", "", nullptr, icons::menuPortafilterDelete).clicked = [&m, index, number](long now) {
        auto popup = std::make_unique<ChoicePopUp>(
            m, "Delete PF" + number + "?", std::vector<std::string>{"Cancel", "Delete"}, -1, [&m, index](int option, long at) {
                m.leave_screen(at);  // screenConfirmed, leaveScreen
                if (option != 1) return;
                m.leave_screen(at);  // the portafilter's screen first, then the portafilter
                edit(m, {{"action", "delete"}, {"index", index}}, weight_overlaps, at);
            });
        popup->icon = icons::screenPortafilterDelete;
        m.push(std::move(popup), now);
    };
}

void open_settings(Menus& m, int index, long now) {
    m.push(std::make_unique<SettingsScreen>(m, [index](SettingsScreen& p) { portafilter_settings(p, index); }), now);
}

// PortafilterMenu.qml's SettingsGroup of one portafilter: SettingPortafilter.qml, 80 high, then a SettingsSeparator,
// 16; the group's offset is the setting's, 24. Its PortafilterIcon at x −8, "Portafilter N" at x 40 on baseline 34
// and its weight right-aligned on it, these three in successColor when it is the detected one and at half opacity
// unless selected; "Tolerance +/-" on baseline 66 and the tolerance right-aligned on it, white at half opacity always.
struct PortafilterEntry : ListItem {
    PortafilterEntry(lv_obj_t* parent, const Style& s, int index, const nlohmann::json& pf, bool highlighted)
        : index(index), highlighted(highlighted), weight(grams(pf, "weight_mg")), tolerance(grams(pf, "weight_tolerance_mg")) {
        obj = box(parent);
        h = 80 + 16;
        lv_obj_set_size(obj, 320, h);
        lv_obj_set_overflow_visible(obj, true);
        const Font& f = s.settingsEntryFont;
        const uint32_t colour = highlighted ? style::successColor : style::activeColor;
        dimmed.push_back(portafilter_icon(obj, s, 1u << index, colour, -8, 0));
        lv_obj_t* t = coffee::text(obj, f, "Portafilter " + std::to_string(index + 1), colour);
        place_by_baseline(t, f, 40, 34);
        dimmed.push_back(t);
        lv_obj_t* tt = coffee::text(obj, f, "Tolerance +/-");
        place_by_baseline(tt, f, 40, 66);
        lv_obj_set_style_opa(tt, style::inactiveOpacity, 0);
        lv_obj_t* w = coffee::text(obj, f, weight, colour);
        place_by_baseline(w, f, 320 - advance_width(f, weight), 34);
        dimmed.push_back(w);
        lv_obj_t* tv = coffee::text(obj, f, tolerance);
        place_by_baseline(tv, f, 320 - advance_width(f, tolerance), 66);
        lv_obj_set_style_opa(tv, style::inactiveOpacity, 0);
        lv_obj_t* line = box(obj);  // SettingsSeparator: a 2 px line at its y 7, at half opacity
        lv_obj_set_pos(line, 0, 80 + 7);
        lv_obj_set_size(line, 320, 2);
        lv_obj_set_style_bg_color(line, lv_color_hex(style::inactiveColor), 0);
        lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
        lv_obj_set_style_opa(line, style::inactiveOpacity, 0);
        set_selected(false);
    }
    int offset() const override { return 24; }
    void set_selected(bool sel) override {
        selected = sel;
        for (auto* o : dimmed) lv_obj_set_style_opa(o, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override {
        return "[" + portafilter_label(1u << index) + "] Portafilter " + std::to_string(index + 1) + " = " + weight +
               " | Tolerance +/- = " + tolerance + (highlighted ? " (detected)" : "") + " ---";
    }
    int index;
    bool highlighted;
    std::string weight, tolerance;
    std::vector<lv_obj_t*> dimmed;
};

// PortafilterMenu.qml's rows: a group a portafilter, then "Add Portafilter" while detection is on and there are
// fewer than 6 (portafiltersExhausted: more than 5).
void portafilter_menu(SettingsScreen& p) {
    Menus& m = p.m;
    const MenuData& d = m.data();
    p.add<SettingsHeadline>("Portafilter Management");
    const int n = count(d), now_detected = detected(d);
    for (int i = 0; i < n; ++i)
        p.add<PortafilterEntry>(i, portafilter(d, i), now_detected == i).clicked = [&m, i](long now) { open_settings(m, i, now); };
    auto add = std::make_unique<SettingControl>(p.list.column(), p.s, "Add Portafilter", "", nullptr, icons::menuPortafilterAdd);
    add->visible = setting(d.settings, "Grinding.Portafilter.DetectionEnabled") == "true" && !(n > 5);
    add->clicked = [&m](long now) {
        open_scan(
            m,
            [&m](long weight, long at) {
                // addNewPortafilter: Success opens the new one, the last; RangeOverlap says with which.
                const int last = count(m.data());
                const auto a = m.ask({{"do", "portafilter"}, {"action", "add"}, {"weight_mg", weight}});
                if (a.value("ok", false) && m.changed) m.changed();
                const std::string result = a.value("result", "");
                if (result == "Success") open_settings(m, last, at);
                else if (result == "RangeOverlap")
                    m.push(std::make_unique<PortafilterOverlapErrorPopup>(m, weight_overlaps, a.value("overlap_mask", 0u)), at);
            },
            now);
    };
    p.list.add(std::move(add));
}

// RecipePortafilterScreen.qml's entry: a PortafilterIcon of the one portafilter, in selectionColor when the recipe
// has it, else white when it is free or the recipe's, else unavailableColor; whole when selected and available.
struct PortafilterChoice : ListItem {
    PortafilterChoice(lv_obj_t* parent, const Style& s, int index, bool chosen, bool available)
        : index(index), chosen(chosen), available(available) {
        obj = box(parent);
        h = 80;
        lv_obj_set_size(obj, 48, 80);
        portafilter_icon(obj, s, 1u << index,
                         chosen ? style::selectionColor : available ? style::activeColor : style::unavailableColor, 0, 0);
        set_selected(false);
    }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(obj, sel && available ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override {
        return "PF" + std::to_string(index + 1) + (chosen ? " [chosen]" : "") + (available ? "" : " [unavailable]");
    }
    int index;
    bool chosen, available;
};

// RecipePortafilterScreen.qml: "Multiple\nSelect / Deselect" at x 80, vertically centred, at half opacity; a MenuList
// 48 wide ending at 480 − 80, an entry a portafilter. The knob's release flips the selected one, if available; the
// detected portafilter changing moves its bit from the one before to it; the top and bottom buttons save the mask,
// when it changed, before they leave.
struct RecipePortafilterScreen : ListPage {
    RecipePortafilterScreen(Menus& m, int recipe) : ListPage(m), recipe(recipe) {}
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        lv_obj_t* t = coffee::text(root, s.settingsEntryFont, "Multiple\nSelect / Deselect");
        lv_obj_set_width(t, 480 - 80 - 80 - 48 - 10);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 80, 0);
        mask = portafilter_mask(m.data(), recipe);
        previous = detected(m.data());
        fill(0);
    }
    bool available(int i) const {
        const auto r = portafilter(m.data(), i).value("recipe_index", nlohmann::json());
        return !r.is_number_integer() || r.get<int>() == recipe;  // associatedRecipeIndexVariant: none, or this recipe
    }
    void make(lv_obj_t* parent, int x) {
        list.build(parent, x, 48);
        for (int i = 0; i < count(m.data()); ++i)
            list.add(std::make_unique<PortafilterChoice>(list.column(), s, i, (mask >> i & 1u) != 0, available(i)));
        list.positioned();
    }
    void fill(int index) {
        if (holder) lv_obj_delete(holder);
        holder = box(root);
        lv_obj_set_size(holder, 480, 320);
        list = MenuList();
        make(holder, 480 - 80 - 48);
        list.select_absolute(std::clamp(index, 0, std::max(0, list.count() - 1)), false);
        scroll.set(list.current_index(), list.count(), old_index, false);
        lv_obj_move_to_index(holder, 0);
        shown = list.text();
    }
    void released(bool, long) override {
        const int i = list.current_index();
        if (i < 0 || i >= list.count() || !available(i)) return;
        mask ^= 1u << i;
        fill(i);
    }
    void refresh(long) override {
        // pfIndexCurrent changed: portafilterMask_changeBit clears the bit of the one before and sets the current
        // one's, each only when it is a portafilter (an index below 0 changes nothing).
        if (const int now_detected = detected(m.data()); now_detected != previous) {
            if (previous >= 0) mask &= ~(1u << previous);
            if (now_detected >= 0) mask |= 1u << now_detected;
            previous = now_detected;
            return fill(list.current_index());
        }
        // Made again only when what the entries say would differ.
        lv_obj_t* probe = box(root);
        MenuList fresh;
        std::swap(list, fresh);
        make(probe, 0);
        list.select_absolute(std::clamp(fresh.current_index(), 0, std::max(0, list.count() - 1)), false);
        const std::string now_shown = list.text();
        std::swap(list, fresh);
        lv_obj_delete(probe);
        if (now_shown != shown) fill(list.current_index());
    }
    // saveIfChanged; a refusal says why, and the screen stays.
    bool save(long now) {
        if (mask == portafilter_mask(m.data(), recipe)) return true;
        const auto a = m.ask({{"do", "portafilter_mask"}, {"recipe", recipe}, {"mask", mask}});
        if (!a.value("ok", false)) {
            m.fail(a.value("error", "refused"), now);
            return false;
        }
        if (m.changed) m.changed();
        return true;
    }
    void top(long now) override {
        if (save(now)) m.leave_screen(now);
    }
    void bottom(long now) override {
        if (save(now)) m.leave_menu();
    }
    std::string text() const override { return "Multiple\nSelect / Deselect\n" + list.text(); }
    int recipe;
    unsigned mask = 0;
    int previous = -1;
    lv_obj_t* holder = nullptr;
    std::string shown;
};

}  // namespace

// MainScreen.qml's top button with no recipe selected and an unknown portafilter on the fork: addNewPortafilter of
// unknownPortafilterWeight; Success opens PortafilterSettings of the one added, the last; RangeOverlap the popup
// "Portafilter will overlap existing portafilter"; anything else nothing.
void Menus::add_unknown_portafilter(long weight_mg, long now_ms) {
    const int last = count(data());
    const auto a = ask({{"do", "portafilter"}, {"action", "add"}, {"weight_mg", weight_mg}});
    if (a.value("ok", false) && changed) changed();
    const std::string result = a.value("result", "");
    if (result == "Success") ::coffee::open_settings(*this, last, now_ms);
    else if (result == "RangeOverlap")
        push(std::make_unique<PortafilterOverlapErrorPopup>(*this, "Portafilter will overlap existing portafilter",
                                                            a.value("overlap_mask", 0u)),
             now_ms);
}

void Menus::open_portafilters(long now_ms) { push(std::make_unique<SettingsScreen>(*this, portafilter_menu), now_ms); }

void Menus::open_recipe_portafilters(int recipe, long now_ms) {
    push(std::make_unique<RecipePortafilterScreen>(*this, recipe), now_ms);
}

}  // namespace coffee
