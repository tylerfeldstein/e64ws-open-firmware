// The scale: the load cell's converter read in blocks through its buffer, turned into grams, filtered. The map is
// the hardware map, "The load cell"; the stock's filters, which these follow in seconds rather than in samples,
// are in the decompiled stock's notes/grinding.md 1.2–1.4.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace coffee {

// Grams from counts, the stock's pair: grams = c0 + c1 × counts (grinding.md 1.6). C0 carries the tare.
struct Calibration {
    double c0 = 0, c1 = 0;
};

// Reads `gbwAdcToWeightC0` and `gbwAdcToWeightC1` from the stock's HsgConfig.json [live] keys.
std::optional<Calibration> stock_calibration(const std::string& file, std::string& error);

// The filters, fed 1000 values a second (each the mean of 20 conversions at 20 kHz): grams now (a sliding mean of
// 0.08 s, the stock's arithAverageDurationSec), and a least-squares line over the last 1.2 s (its
// linearApproxDurationSec), whose slope is g/s. Stable: the slope under `stable_slope` g/s for 0.2 s (the stock's
// discriminatorValidDurationSec).
class WeightFilter {
public:
    static constexpr int rate_hz = 1000;
    explicit WeightFilter(double stable_slope = 0.5);
    void add(double grams);
    double grams() const { return mean_; }
    double slope() const;         // g/s, of the line
    double at_newest() const;     // g, the line's value at the newest sample
    bool stable() const { return stable_for_ >= stable_needed_; }
    long samples() const { return samples_; }

private:
    double stable_slope_;
    std::deque<double> mean_window_, line_window_;
    double mean_sum_ = 0, mean_ = 0;
    int stable_for_ = 0, stable_needed_;
    long samples_ = 0;
};

class Scale {
public:
    // Finds the converter and its trigger by name, and starts the buffer: 64-fold oversampling, 20 kHz.
    std::string open(const Calibration& calibration);
    // Called after each value the filter takes: what it says is as at that value.
    std::function<void()> on_value;
    // Called with each conversion as it comes, before it is averaged: the stock's grinding weighs every one
    // (../grinding/weigh.hpp).
    std::function<void(std::uint16_t counts)> on_sample;
    static constexpr int sampling_hz = 20000;
    // Reads what has come, at most `wait_ms` waiting for it, into the filter. False when the converter has stopped
    // (on a made-up tree: its file is at its end).
    bool read(int wait_ms);
    // Grams with the tare taken off.
    double grams() const { return filter_.grams() - tare_; }
    const WeightFilter& filter() const { return filter_; }
    void tare() { tare_ = filter_.grams(); }
    // Another pair from the next value on: the load cell's calibration's (../control/calibration.hpp).
    void set_calibration(const Calibration& calibration) { calibration_ = calibration; }
    double counts() const { return last_counts_; }
    // The converter's file, for a caller's poll.
    int fd() const { return fd_; }
    ~Scale();

private:
    Calibration calibration_;
    WeightFilter filter_;
    std::string device_, trigger_;
    int fd_ = -1;
    double tare_ = 0;
    double block_sum_ = 0, last_counts_ = 0;
    int block_n_ = 0;
    std::vector<std::uint16_t> buffer_ = std::vector<std::uint16_t>(4096);
};

}  // namespace coffee
