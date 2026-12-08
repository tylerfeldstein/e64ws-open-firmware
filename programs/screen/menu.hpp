// The menus, each screen ported from the stock's QML file of the same name
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware], with the stock's fonts and icons (art/).
// A screen stands in front of the one that opened it, as the stock's currentSubScreen does; the top button's press
// leaves it (leaveScreen), the bottom button's press leaves the menus (leaveMenu); a screen's LeaveMenuObserver leaves
// the menus after 4 minutes with no turn and no press.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <lvgl.h>
#include <nlohmann/json.hpp>

#include "../access/access.hpp"
#include "clicks.hpp"
#include "inputs.hpp"
#include "style.hpp"

namespace coffee {

// What the menus show, as the control program last gave it; the screen program keeps it current.
struct MenuData {
    nlohmann::json state = nlohmann::json::object();
    nlohmann::json recipes = nlohmann::json::array();
    nlohmann::json settings = nlohmann::json::object();
    nlohmann::json counters = nlohmann::json::object();
    nlohmann::json info = nlohmann::json::object();          // {"get":"info"}: serial numbers, version, release notes
    nlohmann::json portafilters = nlohmann::json::array();  // {"get":"portafilters"}, in the stock's order
};

class Menus {
public:
    using Ask = std::function<nlohmann::json(const nlohmann::json&)>;
    Menus(const Style& style, Ask ask, const MenuData& data);
    ~Menus();
    void build(lv_obj_t* screen);

    bool open() const { return !pages_.empty(); }
    // From the main screen: the bottom button's press, the knob's click with a recipe selected, its double click.
    void open_main_menu(long now_ms);
    void open_direct_distance(int recipe, long now_ms);  // disc-distance.cpp
    void open_recipe_value(int recipe, long now_ms);     // recipes.cpp
    // Edit Recipes' "Portafilter Management" and a recipe's "PF Allocation" (portafilters.cpp).
    void open_portafilters(long now_ms);
    void open_recipe_portafilters(int recipe, long now_ms);
    // The main screen's top button with an unknown portafilter (portafilters.cpp).
    void add_unknown_portafilter(long weight_mg, long now_ms);
    // PopupScreen.qml's alert pop-up: AlertDetailsScreen of the control program's pop-up, as a pop-up (alerts.cpp).
    void open_alert_popup(const nlohmann::json& alert, long now_ms);

    // The main menu's entries (MainMenu.qml): recipes.cpp, alerts.cpp, menu.cpp, info.cpp.
    void open_recipes(long now_ms);
    void open_notifications(long now_ms);
    void open_settings(long now_ms);
    void open_info(long now_ms);
    // The emergency factory reset's dialog (FactoryResetScreen.qml); the firmware update screen, which follows the
    // update's state (updates.cpp).
    void open_emergency_factory_reset(long now_ms);
    void follow_update(long now_ms);
    void open_wizards(long now_ms);          // wizards.cpp: WizardsMenu, "Setup Assistance"
    void open_service(long now_ms);          // service.cpp: ServiceMenuHsgService
    void open_connectivity(long now_ms);     // connectivity.cpp: ConnectivityMenu
    // WizardsMenu's entries count (numberOfEntries): Setup Assistance is in the main menu only with one or more.
    int wizards_count() const;               // wizards.cpp
    // SettingsMenu's screens that others open too (settings.cpp): the SetupWizard asks the welcome name, the
    // brightness.
    void open_welcome_name(long now_ms, std::function<void(long)> done = nullptr);
    void open_standby_settings(long now_ms);
    // Ours: Grind by Sync, the main menu's entry (settings.cpp): the Wendougee Data S, its link, its question, its
    // requests and how its adjustments are applied.
    void open_grind_by_sync(long now_ms);
    // Ours, as a pop-up over the main screen: the Wendougee machine's change of a recipe's distance that asks, from the
    // control program's state's ares.asking; Yes applies it, No or leaving declines it.
    void open_wendougee_question(const nlohmann::json& change, long now_ms);
    // Screens of one area that another opens: WifiConnectionWizard.qml (DONE with whether the Wi-Fi's configuration
    // changed, its wifiConfigChanged) and QrCodeScreen.qml, in connectivity.cpp; ConnectivityWizard.qml, in
    // wizards.cpp.
    void open_wifi_connection_wizard(long now_ms, std::function<void(bool changed, long)> done = nullptr);
    void open_qr_code(long now_ms, std::string title, std::string instructions, std::string content, std::string text);
    void open_connectivity_wizard(long now_ms, bool show_finished = true, std::function<void(long)> done = nullptr);

    // The role the menus run as: always the Owner, as the HSG board names it (OwnerHsg), with no password, sign-in or
    // lock [my decision, 2026-12-03]; and whether it holds P, as the QML asks activeAccessToken.provides(P)
    // (../access/access.hpp), so each menu shows as the stock shows it to the Owner.
    static constexpr int role() { return access::OwnerHsg; }
    bool may(access::Privilege p) const;

    void control(Control c, Click k, long now_ms);
    void turn(int offset, long now_ms);
    // The data changed: the screen in front is drawn again where what it shows differs. Also the 4 minutes' check.
    void refresh(long now_ms);
    // A number that changes with each screen, for the clicks' rule that a click whose screen changed is dropped.
    int focus() const { return focus_; }

    // For the checks: the screen in front, as text, its selected row marked with "> ".
    std::string text() const;
    std::vector<std::string> asked;  // every request made, in order
    // Called when a change was made, so that the recipes and settings are asked again at once.
    std::function<void()> changed;
    // The backlight, which the screen program drives (standby.hpp): BrightnessManager's setBacklightBrightness, the
    // level shown at once and not stored, and reloadBrightness, the stored level again.
    std::function<void(int level)> set_brightness;
    std::function<void()> reload_brightness;
    std::function<void(int level)> store_brightness;  // storeBacklightBrightness: LEVEL the stored one from now

    // For the screens themselves (menu.cpp).
    struct Page;
    const Style& style() const { return style_; }
    const MenuData& data() const { return data_; }
    nlohmann::json ask(const nlohmann::json& request);
    void push(std::unique_ptr<Page> page, long now_ms);
    void leave_screen(long now_ms);  // the screen in front goes; the one under it shows again
    void leave_menu();               // every screen goes
    void fail(const std::string& why, long now_ms);
    int depth() const { return static_cast<int>(pages_.size()); }
    // A change asked of the control program: true when made, else an ErrorPopup says why.
    bool set_setting(const std::string& key, const nlohmann::json& value, long now_ms);
    bool set_recipe(int recipe, const std::string& field, const nlohmann::json& value, long now_ms);

private:
    const Style& style_;
    Ask ask_;
    const MenuData& data_;
    lv_obj_t* layer_ = nullptr;
    std::vector<std::unique_ptr<Page>> pages_;
    int focus_ = 1000;
    int pressed_focus_ = -1;
    long observer_ms_ = 0;  // when the LeaveMenuObserver last restarted
    std::string update_seen_;  // the update's state when follow_update last looked
};

// PortafilterIcon.qml (portafilters.cpp): the portafilters of SELECTION's bits, bit i the list's i-th, in a 48 × 80
// box at X, Y in COLOUR; and as its label, for the checks. portafilter_mask: getPortafilterMask, the bits of the
// portafilters assigned to RECIPE.
// AgsaDdSensorConfig::fakeTargetedDdValue (disc-distance.cpp): from the control program's state, the distance read in
// whole µm, the target instead within 2 µm of it; 0 with none read.
long fake_targeted_dd(const nlohmann::json& state);
// The agsaMotionScheduler's agsaLimitLower and agsaLimitUpper (disc-distance.cpp), in µm: the control program's
// dd_limits_um, the stock's own; with none, the E64 WS's 5 and 391.
std::pair<long, long> agsa_limits(const nlohmann::json& state);

// RecipeIcon.qml for the main screen's RecipeRotary (recipes.cpp): RECIPE's icon (its type's long shot) with its
// mode's overlay, at its normal size (89 x 80, normalSize) or shrunk (56 x 50), its top left at X, Y, in COLOUR; and
// its name, for the checks.
lv_obj_t* recipe_icon_of(lv_obj_t* parent, const Style& s, const nlohmann::json& recipe, bool normal, uint32_t colour, int x,
                         int y);
std::string recipe_icon_name(const nlohmann::json& recipe);
// Ours, not the stock's [my decision, 2026-12-06]: a recipe's name as the control program gives it ("name", "" none), else
// "Recipe " and NUMBER, as the stock calls a recipe. At most recipe_name_most characters, as the control program keeps
// it; the editor's limit too.
constexpr int recipe_name_most = 16;
std::string recipe_title(const nlohmann::json& recipe, long number);
// The stock's short date and time of an alert (alerts.cpp): an ISO time in UTC, "2026-11-26T00:29:11Z", as
// "11/26/26 12:29 AM" in local time; "" when it is not one.
std::string short_format(const std::string& iso);

lv_obj_t* portafilter_icon(lv_obj_t* parent, const Style& s, unsigned selection, uint32_t colour, int x, int y);
std::string portafilter_label(unsigned selection);
unsigned portafilter_mask(const MenuData& d, int recipe);

}  // namespace coffee
