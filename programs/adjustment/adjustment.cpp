#include "adjustment.hpp"

#include <cmath>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <thread>
#include <time.h>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee {

namespace {

using clock = std::chrono::steady_clock;

// research/hardware.md, "The adjustment motor (AGSA)" [live], [firmware]: TIM1's channel index 3 (TIM1_CH4, PA11) at a period
// of 20000 ns; the pin high runs the motor, low stops it (the stock's setDutyPercent(0) runs, 100 stops, and writes
// duty_cycle = period − duty: burr-distance.md 6).
constexpr const char* tim1 = "44000000.timer";
constexpr const char* tim8 = "44001000.timer";
constexpr int pwm_channel = 3;
constexpr const char* period_ns = "20000";
const std::string leds = "/sys/class/leds/";
// The stock's limit on the motor's current, `agsaMotorOvercurrentThresholdMa` on this grinder [live] config.
constexpr double current_limit_ma = 2000;
// The direction line: with `agsaMotorInvertDirection` true on this grinder [live], the stock sets PHASE high to grow
// the distance and low to shrink it (burr-distance-2.md 5.4) [firmware]. A pulse that moves the counter the other way
// is stopped at once: that is how a wrong line would show.
int phase_level(Way way) { return way == Way::coarser ? 1 : 0; }
int sign(Way way) { return way == Way::coarser ? 1 : -1; }

void nap_us(long us) {
    timespec t{0, us * 1000};
    nanosleep(&t, nullptr);
}

double ms_since(clock::time_point t0) { return std::chrono::duration<double, std::milli>(clock::now() - t0).count(); }

// The counter is TIM8's 16 bits: a step below 0 wraps to 65535. Read as signed, as the stock does (burr-distance.md
// 1.4).
std::optional<int> read_count(const std::string& counter) {
    const auto t = read_text(counter + "/count");
    if (!t || t->empty()) return std::nullopt;
    char* end = nullptr;
    const long raw = std::strtol(t->c_str(), &end, 10);
    if (*end) return std::nullopt;
    return static_cast<int>(raw >= 32768 ? raw - 65536 : raw);
}

void motor_off(const std::string& pwm) {
    write_text(pwm + "/duty_cycle", "0");
    write_text(leds + "AGSA_DRV_nSLEEP/brightness", "0");
}

}  // namespace

const char* name(Way way) { return way == Way::coarser ? "coarser" : "finer"; }

std::string Adjustment::open() {
    const auto counter = by_parent("/sys/bus/counter/devices", "counter", tim8);
    if (!counter) return std::string("no counter under ") + tim8;
    counter_ = *counter + "/count0";
    if (read_text(counter_ + "/function") != "quadrature x2 b") write_text(counter_ + "/function", "quadrature x2 b");
    if (read_text(counter_ + "/enable") != "1") write_text(counter_ + "/enable", "1");
    if (!count()) return "the counter does not read";

    const auto chip = by_parent("/sys/class/pwm", "pwmchip", tim1);
    if (!chip) return std::string("no pwmchip under ") + tim1;
    pwm_ = *chip + "/pwm" + std::to_string(pwm_channel);
    if (entries(pwm_).empty()) write_text(*chip + "/export", std::to_string(pwm_channel));
    if (entries(pwm_).empty()) return "cannot export " + pwm_;
    for (const char* line : {"AGSA_DRV_nSLEEP", "AGSA_DRV_PHASE", "AGSA_DRV_MODE1", "AGSA_DRV_MODE2"}) {
        if (!read_text(leds + line + "/brightness")) return std::string("no line ") + line;
    }
    const auto keys = input_device("gpio-keys");
    if (!keys) return "no gpio-keys";
    keys_ = *keys;
    if (const auto adc = iio_device("48003000.adc:adc@100")) {
        current_ = *adc + "/in_voltage2_raw";
        current_scale_ = std::strtod(read_text(*adc + "/in_voltage_scale").value_or("0").c_str(), nullptr);
    }
    if (current_.empty() || current_scale_ <= 0) return "no converter for the motor's current";

    // At rest, as the stock leaves it: the motor off, the driver asleep, MODE1 high and MODE2 low (burr-distance-2.md
    // 5.2), the PWM enabled at 0.
    write_text(pwm_ + "/duty_cycle", "0");
    write_text(pwm_ + "/period", period_ns);
    write_text(pwm_ + "/enable", "1");
    awake(false);
    write_text(leds + "AGSA_DRV_MODE1/brightness", "1");
    write_text(leds + "AGSA_DRV_MODE2/brightness", "0");

    // The watcher: a process of its own that every 2 ms reads the counter and whether this one is still there, and
    // stops the motor when the counter is past its reach, when this process has gone, or when the pipe from it
    // closes. It keeps no state of this one's and trusts nothing it says.
    int pipe_fds[2];
    if (pipe2(pipe_fds, O_CLOEXEC) != 0) return std::string("pipe: ") + std::strerror(errno);
    const pid_t parent = getpid();
    watcher_ = fork();
    if (watcher_ < 0) return std::string("fork: ") + std::strerror(errno);
    if (watcher_ == 0) {
        close(pipe_fds[1]);
        fcntl(pipe_fds[0], F_SETFL, O_NONBLOCK);
        for (int s : {SIGHUP, SIGINT, SIGTERM, SIGPIPE}) signal(s, SIG_IGN);
        for (;;) {
            char b;
            const ssize_t n = read(pipe_fds[0], &b, 1);
            const bool parent_gone = getppid() != parent || n == 0;
            const auto c = read_count(counter_);
            if (parent_gone || !c || std::abs(*c) > reach_counts) motor_off(pwm_);
            if (parent_gone) _exit(0);
            nap_us(2000);
        }
    }
    close(pipe_fds[0]);
    watcher_pipe_ = pipe_fds[1];
    return "";
}

Adjustment::~Adjustment() {
    if (!pwm_.empty()) stop();
    if (watcher_pipe_ >= 0) close(watcher_pipe_);
    if (watcher_ > 0) waitpid(watcher_, nullptr, 0);
}

std::optional<int> Adjustment::count() const { return read_count(counter_); }

std::optional<bool> Adjustment::fault() const {
    const int fd = ::open(at(keys_).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return std::nullopt;
    std::array<unsigned char, KEY_MAX / 8 + 1> state{};
    const bool ok = ioctl(fd, EVIOCGKEY(state.size()), state.data()) >= 0;
    close(fd);
    if (!ok && !root.empty()) {  // a made-up tree (--root): the device is a plain file, its text the line's level
        const auto t = read_text(keys_);
        if (t == "0" || t == "1") return *t == "1";
    }
    if (!ok) return std::nullopt;
    return ((state[KEY_7 / 8] >> (KEY_7 % 8)) & 1) != 0;  // #AGSA_DRV_nFAULT is KEY_7 [dt]
}

std::optional<double> Adjustment::current_ma() const {
    const auto t = read_text(current_);
    if (!t) return std::nullopt;
    return std::strtod(t->c_str(), nullptr) * current_scale_;
}

void Adjustment::run(bool on) { write_text(pwm_ + "/duty_cycle", on ? period_ns : "0"); }

void Adjustment::awake(bool on) { write_text(leds + "AGSA_DRV_nSLEEP/brightness", on ? "1" : "0"); }

void Adjustment::stop() {
    run(false);
    awake(false);
}

Pulse Adjustment::pulse(Way way, int max_ms, int max_counts) {
    Pulse p;
    const auto start = count();
    if (!start) return p.stopped_by = "refused: the counter does not read", p;
    p.start = p.at_stop = p.end = *start;
    // Never past the counter's reach: the most it may move leaves room for the coast after the stop.
    const int room = reach_counts - sign(way) * *start - runout_ - 5;
    if (room <= 0) return p.stopped_by = "refused: no room within the counter's reach", p;
    if (max_counts > room) max_counts = room;
    if (max_ms <= 0 || max_ms > 2000) return p.stopped_by = "refused: a pulse is 1 to 2000 ms", p;
    const auto fault_at_rest = fault();
    if (!fault_at_rest) return p.stopped_by = "refused: the fault line does not read", p;

    write_text(leds + "AGSA_DRV_PHASE/brightness", std::to_string(phase_level(way)));
    awake(true);
    nap_us(2000);
    // Awake and at 0, the motor must stay still: if it turns, the pin's sense is not what the map says.
    const auto t_rest = clock::now();
    while (ms_since(t_rest) < 20) {
        const auto c = count();
        if (!c || std::abs(*c - *start) > 2) {
            stop();
            p.stopped_by = "runs at rest";
            p.end = count().value_or(p.start);
            return p;
        }
        nap_us(500);
    }

    run(true);
    const auto t0 = clock::now();
    int polls = 0;
    for (;;) {
        const auto c = count();
        if (!c) { p.stopped_by = "counter"; break; }
        const int moved = sign(way) * (*c - *start);
        if (std::abs(*c) >= reach_counts - 5) { p.stopped_by = "reach"; break; }
        if (moved < -3) { p.stopped_by = "wrong way"; break; }
        if (moved >= max_counts) { p.stopped_by = "counts"; break; }
        if (ms_since(t0) >= max_ms) { p.stopped_by = "time"; break; }
        if (++polls % 8 == 0) {
            if (fault() != fault_at_rest) { p.stopped_by = "fault"; break; }
            if (const auto ma = current_ma(); ma && *ma >= current_limit_ma) { p.stopped_by = "current"; break; }
        }
        nap_us(250);
    }
    run(false);
    p.ms = ms_since(t0);
    p.at_stop = count().value_or(p.start);
    // The coast: until the counter has not moved for 40 ms, at most half a second.
    auto last_move = clock::now();
    int last = p.at_stop;
    const auto t_stop = clock::now();
    while (ms_since(last_move) < 40 && ms_since(t_stop) < 500) {
        nap_us(1000);
        if (const auto c = count(); c && *c != last) {
            last = *c;
            last_move = clock::now();
        }
    }
    awake(false);
    p.end = last;
    if (p.ok()) runout_ = std::max(0, sign(way) * (p.end - p.at_stop));
    return p;
}

int Adjustment::stock_timeout_ms(int counts) {
    const double dum = std::abs(counts) * 10.0 / counts_per_um;
    return static_cast<int>(std::lround(dum / 240 * 1500)) + 10000;
}

std::string Adjustment::go_to(int target, int tolerance, int timeout_ms) {
    if (std::abs(target) > reach_counts - 30) return "refused: the target is past the counter's reach";
    const auto t0 = clock::now();
    // The swing position: the target plus the swing-back, within the counter's reach.
    const int above = std::min(target + swing_counts, reach_counts - 30);
    // A pulse up to the 2 s a pulse may be, for the stock's long moves (up to 386 µm, some 17 000 counts at its
    // 24 µm/s).
    const int longest_ms = 2000;
    // Start: to the swing position first when it is above the discs (setMotorDirection(aim − ddValue), the aim the
    // swing position), until they are there (DriveToSwingPos); then down to the target (DriveToTarget,
    // ApproachToTarget). FinalTarget: a target missed below, to the swing position again.
    bool swinging = true;
    for (int i = 0; i < 40; ++i) {
        const auto c = count();
        if (!c) return "the counter does not read";
        if (std::abs(*c - target) <= tolerance) return "";
        if (timeout_ms > 0 && ms_since(t0) >= timeout_ms) return "timed out";  // the stock's "AGSA timed out"
        if (*c < target - tolerance) swinging = true;
        Way way;
        int want;
        if (swinging && *c < above - tolerance) {
            way = Way::coarser;
            want = above - *c;
        } else {
            swinging = false;
            way = Way::finer;
            want = *c - target;
        }
        const int ask = std::max(1, want - runout_);
        const Pulse p = pulse(way, std::min(longest_ms, 30 + ask * 2), ask);
        log += std::string(name(way)) + " " + std::to_string(p.start) + " -> " + std::to_string(p.at_stop) + " -> " +
               std::to_string(p.end) + " in " + std::to_string(static_cast<int>(p.ms)) + " ms (" + p.stopped_by + ")\n";
        if (!p.ok()) return "a pulse stopped: " + p.stopped_by;
        // The stock's blockage: the hall counter still while the motor runs (burr-distance.md 3.1).
        if (std::abs(p.end - *c) == 0 && p.stopped_by == "time") return "blocked: the motor ran but the counter did not move";
    }
    return "not there after 40 pulses";
}

}  // namespace coffee
