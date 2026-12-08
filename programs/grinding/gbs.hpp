// Grind by Sync with a scale (../../guide/04-grind-by-sync.md, "The Bookoo scale"): a recipe's next distance from each shot, ported from
// the stock's default, GbS3: Gbs::AlgorithmV3::adjust @0x32fc80 and Gbs::LinearRegression::predict @0x339d28 of
// libNgxUi.so [firmware]. Per recipe, from each shot's brew time and the distance it was ground at, the distance for
// the next: two estimates blended, one that takes distance × brew time as constant, one a straight line of the brew
// time's error over the distance of the last 5 shots, trusted the more the nearer the shot was to its target. No
// seconds per µm is kept: the line is fitted again at every shot, its slope at least 0.5 s per µm. Each change is cut
// to the Largest Change by the control program: on the bench the rule alone swung, and went further off, on a grinder
// slower than about 1.5 s per µm, and the cut settled it [bench].
//
// Ours where the stock has more: the stock's distance actually ground (EffectiveDdPrediction, the grounds left from an
// earlier distance) is not ported; the distance the dose was ground at stands for it [open].
#pragma once

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace coffee::gbs {

// AlgorithmV3's constants [firmware]: GbsService::initAlgorithm's (lockIn 2, mid 0.5, near 1.0, filter 0.5), its
// constructor's thresholdSec 2.0 and keepMediumIntervalWidth false (Gbs.Algo3.Threshold 2000 ms and
// Gbs.Algo3.KeepMediumInterval false unset), the far threshold 5.0 s (thresBrewDurationErrorFarSec @0x32d64c), the
// line's blend 0.6 (@0x330588), the 50 µm jump (500 deci-µm), the history of 5.
constexpr int lock_in = 2, history_most = 5;
constexpr double near_factor = 1.0, mid_factor = 0.5, far_factor = 0.0, filter = 0.5, threshold_s = 2.0, far_s = 5.0,
                 line_blend = 0.6, jump_um = 50.0;
// GbsService::receivedBrewEvent drops a brew of 10 s or less (brewEventDroppedDueToBrewDuration) [firmware].
constexpr double shortest_brew_s = 10.0;

struct Sample {
    double dd_um, brew_s;
};

// What AlgorithmV3 keeps of a recipe (its serialized filteredDdTimesBrew, history, nearPhaseHoldCyclesRemaining,
// lastAdjustmentInDeciMicroMeters, lastTargetDdInDeciMicroMeters) [firmware], in µm and s.
struct State {
    std::optional<double> filtered;  // the distance × brew time, low-passed, µm·s
    std::deque<Sample> history;
    int hold = 0;
    std::optional<double> last_dd, last_result;

    nlohmann::json to_json() const {
        nlohmann::json h = nlohmann::json::array();
        for (const auto& s : history) h.push_back({s.dd_um, s.brew_s});
        return {{"filtered", filtered ? nlohmann::json(*filtered) : nlohmann::json(nullptr)}, {"history", h}, {"hold", hold},
                {"last_dd", last_dd ? nlohmann::json(*last_dd) : nlohmann::json(nullptr)},
                {"last_result", last_result ? nlohmann::json(*last_result) : nlohmann::json(nullptr)}};
    }
    static State from_json(const nlohmann::json& j) {
        State s;
        if (!j.is_object()) return s;
        const auto num = [&](const char* k) -> std::optional<double> {
            return j.contains(k) && j[k].is_number() ? std::optional<double>(j[k].get<double>()) : std::nullopt;
        };
        s.filtered = num("filtered");
        s.last_dd = num("last_dd");
        s.last_result = num("last_result");
        s.hold = j.contains("hold") && j["hold"].is_number_integer() ? std::clamp(j["hold"].get<int>(), 0, lock_in) : 0;
        if (j.contains("history") && j["history"].is_array())
            for (const auto& p : j["history"])
                if (p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number() && s.history.size() < history_most)
                    s.history.push_back({p[0].get<double>(), p[1].get<double>()});
        return s;
    }
};

// LinearRegression::predict: the distance at which the line of (brew time − target) over the distance crosses 0; one
// sample alone moves 0.5 µm a second off; a slope flatter than −0.5 s per µm is taken as −0.5, one with no spread of
// distance (0.001 µm² or less) as −2.0.
inline double predict(const std::deque<Sample>& h, double target_s) {
    if (h.size() == 1) return h[0].dd_um + (h[0].brew_s - target_s) * 0.5;
    const double n = static_cast<double>(h.size());
    double mean_dd = 0, mean_err = 0;
    for (const auto& s : h) mean_dd += s.dd_um, mean_err += s.brew_s - target_s;
    mean_dd /= n, mean_err /= n;
    double var = 0, cov = 0;
    for (const auto& s : h) {
        const double d = s.dd_um - mean_dd;
        var += d * d, cov += d * ((s.brew_s - target_s) - mean_err);
    }
    double slope = var > 0.001 ? std::min(cov / var, -0.5) : -2.0;
    return mean_dd - mean_err / slope;
}

// Ours: the seconds a shot runs longer for each µm finer, as the history's line has it (its slope, not clamped,
// turned positive), when the history holds 2 shots or more at distances more than 0.03 µm apart; for the screens.
inline std::optional<double> seconds_per_um(const std::deque<Sample>& h) {
    if (h.size() < 2) return std::nullopt;
    const double n = static_cast<double>(h.size());
    double mean_dd = 0, mean_brew = 0;
    for (const auto& s : h) mean_dd += s.dd_um, mean_brew += s.brew_s;
    mean_dd /= n, mean_brew /= n;
    double var = 0, cov = 0;
    for (const auto& s : h) var += (s.dd_um - mean_dd) * (s.dd_um - mean_dd), cov += (s.dd_um - mean_dd) * (s.brew_s - mean_brew);
    if (var <= 0.001) return std::nullopt;
    return -cov / var;
}

struct Result {
    double dd_um;      // the distance for the recipe's next grind
    bool moved;        // false: within the tolerance, or straight after a jump: the distance as it was
    std::string mode;  // near, mid, far, jump
    double hyper_um = 0, linear_um = 0;
};

// One brew: BREW_S its time, TARGET_S the recipe's, DD_UM the distance its dose was ground at (ddEstimated, and the
// setpoint), TOLERANCE_S the brew time within which the discs are not moved (PreventAgsaBrewtimeRange), the learning
// still done.
inline Result adjust(State& st, double brew_s, double target_s, double dd_um, double tolerance_s) {
    const double unchanged = st.last_result.value_or(dd_um);
    // "Do not adjust again directly after a huge adjustment".
    if (st.last_dd && std::fabs(dd_um - *st.last_dd) > jump_um) {
        st.last_dd = dd_um;
        return {unchanged, false, "jump"};
    }
    const double err = std::fabs(brew_s - target_s);
    std::string mode;
    if (err < threshold_s && st.history.size() >= 3) {
        mode = "near", st.hold = lock_in;
    } else if (st.hold > 0) {
        mode = "near", --st.hold;
    } else if (err > far_s) {
        mode = "far", st.history.clear();  // far off: what was fitted no longer holds; this shot not kept either
    } else {
        mode = "mid";
    }
    if (mode != "far") st.history.push_back({dd_um, brew_s});
    while (st.history.size() > history_most) st.history.pop_front();

    const double eff = dd_um * brew_s;
    st.filtered = st.filtered ? eff + (*st.filtered - eff) * filter : eff;
    const double hyper = *st.filtered / target_s;
    const double linear = st.history.size() < 2 ? hyper : dd_um + line_blend * (predict(st.history, target_s) - dd_um);
    const double f = mode == "near" ? near_factor : mode == "mid" ? mid_factor : far_factor;
    const double result = std::round((hyper + (linear - hyper) * f) * 10.0) / 10.0;
    // Within the tolerance: the last result kept, and the shot's distance taken as the last distance and result when
    // there were none, so that the next shot's jump is checked (adjust's end, @0x340400 of the decompiled) [firmware].
    if (err < std::fabs(tolerance_s)) {
        if (!st.last_dd) st.last_dd = dd_um;
        if (!st.last_result) st.last_result = dd_um;
        return {unchanged, false, mode, hyper, linear};
    }
    st.last_dd = dd_um;
    st.last_result = result;
    return {result, true, mode, hyper, linear};
}

}  // namespace coffee::gbs
