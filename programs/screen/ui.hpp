// The main screen and the grind screen, ported from the stock's QML (the decompiled stock's application/resources/
// Qml/NgxUi/) [firmware] with its fonts and icons (art/): MainScreen.qml with MainRecipeValue.qml and MainValue.qml,
// RecipeRotary.qml with RecipeIcon.qml, ScrollIndicator.qml's rounded indicator, DiscDistanceBar.qml,
// DiscDistanceInformation.qml, StatusIndicator.qml (with ours: the Wendougee link), ButtonConfiguration.qml and its portafilter detection indicator;
// GrindScreen.qml; and PopupScreen.qml's alert pop-up, over both, as MainItem.qml lays them. Everything shown comes from
// the control program, asked over its socket; everything done is asked of it. The menus are menu.hpp's.
//
// The controls do what the QML's InputFocus does:
//   main screen   knob turned: the rotary, unless a recipe was detected; knob click: the disc distance (DirectAgsa),
//                 double click: the recipe's value, both with a recipe selected and none detected; knob long press:
//                 the grinding service's; top button pressed: the grinding service's with a recipe selected, else, with
//                 an unknown portafilter, it is added; released, click, long press: the grinding service's; bottom
//                 button pressed: the main menu, unless a recipe was detected
//   grind screen  top button pressed (unless it failed) and released: the grinding service's; bottom button: Home;
//                 knob click: pause and continue; a turn: nothing (its purge mode moves the discs, not ported)
//   pop-up        its AlertDetailsScreen's (alerts.cpp)
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <lvgl.h>
#include <nlohmann/json.hpp>

#include "clicks.hpp"
#include "inputs.hpp"
#include "list.hpp"
#include "menu.hpp"
#include "standby.hpp"

namespace coffee {

// MainValue.qml, not editing: a raw value in a metric (its resolution, decimals and unit), its integer part right-
// aligned at the state's display.x, the fraction and the unit beside it, as its state table "s<integer digits><fraction
// digits>" places them.
struct MainValueView {
    void build(lv_obj_t* parent, const Style& s);
    void set(long initial, long resolution, int decimals, const std::string& unit);
    void set_hidden(bool hidden);
    lv_obj_t* big = nullptr;
    lv_obj_t* fraction = nullptr;
    lv_obj_t* unit = nullptr;
    const Style* style = nullptr;
    std::string shown;  // for the checks: what it says, "19.0g"
    int x = 0;          // display.x, for the checks
    bool small = false;
};

class Ui {
public:
    using Ask = std::function<nlohmann::json(const nlohmann::json&)>;
    Ui(const Style& style, Ask ask)
        : style_(style), ask_(std::move(ask)), menus_(std::make_unique<Menus>(style, ask_, data_)),
          popups_(std::make_unique<Menus>(style, ask_, data_)) {}

    void build(lv_obj_t* screen);
    // The recipes as the control program gives them, and whether the rotary ends in the portafilter detection
    // (RecipeRotary.portafilterDetection).
    void set_recipes(const nlohmann::json& recipes, bool detection_entry);
    // The control program's state, each time it is asked.
    void update(const nlohmann::json& state, long now_ms);
    void control(Control c, Click k);
    void turn(int offset);
    // The screen in front, for the clicks' rule that a click whose screen changed is dropped: 0 main, 1 grind, a
    // menu's own number, a pop-up's own plus a million.
    int focus() const;
    // What the menus show besides the state and the recipes: the settings, the counters, the machine's info.
    MenuData& menu_data() { return data_; }
    Menus& menus() { return *menus_; }
    Menus& popups() { return *popups_; }
    // Whether a button or a portafilter may start a grind: MainScreen.qml's StateInterface (no pop-up active and no
    // screen over it but the grind screen), or the pop-up's, when its alert AllowsGrindTrigger [firmware].
    bool grind_start_allowed() const;
    // The rotary's Behavior on offset, a step of it: the position in thousandths of an item.
    void turn_step(int32_t v);

    // The backlight, which the program gives (standby.hpp's Backlight): the level 1..7, and its power.
    std::function<void(int level)> brightness;
    std::function<void(bool on)> backlight_on;
    // The standby (standby.hpp): a press of a control wakes it, its time is Standby.ActivationTimeSec; while it is
    // active the "Standby Screen" pop-up covers everything.
    const Standby& standby() const { return standby_; }
    bool standby_shown() const;

    // For the checks.
    int carousel_index() const { return index_; }
    int carousel_count() const { return count(); }
    bool grind_shown() const { return grind_shown_; }
    bool popup_shown() const { return popups_->open(); }
    std::string value_text() const;      // MainRecipeValue: "19.0g", "" hidden
    std::string distance_text() const;   // DiscDistanceInformation and the bar
    std::string buttons_text() const;    // ButtonConfiguration's icons: "top|bottom|knob"
    std::string rotary_text() const;     // the rotary's entries, the current one in [ ]
    std::string detection_text() const;  // the portafilter detection indicator
    std::string status_text() const;     // StatusIndicator: "NoScale linked finer 5um", its shown parts in order
    std::string grind_text() const;      // GrindScreen: its state, value, progress and icons
    std::string name_text() const;       // ours: the recipe's name line, "Espresso 323..384" from its left to its right, "" hidden
    std::vector<std::string> asked;      // every request made, in order

private:
    nlohmann::json ask(const nlohmann::json& request);
    void button(const char* name, const char* event);
    int count() const;
    int active_count() const { return static_cast<int>(active_.size()); }
    int selected() const;  // grindingService.selectedRecipeIndex: -1 the detection, or none
    const nlohmann::json* recipe(int index) const;
    bool recipe_detected() const;
    void draw_name(const std::string& name);
    bool known_portafilter() const;
    bool unknown_portafilter() const;
    void follow_selection();
    void rotate_to(int index, bool animate);
    void draw_rotary_items();
    void place_rotary(double position);
    void draw_rounded_indicator(lv_obj_t* parent, std::vector<lv_obj_t*>& arcs, int current, int n);
    void draw_main();
    void draw_header();
    void draw_detection();
    void draw_status();
    void draw_grind();
    void open_grind(bool open);
    void update_popup();
    // What the screen program takes from the settings itself: the backlight's stored level, the standby time, the
    // time zone, MainScreen's start of the setup wizard.
    void follow_settings(long now_ms);

    const Style& style_;
    Ask ask_;
    MenuData data_;
    std::unique_ptr<Menus> menus_;
    std::unique_ptr<Menus> popups_;
    nlohmann::json state_ = nlohmann::json::object();
    long now_ms_ = 0;

    // The rotary: the active recipes, in the recipes' order, then the detection when it is there.
    std::vector<nlohmann::json> active_;
    bool detection_entry_ = false;
    int index_ = 0;            // impl.currentIndex
    double position_ = 0;      // where the path's offset has got to, in items, as Behavior on offset animates it
    int drawn_current_ = -2;   // the item drawn at its normal size
    std::string drawn_recipes_;
    lv_obj_t* selectable_ = nullptr;
    lv_obj_t* rotary_ = nullptr;
    std::vector<lv_obj_t*> items_;
    std::vector<lv_obj_t*> arcs_;
    lv_obj_t* detected_ = nullptr;  // portafilterDetectionResultRecipe
    lv_obj_t* detected_icon_ = nullptr;
    std::vector<lv_obj_t*> detected_arcs_;
    std::string detected_shown_;
    // Ours [my decision, 2026-12-06]: the selected recipe's name, under its value.
    lv_obj_t* name_ = nullptr;
    std::string name_shown_;
    int name_left_ = 0;

    // The header.
    lv_obj_t* bar_back_ = nullptr;
    lv_obj_t* bar_front_clip_ = nullptr;
    lv_obj_t* bar_target_ = nullptr;
    lv_obj_t* bar_current_ = nullptr;
    lv_obj_t* bar_left_ = nullptr;
    lv_obj_t* bar_right_ = nullptr;
    lv_obj_t* arrows_ = nullptr;
    std::vector<lv_obj_t*> arrow_lines_;
    std::vector<std::array<lv_point_precise_t, 3>> arrow_points_;
    bool moving_ = false;
    bool direction_right_ = false;
    lv_obj_t* dd_icon_ = nullptr;
    lv_obj_t* dd_value_ = nullptr;
    lv_obj_t* dd_unit_ = nullptr;
    lv_obj_t* dd_target_value_ = nullptr;
    lv_obj_t* dd_target_unit_ = nullptr;
    long start_um_ = 0;  // DiscDistanceInformation.startDistance
    std::string distance_shown_;

    // The rest of the main screen.
    ButtonConfiguration buttons_;
    std::array<const char*, 3> button_icons_{};
    MainValueView value_;
    lv_obj_t* pf_ = nullptr;
    lv_obj_t* pf_blurred_ = nullptr;
    lv_obj_t* pf_plain_ = nullptr;
    lv_obj_t* pf_tinted_ = nullptr;
    lv_obj_t* pf_title_ = nullptr;
    lv_obj_t* pf_number_ = nullptr;
    lv_obj_t* pf_unknown_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* load_cell_ = nullptr;
    // Ours in the StatusIndicator's Row: the Wendougee link and the machine's last adjustment (draw_status).
    lv_obj_t* link_icon_ = nullptr;
    lv_obj_t* adjust_icon_ = nullptr;
    lv_obj_t* adjust_size_ = nullptr;
    lv_obj_t* adjust_unit_ = nullptr;
    std::string status_shown_ = "-";

    // The grind screen, over the main screen from grindingStarted to grindingFinished.
    lv_obj_t* grind_ = nullptr;
    lv_obj_t* circle_ = nullptr;
    ButtonConfiguration grind_buttons_;
    std::array<const char*, 3> grind_icons_{};
    MainValueView grind_value_;
    lv_obj_t* green_note_ = nullptr;
    bool grind_shown_ = false;
    bool counters_known_ = false;
    long started_ = 0, finished_ = 0;
    std::string grind_state_ = "grinding";
    int progress_ = 0;

    // The pop-up.
    std::string popup_uuid_;
    unsigned popup_flags_ = 0;
    int popups_count_ = 0;

    // The standby and the backlight (standby.hpp), the time zone, the setup wizard.
    Standby standby_;
    bool woken_[3] = {false, false, false};  // a control whose press woke the standby, until its next press
    int stored_level_ = -1;                  // the backlight level stored, as last applied
    std::string zone_;                       // the time zone applied (TZ)
    bool wizard_checked_ = false;            // MainScreen's Component.onCompleted: the setup wizard once
    long remind_ms_ = -1;                    // its reminder timer, 48 h after a "Remind me"
    lv_obj_t* standby_screen_ = nullptr;
};

}  // namespace coffee
