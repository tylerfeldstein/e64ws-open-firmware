// The update and the factory reset on the panel, each screen ported from the stock's QML
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]: FactoryResetWizard.qml and
// FactoryResetScreen.qml, which the Service menu's Factory Reset (service.cpp) and the emergency factory reset open,
// and FirmwareUpdateScreen.qml with ProgressBar.qml; FirmwareUpdateManager::setSwuState's way from the update's state
// to the screen's (libNgxUi.so @0x32d080). What they do the control program does: {"do":"factory_reset"},
// {"do":"update"}, and the state's "update".
#include "editors.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

// The Text the factory reset's ongoing screen draws, as SuccessPopUp's: anchors.fill with margins of 55,
// centred both ways, wrapping at words, in subMenuFont.
lv_obj_t* centred_text(lv_obj_t* root, const Font& f, const std::string& t, uint32_t colour) {
    lv_obj_t* l = coffee::text(root, f, t, colour);
    lv_obj_set_width(l, 480 - 2 * 55);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
    return l;
}

// The factory reset's "ongoing" Screen (FactoryResetWizard.qml's idFactoryResetOngoingComponent): "Factory reset\n
// ongoing ..." in activeColor; the reset itself (service.factoryReset.resetToFactoryState(), here the control
// program's), then at least Style.successPopUpTimeout on the screen before it goes on. The stock's reset holds its
// whole interface while it runs; here it is asked at the first state after the screen is drawn, and no press does
// anything until it goes on. A refusal, which the stock has none of (its storage's failure ends its program), shows in
// an ErrorPopup instead of the done screen.
struct FactoryResetOngoing : Menus::Page {
    FactoryResetOngoing(Menus& m, std::function<void(long)> finished) : Page(m), finished(std::move(finished)) {}
    void build() override {
        make_root();
        centred_text(root, s.subMenuFont, "Factory reset\nongoing ...", style::activeColor);
    }
    void refresh(long now) override {
        if (started_ms < 0) {
            started_ms = now;
            const auto answer = m.ask({{"do", "factory_reset"}});
            if (!answer.value("ok", false)) error = answer.value("error", "refused");
            if (m.changed) m.changed();  // the recipes, the portafilters and the settings asked again at once
            return;
        }
        if (now - started_ms < style::successPopUpTimeout) return;
        // This screen is gone once it leaves: what comes after is taken from it first.
        Menus& menus = m;
        const auto next = finished;
        const std::string why = error;
        menus.leave_screen(now);
        if (why.empty()) next(now);
        else menus.fail(why, now);
    }
    void top(long) override {}
    void bottom(long) override {}
    bool menu_observer() const override { return false; }
    std::string text() const override { return "Factory reset\nongoing ...\n"; }
    std::function<void(long)> finished;
    long started_ms = -1;
    std::string error;
};

}  // namespace

// FactoryResetWizard.qml and, with EMERGENCY, FactoryResetScreen.qml: the question "Factory Reset?", a warning, No or
// Yes, the cursor on No; No, or the top button, leaves; Yes shows the ongoing screen, then "Factory reset done!"
// without buttons, then the wizard ends where it began, the Service menu; the emergency's screen leaves the menus.
void factory_reset(Menus& m, long now, bool emergency) {
    static const std::vector<std::string> options{"No", "Yes"};
    m.push(std::make_unique<ChoicePopUp>(
               m, "Factory Reset?", options, -1,
               [&m, emergency](int i, long at) {
                   m.leave_screen(at);
                   if (i != 1) return;
                   m.push(std::make_unique<FactoryResetOngoing>(m,
                                                                [&m, emergency](long t) {
                                                                    m.push(success_popup(m, "Factory reset done!", false, t,
                                                                                     [&m, emergency](long) {
                                                                                         if (emergency) m.leave_menu();
                                                                                     }),
                                                                       t);
                                                                }),
                          at);
               },
               true),
           now);
}

namespace {

// FirmwareUpdateManager::setSwuState @0x32d080 [firmware]: the update's state, as coffee-update writes it in the
// stock's FirmwareUpdateState.json form, to the screen's; and the error's reason, the stock's own words (its tr()
// strings at 0x4a52b8 to 0x4a52f0). UPLOAD_FAILED and our STAGED, UPDATE_CONFIRMED and ROLLED_BACK are not the
// stock's: an upload that failed is an error with coffee-update's reason, the others leave the screen.
struct Local {
    std::string state;   // FirmwareUpdateScreen.qml's state name; "" leaves the screen
    std::string reason;  // UpdateError's
};
Local local_state(const nlohmann::json& update) {
    const std::string st = update.is_object() ? update.value("state", "") : "";
    const std::string file_reason = update.is_object() && update.contains("errorReason") && update["errorReason"].is_string()
                                        ? update["errorReason"].get<std::string>()
                                        : "";
    if (st == "UPLOAD_STARTED" || st == "UPLOAD_IN_PROGRESS") return {"DownloadInProgress", ""};
    if (st == "UPLOAD_COMPLETED" || st == "EVALUATE_PACKAGE" || st == "UNPACK_APPLICATION") return {"UpdateImage1", ""};
    if (st == "UNPACK_ROOTFS") return {"UpdateImage2", ""};
    if (st == "UNPACK_FIRMWARE") return {"UpdateImage3", ""};
    if (st == "REBOOT" || st == "UPDATE_COMPLETED") return {"Reboot", ""};
    if (st == "UPLOAD_ABORTED") return {"UpdateError", "User abort!"};
    if (st == "PACKAGE_FAILED") return {"UpdateError", "Package corrupt!"};
    if (st == "PACKAGE_NO_UPGRADE") return {"UpdateError", "Package is no upgrade!"};
    if (st == "UNPACK_APPLICATION_FAILED") return {"UpdateError", "Unpacking image #1 failed!"};
    if (st == "UNPACK_ROOTFS_FAILED") return {"UpdateError", "Unpacking image #2 failed!"};
    if (st == "UNPACK_FIRMWARE_FAILED") return {"UpdateError", "Unpacking image #3 failed!"};
    if (st == "TIMEOUT") return {"UpdateError", "Internal timeout!"};
    if (st == "UPDATE_FAILED" || st == "UPLOAD_FAILED") return {"UpdateError", file_reason};
    return {"", ""};
}

// Each state's currentUpdateStepDesc.
std::string step(const std::string& state) {
    if (state == "DownloadInProgress") return "Download in progress";
    if (state == "FileStorage") return "Storage in progress";
    if (state == "StartUpdate") return "Prepare start of update";
    if (state == "UpdateImage1") return "Update image #1 of 3";
    if (state == "UpdateImage2") return "Update image #2 of 3";
    if (state == "UpdateImage3") return "Update image #3 of 3";
    if (state == "Reboot") return "System reboot";
    return "";
}

constexpr long simulated_ms = 140000;  // UpdateImage1's simulated progress: "empirical detected"

// FirmwareUpdateScreen.qml: no 4 minutes' leave. While it runs, no buttons shown and none that does anything: the
// text "Firmware update is in progress. ..." with the step, centred, and under it a ProgressBar 70 % of the width, its
// value the upload's progress while downloading, else simulated from UpdateImage1 on: 0 to 100 % over 140 s in steps of
// 100 ms, as its simulateTimer, and held where it was through the later states. On an error: the check on the top
// button, which confirms it (confirmUpdateError: the screen leaves), and "Update was aborted\nwith error!\nReason:\n"
// with the reason; allowRetry is never set on the HSG's path, so no retry.
struct FirmwareUpdateScreen : Menus::Page {
    explicit FirmwareUpdateScreen(Menus& m) : Page(m) {}
    void build() override {
        make_root();
        follow(-1);
        draw();
    }
    // The state now, and the simulation's clock: started at the first state of UpdateImage1 (NOW −1: no time yet).
    void follow(long now) {
        const nlohmann::json none = nlohmann::json::object();
        const auto& upd = m.data().state.contains("update") ? m.data().state["update"] : none;
        const Local l = local_state(upd.is_object() ? upd.value("state", none) : none);
        if (l.state == "UpdateImage1" && simulation_ms < 0 && now >= 0) simulation_ms = now, simulation = true;
        if (l.state == "DownloadInProgress") simulation = false, simulation_ms = -1;
        if (!l.state.empty()) state = l.state, reason = l.reason;
        else state.clear();
        const auto& file = upd.is_object() ? upd.value("state", nlohmann::json::object()) : nlohmann::json::object();
        upload = file.is_object() && file.contains("progress") && file["progress"].is_number() ? file["progress"].get<double>() / 100 : 0;
        if (simulation && simulation_ms >= 0) progress = std::min(1.0, static_cast<double>((now - simulation_ms) / 100 * 100) / simulated_ms);
        else if (!simulation) progress = upload;
    }
    void draw() {
        lv_obj_clean(root);
        buttons = ButtonConfiguration();
        if (state == "UpdateError") {
            buttons.build(root, s, icons::buttonCheck, nullptr);
            lv_obj_t* t = coffee::text(root, s.subMenuFont, "Update was aborted\nwith error!\nReason:\n" + reason);
            lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_align(t, LV_ALIGN_CENTER, 0, 0);
            drawn = state + reason;
            return;
        }
        lv_obj_t* label = coffee::text(root, s.subMenuFont,
                                       "Firmware update is in progress.\nDo not touch any buttons\nor turn the grinder off!\n\n" + step(state));
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
        lv_obj_update_layout(label);
        // The ProgressBar, 80 high, centred in an item 20 high under the label: its row 40 below its top, as high as
        // settingsEntryFont; the bar 16 high, radius 8, fills what the percentage, right-aligned and at least six
        // average characters wide, leaves after a spacing of 8.
        const Font& f = s.settingsEntryFont;
        const int width = 480 * 7 / 10, x = (480 - width) / 2;
        const int row_y = lv_obj_get_y(label) + lv_obj_get_height(label) + (20 - 80) / 2 + 40;
        const int row_h = f.face->line_height;
        const int percent = static_cast<int>(std::lround(std::clamp(progress, 0.0, 1.0) * 100));
        const std::string bar_text = std::to_string(percent) + "%";
        const int text_w = std::max(advance_width(f, bar_text), advance_width(f, "n") * 6);
        lv_obj_t* bar = box(root);
        const int bar_w = width - 8 - text_w;
        lv_obj_set_size(bar, bar_w, 16);
        lv_obj_set_pos(bar, x, row_y + (row_h - 16) / 2);
        lv_obj_set_style_radius(bar, 8, 0);
        lv_obj_set_style_clip_corner(bar, true, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(style::healthBarGoodColor), 0);
        lv_obj_set_style_bg_opa(bar, style::inactiveElement2Opacity, 0);
        lv_obj_t* filled = box(bar);
        lv_obj_set_size(filled, static_cast<int>(std::lround(bar_w * std::clamp(progress, 0.0, 1.0))), 16);
        lv_obj_set_style_bg_color(filled, lv_color_hex(style::healthBarGoodColor), 0);
        lv_obj_set_style_bg_opa(filled, LV_OPA_COVER, 0);
        lv_obj_t* t = coffee::text(root, f, bar_text);
        lv_obj_set_width(t, text_w);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(t, x + width - text_w, row_y);
        drawn = state + bar_text;
    }
    void refresh(long now) override {
        follow(now);
        if (state.empty()) return m.leave_screen(now);  // setLocalState's default: leaveScreen()
        if (state + (state == "UpdateError" ? reason : std::to_string(std::lround(progress * 100)) + "%") != drawn) draw();
    }
    // onTopButtonPressed: confirmUpdateError, in UpdateError alone; the update's state stays, so the screen is not
    // opened again until a new update starts (Menus::follow_update).
    void top(long now) override {
        if (state == "UpdateError") m.leave_screen(now);
    }
    void bottom(long) override {}
    bool menu_observer() const override { return false; }
    std::string text() const override {
        if (state == "UpdateError") return "Update was aborted\nwith error!\nReason:\n" + reason + "\n";
        return "Firmware update is in progress.\nDo not touch any buttons\nor turn the grinder off!\n\n" + step(state) + "\n[bar " +
               std::to_string(std::lround(progress * 100)) + "%]\n";
    }
    ButtonConfiguration buttons;
    std::string state, reason, drawn;
    bool simulation = false;
    long simulation_ms = -1;
    double upload = 0, progress = 0;
};

}  // namespace

void Menus::open_emergency_factory_reset(long now_ms) { factory_reset(*this, now_ms, true); }

bool update_running(const nlohmann::json& state) {
    const auto it = state.find("update");
    if (it == state.end() || !it->is_object() || !it->contains("state") || !(*it)["state"].is_object()) return false;
    const std::string shown = local_state((*it)["state"]).state;
    return !shown.empty() && shown != "UpdateError";
}

// The stock shows FirmwareUpdateScreen when the update manager's state leaves Idle. Here: when the update's state
// becomes one of an update under way, wherever the panel is, in front of everything; it leaves by itself when the state
// is no longer one it shows, and an error stays until the top button confirms it.
void Menus::follow_update(long now_ms) {
    const auto& upd = data_.state.contains("update") && data_.state["update"].is_object() ? data_.state["update"] : nlohmann::json::object();
    const nlohmann::json file = upd.contains("state") && upd["state"].is_object() ? upd["state"] : nlohmann::json::object();
    const std::string st = file.value("state", "");
    const bool changed_now = st != update_seen_;
    update_seen_ = st;
    if (!changed_now) return;
    const std::string shown = local_state(file).state;
    const bool in_front = !pages_.empty() && dynamic_cast<FirmwareUpdateScreen*>(pages_.back().get());
    if (!in_front && !shown.empty() && shown != "UpdateError") push(std::make_unique<FirmwareUpdateScreen>(*this), now_ms);
}

}  // namespace coffee
