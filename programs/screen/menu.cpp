#include "menu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "screens.hpp"

namespace coffee {

Menus::Menus(const Style& style, Ask ask, const MenuData& data) : style_(style), ask_(std::move(ask)), data_(data) {}
Menus::~Menus() { pages_.clear(); }

void Menus::build(lv_obj_t* screen) {
    layer_ = box(screen);
    lv_obj_set_size(layer_, 480, 320);
    lv_obj_set_hidden(layer_, true);
}

nlohmann::json Menus::ask(const nlohmann::json& request) {
    asked.push_back(request.dump());
    return ask_ ? ask_(request) : nlohmann::json{{"ok", false}};
}

void Menus::push(std::unique_ptr<Page> page, long now_ms) {
    if (!pages_.empty()) lv_obj_set_hidden(pages_.back()->root, true);
    pages_.push_back(std::move(page));
    pages_.back()->build();
    ++focus_;
    observer_ms_ = now_ms;
    lv_obj_set_hidden(layer_, false);
}

void Menus::leave_screen(long now_ms) {
    if (pages_.empty()) return;
    pages_.pop_back();
    ++focus_;
    observer_ms_ = now_ms;
    if (pages_.empty()) return lv_obj_set_hidden(layer_, true);
    lv_obj_set_hidden(pages_.back()->root, false);
    pages_.back()->refresh(now_ms);
}

void Menus::leave_menu() {
    pages_.clear();
    ++focus_;
    lv_obj_set_hidden(layer_, true);
}

void Menus::fail(const std::string& why, long now_ms) { push(std::make_unique<ErrorPopup>(*this, why), now_ms); }

std::string Menus::text() const { return pages_.empty() ? "" : pages_.back()->text(); }

void Menus::control(Control c, Click k, long now_ms) {
    if (pages_.empty()) return;
    Page& p = *pages_.back();
    if (k == Click::Pressed) {
        observer_ms_ = now_ms;  // LeaveMenuObserver restarts at a press of the knob or of either button
        pressed_focus_ = focus_;
        if (c == Control::Top) return p.top(now_ms);
        if (c == Control::Bottom) return p.bottom(now_ms);
        return;
    }
    // Let go after a click or after a long press, as InputFocus's onTopButtonReleased: holding the top button, as the
    // disc calibration asks, ends in ReleasedLong. The control program stops that motor itself at the release, read
    // from the button; this is the screen's own stop.
    // To every page open, not the top one only: a pop-up over the disc calibration never keeps its motor running.
    if (c == Control::Top && (k == Click::Released || k == Click::ReleasedLong)) {
        for (auto& page : pages_) page->top_released(now_ms);
        return;
    }
    if (c != Control::Knob) return;
    if (k == Click::Released) return p.released(pressed_focus_ == focus_, now_ms);
    if (k == Click::Long) return p.long_pressed(now_ms);
    if (k == Click::Single || k == Click::Double) return p.clicked(k, now_ms);
}

void Menus::turn(int offset, long now_ms) {
    if (pages_.empty()) return;
    observer_ms_ = now_ms;  // and at a turn
    pages_.back()->rotated(offset, now_ms);
}

void Menus::refresh(long now_ms) {
    follow_update(now_ms);  // the firmware update screen comes in front of anything, the main screen too
    if (pages_.empty()) return;
    if (pages_.back()->menu_observer() && now_ms - observer_ms_ >= leave_menu_ms) return leave_menu();
    pages_.back()->refresh(now_ms);
}

bool Menus::set_setting(const std::string& key, const nlohmann::json& value, long now_ms) {
    const auto a = ask({{"do", "setting"}, {"key", key}, {"value", value}});
    if (!a.value("ok", false)) {
        fail(a.value("error", "refused"), now_ms);
        return false;
    }
    if (changed) changed();
    return true;
}

bool Menus::set_recipe(int n, const std::string& field, const nlohmann::json& value, long now_ms) {
    const auto a = ask({{"do", "recipe"}, {"recipe", n}, {"field", field}, {"value", value}});
    if (!a.value("ok", false)) {
        fail(a.value("error", "refused"), now_ms);
        return false;
    }
    if (changed) changed();
    return true;
}

// ---- The screens' contents, each from its QML. ----

namespace {

// MainMenu.qml's Notifications entry, its icons by AlertManager::urgency (the highest urgency of the alerts not
// acknowledged and not NoIcon, as the control program gives it): Plain for none, Info for Low, Warning for Normal,
// Alert for High and Highest.
std::pair<const char*, const char*> notification_icons(const MenuData& data) {
    switch (data.state.value("alert_urgency", 0)) {
        case 1: return {icons::mainMenuNotificationSmallInfo, icons::mainMenuNotificationBigInfo};
        case 2: return {icons::mainMenuNotificationSmallWarning, icons::mainMenuNotificationBigWarning};
        case 3:
        case 4: return {icons::mainMenuNotificationSmallAlert, icons::mainMenuNotificationBigAlert};
        default: return {icons::mainMenuNotificationSmallPlain, icons::mainMenuNotificationBigPlain};
    }
}

// MainMenu.qml: the Notifications entry's icons follow the urgency while the menu is open, as its binding does.
struct MainMenu : MainMenuScreen {
    using MainMenuScreen::MainMenuScreen;
    MainMenuEntry* notifications() const {
        for (const auto& i : list.items())
            if (auto* e = dynamic_cast<MainMenuEntry*>(i.get()); e && e->title == "Notifications") return e;
        return nullptr;
    }
    void refresh(long) override {
        const auto [small, big] = notification_icons(m.data());
        if (auto* e = notifications(); e && e->small != small) {
            e->small = small;
            e->big = big;
            e->set_selected(e->selected);
        }
    }
    // For the checks: the Notifications entry's icon after the list.
    std::string text() const override {
        const auto* e = notifications();
        return ListPage::text() + "notifications icon: " + (e ? e->small : "") + "\n";
    }
};

}  // namespace

bool Menus::may(access::Privilege p) const { return access::is_granted(role(), p); }

void Menus::open_main_menu(long now_ms) {
    // MainMenu.qml's entries, each shown when the panel's role holds its privilege (MainMenuScreen.qml: visible:
    // entry.enabled); Setup Assistance also wants WizardsMenu to have an entry.
    std::vector<MainMenuScreen::Entry> entries;
    if (may(access::EnterWizardsMenu) && wizards_count() > 0)
        entries.push_back({"Setup Assistance", icons::mainMenuWizardsSmall, icons::mainMenuWizardsBig, [this](long now) { open_wizards(now); }});
    if (may(access::EditRecipes))
        entries.push_back({"Edit Recipes", icons::mainMenuRecipeSmall, icons::mainMenuRecipeBig, [this](long now) { open_recipes(now); }});
    if (may(access::EnterNotificationsMenu)) {
        const auto [small, big] = notification_icons(data_);
        entries.push_back({"Notifications", small, big, [this](long now) { open_notifications(now); }});
    }
    if (may(access::EnterSettingsMenu))
        entries.push_back({"Settings", icons::mainMenuSettingsSmall, icons::mainMenuSettingsBig, [this](long now) { open_settings(now); }});
    // Ours, not the stock's [my decision, 2026-12-06]: Grind by Sync, out of Settings, with the stock's own Grinder Settings
    // icons (Icons.qml's mainMenuGrinderSettings, which the E64 WS's menu does not use); shown with Settings.
    if (may(access::EnterSettingsMenu))
        entries.push_back({"Grind by Sync", icons::mainMenuGrinderSettingsSmall, icons::mainMenuGrinderSettingsBig,
                           [this](long now) { open_grind_by_sync(now); }});
    // Service opens ServiceMenuHsgService on the HSG family once its production line test is completed, as
    // HsgConfig.json says on this grinder [live]; ServiceMenu, the factory's, is not ported.
    if (may(access::EnterServiceMenu))
        entries.push_back({"Service", icons::mainMenuServiceSmall, icons::mainMenuServiceBig, [this](long now) { open_service(now); }});
    if (may(access::EnterConnectivityMenu))
        entries.push_back({"Connectivity", icons::mainMenuConnectivitySmall, icons::mainMenuConnectivityBig, [this](long now) { open_connectivity(now); }});
    // User Mgmt. is the panel's sign-in and passwords only: ours has none [my decision, 2026-12-03].
    if (may(access::EnterInfoMenu))
        entries.push_back({"Info", icons::mainMenuInfoSmall, icons::mainMenuInfoBig, [this](long now) { open_info(now); }});
    push(std::make_unique<MainMenu>(*this, std::move(entries)), now_ms);
}

}  // namespace coffee
