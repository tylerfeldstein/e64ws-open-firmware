// The main menu's Setup Assistance and the wizards it opens, each ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/) [firmware]: WizardsMenu, the Wizard framework
// (Components/Wizard.qml, Components/Wizard/*), SetupWizard, ConnectivityWizard, DialInWizard with RoastDegreeScreen,
// BrewTimeScreen, CustomRecipeGrindScreen and DialInAgsaAdjustScreen. Every text is the QML's English source; a
// title's HTML (<b>, <br/>) is taken out, its bold lost.
//
// The variant they are drawn for is the E64 WS's: isHsgFamily 1, hasLoadCell 1, isDevVersion false, and its board's
// constants (NgxUiApp's hsgBoardConstants, .data.rel.ro 0x399c4: recipeCount 6, supportsCmXenia 1,
// gbsModeManualEnabled 1, hasWelcomeScreen 1, BoardConstants::qt_static_metacall @0x15ed5c for the offsets).
//
// What ours leaves out, as the conditions do or because ours has no cloud and no GbS:
//   - ConnectivityWizard's cloud question ("Do you want to connect the grinder to cloud ...") would show by its own
//     condition (!cloudKeepConfigChoice); ours has no cloud, so it is not asked and cloudConnectChoice stays false.
//     That leaves out by the stock's own conditions: the cloud's terms, "How do you want to connect?" (Via App /
//     Manually) and the vendor's app's Quick Connect (its "Preparing WiFi…" and its QR code). The question "Cloud is
//     already configured. Keep this setup?" is kept: it shows only with Cloud.ConnectionEnabled and
//     Cloud.TermsAcknowledged, which ours never sets.
//   - GbS (the brewer's Grind-by-Sync) is not ported: DialInWizard's useStandardGbs is false in the stock too, so its
//     "Please brew now! Awaiting the brewing result." is never reached; updateDdFromGbs, which would derive the next
//     distance from the brew time, changes nothing here; "Enable one" offers "Brew Time" only (coffeeMachines.anyActive
//     is never true) and enables nothing.
//   - The stock's Conditionals whose condition is the constant false (DialInWizard's iterativeIntroduction and
//     congrats) are left out.
//
// The requests these screens make of the control program (../control/control.hpp), one JSON object a line, as
// everything else:
//   {"do":"distance","um":D}   DialInWizard's forceMoveToDd and agsaAdjustmentStart: the discs to D µm; the
//     control program refuses a distance outside the window, and the wizard then ends with the refusal shown.
//   {"do":"special_recipe","mode":"ByWeight"|"ByTime","weight_mg":W,"coarseness_um":D}
//     DialInWizardHelper::initRecipeAndGbs and StateInterface's specialGrindRecipe: until cleared, a portafilter put
//     in (by weight) or {"do":"button","name":"jog","event":"long"} (by time: CustomRecipeGrindScreen's "Grind", the
//     stock's handleJogDialLongPressed) grinds this recipe, at the discs where they are, whatever "screen"'s
//     grind_start says (its grindStartEnabled is true). By time, the time is the one the stock's timeFromGta gives
//     for W [open]. Answered {"ok":true} or {"ok":false,"error":why}. The grind's end is seen in the state:
//     routine.running true, then false, last_grind.ok.
//   {"do":"special_recipe","clear":true}   the wizard's Component.onDestruction (specialGbsReset): none set.
//   {"do":"recipe","recipe":N,"field":F,"value":V}   dialInStoreToSlot: mode, amount (by weight), type, icon,
//     coarseness, brew_time (ms, the recipe's recipe_brew_time, 15000 to 50000 as RecipeMetrics'
//     brewTimeRange), brew_weight, active.
//   {"do":"select","recipe":N}   the saved recipe selected on the main screen.
//   {"get":"network"}, {"get":"network_diagnosis"}, {"do":"wifi_enabled","on":B}   (connectivity.cpp's) the Wi-Fi's
//     state, internet_available and clock.ntp ("Success": ClockManager's ntpAvailable [open]), the Wi-Fi on or off.
//   {"get":"time_zones"}   TimeZoneCollection's ids (QTimeZone::availableTimeZoneIds, the board's zoneinfo):
//     {"ok":true,"ids":["Africa/Abidjan",...]}. A category is an id's part before its first "/", a region the rest,
//     in the order given; an id with no "/" is in no category [open: TimeZoneCollection::init's filter not read].
//   {"do":"clock","datetime":"YYYY-MM-DDTHH:MM"}   ClockManager::setDateTime with isDateTimeFromUser, its
//     service event DateTimeChange, and the alert DateTimeInvalid raised or revoked as isDateTimeValid says.
// The settings, through {"do":"setting"} (ConfigManager in libNgxUi.so, Ghidra addresses) [firmware]:
//   System.SetupWizard.State   enum by name, NotRun, Disabled or Completed; unset reads NotRun (@0x2e6b08, set
//                              @0x2e6c98)
//   System.WelcomeName         string, "" when unset
//   timezoneId                 string, a QTimeZone id; setting it sets the clock's zone too (ClockManager::setTimeZone)
//                              [its default and whether ConfigManager::setTimezoneId also sets timezoneIdWasEntered:
//                              open]
//   read only: timezoneIdWasEntered (bool, false when unset, @0x2e4d08), System.UseAmPm (bool, offset 0x4c),
//   Cloud.ConnectionEnabled and Cloud.TermsAcknowledged (bool), Grinding.LoadCell.Disabled (bool).
#include "wizards.hpp"

#include <chrono>
#include <cstdio>

#include "editors.hpp"
#include "screens.hpp"

namespace coffee {

namespace {

// The E64 WS's variant and board (above).
constexpr bool is_hsg_family = true;
constexpr bool has_load_cell = true;
constexpr bool has_welcome_screen = true;
constexpr bool supports_cm_xenia = true;
constexpr bool gbs_mode_manual_enabled = true;

bool setting_true(const Menus& m, const char* key, bool unset) {
    const std::string v = setting(m.data().settings, key);
    return v.empty() ? unset : v == "true";
}

// The QML's rich text as plain text: <br/> a line break, any other tag left out.
std::string plain(const std::string& html) {
    std::string out;
    for (std::size_t i = 0; i < html.size(); ++i) {
        if (html[i] != '<') {
            out += html[i];
            continue;
        }
        const std::size_t end = html.find('>', i);
        if (end == std::string::npos) {
            out += html.substr(i);
            break;
        }
        if (html.compare(i, end - i + 1, "<br/>") == 0) out += '\n';
        i = end;
    }
    return out;
}

std::string replace_arg(std::string s, const std::string& value) {
    if (const auto at = s.find("%1"); at != std::string::npos) s.replace(at, 2, value);
    return s;
}

// The WizardsMenu's and the SetupWizard's connectivity condition: Access.ChangeEnableWifi (or, for the other roles,
// which ours has not, the HSG family with Connectivity.ChangesPermitted).
bool connectivity_allowed(const Menus& m) { return m.may(access::ChangeEnableWifi); }

// ---- The Wizard framework: Components/Wizard.qml and Components/Wizard/*.qml. ----

struct Wizard;

// ControlFlow.qml and what derives from it: Sequence, Conditional (its condition), Loop (its repeatCondition),
// ShowScreen (its screen, skipOnBack), SubWizard (its wizard, made once with the flow and kept, as its
// Component.onCompleted does) and ScriptAction (runOnce, skipOnBack, triggered).
struct Flow {
    enum Kind { Sequence, Conditional, Loop, ShowScreen, SubWizard, ScriptAction };
    Kind kind = Sequence;
    std::vector<Flow> sequence;
    std::function<bool()> condition;   // Conditional's condition; Loop's repeatCondition
    std::function<void(long)> screen;  // ShowScreen: pushes the screen
    bool skip_on_back = false;
    bool run_once = false;
    std::shared_ptr<bool> first_run = std::make_shared<bool>(true);  // ScriptAction's impl.isFirstRun
    std::function<void(bool back, long)> triggered;
    std::shared_ptr<Wizard> wizard;
};

Flow sequence(std::vector<Flow> s) {
    Flow f;
    f.kind = Flow::Sequence;
    f.sequence = std::move(s);
    return f;
}
Flow when(std::function<bool()> c, std::vector<Flow> s) {
    Flow f;
    f.kind = Flow::Conditional;
    f.condition = std::move(c);
    f.sequence = std::move(s);
    return f;
}
Flow loop(std::function<bool()> repeat, std::vector<Flow> s) {
    Flow f;
    f.kind = Flow::Loop;
    f.condition = std::move(repeat);
    f.sequence = std::move(s);
    return f;
}
Flow show(std::function<void(long)> screen, bool skip_on_back = false) {
    Flow f;
    f.kind = Flow::ShowScreen;
    f.screen = std::move(screen);
    f.skip_on_back = skip_on_back;
    return f;
}
Flow sub(std::shared_ptr<Wizard> w) {
    Flow f;
    f.kind = Flow::SubWizard;
    f.wizard = std::move(w);
    return f;
}
Flow script(std::function<void(bool back, long)> t, bool skip_on_back = false, bool run_once = false) {
    Flow f;
    f.kind = Flow::ScriptAction;
    f.triggered = std::move(t);
    f.skip_on_back = skip_on_back;
    f.run_once = run_once;
    return f;
}

struct WizardHost;

// Wizard.qml: a stack of frames over the control flow; goToNextScreen, goToPreviousScreen, finishWizard, startWizard,
// applyControlFlow, as there. A sub-wizard's finish is its parent's next, its leaving its parent's previous.
struct Wizard : std::enable_shared_from_this<Wizard> {
    struct Frame {
        int index;
        const std::vector<Flow>* sequence;
        const Flow* loop;
    };
    WizardHost* host = nullptr;
    Wizard* parent = nullptr;
    std::vector<Flow> sequence;
    std::function<void(long)> confirmed;  // the wizard's onScreenConfirmed
    std::vector<Frame> stack;
    Wizard* active = nullptr;  // impl.activeSubWizard

    Wizard* deepest() {
        Wizard* w = this;
        while (w->active) w = w->active;
        return w;
    }
    void push_frame(const std::vector<Flow>& s, bool back, const Flow* loop_item) {
        stack.push_back({back ? static_cast<int>(s.size()) : -1, &s, loop_item});
    }
    void start(bool back, long now);
    void next(long now);
    void previous(long now);
    void finish(long now);
    void leave(long now);
    bool apply(const Flow& f, bool back, long now);
};

// The screen a wizard stands for in the menus' stack: the stock's Wizard is a ScreenLike whose Loader shows the
// current screen; here the current screen is pushed in front of this one, which shows nothing of its own.
//
// Who goes on: a screen's screenConfirmed is a callback here, which calls confirmed(); its leaveScreen (the top
// button) is seen when this screen is in front again with no confirmation: at once when the top button was pressed
// on a screen of ours (Step), else at the next refresh, since the editors leave first and then call back.
struct WizardHost : Menus::Page {
    explicit WizardHost(Menus& m) : Page(m) {}
    ~WizardHost() override {
        *alive = false;
        for (auto& f : on_destruction) f();
    }
    void build() override {
        make_root();
        depth = m.depth();
    }
    void top(long now) override { back(now); }
    void refresh(long now) override;
    std::string text() const override { return ""; }

    // Every screen of the wizard in front of this one goes, with no notice taken.
    void clear(long now) {
        quiet = true;
        while (m.depth() > depth) m.leave_screen(now);
        quiet = false;
        child = backing = pending = false;
    }
    void page(std::unique_ptr<Menus::Page> p, long now);
    // A screen of another area's that pushes its own screens (WifiConnectionWizard).
    void external(const std::function<void(long)>& open, long now) {
        clear(now);
        child = true;
        open(now);
    }
    // The current screen's screenConfirmed: the deepest wizard goes on.
    void confirmed(long now) {
        if (!*alive) return;
        clear(now);
        root->deepest()->next(now);
    }
    // Its leaveScreen: the deepest wizard goes back.
    void back(long now) {
        clear(now);
        root->deepest()->previous(now);
    }
    // A request refused where the wizard cannot go on: the refusal shown, then the wizard left.
    void abort(const std::string& why, long now) {
        clear(now);
        aborted = true;
        m.fail(why, now);
    }
    // A change refused on a screen (its ErrorPopup already shown): that screen again, once the popup is gone.
    void refused() {
        pending = false;
        if (m.depth() <= depth + 1) reshow = true;
    }
    // The wizard leaves, and this screen with it.
    void leave(long now) {
        quiet = true;
        Menus& menus = m;
        const int d = depth;
        while (menus.depth() >= d) menus.leave_screen(now);
    }
    // A callback of a screen's, run with this screen's refresh held off, and not at all once the wizard is gone.
    template <class F>
    auto guard(F f) {
        return [this, a = alive, f](auto&&... args) {
            if (!*a) return;
            busy = true;
            f(std::forward<decltype(args)>(args)...);
            if (*a) busy = false;
        };
    }

    std::shared_ptr<Wizard> root;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    std::function<void(long)> done;  // once the root wizard finished and left
    std::vector<std::function<void()>> on_destruction;
    std::function<void(long)> current;  // the ShowScreen shown last
    int depth = 0;
    bool child = false, backing = false, pending = false, quiet = false, busy = false, aborted = false, reshow = false;
};

// A screen of the wizard's, in front of the WizardHost: the screen itself, with its top button noted.
struct Step : Menus::Page {
    Step(Menus& m, std::unique_ptr<Menus::Page> inner, WizardHost* h) : Page(m), inner(std::move(inner)), h(h), h_alive(h->alive) {}
    ~Step() override {
        *me = false;
        root = nullptr;  // the inner screen's, which it deletes
    }
    void build() override {
        inner->build();
        root = inner->root;
    }
    void rotated(int o, long now) override { inner->rotated(o, now); }
    void released(bool same, long now) override { inner->released(same, now); }
    void long_pressed(long now) override { inner->long_pressed(now); }
    void clicked(Click k, long now) override { inner->clicked(k, now); }
    void top(long now) override {
        const auto self = me;
        const auto host = h_alive;
        WizardHost* w = h;
        w->backing = true;
        inner->top(now);
        if (*self && *host) w->backing = false;  // it did not leave
    }
    void bottom(long now) override { inner->bottom(now); }
    void refresh(long now) override { inner->refresh(now); }
    bool menu_observer() const override { return inner->menu_observer(); }
    std::string text() const override { return inner->text(); }
    std::unique_ptr<Menus::Page> inner;
    WizardHost* h;
    std::shared_ptr<bool> h_alive;
    std::shared_ptr<bool> me = std::make_shared<bool>(true);
};

void WizardHost::page(std::unique_ptr<Menus::Page> p, long now) {
    clear(now);
    child = true;
    m.push(std::make_unique<Step>(m, std::move(p), this), now);
}

void WizardHost::refresh(long now) {
    if (quiet || busy) return;
    if (aborted) return leave(now);
    if (reshow) {
        reshow = false;
        if (current) {
            const auto c = current;
            c(now);
        }
        return;
    }
    if (child) {
        child = false;
        if (backing) {
            backing = false;
            return back(now);
        }
        pending = true;  // a callback may follow; else the next refresh goes back
        return;
    }
    if (pending) {
        pending = false;
        back(now);
    }
}

void Wizard::start(bool back, long now) {
    stack.clear();
    active = nullptr;
    push_frame(sequence, back, nullptr);
    if (back) previous(now);
    else next(now);
}

void Wizard::next(long now) {
    const auto keep = shared_from_this();
    const auto alive = host->alive;
    while (!stack.empty()) {
        Frame& f = stack.back();
        ++f.index;
        if (f.index >= static_cast<int>(f.sequence->size())) {
            if (f.loop && f.loop->condition && f.loop->condition()) f.index = -1;
            else stack.pop_back();
            continue;
        }
        const Flow& item = (*f.sequence)[static_cast<std::size_t>(f.index)];
        if (apply(item, false, now)) return;
        if (!*alive || host->aborted) return;
    }
    finish(now);
}

void Wizard::previous(long now) {
    const auto keep = shared_from_this();
    const auto alive = host->alive;
    while (!stack.empty()) {
        Frame& f = stack.back();
        if (f.index <= 0) {
            stack.pop_back();
            continue;
        }
        --f.index;
        const Flow& item = (*f.sequence)[static_cast<std::size_t>(f.index)];
        if (apply(item, true, now)) return;
        if (!*alive || host->aborted) return;
    }
    leave(now);
}

void Wizard::finish(long now) {
    const auto keep = shared_from_this();
    const auto alive = host->alive;
    WizardHost* h = host;
    h->clear(now);
    if (confirmed) confirmed(now);
    if (!*alive) return;
    if (parent) {
        Wizard* p = parent;
        p->active = nullptr;
        return p->next(now);
    }
    const auto d = h->done;
    h->leave(now);
    if (d) d(now);
}

void Wizard::leave(long now) {
    if (parent) {
        Wizard* p = parent;
        p->active = nullptr;
        return p->previous(now);
    }
    host->leave(now);
}

bool Wizard::apply(const Flow& f, bool back, long now) {
    switch (f.kind) {
        case Flow::ShowScreen:
            if (back && f.skip_on_back) return false;
            host->current = f.screen;
            f.screen(now);
            return true;
        case Flow::Conditional:
            if (f.condition()) push_frame(f.sequence, back, nullptr);
            return false;
        case Flow::Loop:
            push_frame(f.sequence, back, &f);
            return false;
        case Flow::Sequence:
            push_frame(f.sequence, back, nullptr);
            return false;
        case Flow::SubWizard:
            host->clear(now);
            active = f.wizard.get();
            f.wizard->parent = this;
            f.wizard->start(back, now);
            return true;
        case Flow::ScriptAction:
            if ((*f.first_run || !f.run_once) && (!f.skip_on_back || !back)) {
                *f.first_run = false;
                f.triggered(back, now);
            }
            return false;
    }
    return false;
}

std::shared_ptr<Wizard> make_wizard(WizardHost& h) {
    auto w = std::make_shared<Wizard>();
    w->host = &h;
    return w;
}

WizardHost& open_host(Menus& m, long now) {
    auto p = std::make_unique<WizardHost>(m);
    WizardHost& h = *p;
    m.push(std::move(p), now);
    return h;
}

// ---- The screens the wizards show. ----

// A ChoicePopUp of a wizard's: its texts are its QML file's; centerTitle puts the question in the middle of the
// screen's height.
struct WizardChoice : ChoicePopUp {
    WizardChoice(Menus& m, const char* qml, std::string title, std::vector<std::string> options, std::function<void(int, long)> selected,
                 bool centre = false, int selected_index = -1, int initial_index = -1)
        : ChoicePopUp(m, std::move(title), std::move(options), selected_index, std::move(selected), false, initial_index), qml(qml),
          centre(centre) {}
    void build() override {
        ChoicePopUp::build();
        if (!centre) return;
        // The title is the screen's first label of its own (ChoicePopUp::build).
        for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
            lv_obj_t* c = lv_obj_get_child(root, static_cast<int32_t>(i));
            if (!lv_obj_check_type(c, &lv_label_class)) continue;
            lv_obj_update_layout(c);
            lv_obj_set_y(c, (320 - lv_obj_get_height(c)) / 2);
            break;
        }
    }
    const char* qml;
    bool centre;
};

const std::vector<std::string> yes_no = {"Yes", "No"};

// RoastDegreeScreen.qml: the question at x 80, (336 − the list's width) wide, wrapping, at half opacity, centred on
// the height; the list anchored 54 from the right, one 80 high row a degree: its bean icon (Icons.roastDegree, the
// HSG's offset 5: Bean-light, Bean-middle, Bean-dark) in a 64 × 64 box, 6 apart from its label, as wide as the widest
// label. The knob's release selects; the top button leaves; the bottom button leaves the menus.
struct RoastOption : ListItem {
    RoastOption(lv_obj_t* parent, const Style& s, const char* icon, std::string label, int label_width) : label(std::move(label)) {
        obj = box(parent);
        h = 80;
        lv_obj_set_size(obj, 64 + 6 + label_width, 80);
        lv_obj_t* frame = box(obj);
        lv_obj_set_size(frame, 64, 64);
        lv_obj_set_pos(frame, 0, 8);
        lv_obj_t* img = image(frame, s, icon, 0, 0);
        lv_obj_align(img, LV_ALIGN_CENTER, 0, 0);
        text_label = coffee::text(obj, s.settingsEntryFont, this->label);
        lv_obj_set_width(text_label, label_width);
        lv_obj_align(text_label, LV_ALIGN_LEFT_MID, 70, 0);
        set_selected(false);
    }
    void set_selected(bool sel) override {
        selected = sel;
        lv_obj_set_style_opa(text_label, sel ? style::full : style::inactiveOpacity, 0);
    }
    std::string text() const override { return label; }
    std::string label;
    lv_obj_t* text_label = nullptr;
};

struct RoastDegreeScreen : ListPage {
    RoastDegreeScreen(Menus& m, std::string title, int initial, std::function<void(int, long)> selected)
        : ListPage(m), title(std::move(title)), initial(initial), on_selected(std::move(selected)) {}
    void build() override {
        static const char* const icons_hsg[3] = {"Recipes/roast-degrees/Bean-light", "Recipes/roast-degrees/Bean-middle",
                                                  "Recipes/roast-degrees/Bean-dark"};
        static const char* const labels[3] = {"Light", "Medium", "Dark"};
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        const Font& f = s.settingsEntryFont;
        int widest = 0;
        for (const char* l : labels) widest = std::max(widest, advance_width(f, l));
        const int width = 64 + 6 + widest;
        lv_obj_t* t = coffee::text(root, f, title);
        lv_obj_set_width(t, std::max(1, 336 - width));
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
        lv_obj_update_layout(t);
        lv_obj_set_pos(t, 80, (320 - lv_obj_get_height(t)) / 2);
        list.build(root, 480 - 54 - width, width);
        for (int i = 0; i < 3; ++i) list.add(std::make_unique<RoastOption>(list.column(), s, icons_hsg[i], labels[i], widest));
        positioned();
        if (initial >= 0) {
            list.select_absolute(initial, false);
            scroll.set(list.current_index(), list.count(), old_index, false);
        }
    }
    void released(bool, long now) override {
        const auto f = on_selected;
        const int i = list.current_index();
        m.leave_screen(now);
        f(i, now);
    }
    std::string text() const override { return title + "\n" + list.text(); }
    std::string title;
    int initial;
    std::function<void(int, long)> on_selected;
};

// BrewTimeScreen.qml: the brew time in whole seconds (ManualBrewTime) within RecipeMetrics.brewTimeRange, 15 to 50 s,
// on one Spinner (40 high a value, the current one in the middle) right of its time-range bar and left of the unit
// 80 from the right; the bar a 4 px line in hint1Color with the Beverage-Time-Range mark at the suggested time, moving
// with the spinner, and a white 15 × 2 mark at the middle; the title at x 80, 226 wide, centred on the height. The
// knob's release confirms (here: leaves, then EDITED).
struct BrewTimeScreen : Menus::Page {
    BrewTimeScreen(Menus& m, std::string title, long brew_ms, std::function<void(long, long)> edited)
        : Page(m), title(std::move(title)), brew_ms(brew_ms), v(brew_ms, 15000, 50000, 1000, 0), edited(std::move(edited)) {}
    void build() override {
        make_root();
        buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        scroll.build(root);
        const Font& f = s.settingsEntryFont;
        lv_obj_t* t = coffee::text(root, f, title);
        lv_obj_set_width(t, 226);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
        lv_obj_update_layout(t);
        lv_obj_set_pos(t, 80, (320 - lv_obj_get_height(t)) / 2);
        lv_obj_t* u = coffee::text(root, f, "s");
        lv_obj_update_layout(u);
        unit_x = 480 - 80 - lv_obj_get_width(u);
        lv_obj_set_pos(u, unit_x, (320 - lv_obj_get_height(u)) / 2);
        draw();
    }
    void draw() {
        if (dyn) lv_obj_delete(dyn);
        dyn = box(root);
        lv_obj_set_size(dyn, 480, 320);
        lv_obj_move_to_index(dyn, 0);
        const Font& nf = s.settingsNumberFont;
        const int spinner_w = advance_width(nf, std::string(static_cast<std::size_t>(v.digit_count()), '8'));
        const int spinner_x = unit_x - 2 - spinner_w;
        const long current = v.shown(), lo = v.lo(), hi = v.hi();
        for (long k = lo; k <= hi; ++k) {
            const int y = 140 + static_cast<int>(k - current) * 40;
            if (y < -40 || y > 320) continue;
            lv_obj_t* l = coffee::text(dyn, nf, std::to_string(k));
            lv_obj_set_width(l, spinner_w);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
            lv_obj_set_pos(l, spinner_x, y + (40 - nf.face->line_height) / 2);
            lv_obj_set_style_opa(l, k == current ? style::full : style::inactiveOpacity, 0);
        }
        // timeRangeBar: 15 wide, 15 left of the spinner.
        const int bar_x = spinner_x - 15 - 15;
        const int offset = 140 - static_cast<int>(current - lo) * 40;
        const int sweet = static_cast<int>((static_cast<double>(brew_ms) / 1000 - static_cast<double>(lo) + 0.5) * 40);
        const int full = static_cast<int>(hi - lo + 1) * 40;
        lv_obj_t* mark = image(dyn, s, icons::beverageTimeRange, bar_x, 0);
        lv_obj_update_layout(mark);
        const int mh = lv_obj_get_height(mark);
        lv_obj_set_pos(mark, bar_x + 6 + 2 - lv_obj_get_width(mark) / 2, offset + sweet - mh / 2);
        auto line = [&](int y, int height) {
            if (height <= 0) return;
            lv_obj_t* r = box(dyn);
            lv_obj_set_pos(r, bar_x + 6, y);
            lv_obj_set_size(r, 4, height);
            lv_obj_set_style_bg_color(r, lv_color_hex(style::hint1Color), 0);
            lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        };
        line(offset, std::max(0, sweet - mh / 2));
        const int below = std::min(sweet + mh / 2, full);
        line(offset + below, full - below);
        lv_obj_move_foreground(mark);
        lv_obj_t* middle = box(dyn);
        lv_obj_set_pos(middle, bar_x, 159);
        lv_obj_set_size(middle, 15, 2);
        lv_obj_set_style_bg_color(middle, lv_color_hex(style::activeColor), 0);
        lv_obj_set_style_bg_opa(middle, LV_OPA_COVER, 0);
        scroll.set(v.digit_index(), v.digit_count_in_decade(), -1, false);
    }
    void rotated(int offset, long) override {
        if (v.apply(style::defaultSpinnerDirection * offset) != 0) draw();
    }
    void released(bool, long now) override {
        const auto e = edited;
        const long value = v.raw;
        m.leave_screen(now);
        e(value, now);
    }
    std::string text() const override { return title + ": " + v.text() + "s"; }
    ButtonConfiguration buttons;
    ScrollIndicator scroll;
    std::string title;
    long brew_ms;
    ValueEditor v;
    std::function<void(long, long)> edited;
    int unit_x = 0;
    lv_obj_t* dyn = nullptr;
};

// CustomRecipeGrindScreen.qml: a ChoicePopUp; by weight "Place the portafilter to grind" with no option, by time
// "Insert portafilter or press Grind to start grinding" with "Grind", which starts the grind as the knob's long press
// does. Its grind's end (grindingFinished) confirms it, with whether it succeeded. (The stock shows its grind screen
// in front while it grinds; here the question stays.)
struct GrindScreen : ChoicePopUp {
    GrindScreen(Menus& m, bool by_weight, std::function<void(bool ok, long)> finished)
        : ChoicePopUp(m, by_weight ? "Place the portafilter to grind" : "Insert portafilter or press Grind to start grinding",
                      by_weight ? std::vector<std::string>{} : std::vector<std::string>{"Grind"}, -1, nullptr),
          finished(std::move(finished)) {}
    void released(bool, long now) override {
        if (options.empty()) return;
        const auto a = m.ask({{"do", "button"}, {"name", "jog"}, {"event", "long"}});
        if (!a.value("ok", false)) m.fail(a.value("error", "refused"), now);
    }
    void refresh(long now) override {
        const auto& st = m.data().state;
        const bool running = st.contains("routine") && st["routine"].is_object() && st["routine"].value("running", false);
        if (running) {
            started = true;
            return;
        }
        if (!started || reported) return;
        reported = true;
        const bool ok = st.contains("last_grind") && st["last_grind"].is_object() && st["last_grind"].value("ok", false);
        const auto f = finished;
        f(ok, now);
    }
    std::function<void(bool, long)> finished;
    bool started = false, reported = false;
};

// DialInAgsaAdjustScreen.qml: the recipe's value (MainValue), the discs' distance and its target (DiscDistanceBar
// and DiscDistanceInformation, here as text: disc-distance.cpp's screen is its own) while the discs go to TARGET µm;
// the target reached confirms it, at once when it is reached already (agsaNotNeeded). Its top button purges only
// after a blockage or a timeout (allowPurge), which ours reports as the move's failure instead: the wizard ends with
// it. The bottom button leaves the menus.
struct AgsaAdjustScreen : Menus::Page {
    AgsaAdjustScreen(Menus& m, long target_um, long weight_mg, std::function<void(long)> reached, std::function<void(const std::string&, long)> failed)
        : Page(m), target_um(target_um), weight_mg(weight_mg), reached(std::move(reached)), failed(std::move(failed)) {}
    void build() override {
        make_root();
        ButtonConfiguration b;
        b.build(root, s, nullptr, icons::buttonHome);
        value = coffee::text(root, s.recipeSettingBigValueFont, format(weight_mg, Metric{1000, 1, ""}));
        lv_obj_align(value, LV_ALIGN_TOP_MID, -20, 50);
        lv_obj_t* unit = coffee::text(root, s.recipeSettingBigUnitFont, "g");
        lv_obj_set_style_opa(unit, style::mainValueUnitOpacity, 0);
        lv_obj_align_to(unit, value, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, 0);
        info = coffee::text(root, s.settingsEntryFont, "");
        lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 220);
        draw();
    }
    std::string shown() const {
        return format(fake_targeted_dd(m.data().state), ddMetric) + " / " + format(target_um, ddMetric);
    }
    void draw() { lv_label_set_text(info, shown().c_str()); }
    void top(long) override {}
    void refresh(long now) override {
        if (done) return;
        const auto& st = m.data().state;
        draw();
        if (st.value("moving", false)) return;
        const std::string result = st.contains("move") && st["move"].is_string() ? st["move"].get<std::string>() : "";
        const bool on_target = st.contains("target_um") && st["target_um"].is_number() &&
                               std::abs(st["target_um"].get<double>() - static_cast<double>(target_um)) < 0.5;
        if (!on_target) return;
        if (result == "there") {
            done = true;
            const auto r = reached;
            return r(now);
        }
        if (!result.empty()) {
            done = true;
            const auto f = failed;
            f(result, now);
        }
    }
    std::string text() const override { return "Disc distance " + shown(); }
    long target_um, weight_mg;
    std::function<void(long)> reached;
    std::function<void(const std::string&, long)> failed;
    lv_obj_t* value = nullptr;
    lv_obj_t* info = nullptr;
    bool done = false;
};

// ---- The wizards. ----

// A change asked of the control program from a screen's callback: false, its ErrorPopup shown and the screen shown
// again after it, when refused.
bool change(WizardHost& h, const nlohmann::json& request, long now) {
    const auto a = h.m.ask(request);
    if (a.value("ok", false)) return true;
    h.m.fail(a.value("error", "refused"), now);
    h.refused();
    return false;
}

nlohmann::json network(Menus& m) {
    const auto a = m.ask({{"get", "network"}});
    return a.value("ok", false) ? a : nlohmann::json::object();
}
nlohmann::json diagnosis(Menus& m) {
    const auto a = m.ask({{"get", "network_diagnosis"}});
    return a.value("ok", false) ? a : nlohmann::json::object();
}
std::string ntp_state(const nlohmann::json& d) {
    return d.contains("clock") && d["clock"].is_object() ? d["clock"].value("ntp", "") : "";
}

// ConnectivityWizard.qml.
std::shared_ptr<Wizard> connectivity_wizard(WizardHost& h, bool show_finished) {
    Menus& m = h.m;
    auto w = make_wizard(h);
    enum Mode { NoWifi, ExistingWifi, ViaApp, Manually };
    struct Impl {
        bool cloud_keep_config_choice = false;
        bool preconfigured_wifi = false;
        bool run_setup = true;
        const bool cloud_connect_choice = false;  // ours has no cloud: never asked (above)
        bool wifi_keep_config_choice = false;
        bool connect_to_wifi = false;
        bool wifi_config_changed = false;
        std::vector<std::string> zones;           // the time zones' ids
        std::vector<std::string> categories;      // their categories, in order
        std::string selected_category;
        int year = 2024, month = 1, day = 1;      // impl.selectedDate
        Mode mode() const {
            if (!wifi_config_changed && wifi_keep_config_choice) return ExistingWifi;
            return connect_to_wifi ? Manually : NoWifi;  // cloudConnectChoice false
        }
        bool date_and_time_used() const { return is_hsg_family ? mode() != NoWifi : true; }
    };
    auto impl = std::make_shared<Impl>();
    {  // Component.onCompleted
        const auto n = network(m);
        impl->preconfigured_wifi = n.value("enabled", false) && n.value("mode", "") == "Station";
    }
    w->confirmed = [&m, impl](long now) {
        if (impl->run_setup) m.set_setting("System.SetupWizard.State", "Completed", now);
    };
    WizardHost* hp = &h;
    auto ok = [hp](long now) { hp->confirmed(now); };
    auto choice = [hp, &m](std::string title, std::vector<std::string> options, std::function<void(int, long)> selected, bool centre = false,
                           int selected_index = -1) {
        return [hp, &m, title, options, selected, centre, selected_index](long now) {
            hp->page(std::make_unique<WizardChoice>(m, "ConnectivityWizard", title, options, hp->guard(selected), centre, selected_index), now);
        };
    };
    auto wifi_on = [hp, &m](bool on) {
        return [hp, &m, on](bool, long now) {
            const auto a = m.ask({{"do", "wifi_enabled"}, {"on", on}});
            if (!a.value("ok", false)) hp->abort(a.value("error", "refused"), now);
        };
    };

    // The time zones, as TimeZoneCollection gives them.
    auto load_zones = [&m, impl] {
        impl->zones.clear();
        impl->categories.clear();
        const auto a = m.ask({{"get", "time_zones"}});
        if (!a.value("ok", false) || !a.contains("ids") || !a["ids"].is_array()) return;
        for (const auto& id : a["ids"]) {
            if (!id.is_string()) continue;
            const std::string s = id.get<std::string>();
            const auto slash = s.find('/');
            if (slash == std::string::npos) continue;
            impl->zones.push_back(s);
            const std::string c = s.substr(0, slash);
            if (std::find(impl->categories.begin(), impl->categories.end(), c) == impl->categories.end()) impl->categories.push_back(c);
        }
    };
    auto category_of = [](const std::string& id) { return id.substr(0, id.find('/')); };

    auto reuse_wifi = [choice, impl, ok, &m](long now) {
        std::string title;
        switch (network(m).value("state", 0)) {
            default: title = ""; break;  // Should never be the case
            case 1: title = "WiFi is already configured. Keep this setup?\n\nConnection failed!"; break;
            case 2: title = "WiFi is already configured. Keep this setup?\n\nWiFi connecting\xE2\x80\xA6"; break;
            case 3:
            case 4:
            case 5:
            case 6: title = "WiFi is already configured. Keep this setup?\n\nWiFi connected!"; break;
        }
        choice(title, yes_no, [impl, ok](int i, long at) {
            impl->wifi_keep_config_choice = i == 0;
            ok(at);
        }, true)(now);
    };
    auto cloud_keep_config = choice("Cloud is already configured.\nKeep this setup?", yes_no, [impl, ok](int i, long at) {
        impl->cloud_keep_config_choice = i == 0;
        ok(at);
    });
    auto connect_to_wifi = choice("Do you want to connect the grinder to wifi to benefit from synchronized clock?", yes_no,
                                  [impl, ok](int i, long at) {
                                      impl->connect_to_wifi = i == 0;
                                      ok(at);
                                  });
    auto wifi_connection_wizard = [hp, &m, impl](long now) {
        hp->external([hp, &m, impl](long at) {
            m.open_wifi_connection_wizard(at, hp->guard([hp, impl](bool changed, long t) {
                if (changed) impl->wifi_config_changed = true;  // onWifiConfigChanged
                hp->confirmed(t);
            }));
        }, now);
    };
    auto wait_for_connection = [hp, &m, ok](long now) {
        // readyConditions: wifiConnected, internetConnected and the NTP's watchdog not running, asked once a second.
        struct Poll {
            std::chrono::steady_clock::time_point at{};
            bool asked = false, ready = false;
        };
        auto poll = std::make_shared<Poll>();
        auto ready = [&m, poll] {
            const auto t = std::chrono::steady_clock::now();
            if (poll->asked && t - poll->at < std::chrono::seconds(1)) return poll->ready;
            poll->asked = true;
            poll->at = t;
            const auto d = diagnosis(m);
            poll->ready = network(m).value("connected", false) && d.value("internet_available", false) && ntp_state(d) != "Ongoing";
            return poll->ready;
        };
        hp->page(waiting_screen(m, "Connecting\xE2\x80\xA6", ready, hp->guard(ok)), now);
    };
    auto time_zone_category = [hp, &m, impl, load_zones, category_of, ok](long now) {
        load_zones();
        const std::string active = setting(m.data().settings, "timezoneId");
        const auto it = std::find(impl->categories.begin(), impl->categories.end(), category_of(active));
        const int selected = it == impl->categories.end() || active.find('/') == std::string::npos
                                 ? -1 : static_cast<int>(it - impl->categories.begin());
        hp->page(std::make_unique<WizardChoice>(m, "ConnectivityWizard", "Timezone", impl->categories, hp->guard([impl, ok](int i, long at) {
                     if (i < 0 || i >= static_cast<int>(impl->categories.size())) return;
                     impl->selected_category = impl->categories[static_cast<std::size_t>(i)];
                     ok(at);
                 }), false, selected), now);
    };
    auto time_zone_region = [hp, &m, impl, category_of](long now) {
        std::vector<std::string> ids, regions;
        for (const auto& z : impl->zones)
            if (category_of(z) == impl->selected_category) ids.push_back(z), regions.push_back(z.substr(z.find('/') + 1));
        const std::string active = setting(m.data().settings, "timezoneId");
        const auto it = std::find(ids.begin(), ids.end(), active);
        const int selected = it == ids.end() ? -1 : static_cast<int>(it - ids.begin());
        hp->page(std::make_unique<WizardChoice>(m, "ConnectivityWizard", "Timezone", regions, hp->guard([hp, &m, ids](int i, long at) {
                     // service.config.timezoneId, and with it the clock's zone (setTimeZone).
                     if (i < 0 || i >= static_cast<int>(ids.size())) return;
                     if (!m.set_setting("timezoneId", ids[static_cast<std::size_t>(i)], at)) return hp->refused();
                     hp->confirmed(at);
                 }), false, selected), now);
    };
    // The clock's date and time now: the diagnosis's (UTC [open]).
    auto clock_now = [&m](int& y, int& mo, int& d, int& hh, int& mi) {
        y = 2024, mo = 1, d = 1, hh = 0, mi = 0;
        const auto c = diagnosis(m);
        if (!c.contains("clock") || !c["clock"].is_object()) return;
        const std::string utc = c["clock"].value("utc", "");
        int Y = 0, M = 0, D = 0, H = 0, N = 0;
        if (std::sscanf(utc.c_str(), "%d-%d-%dT%d:%d", &Y, &M, &D, &H, &N) == 5) y = Y, mo = M, d = D, hh = H, mi = N;
    };
    auto set_date = [hp, &m, impl, clock_now, ok](long now) {
        int y, mo, d, hh, mi;
        clock_now(y, mo, d, hh, mi);
        hp->page(edit_date(m, y, mo, d, hp->guard([impl, ok](int year, int month, int day, long at) {
                     impl->year = year, impl->month = month, impl->day = day;
                     ok(at);
                 })), now);
    };
    auto set_time = [hp, &m, impl, clock_now](long now) {
        int y, mo, d, hh, mi;
        clock_now(y, mo, d, hh, mi);
        hp->page(edit_time(m, hh, mi, setting_true(m, "System.UseAmPm", false), hp->guard([hp, impl](int hours, int minutes, long at) {
                     char dt[32];
                     std::snprintf(dt, sizeof dt, "%04d-%02d-%02dT%02d:%02d", impl->year, impl->month, impl->day, hours, minutes);
                     if (!change(*hp, {{"do", "clock"}, {"datetime", dt}}, at)) return;
                     hp->confirmed(at);
                 })), now);
    };
    auto finished = [hp, &m, ok](long now) { hp->page(success_popup(m, "Connectivity wizard completed!", true, now, hp->guard(ok)), now); };

    w->sequence = {
        when([&m] { return connectivity_allowed(m); },
             {
                 when([impl, &m] { return impl->preconfigured_wifi && network(m).value("connected", false); }, {show(reuse_wifi)}),
                 when([&m] { return setting_true(m, "Cloud.ConnectionEnabled", false) && setting_true(m, "Cloud.TermsAcknowledged", false); },
                      {show(cloud_keep_config)}),
                 // !impl.cloudKeepConfigChoice: the cloud's question, its terms: not ours (above).
                 when([impl] { return !impl->wifi_keep_config_choice; },
                      {
                          // impl.cloudConnectChoice: "How do you want to connect?": never (above).
                          when([impl] { return !impl->cloud_connect_choice; }, {show(connect_to_wifi)}),
                          // WifiSetupMode.ViaApp: never (above).
                          when([impl] { return impl->mode() == Manually; },
                               {script(wifi_on(true), true),  // Ensure that WiFi could scan
                                show(wifi_connection_wizard)}),
                          when([impl] { return impl->mode() == NoWifi; }, {script(wifi_on(false), true)}),
                          when([impl] { return impl->mode() != NoWifi; }, {show(wait_for_connection, true)}),
                      }),
                 when([impl, &m] {
                     return impl->date_and_time_used() && !setting_true(m, "timezoneIdWasEntered", false) && m.may(access::ChangeDateTime);
                 },
                      {show(time_zone_category), show(time_zone_region),
                       when([&m] { return ntp_state(diagnosis(m)) != "Success"; }, {show(set_date), show(set_time)})}),
             }),
        when([show_finished] { return show_finished; }, {show(finished)}),
    };
    return w;
}

// DialInWizard.qml with its DialInWizardHelper (libNgxUi.so).
std::shared_ptr<Wizard> dial_in_wizard(WizardHost& h) {
    Menus& m = h.m;
    auto w = make_wizard(h);
    struct Impl {
        int target_recipe_index = -1;  // wizard.recipeIndex: -1, the slot asked at the end
        int brewtime_min_sec = 10, brewtime_max_sec = 40;
        int roast_degree_index = 1;
        std::string recipe_type = "DoubleShot";
        std::string recipe_icon = "DoubleCup";
        long recipe_weight_mg = 18000;
        long recipe_brew_weight_mg = 30000;
        long brew_time_ms = 25000;
        bool select_new_recipe_on_leave = true;
        long proposed_dd() const { return proposed_dd_um(recipe_brew_weight_mg, roast_degree_index); }
        bool gbs_mode_selection = false;
        bool by_weight = true;           // recipeMode
        const bool manual_gbs = true;    // dialInGbsMode: useStandardGbs is false
        bool grind_successfull = false;
        bool repeat_grind = false;
        long actual_brew_time_ms = -1;   // null
        long updated_brew_time_ms = -1;  // the helper's recipe's, once setUpdatedBrewTime
        bool beverage_quality_good_enough = false;
        bool special_set = false;
        // brewTimeTooCloseForAgsaDrive: the actual brew time within 0.5 s of the suggested one.
        bool brew_time_too_close() const {
            return actual_brew_time_ms >= 0 && actual_brew_time_ms >= brew_time_ms - 500 && actual_brew_time_ms <= brew_time_ms + 500;
        }
    };
    auto impl = std::make_shared<Impl>();
    impl->by_weight = has_load_cell && !setting_true(m, "Grinding.LoadCell.Disabled", false);
    // Component.onDestruction: specialGbsReset, the special recipe gone.
    h.on_destruction.push_back([&m, impl] {
        if (impl->special_set) m.ask({{"do", "special_recipe"}, {"clear", true}});
    });
    WizardHost* hp = &h;
    auto ok = [hp](long now) { hp->confirmed(now); };
    auto choice = [hp, &m](std::string title, std::vector<std::string> options, std::function<void(int, long)> selected, bool centre = false,
                           int initial = -1) {
        return [hp, &m, title, options, selected, centre, initial](long now) {
            hp->page(std::make_unique<WizardChoice>(m, "DialInWizard", title, options, hp->guard(selected), centre, -1, initial), now);
        };
    };
    // The discs to the distance (forceMoveToDd): a refusal ends the wizard with it.
    auto move_to = [hp, &m, impl](bool, long now) {
        const auto a = m.ask({{"do", "distance"}, {"um", impl->proposed_dd()}});
        if (!a.value("ok", false)) hp->abort(a.value("error", "refused"), now);
    };

    auto roast_degree = [hp, &m, impl, ok](long now) {
        hp->page(std::make_unique<RoastDegreeScreen>(m, plain("Pick a color that best matches your coffee bean <b>roast degree</b>."),
                                                     impl->roast_degree_index, hp->guard([impl, ok](int roast, long at) {
                                                         impl->roast_degree_index = roast;
                                                         ok(at);
                                                     })),
                 now);
    };
    auto recipe_type = [choice, impl, ok](long now) {
        choice("Do you want to set up a single shot, or a double shot espresso?", {"Single", "Double"},
               [impl, ok](int i, long at) {
                   impl->recipe_type = i == 0 ? "SingleShot" : "DoubleShot";
                   impl->recipe_icon = i == 0 ? "SingleCup" : "DoubleCup";
                   ok(at);
               },
               true, impl->recipe_type == "DoubleShot" ? 1 : 0)(now);
    };
    auto recipe_weight = [hp, &m, impl, ok](long now) {
        // quantity: 12 g for a single shot, 18 g for a double, whatever was edited before; 5 to 25 g.
        hp->page(edit_quantity(m, plain("Here\xE2\x80\x99s the suggested <b>grind weight</b>. Adjust if needed!"),
                               impl->recipe_type == "SingleShot" ? 12000 : 18000, 5000, 25000, weightMetric,
                               hp->guard([impl, ok](long weight, long at) {
                                   impl->recipe_weight_mg = weight;
                                   impl->recipe_brew_weight_mg = weight * 2;
                                   ok(at);
                               })),
                 now);
    };
    auto recipe_brew_weight = [hp, &m, impl, ok](long now) {
        // Recipe::brewWeightRange, 10 to 80 g whatever the type; RecipeMetrics.brewWeightMetric, whole grams.
        hp->page(edit_quantity(m, plain("Here\xE2\x80\x99s the suggested <b>brew weight</b>. Adjust if needed!"), impl->recipe_brew_weight_mg,
                               10000, 80000, Metric{1000, 0, "g"}, hp->guard([impl, ok](long brew_weight, long at) {
                                   impl->recipe_brew_weight_mg = brew_weight;
                                   ok(at);
                               })),
                 now);
    };
    auto brew_time = [hp, &m, impl, ok](long now) {
        hp->page(std::make_unique<BrewTimeScreen>(m, plain("Here\xE2\x80\x99s the suggested <b>brew time</b>. Adjust if needed!"), impl->brew_time_ms,
                                                  hp->guard([impl, ok](long t, long at) {
                                                      impl->brew_time_ms = t;
                                                      ok(at);
                                                  })),
                 now);
    };
    auto proposed_dd_info = [hp, &m, ok](long now) {
        hp->page(simple_info(m,
                             plain("Based on previous settings, we've derived an initial <b>grinding degree</b> to begin the dial-in.<br/><br/>"
                                   "Press rotary knob to proceed."),
                             false, hp->guard(ok)),
                 now);
    };
    auto gbs_agsa = [hp, &m, impl, ok](long now) {
        hp->page(std::make_unique<AgsaAdjustScreen>(m, impl->proposed_dd(), impl->recipe_weight_mg, hp->guard(ok),
                                                    hp->guard([hp](const std::string& why, long at) { hp->abort(why, at); })),
                 now);
    };
    auto init_recipe = [hp, &m, impl](bool, long now) {
        const auto a = m.ask({{"do", "special_recipe"}, {"mode", impl->by_weight ? "ByWeight" : "ByTime"}, {"weight_mg", impl->recipe_weight_mg},
                              {"coarseness_um", impl->proposed_dd()}});
        if (!a.value("ok", false)) return hp->abort(a.value("error", "refused"), now);
        impl->special_set = true;
    };
    auto shot_grind = [hp, &m, impl, ok](long now) {
        hp->page(std::make_unique<GrindScreen>(m, impl->by_weight, hp->guard([impl, ok](bool succeeded, long at) {
                     impl->grind_successfull = succeeded;  // onGrindingSucceeded / onGrindingFailed
                     ok(at);                               // onGrindingFinished
                 })),
                 now);
    };
    auto repeat_failed_grind = choice("Grind failed. Do you want to repeat the grind?", {"Repeat", "Cancel"}, [impl, ok, &m](int i, long at) {
        if (i != 0) return m.leave_menu();
        impl->repeat_grind = true;
        ok(at);
    });
    auto brew_time_result = [hp, &m, impl, ok](long now) {
        hp->page(edit_quantity(m, "Please brew now and enter the brew time here.", impl->brew_time_ms,
                               impl->brewtime_min_sec * 1000L, impl->brewtime_max_sec * 1000L, Metric{1000, 0, "s"},
                               hp->guard([impl, ok](long t, long at) {
                                   impl->actual_brew_time_ms = t;
                                   ok(at);
                               })),
                 now);
    };
    auto quality_good_enough = choice("Happy with your shot?", {"No", "Yes"}, [impl, ok](int i, long at) {
        impl->beverage_quality_good_enough = i == 1;
        ok(at);
    });
    auto select_target_recipe = [hp, &m, impl, ok](long now) {
        std::vector<std::string> options;
        for (std::size_t i = 0; i < m.data().recipes.size(); ++i)
            options.push_back(recipe_title(m.data().recipes[i], static_cast<long>(i + 1)));  // its name, ours, else the stock's
        hp->page(std::make_unique<WizardChoice>(m, "DialInWizard", "Pick a slot to save it.", options, hp->guard([impl, ok, &m](int i, long at) {
                     if (i < 0 || static_cast<std::size_t>(i) >= m.data().recipes.size()) return;
                     impl->target_recipe_index = i;
                     ok(at);
                 })),
                 now);
    };
    // The slot's recipe number: the recipes' i-th, as the control program lists them [open].
    auto recipe_number = [&m](int index) {
        const auto& r = m.data().recipes;
        if (index < 0 || static_cast<std::size_t>(index) >= r.size()) return -1;
        return r[static_cast<std::size_t>(index)].value("recipe_index", -1);
    };
    // dialInStoreToSlot: replaceRecipeGbW / replaceRecipeGbT, gbsDisable, setRecipeActive.
    auto store_to_slot = [hp, &m, impl, recipe_number](bool, long now) {
        const int n = recipe_number(impl->target_recipe_index);
        if (n < 0) return;
        const long brew_ms = impl->updated_brew_time_ms >= 0 ? impl->updated_brew_time_ms : impl->brew_time_ms;
        std::vector<std::pair<std::string, nlohmann::json>> fields = {{"mode", impl->by_weight ? "ByWeight" : "ByTime"}};
        if (impl->by_weight) fields.push_back({"amount", impl->recipe_weight_mg});
        for (auto& f : std::vector<std::pair<std::string, nlohmann::json>>{{"type", impl->recipe_type},
                                                                           {"icon", impl->recipe_icon},
                                                                           {"coarseness", impl->proposed_dd()},
                                                                           {"brew_time", brew_ms},
                                                                           {"brew_weight", impl->recipe_brew_weight_mg},
                                                                           {"active", true}})
            fields.push_back(f);
        for (const auto& [field, value] : fields)
            if (!m.set_recipe(n, field, value, now)) {
                hp->aborted = true;  // its ErrorPopup shown; the wizard leaves after it
                return;
            }
    };
    auto gbs_mode_preselection = [choice, impl, ok](long now) {
        const std::string title =
            supports_cm_xenia
                ? (gbs_mode_manual_enabled
                       ? "Recipe saved to slot %1!<br/><br/><b>Fine-tune with GbS?</b><br/>Enable Sync (Xenia/Scale/Brew Time).<br/>Proceed?"
                       : "Recipe saved to slot %1!<br/><br/><b>Fine-tune with GbS?</b><br/>Enable Sync (Xenia/Scale).<br/>Proceed?")
                : (gbs_mode_manual_enabled
                       ? "Recipe saved to slot %1!<br/><br/><b>Fine-tune with GbS?</b><br/>Enable Sync (Scale/Brew Time).<br/>Proceed?"
                       : "Recipe saved to slot %1!<br/><br/><b>Fine-tune with GbS?</b><br/>Enable Sync (Scale).<br/>Proceed?");
        choice(plain(replace_arg(title, std::to_string(impl->target_recipe_index + 1))), yes_no,
               [impl, ok](int i, long at) {
                   impl->gbs_mode_selection = i == 0;
                   ok(at);
               },
               true)(now);
    };
    // "GbS" only with a coffee machine active (coffeeMachines.anyActive): never in ours.
    auto gbs_mode = choice("Enable one", {"Brew Time"}, [ok](int, long at) { ok(at); }, true);
    auto select_and_leave = [&m, impl, recipe_number](bool, long) {
        const int n = recipe_number(impl->target_recipe_index);
        if (n >= 0 && impl->select_new_recipe_on_leave) m.ask({{"do", "select"}, {"recipe", n}});  // HNGX-299
        m.leave_menu();
    };

    w->sequence = {
        show(roast_degree),
        show(recipe_type),
        show(recipe_weight),
        show(recipe_brew_weight),
        show(brew_time),
        show(proposed_dd_info, true),
        script(move_to, true),
        show(gbs_agsa, true),
        script(init_recipe, true),
        loop([impl] { return !impl->beverage_quality_good_enough; },
             {sequence({
                 loop([impl] { return !impl->grind_successfull && impl->repeat_grind; },
                      {show(shot_grind, true), when([impl] { return !impl->grind_successfull; }, {show(repeat_failed_grind)})}),
                 when([impl] { return impl->grind_successfull; },
                      {
                          when([impl] { return impl->manual_gbs; },
                               {show(brew_time_result),
                                script([impl](bool, long) { impl->updated_brew_time_ms = impl->actual_brew_time_ms; })}),
                          show(quality_good_enough),
                          when([impl] { return !impl->beverage_quality_good_enough; },
                               {script([](bool, long) {}),  // updateDdFromGbs: GbS not ported, the distance as it is
                                when([impl] { return !impl->brew_time_too_close(); }, {script(move_to), show(gbs_agsa)})}),
                      }),
             })}),
        when([impl] { return impl->target_recipe_index < 0; }, {show(select_target_recipe)}),
        script(store_to_slot),
        show(gbs_mode_preselection),
        when([impl] { return impl->gbs_mode_selection; }, {show(gbs_mode)}),
        script([](bool, long) {}),  // gbsEnable / gbsDisable: GbS not ported
        script(select_and_leave),
    };
    return w;
}

// SetupWizard.qml.
std::shared_ptr<Wizard> setup_wizard(WizardHost& h, bool from_menu, std::function<void(long)> reminder_requested) {
    Menus& m = h.m;
    auto w = make_wizard(h);
    struct Impl {
        bool run_setup;
        bool set_welcome_name = false;
        bool ask_for_welcome_name = false;
        bool do_dial_in = false;
        bool do_connectivity = false;
    };
    auto impl = std::make_shared<Impl>(Impl{from_menu});
    // Component.onCompleted
    impl->ask_for_welcome_name =
        has_welcome_screen && setting(m.data().settings, "System.WelcomeName").empty() && m.may(access::ChangeWelcomeName);
    w->confirmed = [&m, impl](long now) {
        if (impl->run_setup) m.set_setting("System.SetupWizard.State", "Completed", now);
    };
    WizardHost* hp = &h;
    auto ok = [hp](long now) { hp->confirmed(now); };
    auto choice = [hp, &m](std::string title, std::vector<std::string> options, std::function<void(int, long)> selected, bool centre = false) {
        return [hp, &m, title, options, selected, centre](long now) {
            hp->page(std::make_unique<WizardChoice>(m, "SetupWizard", title, options, hp->guard(selected), centre), now);
        };
    };

    // exitComponent: a null screen that confirms at once, and so the wizard ends.
    auto exit = [ok](long now) { ok(now); };
    auto run_setup_choice = choice(
        "Do you want to run the setup wizard or get a reminder after 48 hours?", {"Yes", "No", "Remind me"},
        [hp, &m, impl, reminder_requested](int i, long at) {
            switch (i) {
                case 0: impl->run_setup = true; break;
                case 1:
                    impl->run_setup = false;
                    // Disable setup wizard completely
                    if (!m.set_setting("System.SetupWizard.State", "Disabled", at)) return hp->refused();
                    break;
                default:
                    impl->run_setup = false;
                    // Disable setup wizard until next start or 48H timeout
                    if (!m.set_setting("System.SetupWizard.State", "NotRun", at)) return hp->refused();
                    if (reminder_requested) reminder_requested(at);
                    break;
            }
            hp->confirmed(at);
        },
        true);
    auto welcome_name_choice = choice("Do you want to set a welcome name for your grinder?", yes_no, [impl, ok](int i, long at) {
        impl->set_welcome_name = i == 0;
        ok(at);
    });
    auto welcome_name = [hp, &m](long now) {
        EditString e;
        e.title = "Welcome Name";
        e.title_icon = icons::screenGrinder;
        e.text = setting(m.data().settings, "System.WelcomeName");
        e.edited = hp->guard([hp, &m](const std::string& t, long at) {
            if (!m.set_setting("System.WelcomeName", t, at)) return hp->refused();
            hp->confirmed(at);
        });
        hp->page(edit_string(m, std::move(e)), now);
    };
    auto use_connectivity = choice("Do you want to configure connectivity?", yes_no, [impl, ok](int i, long at) {
        impl->do_connectivity = i == 0;
        ok(at);
    });
    auto use_dial_in = choice("Do you want to dial in the first recipe?", yes_no, [impl, ok](int i, long at) {
        impl->do_dial_in = i == 0;
        ok(at);
    });
    auto finished = [hp, &m, ok](long now) { hp->page(success_popup(m, "Setup completed!", true, now, hp->guard(ok)), now); };

    auto may_run = [&m] { return m.may(access::RunSetupWizard); };
    w->sequence = {
        when([may_run] { return !may_run(); }, {show(exit)}),
        when([from_menu, may_run] { return !from_menu && may_run(); }, {show(run_setup_choice)}),
        when([impl, may_run] { return impl->run_setup && may_run(); },
             {
                 // The stock's "set your personal owner password" step is not ported: ours has no password [my decision,
                 // 2026-12-03].
                 // Decide whether HSG owner wants to setup a welcome name
                 when([impl] { return impl->ask_for_welcome_name; },
                      {show(welcome_name_choice), when([impl] { return impl->set_welcome_name; }, {show(welcome_name, true)})}),
                 // Decide whether WiFi is needed at all and how it is to be set up
                 when([&m] { return connectivity_allowed(m); },
                      {show(use_connectivity), when([impl] { return impl->do_connectivity; }, {sub(connectivity_wizard(h, false))})}),
                 // recipe dial in
                 when([&m] { return m.may(access::EditRecipes); },
                      {show(use_dial_in), when([impl] { return impl->do_dial_in; }, {sub(dial_in_wizard(h))})}),
                 show(finished),
             }),
    };
    return w;
}

void open_dial_in_wizard(Menus& m, long now) {
    WizardHost& h = open_host(m, now);
    h.root = dial_in_wizard(h);
    h.root->start(false, now);
}

// WizardsMenu.qml: Setup Assistance, its entries each shown as its privilege or condition says.
struct WizardsMenuScreen : SettingsScreen {
    using SettingsScreen::SettingsScreen;
};

bool setup_entry(const Menus& m) { return m.may(access::RunSetupWizard); }
bool connectivity_entry(const Menus& m) { return connectivity_allowed(m); }
constexpr bool xenia_entry = false;  // visible: false //# see HNGX-541
bool dial_in_entry(const Menus& m) { return m.may(access::EditRecipes); }  // DialInWizard now supports GbT variants

void wizards_rows(SettingsScreen& p) {
    Menus& m = p.m;
    p.add<SettingsHeadline>("Setup Assistance");
    if (setup_entry(m)) sub_settings(p, "Startup Wizard", [&m](long now) { open_setup_wizard(m, now, true); });
    if (connectivity_entry(m)) sub_settings(p, "WiFi & Cloud Setup", [&m](long now) { m.open_connectivity_wizard(now); });
    // "Xenia WiFi Setup" (XeniaWizard): never shown.
    if (dial_in_entry(m)) sub_settings(p, "Assisted Dial-In", [&m](long now) { open_dial_in_wizard(m, now); });
}

}  // namespace

void Menus::open_wizards(long now_ms) { push(std::make_unique<WizardsMenuScreen>(*this, wizards_rows), now_ms); }

int Menus::wizards_count() const {
    return (setup_entry(*this) ? 1 : 0) + (connectivity_entry(*this) ? 1 : 0) + (xenia_entry ? 1 : 0) + (dial_in_entry(*this) ? 1 : 0);
}

void Menus::open_connectivity_wizard(long now_ms, bool show_finished, std::function<void(long)> done) {
    WizardHost& h = open_host(*this, now_ms);
    h.root = connectivity_wizard(h, show_finished);
    h.done = std::move(done);
    h.root->start(false, now_ms);
}

void open_setup_wizard(Menus& m, long now_ms, bool from_menu, std::function<void(long)> reminder_requested) {
    WizardHost& h = open_host(m, now_ms);
    h.root = setup_wizard(h, from_menu, std::move(reminder_requested));
    h.root->start(false, now_ms);
}

long proposed_dd_um(long brew_weight_mg, int roast_degree) {
    // The model type 1 ("Cube": setGrinderType maps E64WS and E64TS to it) table's rows by roast degree, each one row
    // {limit +inf, a, b} at .data.rel.ro 0x699600 (slots +64, +48, +56 for Light, Medium, Dark): dd = b + a × the brew
    // weight in g, + 0.5, truncated (vcvt.s32.f64) [firmware].
    static constexpr double a = 3.5;
    static constexpr double b[3] = {-20, 0, 20};
    if (roast_degree < 0 || roast_degree > 2) return -1;
    return static_cast<long>(b[roast_degree] + a * (static_cast<double>(brew_weight_mg) * 0.001) + 0.5);
}

}  // namespace coffee
