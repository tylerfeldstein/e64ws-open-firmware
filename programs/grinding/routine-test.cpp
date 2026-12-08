// The grinding routine's checks and the portafilter detection's: the routine drives the real grinding controller,
// stepped a value a millisecond on a motor that only counts, and is given the buttons' and the portafilter's events
// as the screen and the detection would give them. Each check names the stock's function it holds ours to
// (routine.hpp, portafilter.hpp). Exits 1 on any failure.

#include <cmath>
#include <iostream>
#include <string>

#include "controller.hpp"
#include "portafilter.hpp"
#include "routine.hpp"

using namespace coffee;

namespace {

int failures = 0;

void check(bool good, const std::string& what) {
    std::cout << (good ? "ok    " : "FAIL  ") << what << "\n";
    if (!good) ++failures;
}

GrindConfig thousand() {
    GrindConfig c;
    c.weigh.rate_hz = 1000;
    c.weigh.stable_samples = 50;
    return c;
}

// The controller and the routine, as the control program joins them; a value a millisecond.
struct Bench {
    GrindController c;
    Routine r;
    long now = 0;
    bool was_busy = false, motor = false;
    int runs = 0, disc_answer = 0;
    bool reached = true;
    int drives = 0;
    std::optional<double> main_time;  // what the main_time hook gives, else the recipe's amount
    int main_times = 0;
    nlohmann::json last;

    explicit Bench(RoutineConfig config = {})
        : c(thousand(), MotorHooks{[this](double) {
                                       motor = true, ++runs;
                                       r.post(event::motor_started);
                                       return true;
                                   },
                                   [this] {
                                       if (motor) r.post(event::motor_stopped);
                                       motor = false;
                                   },
                                   nullptr}),
          r(config, RoutineHooks{[this](double s, bool purge) { return c.start_gbt(s, purge ? "Purge" : "GbT"); }, [this](double g) { return c.start_gbw(g); },
                                 [this] { return c.start_manual(); }, [this] { c.stop(); }, [this] { return !c.busy(); },
                                 [this] {
                                     const auto& j = c.busy() ? c.progress() : c.result();
                                     return GrindResult{Outcome::Unknown, j.value("motor_s", j.value("process_s", 0.0)),
                                                        j.value("grinded_g", 0.0)};
                                 },
                                 [this](const RoutineRecipe&) {
                                     ++drives;
                                     return disc_answer;
                                 },
                                 [this] { return reached; },
                                 [this](const RoutineRecipe& x) {
                                     ++main_times;
                                     return main_time.value_or(*x.amount);
                                 },
                                 [this] { return c.live(); }}) {
        c.on_result = [this](const nlohmann::json& j) { r.post(j.value("ok", false) ? event::grind_stopped : event::grind_failed); };
        r.on_finished = [this](const nlohmann::json& j) { last = j; };
    }
    void ms(long n) {
        for (long i = 0; i < n; ++i) {
            c.step(0);
            if (was_busy && !c.busy()) r.post(event::grind_available);
            was_busy = c.busy();
            r.pump();
            r.tick(++now);
        }
    }
    void post(unsigned e) {
        r.post(e);
        r.pump();
    }
    bool start(Trigger t, std::optional<RoutineRecipe> recipe, bool detected = false) { return r.start(t, std::move(recipe), detected, now); }
    std::string outcome() const { return last.value("outcome", ""); }
    double time() const { return last.value("time_s", -1.0); }
};

RoutineRecipe by_time(double s, int index = 1) { return {index, "ByTime", s}; }

// What the grind screen shows: grindingStarted, Succeeded, Failed, Finished, and the progress (GrindingService.c).
void screen() {
    {
        Bench b;
        const auto none = b.r.screen();
        check(none["started"] == 0 && none["unit"] == "" && none["progress"] == 0, "before any grind: nothing started, no progress");
        b.start(Trigger::Api, by_time(2.0));
        b.ms(1000);
        auto j = b.r.screen();
        check(j["started"] == 1 && j["state"] == "grinding" && j["unit"] == "s", "recipeMainGrind: grindingStarted, a time: " + j.dump());
        const long v = j["value"], p = j["progress"];
        check(v > 900 && v <= 1000 && p > 450 && p <= 500,
              "grindByTime: the controller's time and its progress, the motor's time over the grind's: " + j.dump());
        b.ms(2100);
        j = b.r.screen();
        check(j["state"] == "succeeded" && j["progress"] == 1000 && std::labs(j["value"].get<long>() - 2000) <= 2 && j["finished"] == 0,
              "succeeded: all of the circle and its time, while the purge's window waits: " + j.dump());
        b.ms(1100);
        check(b.r.screen()["finished"] == 1 && !b.r.running(), "the routine's end: grindingFinished");
    }
    {
        Bench b;
        b.start(Trigger::Api, by_time(61.0));
        b.ms(100);
        check(b.r.screen()["state"] == "failed", "a grind the controller fails: grindingFailed, while the dose timeout waits");
    }
    {
        Bench b;
        b.start(Trigger::Api, RoutineRecipe{1, "ByWeight", 18.0});
        b.ms(200);
        const auto j = b.r.screen();
        check(j["unit"] == "g" && j["value"] == 0 && j["state"] == "grinding", "by weight: a weight from 0: " + j.dump());
        b.post(event::externally_aborted);
        b.ms(1100);
        check(b.r.screen()["state"] == "grinding" && b.r.screen()["finished"] == 1, "aborted, it neither succeeded nor failed: no red");
    }
    {
        Bench b;
        b.start(Trigger::TopLongPress, RoutineRecipe{1, "ByWeight", 18.0});
        b.ms(500);
        const auto j = b.r.screen();
        check(j["started"] == 1 && j["progress"] == 1000 && j["unit"] == "s" && j["value"] > 400,
              "a manual grind: all of the circle at once, its time counting: " + j.dump());
    }
    {
        RoutineConfig c;
        c.manual_shows_weight = true;
        Bench b(c);
        b.start(Trigger::Api, RoutineRecipe{1, "Manually", std::nullopt});
        b.ms(1200);
        check(b.r.screen()["unit"] == "g", "a recipe by hand with the weight shown: a weight");
    }
}

void routine() {
    {
        Bench b;
        check(b.start(Trigger::Api, by_time(2.0)) && b.r.running(), "startRoutine: a recipe's grind by time starts");
        check(!b.start(Trigger::Api, by_time(1.0)), "a second while one runs is refused: \"routine state not null\"");
        b.ms(1500);
        check(b.motor && b.r.pause_state() == PauseState::CanPause, "grindByTimeWithBreak: while it grinds it CanPause");
        b.ms(1600);  // 2 s of motor, 1 s of the controller's post-grind
        check(!b.motor && b.r.running() && b.r.uses_top_button(), "postGrindPhase: then the top button waits for a purge");
        b.ms(1100);
        check(!b.r.running() && b.outcome() == "Completed" && std::abs(b.time() - 2.0) < 0.01,
              "with no press in the dose timeout, 1 s, it ends Completed, 2 s ground");
    }
    {
        Bench b;
        b.main_time = 1.0;
        b.start(Trigger::Api, by_time(2.0));
        b.ms(3600);
        check(b.main_times == 1 && !b.r.running() && b.outcome() == "Completed" && std::abs(b.time() - 1.0) < 0.01,
              "recipeMainGrind: by time it grinds the time the caller gives, asked once, 1 s for a recipe of 2 s: " +
                  std::to_string(b.time()));
    }
    {
        Bench b;
        b.main_time = 1.0;
        b.start(Trigger::Api, RoutineRecipe{1, "ByWeight", 18.0});
        b.ms(200);
        check(b.main_times == 0, "and asks it only by time");
    }
    {
        Bench b;
        b.start(Trigger::Api, by_time(2.0));
        b.ms(3100);
        b.post(event::top_pressed);
        b.ms(100);
        b.post(event::top_released);
        b.ms(50);
        check(b.motor && b.runs == 2, "waitForPurgeTrigger: a press under 500 ms is the short purge, a grind by time");
        b.ms(1300);
        b.ms(1100);
        check(!b.r.running() && b.outcome() == "Completed" && std::abs(b.time() - 2.2) < 0.01,
              "the purge of 0.2 s is added to the grind: 2.2 s");
    }
    {
        Bench b;
        b.start(Trigger::Api, by_time(2.0));
        b.ms(3100);
        b.post(event::top_pressed);
        b.ms(600);
        check(b.motor && b.runs == 2, "held 500 ms the purge is a manual grind (\"Do a purge\"), the motor on while held");
        b.ms(400);
        b.post(event::top_released);
        b.ms(1200);
        check(!b.motor && b.r.running(), "let go, it stops, and the purge window opens again");
        b.ms(1100);
        check(b.outcome() == "Completed" && b.time() > 2.45 && b.time() < 2.55, "the held purge's 0.5 s is added: " + std::to_string(b.time()));
    }
    {
        Bench b;
        b.start(Trigger::TopClick, by_time(9.0));
        b.ms(10);
        check(b.motor, "a single click of the top button is the purge tap, whatever the recipe");
        b.ms(1300);
        check(b.r.running() && !b.r.uses_top_button(), "then applyDoseTimeout: no purge window, the dose timeout waited out");
        b.ms(1000);
        check(!b.r.running() && b.outcome() == "Completed" && std::abs(b.time() - 0.2) < 0.01, "and it ends, 0.2 s ground");
    }
    {
        Bench b;
        b.start(Trigger::Api, by_time(3.0));
        b.ms(1000);
        b.post(event::pause);
        b.ms(20);
        check(!b.motor && b.r.pause_state() == PauseState::Paused, "the jog dial's click pauses a grind by time: Paused, the motor off");
        b.ms(2000);
        check(!b.motor && b.r.running(), "and it waits, with no time limit");
        b.post(event::pause);
        b.ms(20);
        check(b.motor && b.r.pause_state() == PauseState::CanPause, "a second click continues it");
        b.ms(2100 + 1000 + 1100);
        check(b.outcome() == "Completed" && std::abs(b.time() - 3.0) < 0.02, "with the rest of its time: 3 s in all, " + std::to_string(b.time()));
    }
    {
        Bench b;
        b.start(Trigger::Api, by_time(3.0));
        b.ms(1000);
        b.post(event::pause);
        b.ms(500);
        b.post(event::home);
        b.ms(1200);
        check(!b.r.running() && b.outcome() == "Interrupted", "Home while paused: Interrupted");
    }
    {
        Bench b;
        b.start(Trigger::PortafilterDetection, RoutineRecipe{2, "ByWeight", 18.0}, true);
        b.ms(500);
        b.post(event::pf_remove);
        b.ms(10);
        check(!b.r.running() && b.outcome() == "NotStarted" && b.runs == 0,
              "a detected recipe waits out a second; the portafilter off within it, nothing grinds");
    }
    {
        Bench b;
        b.start(Trigger::PortafilterDetection, by_time(1.0, 2), true);
        b.ms(999);
        check(b.runs == 0, "and nothing before the second is out");
        b.ms(10);
        check(b.motor, "after it, the recipe grinds");
        b.ms(1000 + 1000 + 3000);
        check(b.r.running() && b.r.uses_top_button(), "after a detected grind the purge window lasts until the portafilter comes off");
        b.post(event::pf_remove);
        b.ms(10);
        check(!b.r.running() && b.outcome() == "Completed", "off, the routine ends, Completed");
    }
    {
        Bench b;
        b.start(Trigger::PortafilterDetection, by_time(3.0, 2), false);
        b.ms(1000);
        b.post(event::pf_remove);
        b.ms(1200);
        check(!b.r.running() && b.outcome() == "Interrupted" && b.time() > 0.9 && b.time() < 1.1,
              "the portafilter off during a grind by time, the break off: Interrupted at 1 s");
    }
    {
        RoutineConfig config;
        config.break_enabled = true, config.break_ms = 2000;
        Bench b(config);
        b.start(Trigger::PortafilterDetection, by_time(3.0, 2), false);
        b.ms(1000);
        b.post(event::pf_remove);
        b.ms(1000);
        check(!b.motor && b.r.running(), "with the break on, the grind waits for the portafilter (\"Wait for PF reinsert\")");
        b.post(event::pf_insert);
        b.ms(20);
        check(b.motor, "back within BreakDuringShot1ms, it continues");
        b.ms(2100 + 1000);
        b.post(event::pf_remove);
        b.ms(10);
        check(b.outcome() == "Completed" && std::abs(b.time() - 3.0) < 0.02, "and completes its 3 s: " + std::to_string(b.time()));
    }
    {
        RoutineConfig config;
        config.break_enabled = true, config.break_ms = 2000;
        Bench b(config);
        b.start(Trigger::PortafilterDetection, by_time(3.0, 2), false);
        b.ms(1000);
        b.post(event::pf_remove);
        b.ms(1900);
        check(b.r.running() && !b.motor, "not back within it:");
        b.ms(200 + 1000);
        check(!b.r.running() && b.outcome() == "Interrupted", "Interrupted (\"No PF detected during break\"), after the dose timeout");
    }
    {
        Bench b;
        b.disc_answer = 1;
        b.reached = false;
        b.start(Trigger::Api, by_time(2.0));
        b.ms(100);
        check(b.r.running() && b.runs == 0 && b.drives == 1, "ensureAgsaCompleted: the discs are driven first, nothing grinds meanwhile");
        b.post(event::agsa_finished);
        b.ms(10);
        check(!b.r.running() && b.outcome() == "NotStarted" && b.runs == 0, "discs that did not get there: NotStarted, nothing ground");
    }
    {
        Bench b;
        b.disc_answer = 1;
        b.start(Trigger::Api, by_time(1.0));
        b.ms(100);
        b.post(event::agsa_finished);
        b.ms(10);
        check(b.motor, "discs that got there: the grind runs");
    }
    {
        Bench b;
        b.start(Trigger::TopLongPress, RoutineRecipe{1, "ByWeight", 18.0});
        b.ms(10);
        check(b.motor, "a long press grinds by hand, whatever the recipe's mode but Manually");
        b.ms(1500);
        b.post(event::top_released);
        b.ms(1100);
        check(b.r.running() && !b.motor, "let go, it stops; then the dose timeout");
        b.ms(1000);
        check(b.outcome() == "Completed" && std::abs(b.time() - 1.51) < 0.02, "Completed, 1.5 s ground: " + std::to_string(b.time()));
    }
    {
        Bench b;
        b.r.set_portafilter_assumed(true);
        b.start(Trigger::TopLongPress, RoutineRecipe{1, "Manually", std::nullopt});
        b.ms(1100);
        check(!b.r.running() && b.outcome() == "NotStarted" && b.runs == 0 &&
                  b.r.take_alerts() == std::vector<std::string>{"PfHolderTouchedAtPurgeGrindStart"},
              "waitForStableWeight: a portafilter assumed on but never recognised in 1 s raises PfHolderTouchedAtPurgeGrindStart");
    }
    {
        Bench b;
        b.start(Trigger::Api, by_time(61.0));
        b.ms(100);
        check(b.runs == 0 && b.r.running(), "a grind by time out of its limits fails in the controller; the dose timeout follows");
        b.ms(1000);
        check(!b.r.running() && b.outcome() == "Failure", "the routine ends a Failure");
    }
    {
        Bench b;
        b.start(Trigger::JogLongPress, RoutineRecipe{1, "ByWeight", 18.0});
        b.ms(10);
        check(!b.r.running() && b.outcome() == "NotStarted", "the jog dial's long press grinds only a recipe by time");
    }
    {
        Bench b;
        b.start(Trigger::Api, RoutineRecipe{1, "ByWeight", 18.0});
        b.ms(500);
        check(b.motor, "a grind by weight runs in the controller");
        b.post(event::externally_aborted);
        b.ms(1100);
        check(!b.r.running() && !b.motor && b.outcome() == "Unknown", "an external abort stops it and ends the routine");
    }
    screen();
}

void detection() {
    PortafilterDetection d;
    std::optional<int> inserted_recipe = -9;
    bool unstable = false;
    int inserts = 0, removes = 0, swaps = 0;
    d.on_inserted = [&](std::optional<int> r, bool u) { inserted_recipe = r, unstable = u, ++inserts; };
    d.on_removed = [&] { ++removes; };
    d.on_fast_swap = [&] { ++swaps; };
    // This grinder's two portafilters [live] 2026-12-03: 609 g for recipe 2, 480 g for recipe 3, each ± 2 g.
    d.set_portafilters({{1, 609000, 2000, 2}, {2, 480000, 2000, 3}}, [](int recipe) { return recipe == 2; });
    long t = 0;
    d.stable_weight(1.0, t);
    d.tick(++t);
    check(inserts == 0, "handleStableWeight: the first stable weight is only the reference");
    d.stable_weight(609.8, ++t);
    check(inserts == 0, "a rise of 150 g or more starts the insertion's check, on the next pass");
    d.tick(++t);
    check(inserts == 1 && inserted_recipe == 2 && d.state() == PortafilterState::Recipe && d.id() == 1,
          "608.8 g is portafilter 1 within its 2 g: state Recipe, recipe 2");
    d.stable_weight(1.2, ++t);
    d.tick(t + 49);
    check(removes == 0, "a fall of 150 g or more: removed after 50 ms, not before");
    d.tick(t + 50);
    check(removes == 1 && d.state() == PortafilterState::None, "and then removed");
    t += 100;
    d.stable_weight(481.0, ++t);
    d.tick(++t);
    check(inserts == 2 && !inserted_recipe && d.state() == PortafilterState::Free, "portafilter 2, its recipe inactive: Free, no recipe");
    d.stable_weight(1.0, ++t);
    d.tick(t += 100);
    d.stable_weight(300.0, ++t);
    d.tick(++t);
    check(inserts == 3 && d.state() == PortafilterState::Unknown, "a weight no portafilter matches: Unknown");
    d.stable_weight(1.0, ++t);
    d.tick(t += 100);
    d.stable_weight(1300.0, ++t);
    d.tick(++t);
    check(inserts == 3, "1300 g is over a portafilter's 1000 g: nothing");
    d.stable_weight(1.0, ++t);
    d.tick(t += 100);
    d.stable_weight(100.0, ++t);
    d.stable_weight(200.0, ++t);
    d.tick(++t);
    check(inserts == 3, "two rises of 100 g are no insertion: only one step of more than 150 g is");

    // A quick swap: the portafilter on, a quick drop and a quick raise, then a stable weight much the same.
    PortafilterDetection s;
    s.on_fast_swap = [&] { ++swaps; };
    s.on_removed = [&] { ++removes; };
    s.set_portafilters({{1, 609000, 2000, 2}}, [](int) { return true; });
    s.stable_weight(1, ++t);
    s.stable_weight(610, ++t);
    s.tick(++t);
    const int removed_before = removes;
    s.quick_drop(++t);
    s.quick_raise(++t);
    s.stable_weight(609.5, ++t);
    s.tick(++t);
    check(removes == removed_before + 1 && swaps == 1, "a quick drop then a quick raise between stable weights: removed, then a fast swap");

    // An insertion that never settles: 3 s assumed.
    PortafilterDetection u;
    int u_inserts = 0;
    u.on_inserted = [&](std::optional<int> r, bool un) { ++u_inserts, unstable = un, inserted_recipe = r; };
    u.unstable_assumed(true, 0);
    u.tick(2999);
    check(u_inserts == 0, "unstablePortaFilterInsertionAssumed: nothing before 3 s");
    u.tick(3000);
    check(u_inserts == 1 && unstable && !inserted_recipe, "held 3 s: portafilterInserted, unstable, no recipe");
    u.unstable_assumed(true, 4000);
    u.stable_weight(500, 4500);
    u.tick(8000);
    check(u_inserts == 1, "a stable weight within the 3 s cancels it");

    // Unreliable, nothing is taken; disabled, every portafilter is Unknown.
    PortafilterDetection q;
    int q_inserts = 0;
    q.on_inserted = [&](std::optional<int>, bool) { ++q_inserts; };
    q.set_portafilters({{1, 609000, 2000, 2}}, [](int) { return true; });
    q.set_reliable(false);
    q.stable_weight(1, 1);
    q.stable_weight(610, 2);
    q.tick(3);
    check(q_inserts == 0, "while the weight is unreliable (grinding), stable weights are not taken");
    q.set_reliable(true);
    q.set_enabled(false);
    q.stable_weight(1, 4);
    q.stable_weight(610, 5);
    q.tick(6);
    check(q_inserts == 1 && q.state() == PortafilterState::Unknown, "with detection off, a portafilter is Unknown");

    PortafilterDetection o;
    o.set_portafilters({{1, 600000, 3000, 2}, {2, 604000, 3000, 3}}, [](int) { return true; });
    o.stable_weight(0, 1);
    o.stable_weight(602, 2);
    o.tick(3);
    check(o.state() == PortafilterState::Overlapping, "within two portafilters' tolerances: Overlapping");

    PortafilterDetection scan;
    bool scan_ok = false;
    double scan_g = 0, progress_g = -1;
    int results = 0;
    scan.on_scan = [&](bool ok, double g) { scan_ok = ok, scan_g = g, ++results; };
    scan.on_scan_progress = [&](double g) { progress_g = g; };
    scan.stable_weight(1, 1);
    scan.start_scan(10);
    check(scan.scanning() && progress_g == 0, "a scan starts at a rise of 0, and says so");
    scan.tick(100000);
    check(scan.scanning() && results == 0, "with nothing put on it waits: its timer starts only at a rise");
    scan.stable_weight(560, 100500);
    check(std::abs(progress_g - 559) < 0.01, "each stable weight says the rise: 559 g");
    scan.tick(102499);
    check(scan.scanning(), "a scan ends 2 s after the rise");
    scan.tick(102500);
    check(!scan.scanning() && scan_ok && std::abs(scan_g - 559) < 0.01, "with the rise as the new portafilter's weight, 559 g");
    scan.stable_weight(1, 103000);
    scan.start_scan(103001);
    scan.stable_weight(1201, 103500);
    scan.tick(105500);
    check(!scan.scanning() && !scan_ok && results == 2, "a rise of 1200 g is no portafilter: the scan fails");
    scan.stable_weight(1, 106000);
    scan.start_scan(106001);
    scan.stable_weight(500, 106500);
    scan.stop_scan();
    scan.tick(200000);
    check(!scan.scanning() && results == 2, "a scan stopped gives no result after");
}

}  // namespace

int main() {
    routine();
    detection();
    return failures ? 1 : 0;
}
