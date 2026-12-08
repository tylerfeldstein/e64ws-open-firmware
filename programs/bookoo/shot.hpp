// A shot, from a Bookoo scale's weight frames: its brew time is the scale's own timer, as the scale shows it
// [my decision, 2026-12-05], started on the scale or by its auto mode. A shot starts when the timer runs from 0. It ends at
// the first of: the timer stopped (unchanged 1.5 s), its time then the timer's; the weight settled (no gain of 0.1 g in
// 4 s), its time the timer's when the weight last rose; the cup taken away (10 g below the most it weighed), its time
// again the timer's at the last rise. A shot of less than 5 g is none. After a shot the timer must go back to 0 (its
// reset) before another starts, so that one shot is never counted twice; one already running when the scale is
// first heard is not counted. All of it ours: the stock takes brew times from its machines, never a scale
// (the decompiled stock's notes/machines-network-cloud-update.md).
#pragma once

#include <algorithm>
#include <optional>
#include <string>

#include "protocol.hpp"

namespace coffee::bookoo {

struct Shot {
    long brew_ms = 0;
    double weight_g = 0;
    std::string end;  // "timer stopped", "weight settled", "cup removed"
};

class ShotFinder {
public:
    static constexpr long timer_still_ms = 1500, settled_ms = 4000;
    static constexpr double rise_g = 0.1, removed_g = 10.0, least_g = 5.0;

    // One frame, heard at NOW_MS: a shot when this one ended it.
    std::optional<Shot> heard(long now_ms, const Sample& s) {
        std::optional<Shot> out;
        if (!brewing_) {
            // Armed by a timer at 0, or one that went back; started when an armed timer runs.
            if (s.timer_ms == 0 || (last_timer_ >= 0 && s.timer_ms < last_timer_)) armed_ = true;
            if (armed_ && last_timer_ >= 0 && s.timer_ms > last_timer_) {
                brewing_ = true, armed_ = false;
                most_g_ = rise_g_ = s.weight_g, rise_timer_ = s.timer_ms, rise_at_ = now_ms, timer_changed_at_ = now_ms;
            }
        } else {
            if (s.timer_ms != last_timer_) timer_changed_at_ = now_ms;
            // A rise is a gain of more than 0.1 g on the last; the shot's weight the most it weighed.
            if (s.weight_g > rise_g_ + rise_g) rise_g_ = s.weight_g, rise_timer_ = s.timer_ms, rise_at_ = now_ms;
            most_g_ = std::max(most_g_, s.weight_g);
            if (s.timer_ms < last_timer_) {
                // Reset while it ran: a shot when there was one, timed by its last rise.
                out = end(rise_timer_, "weight settled");
                armed_ = true;
            } else if (now_ms - timer_changed_at_ >= timer_still_ms) {
                out = end(s.timer_ms, "timer stopped");
            } else if (s.weight_g < most_g_ - removed_g) {
                out = end(rise_timer_, "cup removed");
            } else if (now_ms - rise_at_ >= settled_ms && most_g_ >= least_g) {
                out = end(rise_timer_, "weight settled");
            }
        }
        last_timer_ = s.timer_ms;
        return out;
    }
    bool brewing() const { return brewing_; }

private:
    std::optional<Shot> end(long brew_ms, const char* how) {
        brewing_ = false;
        if (most_g_ < least_g) return std::nullopt;
        return Shot{brew_ms, most_g_, how};
    }
    bool brewing_ = false, armed_ = false;
    long last_timer_ = -1, rise_timer_ = 0, rise_at_ = 0, timer_changed_at_ = 0;
    double most_g_ = 0, rise_g_ = 0;
};

}  // namespace coffee::bookoo
