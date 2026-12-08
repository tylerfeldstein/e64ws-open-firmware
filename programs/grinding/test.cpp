// The grinding controller's checks: stepped value by value, as the converter steps it, on made-up motors. Grind by
// time and manual grinding on a motor that only counts; grind by weight on a made-up grinder whose coffee lands on
// the scale at a flow that ramps up and, after the stop, spins down, with the scale's own noise [live] research/hardware.md
// (one value spreads 2.0 g). Each check names the stock's state or failure it holds the controller to
// (controller.hpp). Exits 1 on any failure.

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

#include "controller.hpp"

using namespace coffee;

namespace {

int failures = 0;

void check(bool good, const std::string& what) {
    std::cout << (good ? "ok    " : "FAIL  ") << what << "\n";
    if (!good) ++failures;
}

struct Motor {
    bool on = false, refuse = false;
    double asked = 0;
    int runs = 0, stops = 0;
    MotorHooks hooks() {
        return {[this](double s) {
                    if (refuse) return false;
                    on = true, asked = s, ++runs;
                    return true;
                },
                [this] { on = false, ++stops; }, nullptr};
    }
};

// For grind by time and manual: a thousand values a second, so a second is a round number of them.
GrindConfig thousand() {
    GrindConfig c;
    c.weigh.rate_hz = 1000;
    return c;
}

// n values at `grams`.
void values(GrindController& c, int n, double grams = 0) {
    for (int i = 0; i < n; ++i) c.step(grams);
}

std::string failed(const GrindController& c) { return c.result().value("failed", ""); }

// A made-up grinder for grind by weight, at the converter's 20 kHz. Its motor has a pulse that ends at its end, as
// ours does, which end_at moves; every 20 ms it is looked at, as coffee-control's tick does.
struct Grinder {
    double flow_gs = 2.6;       // once up to speed
    double ramp_s = 0.3;        // from start to full flow
    double spin_down_s = 0.3;   // the flow after the stop falls by e every this long: 2.6 × 0.3 = 0.78 g more
    double noise_g = 2.0;       // one value's spread
    double base_g = 520;        // the portafilter
    double ground_g = 0, t = 0, on_since = 0, off_since = -1, end_s = 0, flow_at_stop = 0;
    bool on = false, ended_by_itself = false;
    std::uint64_t seed = 1;
    GrindController* c = nullptr;

    MotorHooks hooks() {
        return {[this](double s) {
                    on = true, on_since = t, end_s = s, off_since = -1;
                    return true;
                },
                [this] { off(); }, [this](double s) { end_s = s; }};
    }
    void off() {
        if (!on) return;
        flow_at_stop = flow_now();  // while still on
        on = false;
        off_since = t;
    }
    double flow_now() const {
        if (on) return flow_gs * std::min(1.0, (t - on_since) / ramp_s);
        if (off_since < 0) return 0;
        return flow_at_stop * std::exp(-(t - off_since) / spin_down_s);
    }
    double gauss() {  // Box-Muller on a small generator of its own, so the same run every time
        auto u = [this] {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            return (static_cast<double>(seed >> 11) + 0.5) / 9007199254740992.0;
        };
        return std::sqrt(-2 * std::log(u())) * std::cos(6.283185307179586 * u());
    }
    void run(double seconds) {
        const double dt = 1.0 / 20000;
        for (long i = 0, n = std::lround(seconds * 20000); i < n; ++i) {
            t += dt;
            if (on && t - on_since >= end_s) {
                off();
                ended_by_itself = true;
            }
            ground_g += flow_now() * dt;
            c->step(base_g + ground_g + noise_g * gauss());
            if (i % 400 == 0 && ended_by_itself) {
                ended_by_itself = false;
                c->motor_ended(false);
            }
        }
    }
    // Until the controller is idle, at most `seconds`.
    bool until_idle(double seconds) {
        for (double s = 0; s < seconds; s += 0.05) {
            run(0.05);
            if (!c->busy()) return true;
        }
        return false;
    }
    void take_cup() { ground_g = 0, off_since = -1; }
};

}  // namespace

int main() {
    {
        Motor m;
        GrindController c(thousand(), m.hooks());
        nlohmann::json seen;
        c.on_result = [&](const nlohmann::json& r) { seen = r; };
        check(c.start_gbt(2.0) && c.state() == GrindState::GbtStartGrind, "a grind by time starts in 15, GbtStartGrind");
        check(!c.start_gbt(1.0) && !c.start_manual() && !c.start_gbw(18), "a second start while busy is refused");
        values(c, 1, 3.0);
        check(c.state() == GrindState::GbtGrind && m.on && m.asked == 2.0, "the first value runs the motor for its time: 16, GbtGrind");
        values(c, 2000, 3.0);
        check(c.state() == GrindState::GbtGrind && m.on, "at 2.000 s it still runs: the stock stops when stateTime > grindTime");
        values(c, 1, 3.0);
        check(c.state() == GrindState::GbtPostGrind && !m.on, "after 2 s it stops: 17, GbtPostGrind");
        values(c, 999, 3.0);
        check(c.state() == GrindState::GbtPostGrind, "the post-grind phase waits noneGbwPostGrindDurationSec, 1 s");
        values(c, 1, 3.0);
        check(c.state() == GrindState::Idle && seen.value("ok", false) && seen.value("failed", "") == "None",
              "then 19, GbtGrindFinished, and Idle, the result given");
        check(std::abs(seen.value("motor_s", 0.0) - 2.0) < 0.002, "the result: the motor 2 s");
    }
    {
        Motor m;
        GrindController c(thousand(), m.hooks());
        c.start_gbt(60.5);
        values(c, 1);
        check(failed(c) == "IllegalMaxGbtTime" && m.runs == 0 && !c.busy(), "60.5 s fails in its first state, IllegalMaxGbtTime, the motor never on");
        c.start_gbt(0.1);
        values(c, 1);
        check(failed(c) == "IllegalMinGbtTime" && m.runs == 0, "0.1 s fails, IllegalMinGbtTime");
        c.start_gbt(0.2);
        values(c, 1);
        check(m.runs == 1, "0.2 s, the stock's least, runs");
    }
    {
        Motor m;
        GrindController c(thousand(), m.hooks());
        c.start_gbt(5);
        values(c, 500);
        c.stop();
        check(!c.busy() && c.result().value("ok", false) && !m.on, "a stop ends a grind by time at once, as the stock's stop does");
        c.start_gbt(5);
        values(c, 500);
        c.user_abort();
        check(failed(c) == "UserAbort" && !m.on, "an abort fails it, UserAbort");
    }
    {
        Motor m;
        GrindController c(thousand(), m.hooks());
        c.start_manual();
        values(c, 1);
        check(c.state() == GrindState::ManualGrind && m.on && m.asked == 130, "a manual grind runs: 11, ManualGrind, the pulse at its longest");
        values(c, 3000);
        check(c.state() == GrindState::ManualGrind, "and runs until stopped");
        c.user_abort();
        check(c.state() == GrindState::ManualPostGrind && !m.on, "an abort in ManualGrind is a stop, as the stock's: 12, ManualPostGrind");
        values(c, 1000);
        check(!c.busy() && c.result().value("ok", false) && c.result().value("what", "") == "Manual", "1 s later it has finished, 14");
        c.start_manual();
        values(c, 10);
        c.motor_ended(false);
        check(failed(c) == "MaxMotorRunTimeout", "a manual grind at the motor's longest fails, MaxMotorRunTimeout");
    }
    {
        Motor m;
        GrindController c(thousand(), m.hooks());
        c.start_gbt(3);
        values(c, 100);
        c.check_values(0.9);
        check(c.busy(), "0.9 s without a value is within adcTimeoutMs");
        c.check_values(1.1);
        check(failed(c) == "AdcTimeout" && !m.on, "1.1 s without a value fails, AdcTimeout, the motor off");
        c.check_values(5);
        check(failed(c) == "AdcTimeout", "an idle controller does not watch the values");
        c.start_gbt(3);
        values(c, 100);
        c.motor_ended(true);
        check(failed(c) == "MotorPulseRanOut" && !m.on, "a pulse that ran out fails it, MotorPulseRanOut");
        m.refuse = true;
        c.start_gbt(3);
        values(c, 1);
        check(failed(c) == "MotorNotStarted" && !c.busy(), "a motor that will not start fails it, MotorNotStarted");
        c.start_manual();
        values(c, 1);
        check(failed(c) == "MotorNotStarted" && !c.busy(), "and a manual grind too");
    }

    // The weighing alone.
    {
        LinearApprox line(1000, 0.001);
        for (int i = 0; i < 1500; ++i) line.add(3.0 + 2.5 * i * 0.001);
        check(std::abs(line.slope() - 2.5) < 1e-9 && std::abs(line.newest() - (3.0 + 2.5 * 1.499)) < 1e-9 &&
                  std::abs(line.time_to(line.level() + 5.0) - 2.0) < 1e-9,
              "the line: a perfect line's slope in g/s, its newest value, when it reaches a weight");
        // The stock's 4000 values at its 34,121 a second (weigh.hpp).
        const double stock_hz = 34121;
        StableDetector d(0.2, 0.2, 4000);
        bool stable = false;
        for (int i = 1; i <= 4000; ++i) stable = d.update(10, 0, i / stock_hz);
        check(stable && std::abs(d.average() - 10) < 1e-12, "the detector: 4000 flat values at the stock's rate are stable, their mean the weight");
        int steep = 0;
        for (int i = 4001; stable; ++i, ++steep) stable = d.update(10, 0.5, i / stock_hz);
        check(steep > 2700 && steep < 2900, "steep values are skipped, not counted, until the accepted no longer fit in 0.2 s: " + std::to_string(steep));
        StableDetector slow(0.2, 0.2, 4000);
        for (int i = 1; i <= 8000; ++i) stable = slow.update(10, 0, i / 19000.0);
        check(!stable, "below 20 kHz, 4000 values do not fit in 0.2 s: never stable");
        check(WeighConfig{}.stable_samples == 2345, "ours counts the stock's 0.117 s in our 20 kHz: 2345 values");
    }

    // Grind by weight, on the made-up grinder.
    {
        Grinder g;
        GrindConfig config;  // 20 kHz, this grinder's values
        GrindController c(config, g.hooks());
        g.c = &c;
        c.set_overshoot_ug(776189);  // this grinder's learnt overshoot [live]
        long learnt = 0;
        c.on_overshoot = [&](long ug) { learnt = ug; };
        g.run(2.0);
        check(c.weigh().stable() && std::abs(c.weigh().stable_weight() - 520) < 0.05, "the portafilter alone is stable, 520 g, through the scale's noise");
        check(c.start_gbw(18) && c.state() == GrindState::GbwWaitStableWeight, "a grind by weight of 18 g starts in 20, GbwWaitStableWeight");
        g.run(0.01);
        check(c.state() == GrindState::GbwGrind && g.on, "one value later: 21, GbwGrind, the motor on");
        g.until_idle(20);
        const auto r = c.result();
        const double dev = r.value("deviation_g", 9.0);
        check(r.value("ok", false) && std::abs(dev) < 0.15, "18 g lands within 0.15 g: " + std::to_string(dev) + " g");
        check(std::abs(r.value("requested_stop_g", 0.0) - (520 + 18 - 0.776)) < 0.05, "it asked to stop at the start, plus 18 g, less the overshoot");
        check(std::abs(c.overshoot_ug() - 776189) < 80000 && learnt == c.overshoot_ug(), "the overshoot learnt stays near what the spin-down gives: " + std::to_string(c.overshoot_ug()) + " µg");

        // Learnt from the controller's own default, 116 µg: each grind takes a tenth of what came after the stop.
        c.set_overshoot_ug(116);
        double first = 0, last = 0;
        for (int k = 0; k < 40; ++k) {
            g.take_cup();
            g.run(1.5);
            c.start_gbw(18);
            g.until_idle(20);
            if (k == 0) first = c.result().value("deviation_g", 9.0);
            last = c.result().value("deviation_g", 9.0);
        }
        check(first > 0.5 && first < 1.0 && c.overshoot_ug() > 600000, "from 116 µg the first grind is " + std::to_string(first) +
              " g over; forty later the overshoot is " + std::to_string(c.overshoot_ug()) + " µg");
        check(std::abs(last) < 0.15, "and the grind lands within 0.15 g: " + std::to_string(last) + " g");
        check(g.ended_by_itself == false, "every pulse's end was seen");
    }
    {
        Grinder g;
        GrindController c({}, g.hooks());
        g.c = &c;
        g.flow_gs = 0;  // the hopper empty
        g.run(2.0);
        c.start_gbw(18);
        double t0 = g.t;
        g.until_idle(10);
        check(failed(c) == "NoWeightIncrease" && !g.on && g.t - t0 > 2.0 && g.t - t0 < 2.2,
              "no coffee: NoWeightIncrease after 2 s, the motor off");
    }
    {
        Grinder g;
        GrindController c({}, g.hooks());
        g.c = &c;
        c.set_overshoot_ug(776189);
        g.spin_down_s = 1.0;  // 2.6 g after the stop, where 0.78 is expected
        long learnt = -1;
        c.on_overshoot = [&](long ug) { learnt = ug; };
        g.run(2.0);
        c.start_gbw(18);
        g.until_idle(20);
        check(failed(c) == "MaxGbwTargetWeightDeviation" && learnt == -1 && c.overshoot_ug() == 776189,
              "1.8 g over: MaxGbwTargetWeightDeviation, nothing learnt");
    }
    {
        Grinder g;
        GrindController c({}, g.hooks());
        g.c = &c;
        g.run(2.0);
        c.start_gbw(18);
        g.run(1.0);
        c.user_abort();
        check(failed(c) == "UserAbort" && !g.on, "an abort fails a grind by weight, UserAbort, the motor off");
        c.start_gbw(0);
        check(c.busy(), "a target of 0 is taken, as the stock's floor is 0");
        c.stop();
    }
    return failures ? 1 : 0;
}
