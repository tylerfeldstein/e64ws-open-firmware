// coffee-bookoo: the grinder's link to a Bookoo scale over Bluetooth LE, for Grind by Sync with the scale alone, the
// espresso machine knowing nothing of it [my decision, 2026-12-05] (../../research/bookoo-link.md). The grinder is the central: it
// connects to the scale paired in the setting Bookoo.Scale, finds its service 0x0FFE (gatt.hpp), takes its weight
// frames (protocol.hpp) and finds each shot in them (shot.hpp). It tells the control program, over its socket as the
// screen does, how the link stands, the scale's weight, timer and battery, and each shot, which the control program
// turns into the recipe's next distance. When the control program asks for a search (a pairing on the screen), it has
// the kernel discover for 10 s and tells it each scale found. It uses the radio only while Bookoo.GbsEnabled is on:
// Grind by Sync is the Data S's or the scale's, never both [my decision, 2026-12-05].
//
//   coffee-bookoo [--socket PATH] [--seconds N] [--scan N] [--scale 'ADDRESS TYPE'] [--dry-run]
//
// --socket: the control program's (default /run/coffee-control.sock). --seconds: ends after N seconds, for trying it by
// hand. --scan N: discovers for N seconds (1 to 60), says every scale
// found and every name, and ends, the control program not asked.
// --scale 'ADDRESS TYPE': holds that scale in place of Bookoo.Scale, saying its weight every second, for a try by hand.
// --dry-run: says what it would do and touches nothing. Exit: 0 ended by --seconds, --scan or a signal, 1 failed, 2
// usage.
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <map>
#include <poll.h>
#include <string>
#include <unistd.h>

#include "../bluetooth/hci.hpp"
#include "../screen/link.hpp"
#include "gatt.hpp"
#include "protocol.hpp"
#include "shot.hpp"

using namespace coffee::bookoo;
using coffee::bluetooth::Address;
using coffee::bluetooth::Advert;
using coffee::bluetooth::Controller;

namespace {

volatile std::sig_atomic_t stopping = 0;

long now_ms() {
    using namespace std::chrono;
    return long(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void say(const std::string& line) {
    std::printf("%9.1f  bookoo = %s\n", now_ms() / 1000.0, line.c_str());
    std::fflush(stdout);
}

nlohmann::json found_json(const Advert& a) {
    return {{"address", a.address.text()}, {"type", a.address.type}, {"name", a.name}, {"rssi", a.rssi}};
}

// Bookoo.Scale: "AA:BB:CC:DD:EE:FF type name", as the control program keeps it when a scale is paired.
struct Paired {
    Address address;
    std::string name;
};
std::optional<Paired> paired_of(const std::string& setting) {
    if (setting.size() < 19 || setting[17] != ' ') return std::nullopt;
    const auto a = Address::parse(setting.substr(0, 17), uint8_t(setting[18] - '0'));
    if (!a) return std::nullopt;
    return Paired{*a, setting.size() > 20 ? setting.substr(20) : ""};
}

// One scale's connection: its characteristics found, its weight frames subscribed to.
struct Connection {
    int fd = -1;
    Gatt gatt;
    Gatt::Characteristic weight, commands;
    ShotFinder shots;
    std::optional<Sample> last;
};

}  // namespace

int main(int argc, char** argv) {
    std::string socket_path = "/run/coffee-control.sock";
    long seconds = 0, scan_s = 0;
    std::string scale_by_hand;
    bool dry_run = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--dry-run") dry_run = true;
        else if (a == "--socket" && i + 1 < argc) socket_path = argv[++i];
        else if (a == "--seconds" && i + 1 < argc) seconds = std::atol(argv[++i]);
        else if (a == "--scan" && i + 1 < argc) scan_s = std::atol(argv[++i]);
        else if (a == "--scale" && i + 1 < argc) scale_by_hand = argv[++i];
        else { std::cerr << "usage: coffee-bookoo [--socket PATH] [--seconds N] [--scan N] [--scale 'ADDRESS TYPE'] [--dry-run]\n"; return 2; }
    }
    if (seconds < 0) { std::cerr << "coffee-bookoo: --seconds must not be negative\n"; return 2; }
    if (scan_s < 0 || scan_s > 60) { std::cerr << "coffee-bookoo: --scan takes 1 to 60 seconds\n"; return 2; }
    if (!scale_by_hand.empty() && !paired_of(scale_by_hand + " -")) {
        std::cerr << "coffee-bookoo: --scale takes 'XX:XX:XX:XX:XX:XX T', T 1 public or 2 random\n";
        return 2;
    }
    if (dry_run) {
        say("would switch on the controller on the SDIO bus");
        say(scan_s ? "would scan for " + std::to_string(scan_s) + " s and say each Bookoo scale heard"
                   : "would connect to the scale Bookoo.Scale names, subscribe to FF11 of service 0FFE, and tell " + socket_path);
        return 0;
    }

    std::signal(SIGTERM, [](int) { stopping = 1; });
    std::signal(SIGINT, [](int) { stopping = 1; });
    std::signal(SIGPIPE, SIG_IGN);

    Controller radio;
    if (auto e = radio.open(30); !e.empty()) { say("FAILED: " + e); return 1; }
    say("controller " + radio.name() + ", on the SDIO bus, switched on");
    // The kernel ready for a central of its own, once, when it is first wanted: LE on, for discovery and connections,
    // and both roles at once, where the controller has them, so that a connection to the scale leaves coffee-ares's
    // advertising alone.
    bool ready = false;
    const auto get_ready = [&] {
        if (ready) return;
        ready = true;
        if (auto e = radio.enable_le(); !e.empty()) say("FAILED: LE on: " + e);
        if (auto e = radio.allow_both_roles(); !e.empty()) say("both roles at once not had (" + e + "): the kernel stops advertising while it connects");
        else say("both roles at once");
    };
    // A discovery for SECONDS: every scale found said to FOUND, the kernel's discovery started again when it ends
    // first, and every name heard given back.
    const auto search = [&](long seconds, const std::function<void(const Advert&)>& found) {
        std::map<std::string, std::string> all;
        if (auto e = radio.discover(true); !e.empty()) {
            say("FAILED: discovery: " + e);
            return all;
        }
        const long end = now_ms() + seconds * 1000;
        while (!stopping && now_ms() < end) {
            for (const auto& a : radio.found(200)) {
                if (!a.name.empty() || !all.count(a.address.text())) all[a.address.text()] = a.name;
                if (is_scale(a.name)) found(a);
            }
            if (!radio.discovering() && now_ms() < end - 500) radio.discover(true);
        }
        radio.discover(false);
        return all;
    };

    // By hand: every scale heard within SCAN_S seconds, once each, with every name heard.
    if (scan_s) {
        get_ready();
        std::map<std::string, std::string> seen;
        const auto all = search(scan_s, [&](const Advert& a) {
            if (seen.count(a.address.text())) return;
            seen[a.address.text()] = a.name;
            say("a scale: " + found_json(a).dump());
        });
        // Every name heard too, so that a scan that hears no scale shows it heard the rest.
        std::string names;
        for (const auto& [address, name] : all)
            if (!name.empty()) names += (names.empty() ? "" : ", ") + name;
        say(std::to_string(seen.size()) + " scale(s) heard in " + std::to_string(scan_s) + " s, of " + std::to_string(all.size()) +
            " devices" + (names.empty() ? "" : ": " + names));
        return 0;
    }

    coffee::Link control(socket_path);
    std::optional<Paired> paired;
    std::string paired_setting = "-";
    // Grind by Sync with the scale on (Bookoo.GbsEnabled), or a scale given by hand: only then does this program use
    // the radio. With it off the grinder's Grind by Sync is the Data S's, and nothing here touches what coffee-ares
    // does [my decision, 2026-12-05].
    bool active = !scale_by_hand.empty();
    if (!scale_by_hand.empty()) paired = paired_of(scale_by_hand + " by hand"), say("the scale by hand: " + paired->address.text());
    long said_weight = 0;
    Connection c;
    int connecting = -1;
    long connect_until = 0;
    long next_settings = 0, next_state = 0, next_try = 0, next_word = 0, scan_until = 0, said_at = 0;
    std::string link_said;
    std::map<std::string, Advert> found;
    const long end = seconds ? now_ms() + seconds * 1000 : 0;

    const auto drop = [&](const std::string& why) {
        if (c.fd >= 0) close(c.fd);
        c = Connection();
        say("the scale's connection ended: " + why);
        next_try = now_ms() + 2000;
    };

    while (!stopping && (!end || now_ms() < end)) {
        const long now = now_ms();
        // Bookoo.GbsEnabled and Bookoo.Scale, every 2 s: off, or a change of scale, drops the connection.
        if (scale_by_hand.empty() && now >= next_settings) {
            next_settings = now + 2000;
            const auto st = control.ask({{"get", "settings"}}, 150);
            if (st.value("ok", false) && st.contains("settings") && st["settings"].is_object()) {
                const bool on = st["settings"].value("Bookoo.GbsEnabled", "false") == "true";
                if (on != active) {
                    active = on;
                    say(on ? "Grind by Sync with the scale on" : "Grind by Sync with the scale off: the radio left alone");
                    if (!on && c.fd >= 0) drop("Grind by Sync with the scale turned off");
                    if (!on && scan_until) radio.discover(false), scan_until = 0;
                }
                const std::string want = st["settings"].value("Bookoo.Scale", "");
                if (want != paired_setting) {
                    paired_setting = want;
                    paired = paired_of(want);
                    if (c.fd >= 0) drop("another scale paired");
                    say(paired ? "paired: " + paired->address.text() + " " + paired->name : "no scale paired");
                    next_try = now;
                }
            }
        }
        // A search the control program asks for, with Grind by Sync with the scale on: 10 s from when it is first seen.
        if (active && now >= next_state) {
            next_state = now + 500;
            const auto s = control.ask({{"get", "state"}}, 150);
            const bool asked = s.value("ok", false) && s.contains("bookoo") && s["bookoo"].is_object() && s["bookoo"].value("search", false);
            if (asked && !scan_until) {
                found.clear();
                get_ready();
                if (auto e = radio.discover(true); !e.empty()) say("FAILED: discovery: " + e);
                else scan_until = now + 10000, say("searching for scales");
            }
        }
        if (scan_until) {
            bool more = false;
            for (const auto& a : radio.found(c.fd >= 0 ? 0 : 50)) {
                if (!is_scale(a.name)) continue;
                more = more || !found.count(a.address.text());
                found[a.address.text()] = a;
            }
            if (more || now >= scan_until) {
                nlohmann::json list = nlohmann::json::array();
                for (const auto& [_, a] : found) list.push_back(found_json(a));
                control.ask({{"do", "bookoo"}, {"found", list}, {"searching", now < scan_until}}, 150);
            }
            if (!radio.discovering() && now < scan_until - 500) radio.discover(true);  // the kernel's ended first
            if (now >= scan_until) {
                radio.discover(false);
                scan_until = 0;
                say("the search ended: " + std::to_string(found.size()) + " scale(s)");
            }
        }
        // The paired scale: a connection begun when there is none, 5 s after the last ended, while the search does not
        // run; waited for up to 20 s, the kernel finding the scale, without holding up the rest.
        if (active && paired && c.fd < 0 && connecting < 0 && !scan_until && now >= next_try) {
            get_ready();
            std::string why;
            connecting = Controller::start_att(paired->address, why);
            connect_until = now + 20000;
            if (connecting < 0) next_try = now + 5000, say("the scale not reached: " + why);
        }
        if (connecting >= 0 && (!active || scan_until)) {
            close(connecting), connecting = -1;
            next_try = now;
        }
        if (connecting >= 0) {
            pollfd pf{connecting, POLLOUT, 0};
            const bool answered = poll(&pf, 1, 0) > 0;
            std::string why;
            int fd = -1;
            if (answered && Controller::att_connected(connecting, why)) fd = connecting;
            else if (!answered && now >= connect_until) close(connecting), why = paired->address.text() + " not found within 20 s";
            if (answered || now >= connect_until) {
                connecting = -1;
                next_try = now + 5000;
            }
            if (fd >= 0) {
                c.fd = fd;
                c.gatt.send = [&c](const Gatt::Bytes& b) { return c.fd >= 0 && write(c.fd, b.data(), b.size()) == ssize_t(b.size()); };
                c.gatt.receive = [&c](int wait_ms) -> std::optional<Gatt::Bytes> {
                    pollfd pf{c.fd, POLLIN, 0};
                    if (poll(&pf, 1, wait_ms) <= 0) return std::nullopt;
                    uint8_t b[256];
                    const ssize_t n = read(c.fd, b, sizeof b);
                    if (n <= 0) {
                        c.gatt.broke();
                        return std::nullopt;
                    }
                    return Gatt::Bytes(b, b + n);
                };
                std::vector<Gatt::Characteristic> chars;
                std::string e = c.gatt.discover(service, chars);
                for (const auto& ch : chars) {
                    if (ch.uuid == weight_characteristic) c.weight = ch;
                    if (ch.uuid == command_characteristic) c.commands = ch;
                }
                if (e.empty() && !c.weight.value) e = "no weight characteristic FF11";
                if (e.empty()) e = c.gatt.subscribe(c.weight);
                if (!e.empty()) drop(e);
                else say("connected to " + paired->address.text() + ", its weight subscribed to");
            } else if (!why.empty() && (now - said_at > 60000 || !scale_by_hand.empty())) {
                said_at = now;
                say("the scale not reached: " + why);
            }
        }
        // Its frames: the weight told, each shot found.
        if (c.fd >= 0) {
            for (int k = 0; k < 10; ++k) {  // at most a second's frames before the rest of the loop
                const auto n = c.gatt.next(c.last ? 50 : 100);
                if (!n) break;
                if (n->handle != c.weight.value) continue;
                const auto sample = read_weight(n->value);
                if (!sample) continue;
                c.last = sample;
                if (!scale_by_hand.empty() && now_ms() - said_weight >= 1000) {
                    said_weight = now_ms();
                    char t[96];
                    std::snprintf(t, sizeof t, "%.2f g, timer %.1f s, flow %.2f g/s, battery %d %%", sample->weight_g,
                                  sample->timer_ms / 1000.0, sample->flow_gs, sample->battery ? int(*sample->battery) : -1);
                    say(t);
                }
                if (const auto shot = c.shots.heard(now_ms(), *sample)) {
                    say("a shot: " + std::to_string(shot->brew_ms) + " ms, " + std::to_string(shot->weight_g) + " g, " + shot->end);
                    const auto r = control.ask({{"do", "bookoo"}, {"shot", {{"brew_ms", shot->brew_ms}, {"weight_mg", long(shot->weight_g * 1000 + 0.5)}, {"end", shot->end}, {"scale", paired->address.text()}}}}, 1000);
                    if (!r.value("ok", false)) say("the control program did not take the shot: " + r.dump());
                    else if (r.contains("gbs")) say("the control program: " + r["gbs"].dump());
                }
            }
            if (c.gatt.broken()) drop("closed");
        } else if (!scan_until) {
            pollfd none{-1, 0, 0};  // a pause; a connection's answer is looked for at the next pass
            poll(&none, 0, 100);
        }
        // How the link stands, with the scale's last values: at a change, and every 200 ms while connected, else every
        // second, so that the control program knows this program runs.
        const std::string standing = !active ? "disabled" : scan_until ? "searching" : !paired ? "none" : c.fd < 0 ? (connecting >= 0 ? "connecting" : "away") : c.last ? "connected" : "connecting";
        if (standing != link_said || now >= next_word) {
            nlohmann::json w = {{"do", "bookoo"}, {"link", standing}};
            if (paired) w["scale"] = {{"address", paired->address.text()}, {"name", paired->name}};
            if (c.fd >= 0 && c.last) {
                w["weight_g"] = c.last->weight_g;
                w["timer_ms"] = c.last->timer_ms;
                w["flow_gs"] = c.last->flow_gs;
                if (c.last->battery) w["battery"] = *c.last->battery;
                w["brewing"] = c.shots.brewing();
            }
            control.ask(w, 150);
            if (standing != link_said) say("the link: " + standing);
            link_said = standing;
            next_word = now + (c.fd >= 0 ? 200 : 1000);
        }
    }
    if (c.fd >= 0) close(c.fd);
    if (connecting >= 0) close(connecting);
    if (scan_until) radio.discover(false);
    say(stopping ? "stopped" : "its time is up");
    return 0;
}
