#include "controller.hpp"

#include <algorithm>
#include <cmath>

namespace coffee {

const char* name(GrindState s) {
    switch (s) {
        case GrindState::Idle: return "Idle";
        case GrindState::ManualStartGrind: return "ManualStartGrind";
        case GrindState::ManualGrind: return "ManualGrind";
        case GrindState::ManualPostGrind: return "ManualPostGrind";
        case GrindState::ManualPostLogPhase: return "ManualPostLogPhase";
        case GrindState::ManualGrindFinished: return "ManualGrindFinished";
        case GrindState::GbtStartGrind: return "GbtStartGrind";
        case GrindState::GbtGrind: return "GbtGrind";
        case GrindState::GbtPostGrind: return "GbtPostGrind";
        case GrindState::GbtPostLogPhase: return "GbtPostLogPhase";
        case GrindState::GbtGrindFinished: return "GbtGrindFinished";
        case GrindState::GbwWaitStableWeight: return "GbwWaitStableWeight";
        case GrindState::GbwGrind: return "GbwGrind";
        case GrindState::GbwPostGrind: return "GbwPostGrind";
        case GrindState::GbwPostLogPhase: return "GbwPostLogPhase";
        case GrindState::GbwGrindFinished: return "GbwGrindFinished";
    }
    return "?";
}

const char* name(Failed f) {
    switch (f) {
        case Failed::None: return "None";
        case Failed::AdcTimeout: return "AdcTimeout";
        case Failed::UserAbort: return "UserAbort";
        case Failed::MaxGbwTargetWeightDeviation: return "MaxGbwTargetWeightDeviation";
        case Failed::NoWeightIncrease: return "NoWeightIncrease";
        case Failed::IllegalMinGbtTime: return "IllegalMinGbtTime";
        case Failed::IllegalMaxGbtTime: return "IllegalMaxGbtTime";
        case Failed::MaxMotorRunTimeout: return "MaxMotorRunTimeout";
        case Failed::MotorPulseRanOut: return "MotorPulseRanOut";
        case Failed::MotorNotStarted: return "MotorNotStarted";
    }
    return "?";
}

namespace {

bool manual(GrindState s) { return s >= GrindState::ManualStartGrind && s <= GrindState::ManualGrindFinished; }
bool by_weight(GrindState s) { return s >= GrindState::GbwWaitStableWeight && s <= GrindState::GbwGrindFinished; }
double grams(double g) { return std::round(g * 100) / 100; }
double ms(double s) { return std::round(s * 1000) / 1000; }

// The finished state of the kind of grind that `s` is in.
GrindState finished(GrindState s) {
    if (manual(s)) return GrindState::ManualGrindFinished;
    if (by_weight(s)) return GrindState::GbwGrindFinished;
    return GrindState::GbtGrindFinished;
}

}  // namespace

void GrindController::set_overshoot_ug(long ug) { overshoot_ug_ = ug < 0 ? 0 : ug > 9'999'999 ? 10'000'000 : ug; }

void GrindController::enter(GrindState s) {
    state_ = s;
    state_samples_ = 0;
    // The finished states are left at their first value, to Idle, the result given (grinding.md 1.5, 2.2, 3).
    if (s == GrindState::ManualGrindFinished || s == GrindState::GbtGrindFinished || s == GrindState::GbwGrindFinished) {
        if (motor_on_) run_motor(false);
        result_ = {{"what", what_},
                   {"ok", failed_ == Failed::None},
                   {"failed", name(failed_)},
                   {"start_weight_g", grams(start_weight_)},
                   {"final_weight_g", grams(final_weight_)},
                   {"grinded_g", grams(final_weight_ - start_weight_)},
                   {"motor_s", ms(motor_stop_s_ - motor_start_s_)},
                   {"process_s", ms(static_cast<double>(process_samples_) * dt())}};
        if (s == GrindState::GbtGrindFinished) result_["grind_time_s"] = grind_time_s_;
        if (s == GrindState::GbwGrindFinished) {
            result_["target_g"] = grams(target_g_);
            result_["deviation_g"] = grams(final_weight_ - start_weight_ - target_g_);
            result_["requested_stop_g"] = grams(requested_stop_g_);
            result_["stop_weight_g"] = grams(stop_weight_);
            result_["overshoot_ug"] = overshoot_ug_;
        }
        state_ = GrindState::Idle;
        if (on_result) on_result(result_);
    }
}

bool GrindController::run_motor(bool on, double seconds) {
    const double now = static_cast<double>(process_samples_) * dt();
    if (on) {
        motor_start_s_ = motor_stop_s_ = now;
        motor_on_ = motor_.run(seconds);
    } else {
        motor_.stop();
        if (motor_on_) {
            motor_stop_s_ = now;
            stop_weight_ = weigh_.current();  // runMotor(false) keeps the weight at the stop (grinding.md 1.10)
        }
        motor_on_ = false;
    }
    return motor_on_ == on;
}

void GrindController::begin(const std::string& what, GrindState first) {
    what_ = what;
    failed_ = Failed::None;
    process_samples_ = no_increase_ = 0;
    start_weight_ = final_weight_ = stop_weight_ = weigh_.current();
    motor_start_s_ = motor_stop_s_ = 0;
    enter(first);
}

bool GrindController::start_gbt(double seconds, const std::string& what) {
    if (busy()) return false;
    grind_time_s_ = seconds;
    begin(what, GrindState::GbtStartGrind);
    return true;
}

bool GrindController::start_manual() {
    if (busy()) return false;
    grind_time_s_ = 0;
    begin("Manual", GrindState::ManualStartGrind);
    return true;
}

bool GrindController::start_gbw(double target_g) {
    if (busy()) return false;
    target_g_ = std::max(0.0, target_g);
    begin("GbW", GrindState::GbwWaitStableWeight);
    return true;
}

void GrindController::finish(Failed failed) {
    if (!busy()) return;
    failed_ = failed;
    if (motor_on_) run_motor(false);
    final_weight_ = weigh_.current();
    enter(finished(state_));
}

void GrindController::stop() {
    switch (state_) {
        case GrindState::ManualStartGrind:
        case GrindState::ManualGrind:
            run_motor(false);
            enter(GrindState::ManualPostGrind);
            break;
        case GrindState::ManualPostGrind:
        case GrindState::ManualPostLogPhase:
            final_weight_ = weigh_.current();
            enter(GrindState::ManualGrindFinished);
            break;
        case GrindState::Idle:
            motor_.stop();
            break;
        default:
            run_motor(false);
            final_weight_ = weigh_.current();
            enter(finished(state_));
    }
}

void GrindController::user_abort() {
    if (state_ == GrindState::ManualGrind) return stop();
    finish(Failed::UserAbort);
}

void GrindController::motor_ended(bool ran_out) {
    if (!motor_on_) return;
    if (ran_out) return finish(Failed::MotorPulseRanOut);
    // The pulse ended at its own end. For a grind by time that is its time, which state 16 sees at the next value; a
    // manual grind has reached our motor's longest run. In a grind by weight it is the stock's hardware path, the
    // timer its state 21 re-arms: the stock goes on until its countdown, set to the same time, says stop; ours takes
    // the timer's word at once, so that a line that flattens as the motor spins down cannot hold it in state 21.
    if (manual(state_)) return finish(Failed::MaxMotorRunTimeout);
    if (state_ == GrindState::GbwGrind) {
        run_motor(false);
        enter(GrindState::GbwPostGrind);
    }
}

void GrindController::check_values(double seconds_since_value) {
    if (busy() && seconds_since_value > config_.adc_timeout_s) finish(Failed::AdcTimeout);
}

void GrindController::step(double raw) {
    weigh_.add(raw);
    if (state_ == GrindState::Idle) return;
    ++state_samples_;
    ++process_samples_;
    switch (state_) {
        case GrindState::ManualStartGrind:  // 10: runMotor(true), the timer at its longest
            start_weight_ = weigh_.current();
            if (!run_motor(true, config_.longest_manual_s)) return finish(Failed::MotorNotStarted);
            enter(GrindState::ManualGrind);
            break;
        case GrindState::ManualGrind:  // 11: runs until stopped
            break;
        case GrindState::ManualPostGrind:  // 12: wait noneGbwPostGrindDurationSec; disableMotor; final
        case GrindState::GbtPostGrind:     // 17: the same
            if (state_time() >= config_.post_grind_s) {
                motor_.stop();
                final_weight_ = weigh_.current();
                enter(finished(state_));
            }
            break;
        case GrindState::GbtStartGrind:  // 15: the limits, then runMotor(true) and the timer at the grind time
            if (grind_time_s_ < config_.min_gbt_s) return finish(Failed::IllegalMinGbtTime);
            if (grind_time_s_ > config_.max_gbt_s) return finish(Failed::IllegalMaxGbtTime);
            start_weight_ = weigh_.current();
            if (!run_motor(true, grind_time_s_)) return finish(Failed::MotorNotStarted);
            enter(GrindState::GbtGrind);
            break;
        case GrindState::GbtGrind:  // 16: stateTime > grindTime: runMotor(false)
            if (state_time() > grind_time_s_) {
                run_motor(false);
                enter(GrindState::GbtPostGrind);
            }
            break;
        case GrindState::GbwWaitStableWeight:  // 20, one pass: the stop asked for, the countdown, the motor on
            start_weight_ = weigh_.stable_weight();
            requested_stop_g_ = start_weight_ + target_g_ - static_cast<double>(overshoot_ug_) / 1e6;
            countdown_s_ = config_.first_countdown_s;
            if (!run_motor(true, config_.longest_manual_s)) return finish(Failed::MotorNotStarted);
            enter(GrindState::GbwGrind);
            break;
        case GrindState::GbwGrind:  // 21
            gbw_grind();
            break;
        case GrindState::GbwPostGrind:  // 22
            gbw_post_grind();
            break;
        default:
            break;
    }
}

// State 21, each value (grinding.md 1.5): the weight must rise; the line says when it reaches the stop asked for;
// two paths stop the motor, the countdown here and the motor's own end, moved every motorTimerUpdateSec.
void GrindController::gbw_grind() {
    if (weigh_.slope() <= config_.grind_slope_limit) {
        if (static_cast<double>(++no_increase_) * dt() > config_.no_increase_s) return finish(Failed::NoWeightIncrease);
    } else {
        no_increase_ = 0;
    }
    const double est = weigh_.line().time_to(requested_stop_g_) - config_.weigh.linear_approx_s;  // s from now
    countdown_s_ -= dt();
    if (est <= 1000.0) countdown_s_ = est;  // "skip illegal m_dEstimatedStopTimeSec" above it
    if (countdown_s_ < 0) {
        run_motor(false);
        enter(GrindState::GbwPostGrind);
        return;
    }
    // MotorTimerUpdateSampleCount: int(motorTimerUpdateSec × the rate) (grinding-2.md 2.2).
    const long every = std::max(1L, static_cast<long>(config_.motor_timer_update_s * config_.weigh.rate_hz));
    if (weigh_.samples() % every == 0 && est <= 1000.0 && est > config_.motor_timer_update_s) {
        // The motor started one value before this state: its time is this state's and that value.
        if (motor_.end_at) motor_.end_at(state_time() + dt() + est);
        countdown_s_ = est;
    }
}

// State 22 (grinding.md 1.5, 1.7): wait for a stable weight, at most maxWaitTimeStablePostWeightSec; the result; a
// gram or more off fails; else the overshoot learnt from what came after the stop.
void GrindController::gbw_post_grind() {
    const bool stable = weigh_.stable();
    if (!(state_time() > config_.post_weight_wait_s || stable)) return;
    motor_.stop();  // disableMotor
    final_weight_ = stable ? weigh_.stable_weight() : weigh_.centre();
    const double deviation = final_weight_ - start_weight_ - target_g_;
    if (std::abs(deviation) >= config_.max_deviation_g) {
        failed_ = Failed::MaxGbwTargetWeightDeviation;
    } else if (stable && config_.overshoot_factor <= 1000 && config_.overshoot_factor >= 1) {
        const double n = config_.overshoot_factor;
        const double measured = final_weight_ - stop_weight_;
        const double learnt = measured / n + (n - 1) / n * (static_cast<double>(overshoot_ug_) / 1e6);
        if (learnt > 0) {  // else "skip negative overshoot result"
            set_overshoot_ug(std::lround(learnt * 1e6));
            if (on_overshoot) on_overshoot(overshoot_ug_);
        }
    }
    enter(GrindState::GbwGrindFinished);
}

GrindController::Live GrindController::live() const {
    Live l;
    const double process = static_cast<double>(process_samples_) * dt();
    const double weight = busy() ? weigh_.current() - start_weight_ : final_weight_ - start_weight_;
    const double motor = (motor_on_ ? process : motor_stop_s_) - motor_start_s_;
    l.time_ms = std::lround(motor * 1000);
    l.weight_mg = std::lround(weight * 1000);
    l.grinded_mg = std::lround((final_weight_ - start_weight_) * 1000);
    double p = 0;
    if (what_ == "GbW") p = target_g_ > 0 ? weight / target_g_ : 0;
    else if (what_ == "GbT" || what_ == "Purge") p = grind_time_s_ > 0 ? motor / grind_time_s_ : 0;
    l.permille = static_cast<int>(std::clamp(std::lround(p * 1000), 0L, 1000L));
    return l;
}

nlohmann::json GrindController::progress() const {
    nlohmann::json p = {{"state", name(state_)}, {"what", what_}, {"motor_on", motor_on_}};
    if (busy()) {
        p["process_s"] = ms(static_cast<double>(process_samples_) * dt());
        p["process_weight_g"] = grams(weigh_.current() - start_weight_);
        if (grind_time_s_ > 0 && !by_weight(state_)) p["grind_time_s"] = grind_time_s_;
        if (by_weight(state_)) p["target_g"] = grams(target_g_);
    }
    return p;
}

}  // namespace coffee
