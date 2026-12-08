// The load cell's calibration with a reference weight, as the stock's GrindController runs it in processAdcValue,
// its states 4 to 9 (the decompiled stock's notes/settings-calibration-storage.md 5, corrected below) [firmware],
// and the calibration reminder's due date, as CalibrationReminderService computes it.
//
// Two rings of loadCellCalibrationAverageDurationSec of values: one takes 100 for every value the weighing calls
// stable and 0 for any other, its mean the share of stable values in percent; the other the raw counts of the stable
// values only, its mean their mean. Both means are whole numbers, a sum over a count, the count no more than the ring.
//   WaitTara: the scale empty and still: after more than a ring of values with more than
//     loadCellCalibrationMinStableWeightRatio % stable, the tara is the mean counts. Failed after
//     calibrationWaitTaraTimeoutSec: CalibrationWaitTaraTimeout.
//   WaitInsertWeight: the reference put on: more than that share stable and the mean 3501 counts or more under the
//     tara (the counts fall as the weight grows). Failed after calibrationWaitReferenceTimeoutSec:
//     CalibrationWaitInsertWeightTimeout.
//   WaitStableReference: after more than a ring, more than that share stable: C1 = reference g / (mean − tara),
//     C0 = −C1 × tara. Failed at that same timeout: CalibrationAverageReferenceWeightTimeout.
// Each phase counts its own values and its own seconds from 0.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace coffee {

struct LoadcellCalibrationConfig {
    int rate_hz = 20000;
    // HsgConfig.json's, the stock's defaults (settings-calibration-storage.md 2a); our database gives this grinder's.
    double average_s = 2;          // loadCellCalibrationAverageDurationSec
    double min_stable_ratio = 20;  // loadCellCalibrationMinStableWeightRatio, %
    double tara_timeout_s = 200;   // calibrationWaitTaraTimeoutSec
    double reference_timeout_s = 20;  // calibrationWaitReferenceTimeoutSec
};

// The stock's default pair, which the calibration screen weighs with while it is open
// (setGbwAdcToWeightParamsToDefault) [firmware].
constexpr double default_c0 = 2974.494926, default_c1 = -0.091416034;
// The counts a reference must lower the mean by before it counts as put on [firmware].
constexpr long reference_least_counts = 3501;

class LoadcellCalibration {
public:
    explicit LoadcellCalibration(const LoadcellCalibrationConfig& config);
    // startCalibration: from WaitTara, the reference `reference_mg`.
    void start(long reference_mg);
    // stopCalibration: back to Idle, whatever it was doing; a result stays.
    void stop();
    // One value of the converter, raw, and whether the weighing calls it stable.
    void step(std::uint16_t counts, bool stable);
    bool running() const { return state_ != State::Idle; }
    // {"state","failed","reference_mg","tara_counts","reference_counts","stable_percent","phase_s","c0","c1"}
    nlohmann::json state() const;
    // The pair it found, given once at its end.
    std::function<void(double c0, double c1)> on_done;

private:
    enum class State { Idle, WaitTara, WaitInsertWeight, WaitStableReference };
    void to(State s);
    void clear();
    long mean_counts() const { return counted_ ? static_cast<long>(counts_sum_ / static_cast<long long>(counted_)) : 0; }
    long stable_percent() const { return flags_n_ ? static_cast<long>(flags_sum_ / static_cast<long long>(flags_n_)) : 0; }

    LoadcellCalibrationConfig config_;
    size_t ring_;
    State state_ = State::Idle;
    std::string failed_ = "None", last_ = "None";
    long reference_mg_ = 0;
    long tara_ = 0, reference_counts_ = 0;
    std::optional<double> c0_, c1_;
    long long phase_values_ = 0;
    // The rings.
    std::vector<std::uint16_t> counts_;
    std::vector<std::uint8_t> flags_;
    size_t counts_at_ = 0, counted_ = 0, flags_at_ = 0, flags_n_ = 0;
    long long counts_sum_ = 0, flags_sum_ = 0;
};

// CalibrationReminderService: the reminder interval, Gbw.CalibrationReminderInterval, 0 Never, 1 Daily (a day after
// the last calibration), 2 Weekly (7 days), 3 Monthly (a month); the date it is due, "yyyy-mm-dd", or none: never, or
// no last date.
std::optional<std::string> reminder_due(const std::string& last_date, int interval);

}  // namespace coffee
