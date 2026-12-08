// coffee-grind: the grind motor, run by hand on the grinder while our system is up (motor.hpp).
//
//   coffee-grind [--root DIR] status          TIM2's registers
//   coffee-grind [--root DIR] run SECONDS     one run, at most 130 s; a signal stops it
//   coffee-grind [--root DIR] run SECONDS --end-at S WHEN   the same, its end moved to S once WHEN seconds have
//                                             run, as a grind by weight moves it (motor.hpp's end_at)
//   coffee-grind [--root DIR] stop            the motor at rest
//
// --root DIR puts DIR before every path, for a made-up tree whose dev/mem is a file.

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "../board/board.hpp"
#include "motor.hpp"

using namespace coffee;

namespace {

void say(const std::string& key, const std::string& value) { std::cout << key << " = " << value << std::endl; }

std::string seconds(double s) {
    char out[32];
    std::snprintf(out, sizeof out, "%.3f s", s);
    return out;
}

volatile std::sig_atomic_t stopping = 0;

int usage() {
    std::cerr << "usage: coffee-grind [--root DIR] status | run SECONDS [--end-at S WHEN] | stop\n";
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    int i = 1;
    if (i + 1 < argc && std::string(argv[i]) == "--root") {
        root = argv[i + 1];
        i += 2;
    }
    const std::string command = i < argc ? argv[i] : "";
    if (command != "status" && command != "run" && command != "stop") return usage();
    if (command == "run" && i + 1 >= argc) return usage();

    // A signal stops the motor in the loop below, or through the destructor: the handler only asks.
    for (int s : {SIGHUP, SIGINT, SIGTERM, SIGPIPE}) std::signal(s, [](int) { stopping = 1; });
    GrindMotor motor;
    if (const auto error = motor.open(); !error.empty()) {
        say("motor", "FAILED: " + error);
        return 1;
    }
    if (command == "status" || command == "stop") {
        std::cout << motor.registers();
        say("motor", "at rest");
        return 0;
    }

    char* rest = nullptr;
    const double want = std::strtod(argv[i + 1], &rest);
    if (*rest != '\0') return usage();
    bool move_end = false;
    double end_at = 0, when = 0;
    if (i + 2 < argc) {
        if (std::string(argv[i + 2]) != "--end-at" || i + 4 >= argc) return usage();
        char* r1 = nullptr;
        char* r2 = nullptr;
        end_at = std::strtod(argv[i + 3], &r1);
        when = std::strtod(argv[i + 4], &r2);
        if (*r1 != '\0' || *r2 != '\0') return usage();
        move_end = true;
    }
    if (const auto error = motor.start(want); !error.empty()) {
        say("run", "FAILED: " + error);
        return 1;
    }
    const auto started = std::chrono::steady_clock::now();
    double said = 0;
    while (!stopping && motor.keep()) {
        const double t = motor.elapsed();
        if (t >= said + 0.5) {
            say("running", seconds(t));
            said = t;
        }
        // keep() every 20 ms; the end moved, when asked, to the millisecond.
        for (int ms = 0; ms < 20; ++ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (move_end && motor.elapsed() >= when) {
                motor.end_at(end_at);
                say("end", "moved to " + seconds(end_at) + " at " + seconds(motor.elapsed()));
                move_end = false;
            }
        }
    }
    const double ran = motor.elapsed();
    motor.stop();
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    say("ran", seconds(ran) + " by TIM2's count, " + seconds(wall) + " by the clock");
    std::cout << motor.registers();
    if (stopping) {
        say("run", "stopped by a signal");
        return 1;
    }
    if (motor.ran_out()) {
        say("run", "FAILED: the pulse ran out before it was kept");
        return 1;
    }
    say("run", "done");
    return 0;
}
