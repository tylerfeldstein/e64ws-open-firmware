// coffee-screen: the screen program (ui.hpp). It draws on the panel with LVGL, reads the buttons and the knob, and
// asks the control program for everything, over its socket: a screen that stops never leaves a motor running
// (my choice, 2026-12-03: "two programs").
//
//   coffee-screen [--root DIR] [--socket PATH] [--art DIR] [--seconds N]
//
// It runs until a signal, or for N seconds. The socket is /run/coffee-control.sock unless PATH is given; the stock's
// fonts and icons (art/) are in /usr/share/coffee-screen unless --art says where. --root DIR puts DIR before every device path, for
// a made-up tree. It exits 1 when the panel or the controls are not there.

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>

#include <poll.h>

#include "../board/board.hpp"
#include "clicks.hpp"
#include "display.hpp"
#include "emergency.hpp"
#include "inputs.hpp"
#include "link.hpp"
#include "standby.hpp"
#include "ui.hpp"

using namespace coffee;

namespace {

volatile std::sig_atomic_t stop = 0;
void on_signal(int) { stop = 1; }

constexpr long state_every_ms = 100;   // the control program's state, asked ten times a second
constexpr long recipes_every_ms = 5000;

long now_ms() {
    return static_cast<long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
uint32_t lv_now() { return static_cast<uint32_t>(now_ms()); }

int usage() {
    std::cerr << "usage: coffee-screen [--root DIR] [--socket PATH] [--art DIR] [--seconds N]\n";
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::string socket_path = "/run/coffee-control.sock", art_dir = "/usr/share/coffee-screen";
    double seconds = 0;
    for (int i = 1; i < argc; i += 2) {
        const std::string flag = argv[i];
        if (i + 1 >= argc) return usage();
        if (flag == "--root") root = argv[i + 1];
        else if (flag == "--socket") socket_path = argv[i + 1];
        else if (flag == "--art") art_dir = argv[i + 1];
        else if (flag == "--seconds") seconds = std::atof(argv[i + 1]);
        else return usage();
    }
    std::signal(SIGTERM, on_signal);
    std::signal(SIGINT, on_signal);

    lv_init();
    lv_tick_set_cb(lv_now);
    Display display;
    if (const auto e = display.open(); !e.empty()) return std::cerr << "screen = " << e << "\n", 1;
    Inputs inputs;
    if (const auto e = inputs.open(); !e.empty()) return std::cerr << "screen = " << e << "\n", 1;

    // The stock's own fonts and icons.
    static Style style;
    if (std::string e; !load_style(art_dir, style, e)) return std::cerr << "screen = " << e << "\n", 1;

    Link link(socket_path);
    Ui ui(style, [&link](const nlohmann::json& r) { return link.ask(r); });
    // The backlight, found by its name (standby.hpp); the screen draws without it, said once.
    Backlight backlight;
    if (backlight.open()) {
        ui.brightness = [&backlight](int level) {
            if (!backlight.set_brightness(level)) std::cerr << "screen = the backlight's brightness does not take " << level << "\n";
        };
        ui.backlight_on = [&backlight](bool on) {
            if (!backlight.set_power(on)) std::cerr << "screen = the backlight's power does not take it\n";
        };
        backlight.set_power(true);
    } else {
        std::cerr << "screen = no backlight named \"backlight\"" << std::endl;
    }
    ui.build(lv_screen_active());

    Clicks clicks[3];
    inputs.on_key = [&](Control c, bool pressed) {
        auto& m = clicks[static_cast<int>(c)];
        for (const Click k : pressed ? m.press(now_ms(), ui.focus()) : m.release(now_ms(), ui.focus())) ui.control(c, k);
    };
    inputs.on_turn = [&](int offset) { ui.turn(offset); };

    const long start = now_ms();
    long next_state = 0, next_recipes = 0;
    ui.menus().changed = [&next_recipes] { next_recipes = 0; };  // a change in a menu: its data asked again at once
    ui.popups().changed = ui.menus().changed;                      // and in the alert pop-up
    int allowed = -1;  // what the control program was last told: -1 nothing yet
    // The emergency factory reset (emergency.hpp): its combination sampled every 0.1 s while the board has been up
    // less than 15 s.
    EmergencyHold hold;
    long next_hold = 0;
    std::cout << "screen = drawing" << std::endl;
    while (!stop && (seconds <= 0 || now_ms() - start < static_cast<long>(seconds * 1000))) {
        pollfd fds[2] = {{inputs.keys_fd(), POLLIN, 0}, {inputs.knob_fd(), POLLIN, 0}};
        poll(fds, 2, 10);
        inputs.read();
        const long now = now_ms();
        if (hold.state() == EmergencyHold::State::Ongoing && now >= next_hold) {
            next_hold = now + 100;
            const double uptime = std::atof(read_text("/proc/uptime").value_or("0").c_str());
            if (hold.sample(uptime, inputs.emergency_combination()) == EmergencyHold::State::Requested) {
                std::cout << "screen = the emergency factory reset's combination was held: Factory Reset?" << std::endl;
                ui.menus().open_emergency_factory_reset(now);
            }
        }
        for (int c = 0; c < 3; ++c)
            for (const Click k : clicks[c].tick(now, ui.focus())) ui.control(static_cast<Control>(c), k);
        if (now >= next_recipes) {
            next_recipes = now + recipes_every_ms;
            const auto recipes = link.ask({{"get", "recipes"}});
            const auto settings = link.ask({{"get", "settings"}});
            if (const auto c = link.ask({{"get", "counters"}}); c.value("ok", false)) ui.menu_data().counters = c["counters"];
            if (const auto i = link.ask({{"get", "info"}}); i.value("ok", false)) ui.menu_data().info = i;
            if (const auto p = link.ask({{"get", "portafilters"}}); p.value("ok", false)) ui.menu_data().portafilters = p["portafilters"];
            if (recipes.value("ok", false) && settings.value("ok", false)) {
                const auto& s = settings["settings"];
                ui.menu_data().settings = s;
                // RecipeRotary.portafilterDetection: detection on and the load cell in use [firmware].
                ui.set_recipes(recipes["recipes"], s.value("Grinding.Portafilter.DetectionEnabled", "") == "true" &&
                                                       s.value("Grinding.LoadCell.Disabled", "") != "true");
            }
            allowed = -1;  // said again every 5 s, for a control program started again
        }
        // Whether a button or a portafilter may start a grind: the main screen's StateInterface, or the alert
        // pop-up's (Ui::grind_start_allowed) [firmware].
        if (const int want = ui.grind_start_allowed() ? 1 : 0; want != allowed &&
                                                                link.ask({{"do", "screen"}, {"grind_start", want == 1}}).value("ok", false))
            allowed = want;
        if (now >= next_state) {
            next_state = now + state_every_ms;
            ui.update(link.ask({{"get", "state"}}), now);
        }
        lv_timer_handler();
    }
    if (allowed != 0) link.ask({{"do", "screen"}, {"grind_start", false}});
    std::cout << "screen = stopped" << std::endl;
    return 0;
}
