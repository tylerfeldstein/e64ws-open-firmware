// The emergency factory reset's hold, as the stock's emergencyFactoryReset.sh decides it (app/bin, started by
// S02emergencyFactoryReset) [firmware]: the top button, the bottom button and the hopper switch all read 1 (the HSG's
// gpio_value indices 0, 1 and 4; the hopper switch reads 1 with the hopper off, the hardware map "Inputs"), sampled
// every 0.1 s until the board has been up 15 s. Held to the end, FactoryResetService raises
// emergencyFactoryResetRequested and the main screen shows FactoryResetScreen ("Factory Reset?", No or Yes); let go
// before, nothing. The stock's script starts early in the boot; ours runs in the screen program, from its start: the
// three must also be held when it starts, else nothing.
#pragma once

namespace coffee {

class EmergencyHold {
public:
    enum class State { Ongoing, Requested, Released };
    static constexpr double hold_until_s = 15;  // HOLD_DURATION_INT_SEC, against the uptime in whole seconds

    // One sample: the uptime in seconds and whether the three are held. Requested or Released is final.
    State sample(double uptime_s, bool held) {
        if (state_ != State::Ongoing) return state_;
        if (!held) return state_ = State::Released;
        // The script compares the uptime's whole seconds, cut, with 15.
        if (static_cast<long>(uptime_s) >= static_cast<long>(hold_until_s)) return state_ = State::Requested;
        return state_;
    }
    State state() const { return state_; }

private:
    State state_ = State::Ongoing;
};

}  // namespace coffee
