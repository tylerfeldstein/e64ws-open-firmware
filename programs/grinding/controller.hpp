// The grinding controller: the stock's GrindDriver::GrindController, carried into ours state for state [my decision,
// 2026-12-03: the grinding logic is the stock's]. Its source is the decompiled stock's notes/grinding.md (0, 1, 2,
// 3, 8) and grinding-2.md, read from libNgxUi.so; each state below names the stock's number. It is stepped once for
// each value of the converter, as the stock's processAdcValue is, through the stock's weighing (weigh.hpp), and
// counts time in values, as the stock counts samples.
//
// Here: grind by weight (states 20 to 24) with its overshoot learnt, grind by time (15 to 19), manual grinding (10 to
// 14) and the purge, which the stock runs as a grind by time of Grinding.PurgeValueMs. The stock's logging phases
// (13, 18, 23) follow gbwLoggingEnabled, which is off on this grinder [live] HsgConfig.json, so they are never entered.
#pragma once

#include <functional>
#include <string>

#include <nlohmann/json.hpp>

#include "weigh.hpp"

namespace coffee {

// AbstractGrindController::GrindState, the stock's numbers [certain] grinding.md 0.
enum class GrindState {
    Idle = 0,
    ManualStartGrind = 10, ManualGrind = 11, ManualPostGrind = 12, ManualPostLogPhase = 13, ManualGrindFinished = 14,
    GbtStartGrind = 15, GbtGrind = 16, GbtPostGrind = 17, GbtPostLogPhase = 18, GbtGrindFinished = 19,
    GbwWaitStableWeight = 20, GbwGrind = 21, GbwPostGrind = 22, GbwPostLogPhase = 23, GbwGrindFinished = 24,
};
const char* name(GrindState state);

// FailedState, the stock's numbers [certain] grinding.md 0. Ours, above 100, for what the stock's driver has no word
// for: MotorPulseRanOut, our motor's pulse ended because it was not moved on in time (grind/motor.hpp);
// MotorNotStarted, the motor refused to start.
enum class Failed {
    None = 0, AdcTimeout = 2, UserAbort = 3, MaxGbwTargetWeightDeviation = 4, NoWeightIncrease = 7,
    IllegalMinGbtTime = 12, IllegalMaxGbtTime = 13, MaxMotorRunTimeout = 17,
    MotorPulseRanOut = 101, MotorNotStarted = 102,
};
const char* name(Failed failed);

// The stock's values [certain] grinding.md 8, hardware-layer.md 10 (the limits of a grind by time); this grinder's
// own where its HsgConfig.json sets them [live] 2026-12-03: the caller fills them from our copy of it.
struct GrindConfig {
    WeighConfig weigh;
    double min_gbt_s = 0.2, max_gbt_s = 60;
    double post_grind_s = 1.0;             // noneGbwPostGrindDurationSec
    double adc_timeout_s = 1.0;            // adcTimeoutMs
    double longest_manual_s = 130;         // ours: our motor's own limit (grind/motor.hpp), past which it stops
    double grind_slope_limit = 1.0;        // grindSlopeLimit, g/s: at or below it the weight is not rising
    double no_increase_s = 2.0;            // noWeightIncreaseThresholdSec
    double post_weight_wait_s = 2.0;       // maxWaitTimeStablePostWeightSec
    double motor_timer_update_s = 0.05;    // motorTimerUpdateSec
    double overshoot_factor = 10;          // oversamplingSlidingAvrFactor
    double max_deviation_g = 1.0;          // a gram or more from the target fails, MaxGbwTargetWeightDeviation
    double first_countdown_s = 5.0;        // state 20's countdown, before the line has a slope
};

// What the controller needs of the motor: run (for at most that many seconds; the pulse ends by itself there), stop,
// and the stock's updateTimer: the pulse's end moved to that many seconds after the motor started. True when done.
struct MotorHooks {
    std::function<bool(double seconds)> run;
    std::function<void()> stop;
    std::function<void(double seconds)> end_at;
};

class GrindController {
public:
    GrindController(GrindConfig config, MotorHooks motor) : config_(config), motor_(std::move(motor)), weigh_(config.weigh) {}

    // startGrindGbt, startGrindManual, startGrindGbw: refused when busy. A grind by time out of its limits starts and
    // then fails in its first state, as the stock's does; a target at or below 0 is raised to 0 (grinding-2.md 1).
    bool start_gbt(double seconds, const std::string& what = "GbT");
    bool start_manual();
    bool start_gbw(double target_g);
    // GrindController::stop: manual 10/11 -> 12, 12/13 -> 14; any other grind to its finished state, the motor off.
    void stop();
    // userAbort: in ManualGrind a stop, in any other state a failure, UserAbort.
    void user_abort();
    // The motor's pulse ended by itself: at its own end (`ran_out` false), which ends a manual grind with the
    // stock's MaxMotorRunTimeout, or because it was not moved on in time, MotorPulseRanOut.
    void motor_ended(bool ran_out);

    // One value of the converter, in grams by the calibration: C0 + C1 × counts, before any tare.
    void step(double raw_grams);
    // Every 20 ms, between values: no value for adc_timeout_s while grinding is the stock's AdcTimeout.
    void check_values(double seconds_since_value);

    // The overshoot, in µg as Grinding.OvershootWeight holds it [live]: negative is 0, past 9,999,999 is 10,000,000.
    void set_overshoot_ug(long ug);
    long overshoot_ug() const { return overshoot_ug_; }
    // Called when a grind by weight has learnt a new overshoot, in µg.
    std::function<void(long ug)> on_overshoot;

    GrindState state() const { return state_; }
    bool busy() const { return state_ != GrindState::Idle; }
    bool motor_on() const { return motor_on_; }
    // The sensitivity's slope limit, changed between grinds (Gbw.Sensitivity).
    void set_stable_slope(double limit) { config_.weigh.stable_slope = limit, weigh_.set_stable_slope(limit); }
    const Weigh& weigh() const { return weigh_; }
    nlohmann::json progress() const;
    // What the stock's grinding service reads of its controller for the grind screen [firmware]
    // (GrindDriver__GrindController.c): the motor's run time in ms (updateProgress's setMotorRunTimeSec; that this is
    // the getter the service reads, its vtable's +0x4c, is inferred from the times it shows); processWeight, the weight now less the
    // start's in mg (kept at the end); grindedWeight, the final weight less the start's; progress (@0x1fc008), per
    // mille, as updateProgress (@0x1fcdf8) reckons it: by weight the process weight over the target, by time the
    // motor's time over the grind's time, capped at 1; else 0. Each kept as it was once the grind has ended.
    struct Live {
        int permille = 0;
        long time_ms = 0, weight_mg = 0, grinded_mg = 0;
    };
    Live live() const;
    // The last grind's result, once it has ended; null before.
    const nlohmann::json& result() const { return result_; }
    // Called once at the end of each grind with its result.
    std::function<void(const nlohmann::json&)> on_result;

private:
    void begin(const std::string& what, GrindState first);
    void enter(GrindState s);
    bool run_motor(bool on, double seconds = 0);
    void finish(Failed failed);
    void gbw_grind();
    void gbw_post_grind();
    double dt() const { return weigh_.dt(); }
    double state_time() const { return static_cast<double>(state_samples_) * dt(); }

    GrindConfig config_;
    MotorHooks motor_;
    Weigh weigh_;
    GrindState state_ = GrindState::Idle;
    Failed failed_ = Failed::None;
    std::string what_;
    long state_samples_ = 0, process_samples_ = 0, no_increase_ = 0;
    double grind_time_s_ = 0, target_g_ = 0, requested_stop_g_ = 0, countdown_s_ = 0;
    double start_weight_ = 0, final_weight_ = 0, stop_weight_ = 0;
    double motor_start_s_ = 0, motor_stop_s_ = 0;
    long overshoot_ug_ = 116;  // the controller's own default (grinding.md 1.7)
    bool motor_on_ = false;
    nlohmann::json result_;
};

}  // namespace coffee
