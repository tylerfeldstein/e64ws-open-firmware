#include "portafilter.hpp"

#include <cstdlib>

namespace coffee {

namespace {

constexpr long jump_mg = 150000;       // a rise or fall of more than 150 g [firmware] handleStableWeight
constexpr long most_mg = 1000000;      // a portafilter is under 1000 g [firmware] the insert check
constexpr long scan_ms = 2000, insert_ms = 0, remove_ms = 50, unstable_ms = 3000;

}  // namespace

const char* name(PortafilterState s) {
    switch (s) {
        case PortafilterState::None: return "None";
        case PortafilterState::Unknown: return "Unknown";
        case PortafilterState::Overlapping: return "Overlapping";
        case PortafilterState::Free: return "Free";
        case PortafilterState::Recipe: return "Recipe";
    }
    return "?";
}

void PortafilterDetection::set_portafilters(std::vector<Portafilter> portafilters, std::function<bool(int)> active) {
    portafilters_ = std::move(portafilters);
    active_ = std::move(active);
}

void PortafilterDetection::stable_weight(double grams, long now_ms) {
    if (!reliable_) return;
    stop(unstable_timer_);
    const long w = static_cast<long>(grams * 1000);
    if (!has_ref_) {
        ref_mg_ = w;
        has_ref_ = true;
        return;
    }
    if (fast_ == 2) fast_ = 0;
    if (fast_ == 3) {
        // A drop and a raise between two stable weights: the portafilter swapped quickly.
        swap_ = true;
        stop(remove_timer_);
        start(insert_timer_, now_ms, insert_ms);
        fast_ = 0;
    }
    const long d = w - ref_mg_;
    ref_mg_ = w;
    if (d > jump_mg) {
        jump_mg_ = d;
        swap_ = false;
        if (scanning_) start(scan_timer_, now_ms, scan_ms);
        stop(remove_timer_);
        start(insert_timer_, now_ms, insert_ms);
    } else if (d >= -jump_mg) {
        jump_mg_ += d;
    } else {
        jump_mg_ = 0;
        if (scanning_) stop(scan_timer_);
        stop(insert_timer_);
        start(remove_timer_, now_ms, remove_ms);
    }
    if (scanning_ && on_scan_progress) on_scan_progress(jump_g());
}

void PortafilterDetection::quick_drop(long) {
    if (fast_ == 1) fast_ = 2;
    if (reliable_) removed();
}

void PortafilterDetection::quick_raise(long) {
    if (fast_ == 2) fast_ = 3;
}

void PortafilterDetection::unstable_assumed(bool on, long now_ms) {
    if (on) start(unstable_timer_, now_ms, unstable_ms);
    else stop(unstable_timer_);
}

void PortafilterDetection::start_scan(long) {
    jump_mg_ = 0;
    scanning_ = true;
    if (on_scan_progress) on_scan_progress(0);
}

void PortafilterDetection::stop_scan() {
    scanning_ = false;
    stop(scan_timer_);
}

std::optional<int> PortafilterDetection::index() const {
    if (!id_) return std::nullopt;
    for (std::size_t i = 0; i < portafilters_.size(); ++i)
        if (portafilters_[i].id == *id_) return static_cast<int>(i);
    return std::nullopt;
}

void PortafilterDetection::tick(long now_ms) {
    auto due = [now_ms](long& timer) {
        if (timer < 0 || now_ms < timer) return false;
        timer = -1;
        return true;
    };
    if (due(insert_timer_)) {
        // The insert check @0x3dddb0.
        if (swap_) {
            swap_ = false;
            fast_ = 1;
            if (on_fast_swap) on_fast_swap();
        } else if (jump_mg_ > jump_mg && jump_mg_ < most_mg && !scanning_) {
            detect(jump_mg_);
        }
    }
    if (due(remove_timer_)) removed();
    if (due(unstable_timer_) && on_inserted) on_inserted(std::nullopt, true);  // processUnstableInsertionConfirmed
    if (due(scan_timer_)) {
        scanning_ = false;
        const bool ok = jump_mg_ > jump_mg && jump_mg_ < most_mg;
        if (on_scan) on_scan(ok, jump_g());
    }
}

// detectPortafilter @0x3dd12c: one stored portafilter within its own tolerance.
void PortafilterDetection::detect(long weight_mg) {
    recipe_.reset();
    id_.reset();
    if (!enabled_) {
        state_ = PortafilterState::Unknown;
    } else {
        const Portafilter* match = nullptr;
        int matches = 0;
        for (const auto& pf : portafilters_) {
            if (std::abs(weight_mg - pf.weight_mg) < pf.tolerance_mg) {
                match = &pf;
                ++matches;
            }
        }
        if (matches > 1) state_ = PortafilterState::Overlapping;
        else if (matches == 0) state_ = PortafilterState::Unknown;
        else if (match->recipe_index < 0 || !active_ || !active_(match->recipe_index)) state_ = PortafilterState::Free, id_ = match->id;
        else state_ = PortafilterState::Recipe, recipe_ = match->recipe_index, id_ = match->id;
    }
    fast_ = 1;  // a portafilter on: a quick drop from here begins a swap [inferred]
    if (on_inserted) on_inserted(recipe_, false);
}

void PortafilterDetection::removed() {
    if (state_ == PortafilterState::None) return;
    state_ = PortafilterState::None;
    recipe_.reset();
    id_.reset();
    if (on_removed) on_removed();
}

}  // namespace coffee
