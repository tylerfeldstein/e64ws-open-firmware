#include "calibration.hpp"

#include <cmath>
#include <cstdio>
#include <ctime>

namespace coffee {

LoadcellCalibration::LoadcellCalibration(const LoadcellCalibrationConfig& config)
    : config_(config), ring_(static_cast<size_t>(std::lround(config.average_s * config.rate_hz))) {
    if (ring_ < 1) ring_ = 1;
    counts_.assign(ring_, 0);
    flags_.assign(ring_, 0);
}

void LoadcellCalibration::clear() {
    counts_at_ = counted_ = flags_at_ = flags_n_ = 0;
    counts_sum_ = flags_sum_ = 0;
}

void LoadcellCalibration::to(State s) {
    state_ = s;
    phase_values_ = 0;
}

void LoadcellCalibration::start(long reference_mg) {
    // State 4: the rings cleared, then 5.
    reference_mg_ = reference_mg;
    failed_ = "None", last_ = "None";
    c0_.reset(), c1_.reset();
    tara_ = reference_counts_ = 0;
    clear();
    to(State::WaitTara);
}

void LoadcellCalibration::stop() { to(State::Idle); }

void LoadcellCalibration::step(std::uint16_t counts, bool stable) {
    if (state_ == State::Idle) return;
    // The rings take every value: the flag always, the counts only when stable.
    flags_sum_ += (stable ? 100 : 0) - (flags_n_ == ring_ ? flags_[flags_at_] : 0);
    flags_[flags_at_] = stable ? 100 : 0;
    flags_at_ = (flags_at_ + 1) % ring_;
    if (flags_n_ < ring_) ++flags_n_;
    if (stable) {
        counts_sum_ += counts - (counted_ == ring_ ? counts_[counts_at_] : 0);
        counts_[counts_at_] = counts;
        counts_at_ = (counts_at_ + 1) % ring_;
        if (counted_ < ring_) ++counted_;
    }
    ++phase_values_;
    const double elapsed_s = static_cast<double>(phase_values_ / config_.rate_hz);  // whole seconds, as 0x68 counts
    const bool full = phase_values_ > static_cast<long long>(ring_);
    const bool still = stable_percent() > config_.min_stable_ratio;
    switch (state_) {
    case State::WaitTara:
        if (elapsed_s > config_.tara_timeout_s) return failed_ = last_ = "CalibrationWaitTaraTimeout", to(State::Idle);
        if (full && still) {
            tara_ = mean_counts();
            clear();
            to(State::WaitInsertWeight);
        }
        break;
    case State::WaitInsertWeight:
        if (elapsed_s > config_.reference_timeout_s) return failed_ = last_ = "CalibrationWaitInsertWeightTimeout", to(State::Idle);
        if (still && counted_ && tara_ - mean_counts() >= reference_least_counts) {
            clear();
            to(State::WaitStableReference);
        }
        break;
    case State::WaitStableReference:
        if (elapsed_s >= config_.reference_timeout_s) return failed_ = last_ = "CalibrationAverageReferenceWeightTimeout", to(State::Idle);
        if (full && still) {
            reference_counts_ = mean_counts();
            const double c1 = reference_mg_ * 0.001 / static_cast<double>(reference_counts_ - tara_);
            c1_ = c1, c0_ = -c1 * static_cast<double>(tara_);
            last_ = "Done";
            to(State::Idle);
            if (on_done) on_done(*c0_, *c1_);
        }
        break;
    case State::Idle:
        break;
    }
}

nlohmann::json LoadcellCalibration::state() const {
    static const char* names[] = {"Idle", "WaitTara", "WaitInsertWeight", "WaitStableReference"};
    nlohmann::json j = {{"state", state_ == State::Idle ? (last_ == "None" ? "Idle" : (last_ == "Done" ? "Done" : "Failed")) : names[static_cast<int>(state_)]},
                        {"failed", failed_},
                        {"reference_mg", reference_mg_},
                        {"tara_counts", tara_},
                        {"reference_counts", reference_counts_},
                        {"stable_percent", stable_percent()},
                        {"phase_s", phase_values_ / config_.rate_hz}};
    j["c0"] = c0_ ? nlohmann::json(*c0_) : nlohmann::json(nullptr);
    j["c1"] = c1_ ? nlohmann::json(*c1_) : nlohmann::json(nullptr);
    return j;
}

std::optional<std::string> reminder_due(const std::string& last_date, int interval) {
    int y, m, d;
    if (interval < 1 || interval > 3 || std::sscanf(last_date.c_str(), "%4d-%2d-%2d", &y, &m, &d) != 3) return std::nullopt;
    std::tm t{};
    t.tm_year = y - 1900, t.tm_mon = m - 1, t.tm_mday = d, t.tm_hour = 12;
    if (interval == 1) t.tm_mday += 1;
    if (interval == 2) t.tm_mday += 7;
    if (interval == 3) {
        // QDate::addMonths: the same day of the next month, or its last day when it has fewer.
        t.tm_mon += 1;
        std::tm last{};
        last.tm_year = t.tm_year, last.tm_mon = t.tm_mon + 1, last.tm_mday = 0, last.tm_hour = 12;
        timegm(&last);
        if (t.tm_mday > last.tm_mday) t.tm_mday = last.tm_mday;
    }
    timegm(&t);
    char out[16];
    std::strftime(out, sizeof out, "%Y-%m-%d", &t);
    return std::string(out);
}

}  // namespace coffee
