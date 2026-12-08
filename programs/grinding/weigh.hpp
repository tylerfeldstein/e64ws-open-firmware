// The stock's weighing for grinding, carried into ours step for step: GrindController::processAdcValue's pipeline
// with GbwLinearApprox and GbwStableWeightDetector [firmware] the decompiled stock's notes/grinding.md 1.2 to 1.4
// and 1.8. It takes every value of the converter at the converter's own rate, as the stock's does, not the scale's
// thousand means a second: its windows and its test of "stable" are counted in those values.
//
// One reading of ours: the line's x runs in seconds (the stock steps it by adc1DeltaTimeSec), so its slope, and every
// limit compared with it, is in grams a second, though the stock's names say "per sample" [inferred] grinding.md 1.4.
#pragma once

#include <cstddef>
#include <limits>
#include <vector>

namespace coffee {

// The stock counts its time in values at the rate its own arithmetic gives the converter's registers [live]
// 2026-12-03, research/hardware.md: 37,124,992 / (8.5 + 8.5) / 64 = 34,121 a second (grinding-2.md 2.1). Its times in seconds
// are kept as they are; its one count of values, discriminatorAverageSampleNum, is scaled to our rate, so that "stable"
// asks for the same 0.117 s: at our 20 kHz its 4000 would fill all of the 0.2 s, and a single skipped value would
// end "stable".
constexpr double stock_rate_hz = 37124992.0 / (8.5 + 8.5) / 64;
constexpr int stock_stable_samples(int stock_samples, double rate_hz) {
    return static_cast<int>(stock_samples * rate_hz / stock_rate_hz + 0.5);
}

// This grinder's values are its HsgConfig.json's [live] 2026-12-03; the defaults here are those values.
struct WeighConfig {
    double rate_hz = 20000;                   // the converter's: our scale's trigger
    double arith_average_s = 0.08;            // arithAverageDurationSec
    double linear_approx_s = 1.2;             // linearApproxDurationSec
    double stable_slope = 0.2;                // discriminatorSlopeLimit{Low,Medium,High} by Gbw.Sensitivity: Medium
    double stable_valid_s = 0.2;              // discriminatorValidDurationSec
    int stable_samples = stock_stable_samples(4000, 20000);  // discriminatorAverageSampleNum, at our rate
};

// A sliding mean, filled with the first value it is given (grinding.md 1.2).
class SlidingMean {
public:
    explicit SlidingMean(std::size_t n) : ring_(n ? n : 1) {}
    double add(double y);
    void reset() { started_ = false; }

private:
    std::vector<double> ring_;
    std::size_t next_ = 0;
    double sum_ = 0;
    bool started_ = false;
};

// GbwLinearApprox: the least-squares line through the last n values, x = 0 at the oldest, dt apart.
class LinearApprox {
public:
    LinearApprox(std::size_t n, double dt) : ring_(n ? n : 1), dt_(dt) {}
    void add(double y);
    double level() const { return level_; }        // linearCoeffM0: the line at the window's start, g
    double slope() const { return slope_; }        // linearCoeffC0: g/s
    double newest() const;                         // calcLinearWeightGr
    double centre() const;                         // calcCenterLinearWeightGr
    // interpolateTargetWeightTimeSec: when the line reaches `target`, in seconds from the window's start; the largest
    // double when it does not rise.
    double time_to(double target) const { return slope_ > 1e-10 ? (target - level_) / slope_ : std::numeric_limits<double>::max(); }

private:
    void fit();
    void recount();
    std::vector<double> ring_;
    std::size_t next_ = 0, n_ = 0, since_recount_ = 0;
    double dt_;
    double sum_y_ = 0, sum_xy_ = 0;  // x of the oldest is 0
    double level_ = 0, slope_ = 0;
};

// GbwStableWeightDetector: stable when the last N values whose slope was under the limit all came within the valid
// time; their mean is the stable weight.
class StableDetector {
public:
    StableDetector(double slope_limit, double valid_s, std::size_t n) : limit_(slope_limit), valid_s_(valid_s), times_(n ? n : 1), weights_(n ? n : 1) {}
    bool update(double centre, double slope, double t);
    bool stable() const { return stable_; }
    void set_limit(double slope_limit) { limit_ = slope_limit; }
    double average() const { return accepted_ ? sum_ / static_cast<double>(accepted_) : 0; }

private:
    double limit_, valid_s_;
    std::vector<double> times_, weights_;
    std::size_t next_ = 0, accepted_ = 0;
    double sum_ = 0;
    bool full_ = false, stable_ = false;
};

// processAdcValue's pipeline: raw grams in, the stock's weights out.
class Weigh {
public:
    explicit Weigh(const WeighConfig& c);
    void add(double raw_grams);

    const WeighConfig& config() const { return config_; }
    // Gbw.Sensitivity changed: the slope limit of "stable" from the next value on, as the stock's setter does.
    void set_stable_slope(double limit) { config_.stable_slope = limit, detector_.set_limit(limit); }
    double dt() const { return 1 / config_.rate_hz; }
    double time() const { return time_; }                    // totalTime, s
    long samples() const { return samples_; }                // totalSamples
    double current() const { return line_.newest(); }        // 0x78, the line at the newest value
    double centre() const { return line_.centre(); }
    double slope() const { return line_.slope(); }
    const LinearApprox& line() const { return line_; }
    bool stable() const { return stable_; }
    double stable_weight() const { return stable_weight_; }  // 0x148, the last stable weight
    // updateQuickWeightJump (grinding.md 1.8): 50 g past the centre's extremes since it was last stable; 150 g.
    bool quick_drop() const { return quick_drop_; }
    bool quick_raise() const { return quick_raise_; }
    bool heavy() const { return heavy_; }

private:
    WeighConfig config_;
    SlidingMean mean_;
    LinearApprox line_;
    StableDetector detector_;
    double time_ = 0;
    long samples_ = 0;
    bool stable_ = false;
    double stable_weight_ = 0, highest_ = 0, lowest_ = 0;
    bool quick_drop_ = false, quick_raise_ = false, heavy_ = false;
};

}  // namespace coffee
