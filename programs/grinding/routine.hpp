// The grinding routine: the stock's GrindingService, the layer above the grinding controller that turns the buttons,
// the portafilter and the discs into grinds [my decision, 2026-12-03: the grinding logic is the stock's]. Read from
// libNgxUi.so (the decompiled stock's application/by-namespace/GrindingService.c) [firmware]; the addresses named
// below are its decompiled headings. The stock writes it as C++20 coroutines, each wait a co_await on a queue of
// events; ours is written the same way, so that each function here reads as its namesake there.
//
// Where the stock's notes (grinding.md 7, grinding-2.md 5) differ from the code, this follows the code: a single
// click of the top button is the purge, not a recipe's grind; applyDoseTimeout waits out the dose timeout and nothing
// else; a portafilter matches on its own tolerance.
//
// It owns no hardware and no clock: the caller gives it the controller's events and the time (tick), and it asks
// the caller, through its hooks, to start and stop grinds and to drive the discs.
#pragma once

#include <coroutine>
#include <cstdint>
#include <exception>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "controller.hpp"

namespace coffee {

// GrindingService::RoutineEvent, the stock's bits [firmware] grinding.md 0, confirmed in the handlers.
namespace event {
constexpr unsigned abort = 0x1, timeout = 0x2, top_pressed = 0x4, top_released = 0x8, grind_stopped = 0x10,
                   motor_started = 0x20, motor_stopped = 0x40, pf_switch_pressed = 0x80, pf_switch_released = 0x100,
                   pf_insert = 0x200, pf_remove = 0x400, agsa_finished = 0x800, grind_failed = 0x1000,
                   hopper_locked = 0x2000, grind_available = 0x4000, pause = 0x8000, home = 0x10000,
                   externally_aborted = 0x20000;
}

// GrindOutcome, Trigger and PauseState, the stock's numbers [firmware]. Api is ours: a grind asked over the socket,
// with no button and no portafilter behind it.
enum class Outcome { NotStarted = 0, Unknown = 1, Failure = 2, Interrupted = 3, Completed = 4 };
enum class Trigger { TopClick = 0, TopLongPress = 1, PortafilterSwitch = 2, PortafilterDetection = 3, JogLongPress = 4, Api = 100 };
enum class PauseState { NoPause = 0, CanPause = 1, Paused = 2 };
const char* name(Outcome o);
const char* name(Trigger t);
const char* name(PauseState p);

// What the routine needs of a recipe. Index 0 is a grind with no recipe of the database behind it (ours, Api).
struct RoutineRecipe {
    int index = 0;
    std::string mode;            // "ByWeight", "ByTime", "Manually", as the stock's recipes say
    std::optional<double> amount;  // g by weight, s by time; none: the purge
};

struct GrindResult {
    Outcome outcome = Outcome::NotStarted;
    double time_s = 0;    // the motor's time, summed over a paused grind's parts
    double weight_g = 0;  // the weight ground
    unsigned ended_by = 0;  // the event that ended a grind early, 0 when none did
};

struct RoutineConfig {
    int dose_timeout_ms = 1000;  // Grinding.DoseTimeout1ms: its default 1000, read clamped to 0..60000 [firmware]
    double purge_s = 0.2;        // Grinding.PurgeValueMs
    bool break_enabled = false;  // Grinding.BreakFunctionEnabled: its default is the variant's [open]; ours off
    int break_ms = 0;            // Grinding.BreakDuringShot1ms
    int purge_long_press_ms = 500;  // waitForPurgeTrigger: held this long, the purge is a manual grind [firmware]
    int detected_settle_ms = 1000;  // fullGrind, trigger 3: a detected recipe waits out this much from its trigger
    int stable_wait_ms = 1000;      // waitForStableWeight [firmware]
    // ConfigManager::manualGrindDisplaysWeightNotTime (Grinding.ManualGrind.DisplayedVariable "weight", the load
    // cell in use): a manual grind's progress is its weight; snapWeightToTarget (Grinding.Gbw.SnapWeightToTarget,
    // default true): a weight within 0.5 g of its target shows the target.
    bool manual_shows_weight = false;
    bool snap_weight = true;
};

struct RoutineHooks {
    std::function<bool(double seconds, bool purge)> start_gbt;  // purge: the purge, a grind by time of its own
    std::function<bool(double grams)> start_gbw;
    std::function<bool()> start_manual;
    std::function<void()> grind_stop;          // GrindController::stop
    std::function<bool()> grind_available;     // the controller idle
    std::function<GrindResult()> grind_so_far;  // the time and weight of the grind that runs or ran last
    // ensureAgsaCompleted: 0 the discs are where the recipe wants them, 1 a move started (agsa_finished follows),
    // -1 they cannot get there; discs_reached says, after agsa_finished, whether they did.
    std::function<int(const RoutineRecipe&)> drive_discs;
    std::function<bool()> discs_reached;
    // recipeMainGrind, by time: the seconds to grind for the recipe, read when its main grind begins, after the discs'
    // drive (Recipe::getTime, or GrindTimeAdjustmentService::adjustTime of it); none: its amount.
    std::function<double(const RoutineRecipe&)> main_time;
    // The controller's progress, its time and its weights, as the grind screen's progress reads them.
    std::function<GrindController::Live()> live;
};

// A coroutine of the routine, returning T to whoever awaits it.
template <class T>
class Task {
public:
    struct promise_type {
        T value{};
        std::coroutine_handle<> continuation;
        Task get_return_object() { return Task{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() noexcept { return {}; }
        struct Final {
            bool await_ready() noexcept { return false; }
            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept {
                const auto c = h.promise().continuation;
                return c ? c : std::noop_coroutine();
            }
            void await_resume() noexcept {}
        };
        Final final_suspend() noexcept { return {}; }
        void return_value(T v) { value = std::move(v); }
        void unhandled_exception() { std::terminate(); }
    };
    explicit Task(std::coroutine_handle<promise_type> h) : h_(h) {}
    Task(Task&& o) noexcept : h_(std::exchange(o.h_, {})) {}
    Task& operator=(Task&& o) noexcept {
        if (this != &o) {
            if (h_) h_.destroy();
            h_ = std::exchange(o.h_, {});
        }
        return *this;
    }
    Task(const Task&) = delete;
    ~Task() {
        if (h_) h_.destroy();
    }
    bool await_ready() { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> c) {
        h_.promise().continuation = c;
        return h_;
    }
    T await_resume() { return std::move(h_.promise().value); }
    std::coroutine_handle<promise_type> handle() const { return h_; }

private:
    std::coroutine_handle<promise_type> h_;
};

class Routine {
public:
    Routine(RoutineConfig config, RoutineHooks hooks) : config_(config), hooks_(std::move(hooks)) {}
    // New settings, taken from the next wait on, as the stock reads ConfigManager at each use [firmware].
    void set_config(RoutineConfig config) { config_ = config; }
    ~Routine();

    // startRoutine: refused while one runs ("rejected - routine state not null"). `detected`: the recipe came from the
    // portafilter's detection. `now_ms` is the caller's clock, as tick's.
    bool start(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected, long now_ms);
    bool running() const { return top_.has_value(); }
    // One event, queued; pump() gives the queue to the waits, each event to the wait that takes it, and drops one that
    // no wait takes, as the stock's queue does. The caller pumps where it is safe for the routine to call its hooks:
    // never from inside the controller.
    void post(unsigned event) { queue_.push_back(event); }
    void pump();
    // The time, for the waits that end in a timeout; it pumps too.
    void tick(long now_ms);
    int recipe_index() const { return recipe_index_; }
    Trigger trigger() const { return trigger_; }

    PauseState pause_state() const { return pause_; }
    // What the grind screen shows (GrindScreen.qml) [firmware]: the signals grindingStarted and grindingFinished,
    // counted, so that a screen that asks now and then misses none; the screen's state after the last start,
    // "grinding", "succeeded" (grindingSucceeded) or "failed" (grindingFailed); GrindingService::progress, per
    // mille, and progressValue, its raw value (ms or mg) and its unit ("s", "g"; "" before any).
    nlohmann::json screen() const;
    bool uses_top_button() const { return use_top_button_; }
    // The flag waitForStableWeight reads (+0xb0): a quick raise sets it, a quick drop clears it.
    void set_portafilter_assumed(bool on) { pf_assumed_ = on; }
    // Alerts the routine raised, by the stock's names; taken by the caller.
    std::vector<std::string> take_alerts() { return std::exchange(alerts_, {}); }
    // Called once at the end of each routine.
    std::function<void(const nlohmann::json&)> on_finished;
    std::vector<std::string> log;

private:
    // A wait: the events in `filter` end it with that event; one in `abort` ends it with event::abort; a time of 0 or
    // more ends it with event::timeout after that many milliseconds.
    struct Wait {
        Routine* r;
        unsigned filter, abort;
        long timeout_ms;
        bool await_ready() const noexcept { return false; }
        void await_suspend(std::coroutine_handle<> h) noexcept;
        unsigned await_resume() const noexcept { return r->taken_; }
    };
    Wait wait(unsigned filter, unsigned abort, long timeout_ms = -1) { return Wait{this, filter, abort, timeout_ms}; }

    Task<GrindResult> run_grinding(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected, long started_ms);
    Task<GrindResult> full_grind(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected, long started_ms);
    Task<bool> ensure_agsa(unsigned abort, std::optional<RoutineRecipe> recipe);
    Task<GrindResult> recipe_grind(unsigned abort, RoutineRecipe recipe, unsigned start, unsigned stop, unsigned remove, bool wait_top);
    Task<GrindResult> recipe_main_grind(unsigned abort, RoutineRecipe recipe, unsigned start, unsigned stop, bool wait_top);
    Task<GrindResult> grind_by_weight(unsigned abort, double grams);
    Task<GrindResult> grind_by_time(unsigned abort, double seconds, double offset_s, double offset_g, bool purge = false,
                                    int offset_permille = 0);
    Task<GrindResult> grind_by_time_with_break(unsigned abort, double seconds, unsigned break_event, unsigned continue_event);
    Task<GrindResult> manual_grind(unsigned abort, unsigned stop, double offset_s, double offset_g);
    Task<bool> wait_grind_available(unsigned abort);
    Task<bool> apply_dose_timeout(unsigned abort);
    Task<int> wait_for_purge_trigger(unsigned abort, unsigned stop);
    Task<GrindResult> post_grind_phase(unsigned abort, double time_s, double weight_g, unsigned remove);
    Task<int> wait_for_stable_weight(unsigned abort);
    // GrindingService::Progress (GrindingService.c 0x365b60 to 0x366d60) and its setters, setProgressState (by the
    // recipe's mode: a weight by weight, or by hand showing weight; else a time) and setProgressStateForWeight.
    struct Progress {
        int show = 0;      // ShowProgress: 1 the controller's progress over the base, 2 all of it, else the base
        int kind = 0;      // 1 time, 2 weight, 0 none yet
        bool add = false;  // the controller's time or weight added to the base
        long time_ms = 0, weight_mg = 0, target_mg = 0;
        bool snap = false;
        int permille = 0;
    };
    void set_progress(int show, bool add, long time_ms, long weight_mg, int permille);
    void set_progress_for_weight(int show, bool add, long target_mg, long base_mg);
    int progress_permille() const;
    GrindController::Live live() const { return hooks_.live ? hooks_.live() : GrindController::Live{}; }
    void grinding_started();
    void grinding_succeeded();
    void grinding_failed(const GrindResult& r);
    void resume(unsigned taken);
    void settle();
    void say(const std::string& line);

    RoutineConfig config_;
    RoutineHooks hooks_;
    std::optional<Task<GrindResult>> top_;
    std::coroutine_handle<> waiter_;
    unsigned filter_ = 0, abort_ = 0, taken_ = 0, aborted_by_ = 0;
    long deadline_ms_ = -1, now_ms_ = 0;
    std::vector<unsigned> queue_;
    bool pumping_ = false;
    nlohmann::json result_;
    PauseState pause_ = PauseState::NoPause;
    bool use_top_button_ = false;
    bool pf_assumed_ = false;
    Trigger trigger_ = Trigger::Api;
    int recipe_index_ = 0;
    std::vector<std::string> alerts_;
    Progress progress_;
    std::string mode_;  // the mode of the recipe the progress is shown for; "" none, a time
    long started_ = 0, finished_ = 0;
    std::string screen_state_ = "grinding";
};

}  // namespace coffee
