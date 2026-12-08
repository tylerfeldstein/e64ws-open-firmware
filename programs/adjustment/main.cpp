// coffee-adjust: the adjustment of the disc distance, tried by hand on the grinder while our system is up
// (adjustment.hpp). It keeps the counter's reach only, not the stock's limits on a distance: the caller keeps those.
//
//   coffee-adjust [--root DIR] [--store FILE] status                  the counter, the distance, the lines
//   coffee-adjust [--root DIR] [--store FILE] pulse coarser|finer MS COUNTS
//                                                                   one run of the motor: at most MS ms or COUNTS counts
//   coffee-adjust [--root DIR] [--store FILE] to COUNTS               to that count, the last approach toward finer
//
// The stored distance is the stock's /db/lockedDdStore.json, mounted read-only by rcS at /run/stock-db; it is refused
// when locked. Counts are from where the discs were at the boot: 45 a micrometre, rising as the distance grows.
// --root DIR puts DIR before every path, for a made-up tree.

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

#include "../board/board.hpp"
#include "adjustment.hpp"

using namespace coffee;

namespace {

void say(const std::string& key, const std::string& value) { std::cout << key << " = " << value << std::endl; }

std::string um(int dum) {
    char s[32];
    std::snprintf(s, sizeof s, "%.1f µm", dum / 10.0);
    return s;
}

// The distance in tenths of a micrometre for a count, as the stock's EncoderStorage sensor makes it
// (burr-distance-2.md 3.4).
int distance_dum(int stored, int counts) { return stored + counts * 10 / counts_per_um; }

volatile std::sig_atomic_t stopping = 0;

}  // namespace

int main(int argc, char** argv) {
    std::string store = "/run/stock-db/lockedDdStore.json";
    int i = 1;
    for (; i + 1 < argc && argv[i][0] == '-'; i += 2) {
        const std::string flag = argv[i];
        if (flag == "--root") root = argv[i + 1];
        else if (flag == "--store") store = argv[i + 1];
        else break;
    }
    const std::string command = i < argc ? argv[i] : "";
    if (command != "status" && command != "pulse" && command != "to") {
        std::cerr << "usage: coffee-adjust [--root DIR] [--store FILE] status | pulse coarser|finer MS COUNTS | to COUNTS\n";
        return 2;
    }

    int stored = 0;
    try {
        std::ifstream in(store);
        const auto j = nlohmann::json::parse(in);
        if (j.at("locked").get<bool>()) {
            say("store", "FAILED: locked: a drive of the stock's was under way, so where the discs are is not known");
            return 1;
        }
        stored = j.at("ddValue").get<int>();
    } catch (const std::exception& e) {
        say("store", std::string("FAILED: ") + store + ": " + e.what());
        return 1;
    }
    say("stored", um(stored));

    // A signal stops the motor through the destructor: the handler only asks.
    for (int s : {SIGHUP, SIGINT, SIGTERM, SIGPIPE}) std::signal(s, [](int) { stopping = 1; });
    Adjustment adjustment;
    if (const auto error = adjustment.open(); !error.empty()) {
        say("adjustment", "FAILED: " + error);
        return 1;
    }
    auto report = [&] {
        const auto c = adjustment.count();
        say("counts", c ? std::to_string(*c) : "?");
        if (c) say("distance", um(distance_dum(stored, *c)));
        say("fault_line", adjustment.fault() ? (*adjustment.fault() ? "1" : "0") : "?");
        const auto ma = adjustment.current_ma();
        say("current", ma ? std::to_string(static_cast<int>(*ma)) + " mA" : "?");
    };
    report();
    int status = 0;
    if (command == "pulse" && i + 3 < argc) {
        const std::string way = argv[i + 1];
        if (way != "coarser" && way != "finer") return std::cerr << "coarser or finer\n", 2;
        const Pulse p = adjustment.pulse(way == "coarser" ? Way::coarser : Way::finer, std::atoi(argv[i + 2]), std::atoi(argv[i + 3]));
        say("pulse", way + ": " + std::to_string(p.start) + " -> " + std::to_string(p.at_stop) + " at the stop -> " + std::to_string(p.end) +
                         " at rest, " + std::to_string(static_cast<int>(p.ms + 0.5)) + " ms on, stopped by " + p.stopped_by);
        status = p.ok() ? 0 : 1;
    } else if (command == "to" && i + 1 < argc) {
        const auto error = adjustment.go_to(std::atoi(argv[i + 1]));
        std::cout << adjustment.log;
        say("to", error.empty() ? "there" : "FAILED: " + error);
        status = error.empty() ? 0 : 1;
    } else if (command != "status") {
        std::cerr << "usage: coffee-adjust [--root DIR] [--store FILE] status | pulse coarser|finer MS COUNTS | to COUNTS\n";
        return 2;
    }
    if (stopping) say("signal", "stopped");
    report();
    return status;
}
