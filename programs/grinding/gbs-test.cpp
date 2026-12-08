// gbs.hpp's checks: the regression by hand, each mode of a brew, the tolerance, the jump, the state kept as JSON, and a
// made-up grinder whose shots run 0.45 s longer for each µm finer than 65 µm, which the learning must find from 69 µm.
// Then cases that must fail.
#include <cmath>
#include <cstdio>
#include <string>

#include "gbs.hpp"

using namespace coffee::gbs;

static int failed = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s%s\n", ok ? "ok    " : "FAIL  ", what.c_str());
    if (!ok) ++failed;
}
static bool near(double a, double b, double e = 0.05) { return std::fabs(a - b) <= e; }

int main() {
    // predict: one sample, 0.5 µm a second; a flat line taken as −0.5 s/µm; no spread of distance, −2.0.
    check(near(predict({{69, 32}}, 30), 70.0), "one shot 2 s slow: 1 µm coarser");
    check(near(predict({{60, 32}, {70, 31}}, 30), 68.0), "a slope of −0.1 s/µm taken as −0.5: 65 + 1.5 / 0.5 = 68");
    check(near(predict({{60, 40}, {70, 30}}, 30), 70.0), "a slope of −1 s/µm kept: 70");
    check(near(predict({{65, 33}, {65, 31}}, 30), 66.0), "no spread of distance: −2.0, 65 + 2 / 2 = 66");

    // seconds_per_um: the line's slope turned positive; nothing with one shot or no spread of distance.
    check(seconds_per_um({{60, 40}, {70, 30}}) && near(*seconds_per_um({{60, 40}, {70, 30}}), 1.0), "1 s a µm from two shots");
    check(!seconds_per_um({{60, 40}}) && !seconds_per_um({{65, 33}, {65, 31}}), "none from one shot, nor from one distance");

    // A first shot 2 s fast at 69 µm: mid (2 s is not under the threshold), one sample, the hyperbola alone.
    State s;
    Result r = adjust(s, 28, 30, 69, 0);
    check(r.mode == "mid" && r.moved && near(r.dd_um, 64.4) && s.history.size() == 1, "28 s at 69 µm: 69 × 28 / 30 = 64.4 µm, mid");
    // Far off: the history forgotten, the hyperbola alone; the filter halves the way from the last product.
    r = adjust(s, 45, 30, 64.4, 0);
    check(r.mode == "far" && s.history.empty() && near(r.dd_um, std::round((69 * 28 + (64.4 * 45 - 69 * 28) * 0.5) / 30 * 10) / 10),
          "45 s: far, nothing kept, the filtered product over 30 s: " + std::to_string(r.dd_um));
    // Within the tolerance: learnt from, not moved.
    State t;
    r = adjust(t, 30.5, 30, 69, 1.0);
    check(!r.moved && near(r.dd_um, 69) && t.history.size() == 1, "0.5 s off with 1 s tolerance: kept at 69, learnt");
    check(t.last_dd && near(*t.last_dd, 69) && t.last_result && near(*t.last_result, 69),
          "  and 69 µm taken as the last distance and result, there being none");
    r = adjust(t, 20, 30, 130, 1.0);
    check(r.mode == "jump" && !r.moved && near(r.dd_um, 69), "  so a shot at 130 µm next is a jump, 69 kept");
    // A jump of more than 50 µm since the last: not moved, not learnt.
    State u;
    adjust(u, 33, 30, 69, 0);
    const auto kept = u.history.size();
    r = adjust(u, 20, 30, 130, 0);
    check(r.mode == "jump" && !r.moved && u.history.size() == kept, "130 µm after 69: a jump, nothing done");

    // Near: within 2 s with 3 shots kept, held for 2 shots after.
    State v;
    adjust(v, 33, 30, 69, 0);
    adjust(v, 32, 30, 70, 0);
    adjust(v, 31, 30, 71, 0);
    r = adjust(v, 30.5, 30, 72, 0);
    check(r.mode == "near" && v.hold == lock_in, "0.5 s off with 3 kept: near, held 2");
    r = adjust(v, 34, 30, 72, 0);
    check(r.mode == "near" && v.hold == 1, "4 s off next: still near, 1 left");
    check(v.history.size() == 5, "at most 5 kept: " + std::to_string(v.history.size()));

    // The state as JSON and back.
    const State w = State::from_json(v.to_json());
    check(w.history.size() == v.history.size() && w.hold == v.hold && w.filtered && near(*w.filtered, *v.filtered) && w.last_result &&
              near(*w.last_result, *v.last_result),
          "kept as JSON and read back the same");
    check(State::from_json(nlohmann::json("x")).history.empty() && !State::from_json(nlohmann::json::object()).filtered,
          "anything else read as nothing learnt");

    // A made-up grinder: 30 s at 65 µm, 0.45 s longer for each µm finer. From 69 µm, ten shots.
    State g;
    double dd = 69;
    std::string path;
    for (int i = 0; i < 10; ++i) {
        const double brew = 30 + 0.45 * (65 - dd);
        dd = adjust(g, brew, 30, dd, 0).dd_um;
        char t[16];
        std::snprintf(t, sizeof t, " %.1f", dd);
        path += t;
    }
    check(std::fabs(dd - 65) < 1.0, "the made-up grinder: within 1 µm of 65 after ten shots:" + path);

    std::printf("-- cases that must fail\n");
    const int before = failed;
    check(near(predict({{60, 32}, {70, 31}}, 30), 75.0), "(must fail) the slope of −0.1 kept");
    State x;
    check(adjust(x, 30.5, 30, 69, 1.0).moved, "(must fail) moved within the tolerance");
    const bool caught = failed == before + 2;
    failed = before;
    check(caught, "both seen as failures");
    std::printf("%s\n", failed ? "some failed" : "all held");
    return failed ? 1 : 0;
}
