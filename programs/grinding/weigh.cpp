#include "weigh.hpp"

#include <algorithm>
#include <cmath>

namespace coffee {

double SlidingMean::add(double y) {
    const std::size_t n = ring_.size();
    if (!started_) {
        std::fill(ring_.begin(), ring_.end(), y);
        sum_ = y * static_cast<double>(n);
        next_ = 0;
        started_ = true;
    }
    sum_ += y - ring_[next_];
    ring_[next_] = y;
    if (++next_ == n) {
        next_ = 0;
        // Once a window, the sum counted afresh: a running sum drifts over hours of values.
        sum_ = 0;
        for (double v : ring_) sum_ += v;
    }
    return sum_ / static_cast<double>(n);
}

void LinearApprox::add(double y) {
    const std::size_t size = ring_.size();
    if (n_ < size) {
        sum_y_ += y;
        sum_xy_ += static_cast<double>(n_) * dt_ * y;
        ++n_;
    } else {
        // The oldest leaves; every other x moves down by dt; the new one comes in at the end.
        const double oldest = ring_[next_];
        sum_xy_ -= dt_ * (sum_y_ - oldest);
        sum_y_ += y - oldest;
        sum_xy_ += static_cast<double>(size - 1) * dt_ * y;
    }
    ring_[next_] = y;
    next_ = (next_ + 1) % size;
    if (n_ == size && ++since_recount_ == size) recount();
    fit();
}

void LinearApprox::recount() {
    since_recount_ = 0;
    sum_y_ = sum_xy_ = 0;
    for (std::size_t i = 0; i < n_; ++i) {
        const double y = ring_[(next_ + i) % ring_.size()];  // from the oldest
        sum_y_ += y;
        sum_xy_ += static_cast<double>(i) * dt_ * y;
    }
}

void LinearApprox::fit() {
    const double n = static_cast<double>(n_);
    if (n_ < 2) {
        level_ = n_ ? sum_y_ : 0;
        slope_ = 0;
        return;
    }
    const double sum_x = dt_ * n * (n - 1) / 2, sum_xx = dt_ * dt_ * (n - 1) * n * (2 * n - 1) / 6;
    const double d = n * sum_xx - sum_x * sum_x;
    slope_ = (n * sum_xy_ - sum_x * sum_y_) / d;
    level_ = (sum_y_ - slope_ * sum_x) / n;
}

double LinearApprox::newest() const { return level_ + slope_ * static_cast<double>(n_ ? n_ - 1 : 0) * dt_; }
double LinearApprox::centre() const { return level_ + slope_ * static_cast<double>(n_ ? n_ - 1 : 0) * dt_ / 2; }

bool StableDetector::update(double centre, double slope, double t) {
    const std::size_t n = times_.size();
    if (std::abs(slope) < limit_) {
        if (accepted_ == n) sum_ -= weights_[next_];
        times_[next_] = t;
        weights_[next_] = centre;
        sum_ += centre;
        accepted_ = std::min(accepted_ + 1, n);
        if (++next_ == n) {
            next_ = 0;
            full_ = true;
        }
    } else if (!full_) {
        return stable_ = false;
    }
    // The oldest of the accepted: the next to be overwritten.
    return stable_ = full_ && t - times_[next_] < valid_s_;
}

Weigh::Weigh(const WeighConfig& c)
    : config_(c),
      mean_(static_cast<std::size_t>(std::lround(c.arith_average_s * c.rate_hz))),
      line_(static_cast<std::size_t>(std::lround(c.linear_approx_s * c.rate_hz)), 1 / c.rate_hz),
      detector_(c.stable_slope, c.stable_valid_s, static_cast<std::size_t>(std::max(1, c.stable_samples))) {}

void Weigh::add(double raw) {
    time_ += dt();
    ++samples_;
    line_.add(mean_.add(raw));
    const double c = line_.centre();
    detector_.update(c, line_.slope(), time_);
    if (samples_ == 1) highest_ = lowest_ = c;
    highest_ = std::max(highest_, c);
    lowest_ = std::min(lowest_, c);
    quick_drop_ = highest_ - c > 50.0;
    quick_raise_ = c - lowest_ > 50.0;
    heavy_ = c > 150.0;
    const bool now = detector_.stable();
    if (now) stable_weight_ = detector_.average();
    if (now && !stable_) {
        highest_ = lowest_ = c;
        quick_drop_ = quick_raise_ = false;
    }
    stable_ = now;
}

}  // namespace coffee
