#include "motor.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee {

namespace {

// TIM2 at 0x40000000, its registers as RM0436 names them [dt] reg, [firmware] the vendor's driver.
constexpr off_t tim2_base = 0x40000000;
constexpr size_t tim2_size = 0x1000;
constexpr const char* tim2_parent = "40000000.timer";
enum : unsigned { CR1 = 0x00, SMCR = 0x08, SR = 0x10, EGR = 0x14, CCMR2 = 0x1c, CCER = 0x20, CNT = 0x24, PSC = 0x28,
                  ARR = 0x2c, CCR3 = 0x3c };
constexpr std::uint32_t CEN = 0x1, OPM = 0x8, UG = 0x1;
constexpr std::uint32_t CC3E = 0x100, CC3P = 0x200;
// OC3M in CCMR2's low byte: forced inactive, frozen, and PWM mode 1 (high while the count is below CCR3), without
// preload, so a new CCR3 holds at once. In PWM mode the output changes only when the comparison's result does, or
// when the mode passes from frozen into PWM (RM0436): straight from forced inactive into PWM it stays low, and the
// motor does not run [live] 2026-12-03. So the way in is through frozen, as the vendor's driver goes [firmware].
constexpr std::uint32_t forced_low = 0x40, frozen = 0x00, pwm_mode_1 = 0x60;
// The vendor's device tree: prescaler 0xd1 [dt].
constexpr std::uint32_t prescaler = 0xd1;

constexpr std::uint32_t ticks(double seconds) { return static_cast<std::uint32_t>(seconds * ticks_per_second + 0.5); }
constexpr std::uint32_t horizon = ticks(horizon_s);
// Less than this left before the pulse's end, and keep() was too late: the motor may already have stopped, and
// moving the end on could start it again.
constexpr std::uint32_t too_late = ticks(0.02);

}  // namespace

std::uint32_t GrindMotor::get(unsigned offset) const { return tim2_[offset / 4]; }
void GrindMotor::set(unsigned offset, std::uint32_t value) { tim2_[offset / 4] = value; }
void GrindMotor::mode(std::uint32_t oc3m) { set(CCMR2, (get(CCMR2) & ~0xffu) | oc3m); }

std::string GrindMotor::open() {
    // TIM2's clock is on only while a driver holds it (research/hardware.md, "Under our kernel"): its counter's enable does.
    const auto counter = by_parent("/sys/bus/counter/devices", "counter", tim2_parent);
    if (!counter) return std::string("no counter under ") + tim2_parent;
    if (read_text(*counter + "/count0/enable") != "1" && !write_text(*counter + "/count0/enable", "1"))
        return *counter + "/count0/enable: cannot be written";

    fd_ = ::open(at("/dev/mem").c_str(), O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd_ < 0) return std::string("/dev/mem: ") + std::strerror(errno);
    void* p = mmap(nullptr, tim2_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, tim2_base);
    if (p == MAP_FAILED) return std::string("/dev/mem at TIM2: ") + std::strerror(errno);
    tim2_ = static_cast<volatile std::uint32_t*>(p);

    stop();
    set(CNT, 0);  // the counter's driver lets TIM2 run free until here: no run has been made yet
    // A timer whose clock is off reads 0 whatever is written: the prescaler must read back.
    set(PSC, prescaler);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (get(PSC) != prescaler) {
        tim2_ = nullptr;
        munmap(p, tim2_size);
        return "TIM2 does not answer: its clock is off";
    }
    return "";
}

GrindMotor::~GrindMotor() {
    if (tim2_) {
        stop();
        munmap(const_cast<std::uint32_t*>(tim2_), tim2_size);
    }
    if (fd_ >= 0) close(fd_);
}

void GrindMotor::stop() {
    running_ = false;
    if (!tim2_) return;
    mode(forced_low);
    set(CR1, 0);
    set(CCER, get(CCER) & ~(CC3E | CC3P));  // the pin's pull-down holds it low [dt]
}

std::string GrindMotor::start(double seconds) {
    if (!tim2_) return "not open";
    if (!(seconds > 0 && seconds <= longest_run_s)) {
        char s[96];
        std::snprintf(s, sizeof s, "a run of %g s is outside 0 to %g s", seconds, longest_run_s);
        return s;
    }
    stop();
    ran_out_ = false;
    // Counting on its own clock, ungated: TIM3's output is the scale's 20 kHz trigger under ours (research/hardware.md).
    set(SMCR, 0);
    set(PSC, prescaler);
    set(ARR, 0xffffffffu);
    set(EGR, UG);  // loads the prescaler, the count to 0
    set(SR, 0);
    set(CNT, 0);
    end_ = ticks(seconds);
    set(CCR3, std::min(horizon, end_));
    set(CCER, (get(CCER) & ~CC3P) | CC3E);  // still forced low
    // One pulse: the counter stops itself at its end, 71 minutes on.
    set(CR1, OPM | CEN);
    running_ = true;
    mode(frozen);  // still low; held 10 ms, so that a made-up timer that looks only now and then sees it too
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    mode(pwm_mode_1);  // the motor runs from here
    return "";
}

void GrindMotor::end_at(double seconds) {
    if (!running_) return;
    const std::uint32_t wanted = ticks(std::clamp(seconds, 0.0, longest_run_s)), count = get(CNT), end = get(CCR3);
    // The pulse's end held at the run's end: a later end is too late to take once the pulse is within too_late of it.
    const bool held = end == end_;
    if (wanted > end_ && held && end - std::min(end, count) < too_late) return;
    end_ = wanted;
    if (end > end_) set(CCR3, end_);
    else if (held) set(CCR3, std::min(count + horizon, end_));
}

bool GrindMotor::keep() {
    if (!running_) return false;
    const std::uint32_t count = get(CNT), end = get(CCR3);
    if (count >= end_) {
        stop();
        return false;
    }
    if (end < end_ && end - std::min(end, count) < too_late) {
        ran_out_ = true;
        stop();
        return false;
    }
    set(CCR3, std::min(count + horizon, end_));
    return true;
}

double GrindMotor::elapsed() const { return tim2_ ? get(CNT) / ticks_per_second : 0; }

std::string GrindMotor::registers() const {
    if (!tim2_) return "";
    std::string out;
    for (const auto& [name, offset] : {std::pair{"CR1", CR1}, {"SMCR", SMCR}, {"CCMR2", CCMR2}, {"CCER", CCER},
                                       {"CNT", CNT}, {"PSC", PSC}, {"ARR", ARR}, {"CCR3", CCR3}}) {
        char line[48];
        std::snprintf(line, sizeof line, "%s = 0x%08x\n", name, get(offset));
        out += line;
    }
    return out;
}

}  // namespace coffee
