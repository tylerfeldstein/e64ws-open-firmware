// coffee-ares: the grinder as a Wendougee ARES beside the Data S espresso machine, over Bluetooth LE
// (../../research/wendougee-link.md): advertising the ARES's name and service, serving its attributes (att.hpp) to the machine's
// radio, and speaking its frames (link.hpp): the station id, then the grinder's values every second, and the
// adjustments the machine asks for after a shot. It asks the control program for the disc distance and whether a
// doses, R451, its recipes' grinds counted (never a purge nor a grind by hand), over its socket, as the screen does.
// It tells the control program, for the main screen, how the link stands (advertising, connected, linked once the
// machine took the station id, disabled) at every change and at least once a second, and each adjustment the machine
// asks, which the control program applies or asks about by its settings. Wendougee.LinkEnabled, read every 2 s, set
// false: the machine's connection ended and advertising stopped, until it is true again. Wendougee.Peer, read with it:
// the Data S paired on the panel; once one is, a connection from any other address is refused at once, and one already
// made from another is ended (../../research/wendougee-link.md, "On the grinder's side"). With none paired, a machine may connect, so that the panel
// can pair it, and the control program takes no adjustment from it.
//
//   coffee-ares [--name NAME] [--socket PATH] [--seconds N] [--dry-run]
//
// --name: the advertised name, WDGm_ and 5 to 17 more bytes, not WDGm_M (default WDGm_E64WS0001, the name my
// Data S was set to find, with the ESP32 that played the ARES first, and found the grinder by [live]). --socket: the control program's (default /run/coffee-control.sock). --seconds: ends after N seconds, for
// trying it by hand. --dry-run: says the name, the advertisement and the attributes, and touches nothing.
// Exit: 0 ended by --seconds or a signal, 1 failed, 2 usage.
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <string>
#include <unistd.h>

#include "../screen/link.hpp"
#include "att.hpp"
#include "link.hpp"
#include "radio.hpp"

using namespace coffee::ares;

namespace {

volatile std::sig_atomic_t stopping = 0;

long now_ms() {
    using namespace std::chrono;
    return long(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void say(const std::string& line) {
    std::printf("%9.1f  ares = %s\n", now_ms() / 1000.0, line.c_str());
    std::fflush(stdout);
}

bool good_name(const std::string& n) {
    return n.size() >= 10 && n.size() <= 22 && n.rfind("WDGm_", 0) == 0 && n.rfind("WDGm_M", 0) != 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string name = "WDGm_E64WS0001", socket_path = "/run/coffee-control.sock";
    long seconds = 0;
    bool dry_run = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--dry-run") dry_run = true;
        else if (a == "--name" && i + 1 < argc) name = argv[++i];
        else if (a == "--socket" && i + 1 < argc) socket_path = argv[++i];
        else if (a == "--seconds" && i + 1 < argc) seconds = std::atol(argv[++i]);
        else { std::cerr << "usage: coffee-ares [--name NAME] [--socket PATH] [--seconds N] [--dry-run]\n"; return 2; }
    }
    // 22 bytes at most: with the flags and the service it fills the 31 of the advertisement.
    if (!good_name(name)) { std::cerr << "coffee-ares: the name must be WDGm_ and 5 to 17 more bytes, not WDGm_M: " << name << "\n"; return 2; }
    if (seconds < 0) { std::cerr << "coffee-ares: --seconds must not be negative\n"; return 2; }

    Att att(name);
    AresLink link;
    link.say = say;
    if (dry_run) {
        say("name " + name);
        say("advertisement " + hex(advertising_data(name)));
        say("service FFE0: FFE1 written by the machine, FFE2 notified to it, FFE3");
        say("would switch on the controller on the SDIO bus, advertise, and listen on the ATT channel");
        return 0;
    }

    std::signal(SIGTERM, [](int) { stopping = 1; });
    std::signal(SIGINT, [](int) { stopping = 1; });
    std::signal(SIGPIPE, SIG_IGN);

    Radio radio;
    if (auto e = radio.open(30); !e.empty()) { say("FAILED: " + e); return 1; }
    say("controller " + radio.name() + ", on the SDIO bus, switched on");
    if (auto e = radio.listen(); !e.empty()) { say("FAILED: " + e); return 1; }
    if (auto e = radio.advertise(name); !e.empty()) { say("FAILED: " + e); return 1; }
    say("advertising as " + name + ", service FFE0");

    coffee::Link control(socket_path);
    int conn = -1;
    uint16_t doses = 0;
    long doses_seen = -1;
    bool control_told = false, enabled = true;
    long next_settings = 0;
    std::string paired;   // Wendougee.Peer, "" none
    if (const auto st = control.ask({{"get", "settings"}}, 500); st.value("ok", false) && st["settings"].is_object())
        paired = st["settings"].value("Wendougee.Peer", "");
    double distance_um = 0;
    long next_state = 0;
    // While no machine is connected, the advertising is sent again every 15 s: what else uses the controller
    // (coffee-bookoo, through the kernel) may stop or replace it unseen, and the machine would then never find the
    // grinder again [live, 2026-12-05: the Data S found it again only when the advertising was sent anew].
    constexpr long readvertise_ms = 15000;
    long next_advertise = now_ms() + readvertise_ms;
    const long end = seconds ? now_ms() + seconds * 1000 : 0;

    link.on_adjustment = [&](const Adjustment& a) {
        const auto r = control.ask({{"do", "ares"}, {"adjustment", {{"direction", a.direction}, {"size", a.size}, {"counter", a.counter}}}}, 500);
        if (!r.value("ok", false)) say("the control program did not take the adjustment: " + r.dump());
        else say("the control program: " + r["adjustment"].dump());
    };
    att.on_ffe1 = [&](const Att::Bytes& b) { link.received(b); };
    att.on_subscription = [&](bool on) { link.subscribed(on, now_ms()); };

    std::string peer_shown, link_said;
    long next_word = 0;
    const auto drop = [&](const std::string& why) {
        close(conn);
        conn = -1;
        peer_shown.clear();
        att.reset();
        link.subscribed(false, now_ms());
        say("the machine's connection ended: " + why);
        if (!enabled) return;
        if (auto e = radio.advertise(name); !e.empty()) say("FAILED to advertise again: " + e);
        else say("advertising again");
    };

    while (!stopping && (!end || now_ms() < end)) {
        pollfd fds[1] = {{conn >= 0 ? conn : radio.listen_fd(), POLLIN, 0}};
        const int r = poll(fds, 1, 100);
        if (r > 0 && conn < 0) {
            std::string peer, why;
            conn = radio.accept(peer, why);
            if (conn == -2) say("a link passed over, " + peer + ": " + why);
            else if (conn < 0) say(std::string("a connection could not be accepted: ") + std::strerror(errno));
            else if (!enabled) { close(conn); conn = -1; say("a connection refused, the link disabled: " + peer); }
            else if (!peer_allowed(paired, peer)) {
                close(conn);
                conn = -1;
                say("a connection refused, not the paired Data S " + paired + ": " + peer);
                // A connection ends the advertising: sent again at once, so that the paired machine still finds it.
                if (auto e = radio.advertise(name); !e.empty()) say("FAILED to advertise again: " + e);
            }
            else { att.reset(); peer_shown = peer; say("the machine connected: " + peer + (why.empty() ? "" : " (" + why + ")")); }
            if (conn < 0) conn = -1;
        } else if (r > 0) {
            uint8_t b[512];
            const ssize_t n = read(conn, b, sizeof b);
            if (n <= 0) drop(n == 0 ? "closed" : std::strerror(errno));
            else if (const auto answer = att.handle(Att::Bytes(b, b + n)); !answer.empty()) {
                if (write(conn, answer.data(), answer.size()) < 0) drop(std::strerror(errno));
            }
        }
        const long now = now_ms();
        if (conn >= 0 || !enabled) next_advertise = now + readvertise_ms;
        else if (now >= next_advertise) {
            next_advertise = now + readvertise_ms;
            if (auto e = radio.advertise(name); !e.empty()) say("FAILED to advertise again: " + e);
        }
        if (now >= next_state) {
            next_state = now + 200;
            const auto s = control.ask({{"get", "state"}}, 150);
            if (s.value("ok", false)) {
                // The control program's doses, as R451, its low 16 bits: they go on across restarts, so a change is
                // only ever a new dose, which is what the machine reads.
                if (s.contains("ares") && s["ares"].is_object() && s["ares"]["doses"].is_number_integer()) {
                    const long d = s["ares"]["doses"].get<long>();
                    doses = static_cast<uint16_t>(d & 0xFFFF);
                    if (doses_seen >= 0 && d != doses_seen) say("a dose ground: R451 " + std::to_string(doses));
                    else if (doses_seen < 0) say("the doses so far: R451 " + std::to_string(doses));
                    doses_seen = d;
                }
                const auto& d = s.contains("distance_um") && s["distance_um"].is_number() ? s["distance_um"] : s["stored_um"];
                if (d.is_number()) distance_um = d.get<double>();
                if (!control_told) say("the control program answers: " + std::to_string(distance_um) + " µm"), control_told = true;
            }
        }
        // Wendougee.LinkEnabled, every 2 s: unset or anything but false is on.
        if (now >= next_settings) {
            next_settings = now + 2000;
            const auto st = control.ask({{"get", "settings"}}, 150);
            if (st.value("ok", false) && st.contains("settings") && st["settings"].is_object()) {
                const bool want = st["settings"].value("Wendougee.LinkEnabled", "true") != "false";
                const std::string now_paired = st["settings"].value("Wendougee.Peer", "");
                if (now_paired != paired) {
                    paired = now_paired;
                    say(paired.empty() ? std::string("no Data S paired") : "the Data S paired: " + paired);
                    if (conn >= 0 && !peer_allowed(paired, peer_shown)) drop("not the paired Data S");
                }
                if (want != enabled) {
                    enabled = want;
                    if (!enabled) {
                        say("the link disabled (Wendougee.LinkEnabled)");
                        if (conn >= 0) drop("the link disabled");
                        radio.stop_advertising();
                    } else if (auto e = radio.advertise(name); !e.empty()) {
                        say("FAILED to advertise: " + e);
                    } else {
                        say("the link enabled: advertising as " + name);
                    }
                }
            }
        }
        // How the link stands, for the main screen: at a change, and once a second, so that the control program knows
        // this program still runs.
        const std::string standing = !enabled ? "disabled" : conn < 0 ? "advertising" : att.subscribed() && link.station_taken() ? "linked" : "connected";
        if (standing != link_said || now >= next_word) {
            // Said again a second on, whether the control program took it or was away.
            control.ask({{"do", "ares"}, {"link", standing}, {"peer", peer_shown}}, 150);
            link_said = standing;
            next_word = now + 1000;
        }
        if (conn >= 0) {
            for (const auto& f : link.tick(now, distance_um, doses)) {
                const auto pdu = att.notification(f);
                if (!pdu.empty() && write(conn, pdu.data(), pdu.size()) < 0) { drop(std::strerror(errno)); break; }
            }
        }
    }
    if (conn >= 0) close(conn);
    say(stopping ? "stopped" : "its time is up");
    return 0;
}
