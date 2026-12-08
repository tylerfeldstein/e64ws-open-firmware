#include "routine.hpp"

#include <algorithm>
#include <cmath>

namespace coffee {

using namespace event;

namespace {

// fullGrind's abort mask: Home and an external abort end every wait [firmware] (GrindingService.c, fullGrind).
constexpr unsigned full_grind_abort = home | externally_aborted;
// recipeGrind adds a failed grind and the hopper's lock to it.
constexpr unsigned grind_abort = grind_failed | hopper_locked;

// waitForPurgeTrigger's answers, PurgeTrigger's order [firmware] grinding.md 0.
enum Purge { purge_unknown = 0, purge_stopped = 1, purge_long = 2, purge_short = 3 };

double ms(double s) { return std::round(s * 1000) / 1000; }
long mls(double s) { return std::lround(s * 1000); }  // seconds or grams to ms or mg

}  // namespace

const char* name(Outcome o) {
    switch (o) {
        case Outcome::NotStarted: return "NotStarted";
        case Outcome::Unknown: return "Unknown";
        case Outcome::Failure: return "Failure";
        case Outcome::Interrupted: return "Interrupted";
        case Outcome::Completed: return "Completed";
    }
    return "?";
}

const char* name(Trigger t) {
    switch (t) {
        case Trigger::TopClick: return "MainScreenTopButtonSingleClick";
        case Trigger::TopLongPress: return "MainScreenTopButtonLongpress";
        case Trigger::PortafilterSwitch: return "PortafilterSwitch";
        case Trigger::PortafilterDetection: return "PortafilterDetection";
        case Trigger::JogLongPress: return "MainScreenJogDialLongpress";
        case Trigger::Api: return "Api";
    }
    return "?";
}

const char* name(PauseState p) {
    switch (p) {
        case PauseState::NoPause: return "NoPause";
        case PauseState::CanPause: return "CanPause";
        case PauseState::Paused: return "Paused";
    }
    return "?";
}

Routine::~Routine() { top_.reset(); }

// setProgressState @0x366b34: a weight when the recipe is by weight, or by hand with the weight shown and the load cell
// in use; else a time (Progress::setProgressStateForTime @0x366ad8).
void Routine::set_progress(int show, bool add, long time_ms, long weight_mg, int permille) {
    if (mode_ == "ByWeight" || (mode_ == "Manually" && config_.manual_shows_weight)) {
        // Progress::setProgressStateForWeight straight, with no target to snap to [inferred: its arguments are not
        // legible in the decompiled code].
        progress_.kind = 2, progress_.show = show, progress_.add = add, progress_.weight_mg = weight_mg, progress_.snap = false;
        return;
    }
    progress_.kind = 1, progress_.show = show, progress_.add = add, progress_.time_ms = time_ms, progress_.permille = permille;
}

// GrindingService::setProgressStateForWeight @0x366c08: the target given to snap to only with snapWeightToTarget.
void Routine::set_progress_for_weight(int show, bool add, long target_mg, long base_mg) {
    progress_.kind = 2, progress_.show = show, progress_.add = add, progress_.weight_mg = base_mg;
    progress_.target_mg = target_mg, progress_.snap = config_.snap_weight;
}

// Progress::progress @0x366c68.
int Routine::progress_permille() const {
    if (progress_.show == 1) return std::max(0, live().permille) * (1000 - progress_.permille) / 1000 + progress_.permille;
    if (progress_.show == 2) return 1000;
    return progress_.permille;
}

// Progress::progressValueTime @0x366cd8, progressValueWeight @0x366d08, progressValue @0x366d60.
nlohmann::json Routine::screen() const {
    nlohmann::json j = {{"started", started_}, {"finished", finished_}, {"state", screen_state_}, {"progress", progress_permille()}};
    if (progress_.kind == 1) {
        j["value"] = progress_.time_ms + (progress_.add ? live().time_ms : 0);
        j["unit"] = "s";
    } else if (progress_.kind == 2) {
        long w = progress_.weight_mg + (progress_.add ? live().weight_mg : 0);
        if (progress_.snap && std::labs(w - progress_.target_mg) < 500) w = progress_.target_mg;
        j["value"] = std::max(0L, w);
        j["unit"] = "g";
    } else {
        j["value"] = 0;
        j["unit"] = "";
    }
    return j;
}

void Routine::grinding_started() {
    ++started_;
    screen_state_ = "grinding";
    say("grindingStarted");
}

void Routine::grinding_succeeded() {
    screen_state_ = "succeeded";
    say("grindingSucceeded");
}

// fullGrind's and recipeGrind's test (GrindingService.c 16700 ff.): a grind that failed or was interrupted, or that a
// failure of the controller or the hopper ended, emits grindingFailed; one the user aborted does not.
void Routine::grinding_failed(const GrindResult& r) {
    if (r.outcome != Outcome::Failure && r.outcome != Outcome::Interrupted) return;
    screen_state_ = "failed";
    say(std::string("grindingFailed: ") + name(r.outcome));
}

void Routine::say(const std::string& line) {
    log.push_back(line);
    if (log.size() > 200) log.erase(log.begin());
}

void Routine::Wait::await_suspend(std::coroutine_handle<> h) noexcept {
    r->waiter_ = h;
    r->filter_ = filter;
    r->abort_ = abort;
    r->deadline_ms_ = timeout_ms >= 0 ? r->now_ms_ + timeout_ms : -1;
}

bool Routine::start(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected, long now_ms) {
    if (top_) return false;  // "rejected - routine state not null"
    now_ms_ = now_ms;
    trigger_ = trigger;
    recipe_index_ = recipe ? recipe->index : 0;
    result_ = nullptr;
    queue_.clear();
    say(std::string("start: trigger = ") + name(trigger) + ", recipe = " + std::to_string(recipe_index_));
    top_.emplace(run_grinding(trigger, std::move(recipe), detected, now_ms));
    pumping_ = true;
    top_->handle().resume();
    pumping_ = false;
    settle();
    pump();
    return true;
}

void Routine::resume(unsigned taken) {
    taken_ = taken;
    deadline_ms_ = -1;
    const auto h = std::exchange(waiter_, {});
    h.resume();
    settle();
}

void Routine::settle() {
    if (!top_ || !top_->handle().done()) return;
    const GrindResult r = top_->handle().promise().value;
    top_.reset();
    waiter_ = {};
    pause_ = PauseState::NoPause;
    use_top_button_ = false;
    ++finished_;  // runGrinding's grindingFinished
    result_ = {{"trigger", name(trigger_)}, {"recipe", recipe_index_}, {"outcome", name(r.outcome)},
               {"successful", r.outcome == Outcome::Completed}, {"time_s", ms(r.time_s)}, {"weight_g", ms(r.weight_g)}};
    say("finished: " + result_.dump());
    if (on_finished) on_finished(result_);
}

void Routine::pump() {
    if (pumping_) return;
    pumping_ = true;
    for (std::size_t i = 0; i < queue_.size(); ++i) {
        const unsigned e = queue_[i];
        if (!waiter_) continue;
        if (e & filter_) {
            resume(e);
        } else if (e & abort_) {
            aborted_by_ = e;
            resume(event::abort);
        }
    }
    queue_.clear();
    pumping_ = false;
}

void Routine::tick(long now_ms) {
    now_ms_ = now_ms;
    pump();
    if (waiter_ && deadline_ms_ >= 0 && now_ms_ >= deadline_ms_ && !pumping_) {
        pumping_ = true;
        resume(timeout);
        pumping_ = false;
        pump();
    }
}

// runGrinding: the routine, and its one result (GrindingService.c, runGrinding).
Task<GrindResult> Routine::run_grinding(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected, long started_ms) {
    const GrindResult r = co_await full_grind(trigger, std::move(recipe), detected, started_ms);
    co_return r;
}

// fullGrind, by trigger [firmware] (GrindingService.c heading 16328). Each path drives the discs first.
Task<GrindResult> Routine::full_grind(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected, long started_ms) {
    unsigned abort = full_grind_abort;
    if (!co_await ensure_agsa(abort, recipe)) co_return GrindResult{};
    switch (trigger) {
        case Trigger::TopClick: {
            // A single click is the purge tap: a grind by time of Grinding.PurgeValueMs, with no recipe.
            recipe_index_ = 0;
            mode_.clear();
            set_progress(0, false, 0, 0, 0);
            grinding_started();
            const GrindResult r = co_await grind_by_time(abort | grind_abort, config_.purge_s, 0, 0, true);
            grinding_failed(r);
            co_await apply_dose_timeout(full_grind_abort);
            co_return r;
        }
        case Trigger::TopLongPress: {
            abort |= top_released;
            int s = 2;
            if (recipe && recipe->mode == "Manually") s = co_await wait_for_stable_weight(abort);
            if (s == 1) {
                // doManualGrindStartedByLongPress @0x374710 [firmware; read in part].
                const unsigned a = abort | grind_abort | pf_remove;
                mode_ = recipe->mode;
                set_progress(0, false, 0, 0, 0);
                grinding_started();
                const GrindResult r = co_await manual_grind(a, top_released, 0, 0);
                if (r.outcome == Outcome::Completed) {
                    const GrindResult p = co_await post_grind_phase(a, r.time_s, r.weight_g, pf_remove);
                    grinding_failed(p);
                    co_return p;
                }
                grinding_failed(r);
                if (r.outcome == Outcome::Failure) co_await wait(pf_remove, a);
                co_await apply_dose_timeout(full_grind_abort);
                co_return r;
            }
            if (s == 2) {
                recipe_index_ = 0;  // a manual grind with no recipe
                mode_.clear();
                set_progress(0, false, 0, 0, 0);
                grinding_started();
                const GrindResult r = co_await manual_grind(abort | grind_abort, top_released, 0, 0);
                grinding_failed(r);
                co_await apply_dose_timeout(full_grind_abort);
                co_return r;
            }
            if (s == 3) alerts_.push_back("PfHolderTouchedAtPurgeGrindStart");
            co_return GrindResult{};
        }
        case Trigger::PortafilterDetection: {
            if (!recipe) co_return GrindResult{};
            if (detected) {
                // A detected recipe waits out the rest of a second from its trigger; a removal or an abort cancels.
                const long left = config_.detected_settle_ms - (now_ms_ - started_ms);
                if (left > 0 && co_await wait(0, abort | pf_remove, left) != timeout) co_return GrindResult{};
            }
            co_return co_await recipe_grind(abort, *recipe, pf_insert, pf_remove, pf_remove, true);
        }
        case Trigger::PortafilterSwitch:
            if (!recipe) co_return GrindResult{};
            co_return co_await recipe_grind(abort, *recipe, pf_switch_pressed, pf_switch_released, pf_switch_released, true);
        case Trigger::JogLongPress:
            if (!recipe || recipe->mode != "ByTime") co_return GrindResult{};
            co_return co_await recipe_grind(abort, *recipe, 0, 0, 0, true);
        case Trigger::Api:
            if (!recipe) co_return GrindResult{};
            co_return co_await recipe_grind(abort, *recipe, 0, 0, 0, false);
    }
    co_return GrindResult{};
}

// ensureAgsaCompleted: the discs to the recipe's distance before anything grinds (grinding-2.md 5.2).
Task<bool> Routine::ensure_agsa(unsigned abort, std::optional<RoutineRecipe> recipe) {
    if (!recipe || !hooks_.drive_discs) co_return true;
    const int d = hooks_.drive_discs(*recipe);
    if (d == 0) co_return true;
    if (d < 0) co_return false;
    if (co_await wait(agsa_finished, abort) != agsa_finished) co_return false;
    co_return hooks_.discs_reached();
}

// recipeGrind (heading 15415): the main grind, then the purge's window when it completed; else, once the portafilter
// is off, the dose timeout.
Task<GrindResult> Routine::recipe_grind(unsigned abort, RoutineRecipe recipe, unsigned start, unsigned stop, unsigned remove, bool wait_top) {
    abort |= grind_abort | remove;
    mode_ = recipe.mode;
    const GrindResult r = co_await recipe_main_grind(abort, recipe, start, stop, wait_top);
    if (r.outcome == Outcome::Completed) {
        const GrindResult p = co_await post_grind_phase(abort, r.time_s, r.weight_g, remove);
        grinding_failed(p);
        co_return p;
    }
    grinding_failed(r);
    // The portafilter off before the dose timeout; not waited for when its removal ended the grind [inferred].
    if (remove && r.ended_by != remove) co_await wait(remove, abort);
    co_await apply_dose_timeout(full_grind_abort);
    co_return r;
}

// recipeMainGrind: by the recipe's mode. A recipe with no amount, but by hand, is the purge.
Task<GrindResult> Routine::recipe_main_grind(unsigned abort, RoutineRecipe recipe, unsigned start, unsigned stop, bool wait_top) {
    // Its progress, nothing yet, and grindingStarted (@0x3780ac ff.): by weight the target to snap to.
    if (recipe.mode == "ByWeight" && recipe.amount) set_progress_for_weight(0, false, mls(*recipe.amount), 0);
    else set_progress(0, false, 0, 0, 0);
    grinding_started();
    if (recipe.mode == "Manually") {
        // The stock waits for the top button first (waitForTopButton, not read in full) [open].
        if (wait_top && co_await wait(top_pressed, abort) != top_pressed) co_return GrindResult{Outcome::Unknown};
        co_return co_await manual_grind(abort, top_released | stop, 0, 0);
    }
    if (!recipe.amount) co_return co_await grind_by_time(abort, config_.purge_s, 0, 0, true);
    if (recipe.mode == "ByWeight") {
        if (!co_await wait_grind_available(abort)) co_return GrindResult{Outcome::Interrupted};
        co_return co_await grind_by_weight(abort, *recipe.amount);
    }
    if (recipe.mode == "ByTime") {
        const double seconds = hooks_.main_time ? hooks_.main_time(recipe) : *recipe.amount;
        co_return co_await grind_by_time_with_break(abort, seconds, stop, start);
    }
    co_return GrindResult{};
}

// grindByWeight: the motor started, stopped, and the controller done; a failure of the controller is a Failure.
Task<GrindResult> Routine::grind_by_weight(unsigned abort, double grams) {
    if (!hooks_.start_gbw(grams)) co_return GrindResult{Outcome::Failure};
    set_progress_for_weight(1, true, mls(grams), 0);
    for (const unsigned e : {motor_started, motor_stopped, grind_stopped}) {
        if (co_await wait(e, abort) != e) {
            const unsigned by = aborted_by_;
            hooks_.grind_stop();
            GrindResult r = hooks_.grind_so_far();
            r.outcome = by == grind_failed ? Outcome::Failure : Outcome::Unknown;
            r.ended_by = by;
            co_return r;
        }
    }
    GrindResult r = hooks_.grind_so_far();
    r.outcome = Outcome::Completed;
    set_progress_for_weight(2, false, mls(grams), std::max(0L, live().grinded_mg));
    grinding_succeeded();
    co_return r;
}

// grindByTime @0x369730: the same three events; an abort stops the grind and gives its time so far. Its time and
// weight are added to what came before (a paused grind's parts) [inferred].
Task<GrindResult> Routine::grind_by_time(unsigned abort, double seconds, double offset_s, double offset_g, bool purge,
                                         int offset_permille) {
    if (!hooks_.start_gbt(seconds, purge)) co_return GrindResult{Outcome::Failure, offset_s, offset_g};
    // Its progress over what came before (@0x36a2a0); kept where it got to once the motor stopped (@0x36a3f0); all of
    // it, with the grinded weight, when it succeeded (@0x36a4c0).
    set_progress(1, true, mls(offset_s), mls(offset_g), offset_permille);
    Outcome outcome = Outcome::Completed;
    unsigned by = 0;
    for (const unsigned e : {motor_started, motor_stopped, grind_stopped}) {
        if (co_await wait(e, abort) != e) {
            by = aborted_by_;
            hooks_.grind_stop();
            outcome = by == grind_failed ? Outcome::Failure : Outcome::Unknown;
            break;
        }
    }
    GrindResult r = hooks_.grind_so_far();
    const GrindController::Live l = live();
    set_progress(0, false, l.time_ms + mls(offset_s), l.weight_mg + mls(offset_g), progress_permille());
    if (outcome == Outcome::Completed) {
        set_progress(2, false, l.time_ms + mls(offset_s), std::max(0L, l.grinded_mg) + mls(offset_g), 0);
        grinding_succeeded();
    }
    co_return GrindResult{outcome, offset_s + r.time_s, offset_g + r.weight_g, by};
}

// grindByTimeWithBreak (heading 13489): a grind by time that the pause button (the jog dial's click) pauses and a
// second click continues, and that the break, with Grinding.BreakFunctionEnabled, holds until the portafilter is back.
Task<GrindResult> Routine::grind_by_time_with_break(unsigned abort, double seconds, unsigned break_event, unsigned continue_event) {
    double elapsed = 0, weight = 0;
    int permille = 0;
    for (;;) {
        pause_ = PauseState::CanPause;
        GrindResult r = co_await grind_by_time(abort | break_event | pause, seconds - elapsed, elapsed, weight, false, permille);
        permille = progress_permille();
        pause_ = PauseState::NoPause;
        if (r.outcome != Outcome::Unknown && r.outcome != Outcome::Interrupted) co_return r;
        if (break_event && r.ended_by == break_event) {
            if (!config_.break_enabled) co_return GrindResult{Outcome::Interrupted, r.time_s, r.weight_g, break_event};
            // waitForContinueInBreak @0x36f630: the portafilter back within Grinding.BreakDuringShot1ms.
            say("Wait for PF reinsert");
            if (co_await wait(continue_event, abort & ~pf_remove, config_.break_ms) != continue_event) {
                say("No PF detected during break");
                co_return GrindResult{Outcome::Interrupted, r.time_s, r.weight_g, break_event};
            }
        } else if (r.ended_by == pause) {
            // waitForContinueInPause @0x36ac18: Paused until the pause button again, with no time limit.
            pause_ = PauseState::Paused;
            const unsigned e = co_await wait(pause, abort);
            pause_ = PauseState::NoPause;
            if (e != pause) co_return GrindResult{Outcome::Interrupted, r.time_s, r.weight_g};
        } else {
            co_return r;
        }
        if (!co_await wait_grind_available(abort)) {
            say("Failed to continue");
            co_return GrindResult{Outcome::Failure, r.time_s, r.weight_g};
        }
        elapsed = r.time_s;
        weight = r.weight_g;
        if (elapsed >= seconds) co_return GrindResult{Outcome::Completed, elapsed, weight};
    }
}

// manualGrind: the motor until `stop` (the top button let go) or the controller's own end; its internals were not
// read in full [open]: ours stops the controller on `stop` and waits for it to finish.
Task<GrindResult> Routine::manual_grind(unsigned abort, unsigned stop, double offset_s, double offset_g) {
    if (!hooks_.start_manual()) co_return GrindResult{Outcome::Failure, offset_s, offset_g};
    Outcome outcome = Outcome::Completed;
    unsigned by = 0;
    unsigned e = co_await wait(motor_started, abort);
    if (e == motor_started) {
        // All of the circle while it runs, its time from the motor's start over what came before (@0x36cdf0).
        set_progress(2, true, mls(offset_s) - live().time_ms, mls(offset_g), 0);
        e = co_await wait(stop | grind_stopped, abort);
        if (e != grind_stopped && e != event::abort) {
            hooks_.grind_stop();
            e = co_await wait(grind_stopped, abort);
        }
    }
    if (e == event::abort) {
        by = aborted_by_;
        hooks_.grind_stop();
        outcome = by == grind_failed ? Outcome::Failure : Outcome::Unknown;
    }
    GrindResult r = hooks_.grind_so_far();
    if (outcome == Outcome::Completed) {
        const GrindController::Live l = live();
        set_progress(2, false, l.time_ms + mls(offset_s), std::max(0L, l.grinded_mg) + mls(offset_g), 0);
        grinding_succeeded();
    }
    co_return GrindResult{outcome, offset_s + r.time_s, offset_g + r.weight_g, by};
}

Task<bool> Routine::wait_grind_available(unsigned abort) {
    if (hooks_.grind_available()) co_return true;
    co_return co_await wait(grind_available, abort) == grind_available;
}

// applyDoseTimeout @0x3702b8: Grinding.DoseTimeout1ms, waited out; only Home or an external abort ends it early.
Task<bool> Routine::apply_dose_timeout(unsigned abort) {
    co_return co_await wait(0, abort, config_.dose_timeout_ms) == timeout;
}

// waitForPurgeTrigger @0x37088c: the top button pressed within the dose timeout (or, with a removal to wait for,
// before the portafilter comes off), and held 500 ms or more a long press.
Task<int> Routine::wait_for_purge_trigger(unsigned abort, unsigned stop) {
    use_top_button_ = true;
    const unsigned e = stop ? co_await wait(stop | top_pressed, abort) : co_await wait(top_pressed, abort, config_.dose_timeout_ms);
    use_top_button_ = false;
    if (e != top_pressed) {
        say(e == timeout ? "timeout event happened" : "No trigger for purge.");
        co_return purge_unknown;
    }
    use_top_button_ = true;
    const unsigned e2 = co_await wait(top_released | stop, abort, config_.purge_long_press_ms);
    use_top_button_ = false;
    if (e2 == event::abort || (stop && e2 == stop)) co_return purge_unknown;
    co_return e2 == timeout ? purge_long : purge_short;
}

// postGrindPhase: a purge for each press, until no press comes.
Task<GrindResult> Routine::post_grind_phase(unsigned abort, double time_s, double weight_g, unsigned remove) {
    for (;;) {
        const int p = co_await wait_for_purge_trigger(abort, remove);
        if (p == purge_unknown || p == purge_stopped) co_return GrindResult{Outcome::Completed, time_s, weight_g};
        if (!co_await wait_grind_available(abort)) {
            say("Failed to start purge");
            co_return GrindResult{Outcome::Interrupted, time_s, weight_g};
        }
        say(p == purge_long ? "Do a purge" : "purge");
        const GrindResult r = p == purge_long ? co_await manual_grind(abort, top_released, time_s, weight_g)
                                              : co_await grind_by_time(abort, config_.purge_s, time_s, weight_g, true);
        time_s = r.time_s;
        weight_g = r.weight_g;
        if (r.outcome != Outcome::Completed) co_return r;
    }
}

// waitForStableWeight @0x37276c: with a portafilter assumed on (a quick raise), up to a second for its insertion.
// 0 aborted, 1 inserted, 2 no portafilter, 3 still assumed but never recognised.
Task<int> Routine::wait_for_stable_weight(unsigned abort) {
    if (!pf_assumed_) co_return 2;
    const unsigned e = co_await wait(pf_insert, abort, config_.stable_wait_ms);
    if (e == event::abort) co_return 0;
    if (e == pf_insert) co_return 1;
    co_return pf_assumed_ ? 3 : 2;
}

}  // namespace coffee
