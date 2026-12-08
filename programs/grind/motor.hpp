// The grind motor: PA2 MOTOR_ON, TIM2's channel 3, high while the motor runs (the hardware map, "The grind
// motor"). No open kernel has the vendor's one-pulse driver, so TIM2's registers are written through /dev/mem.
//
// The pulse ends by itself. Channel 3 is in PWM mode 1, high while TIM2's count is below CCR3, and CCR3 is kept at
// most `horizon_s` ahead of the count, never past the run's end. So the motor stops at the run's end with nothing
// done, and a program that dies or hangs leaves it running for at most `horizon_s` more.
#pragma once

#include <cstdint>
#include <string>

namespace coffee {

// TIM2's tick, prescaled by 0xd1 + 1 as the vendor's device tree sets it: the stock writes seconds times this
// (the decompiled stock's notes/grinding-2.md) [firmware].
constexpr double ticks_per_second = 999415.93;
// The stock's hard limit on one run [firmware].
constexpr double longest_run_s = 130;
// How far ahead of the count the pulse's end is kept.
constexpr double horizon_s = 0.25;

class GrindMotor {
public:
    // Holds TIM2's clock through its counter, maps its registers, and puts the motor at rest. Empty when done,
    // else what went wrong.
    std::string open();
    ~GrindMotor();

    // Starts a run of `seconds`, 0 to longest_run_s. Empty when started.
    std::string start(double seconds);
    // Called at least every horizon_s / 5: moves the pulse's end on. False once the run is over, by its time or
    // because it was called too late, and the motor stopped.
    bool keep();
    // Moves the run's end to `seconds` after it started, as the stock's updateTimer does while it grinds by weight
    // (grinding.md 1.5), never past longest_run_s; an end already passed stops it at the next keep(). A later end
    // moves the pulse's end on at once when it was held at the run's end, unless the pulse is within its last 20 ms,
    // when it may already have ended: then the run keeps its end, and ends by its time, not as a pulse run out.
    void end_at(double seconds);
    // At rest: the output forced low, the timer stopped, the channel off. Safe to call at any time.
    void stop();

    bool ran_out() const { return ran_out_; }
    // Seconds since the run started, by TIM2's own count.
    double elapsed() const;
    // The registers that say what TIM2 does, one "NAME = 0x…" a line.
    std::string registers() const;

private:
    std::uint32_t get(unsigned offset) const;
    void set(unsigned offset, std::uint32_t value);
    void mode(std::uint32_t oc3m);

    volatile std::uint32_t* tim2_ = nullptr;
    int fd_ = -1;
    std::uint32_t end_ = 0;
    bool running_ = false;
    bool ran_out_ = false;
};

}  // namespace coffee
