// The three controls and the knob, read from their input devices, found by name (the hardware map, "Inputs"):
// `gpio-keys` gives the top button (KEY_1), the bottom button (KEY_2) and the knob's push (KEY_3); `rotary-encoder`
// the knob's turns, on its relative axis 0. The stock gives a screen the turn negated [firmware]
// application-and-screens.md 2.1; on this grinder clockwise is −1 [live, 2026-11-26], so clockwise is +1 here:
// the next entry, down.
#pragma once

#include <functional>
#include <string>

namespace coffee {

enum class Control { Top, Bottom, Knob };
const char* name(Control c);

class Inputs {
public:
    ~Inputs();
    std::string open();
    int keys_fd() const { return keys_; }
    int knob_fd() const { return knob_; }
    // Reads what has come on either, and gives each press, release and turn.
    void read();
    // Whether the top and bottom buttons and the hopper switch (KEY_1, KEY_2, KEY_6 of gpio-keys) all read pressed
    // now, by EVIOCGKEY: the emergency factory reset's combination (emergency.hpp).
    bool emergency_combination() const;
    std::function<void(Control, bool pressed)> on_key;
    std::function<void(int offset)> on_turn;

private:
    int keys_ = -1, knob_ = -1;
};

}  // namespace coffee
