#include "scale.hpp"

#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <unistd.h>

#include <nlohmann/json.hpp>

#include "../board/board.hpp"

namespace coffee {

namespace {

// research/hardware.md, "The load cell", under our kernel [live] 2026-12-03: 64-fold oversampling as the stock's
// adcOversampling, the trigger tim3_trgo at 20 kHz (22 kHz holds, 24 kHz does not), samples le:u16.
constexpr const char* converter = "48003000.adc:adc@0";
constexpr const char* channel = "in_voltage1-voltage1";
constexpr const char* trigger_name = "tim3_trgo";
constexpr int oversampling = 64;
constexpr int per_value = Scale::sampling_hz / WeightFilter::rate_hz;  // conversions averaged into each filter value

constexpr int mean_samples = WeightFilter::rate_hz * 8 / 100;    // 0.08 s
constexpr int line_samples = WeightFilter::rate_hz * 12 / 10;    // 1.2 s

}  // namespace

std::optional<Calibration> stock_calibration(const std::string& file, std::string& error) {
    try {
        std::ifstream in(at(file));
        if (!in) {
            error = file + ": cannot be read";
            return std::nullopt;
        }
        const auto j = nlohmann::json::parse(in);
        Calibration c{j.at("gbwAdcToWeightC0").get<double>(), j.at("gbwAdcToWeightC1").get<double>()};
        if (!std::isfinite(c.c0) || !std::isfinite(c.c1) || c.c1 == 0) {
            error = file + ": not a calibration";
            return std::nullopt;
        }
        return c;
    } catch (const std::exception& e) {
        error = file + ": " + e.what();
        return std::nullopt;
    }
}

WeightFilter::WeightFilter(double stable_slope) : stable_slope_(stable_slope), stable_needed_(rate_hz / 5) {}

void WeightFilter::add(double grams) {
    if (samples_ == 0) {  // prefilled with the first value, as the stock's sliding mean is (grinding.md 1.2)
        mean_window_.assign(mean_samples, grams);
        mean_sum_ = grams * mean_samples;
    }
    ++samples_;
    mean_sum_ += grams - mean_window_.front();
    mean_window_.pop_front();
    mean_window_.push_back(grams);
    mean_ = mean_sum_ / mean_samples;
    line_window_.push_back(mean_);
    if (static_cast<int>(line_window_.size()) > line_samples) line_window_.pop_front();
    if (static_cast<int>(line_window_.size()) == line_samples && std::fabs(slope()) < stable_slope_) {
        if (stable_for_ < stable_needed_) ++stable_for_;
    } else {
        stable_for_ = 0;
    }
}

// The least-squares slope over the window, x in seconds. Computed afresh: 1200 values, at most 10 times a second
// by those who ask, is cheap, and keeps no drifting sums.
double WeightFilter::slope() const {
    const size_t n = line_window_.size();
    if (n < 2) return 0;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = static_cast<double>(i) / rate_hz, y = line_window_[i];
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
    }
    const double d = n * sxx - sx * sx;
    return d == 0 ? 0 : (n * sxy - sx * sy) / d;
}

double WeightFilter::at_newest() const {
    const size_t n = line_window_.size();
    if (n == 0) return 0;
    double sy = 0;
    for (double y : line_window_) sy += y;
    const double mean_x = (n - 1) / 2.0 / rate_hz, newest_x = (n - 1.0) / rate_hz;
    return sy / n + slope() * (newest_x - mean_x);
}

std::string Scale::open(const Calibration& calibration) {
    calibration_ = calibration;
    const auto dev = iio_device(converter);
    if (!dev) return std::string("no converter named ") + converter;
    device_ = *dev;
    for (const auto& e : entries("/sys/bus/iio/devices")) {
        if (e.rfind("trigger", 0) == 0 && read_text("/sys/bus/iio/devices/" + e + "/name") == trigger_name) trigger_ = "/sys/bus/iio/devices/" + e;
    }
    if (trigger_.empty()) return std::string("no trigger named ") + trigger_name;
    const std::string type = read_text(device_ + "/scan_elements/" + channel + "_type").value_or("?");
    if (type != "le:u16/16>>0") return "the samples are " + type + ", not le:u16/16>>0";

    write_text(device_ + "/buffer/enable", "0");
    if (!write_text(device_ + "/oversampling_ratio", std::to_string(oversampling))) return "cannot set the oversampling";
    write_text(device_ + "/scan_elements/" + channel + "_en", "1");
    write_text(device_ + "/trigger/current_trigger", trigger_name);
    write_text(trigger_ + "/sampling_frequency", std::to_string(sampling_hz));
    write_text(device_ + "/buffer/length", "16384");
    write_text(device_ + "/buffer/watermark", "256");
    if (!write_text(device_ + "/buffer/enable", "1")) return "cannot start the buffer";
    const std::string node = "/dev/" + device_.substr(device_.rfind('/') + 1);
    fd_ = ::open(at(node).c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd_ < 0) return node + ": " + std::strerror(errno);
    return "";
}

Scale::~Scale() {
    if (fd_ >= 0) close(fd_);
    if (!device_.empty()) write_text(device_ + "/buffer/enable", "0");
    if (!trigger_.empty()) write_text(trigger_ + "/sampling_frequency", "0");
}

bool Scale::read(int wait_ms) {
    pollfd p{fd_, POLLIN, 0};
    if (poll(&p, 1, wait_ms) < 0) return errno == EINTR;
    const ssize_t n = ::read(fd_, buffer_.data(), buffer_.size() * sizeof(std::uint16_t));
    if (n == 0) return false;
    if (n < 0) return errno == EAGAIN || errno == EINTR;
    for (ssize_t i = 0; i < n / 2; ++i) {
        if (on_sample) on_sample(buffer_[static_cast<size_t>(i)]);
        block_sum_ += buffer_[static_cast<size_t>(i)];
        if (++block_n_ == per_value) {
            last_counts_ = block_sum_ / per_value;
            filter_.add(calibration_.c0 + calibration_.c1 * last_counts_);
            if (on_value) on_value();
            block_sum_ = 0;
            block_n_ = 0;
        }
    }
    return true;
}

}  // namespace coffee
