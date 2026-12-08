// The buttons' clicks: the stock's UiStateController::stateMachineStep, carried into ours state for state [firmware]
// the decompiled stock's notes/application-and-screens.md 1.2. One machine for each of the three controls (the
// top button, the bottom button, the knob's push). A press and a release are given at once; a single click 400 ms
// after the press when released by then; a long press 800 ms after the press while still held; a double click when
// a second press starts within 400 ms of the first and is let go. A click, long press or double click is dropped
// when the screen in front (the "focus") changed since the press. No auto-repeat.
//
// It owns no clock: the caller gives it the time and the focus with every call.
#pragma once

#include <vector>

namespace coffee {

enum class Click { Pressed, Released, ReleasedLong, Single, Long, Double };
const char* name(Click c);

class Clicks {
public:
    static constexpr long timer_ms = 400;  // startTimer(400, Qt::CoarseTimer), single shot

    std::vector<Click> press(long now_ms, int focus);
    std::vector<Click> release(long now_ms, int focus);
    // The timer, when it is due.
    std::vector<Click> tick(long now_ms, int focus);
    // resetButtonStates: back to idle, with nothing given.
    void reset() { state_ = 0, due_ = -1; }

private:
    int state_ = 0;
    long due_ = -1;
    int focus_ = 0;
};

}  // namespace coffee
