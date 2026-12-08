#include "clicks.hpp"

namespace coffee {

const char* name(Click c) {
    switch (c) {
        case Click::Pressed: return "pressed";
        case Click::Released: return "released";
        case Click::ReleasedLong: return "released long";
        case Click::Single: return "click";
        case Click::Long: return "long";
        case Click::Double: return "double";
    }
    return "?";
}

std::vector<Click> Clicks::press(long now_ms, int focus) {
    switch (state_) {
        case 0:
            focus_ = focus;
            due_ = now_ms + timer_ms;
            state_ = 1;
            return {Click::Pressed};
        case 4:
            if (focus == focus_) {
                state_ = 5;  // the second press of a double click; the first press's timer runs on
                return {};
            }
            focus_ = focus;
            due_ = now_ms + timer_ms;
            state_ = 1;
            return {Click::Pressed};
        default:
            return {};
    }
}

std::vector<Click> Clicks::release(long, int focus) {
    switch (state_) {
        case 1:
            state_ = 4;
            return {Click::Released};
        case 2:
        case 3:
            state_ = 0;
            due_ = -1;
            return {Click::ReleasedLong};
        case 5:
            state_ = 0;
            due_ = -1;
            if (focus == focus_) return {Click::Double, Click::Released};
            return {Click::Released};
        case 6:
            state_ = 0;
            due_ = -1;
            return {Click::Released};
        default:
            return {};
    }
}

std::vector<Click> Clicks::tick(long now_ms, int focus) {
    if (due_ < 0 || now_ms < due_) return {};
    due_ = -1;
    switch (state_) {
        case 1:
            state_ = 2;
            due_ = now_ms + timer_ms;
            return {};
        case 2:
            state_ = 3;
            if (focus == focus_) return {Click::Long};
            return {};
        case 4:
            state_ = 0;
            if (focus == focus_) return {Click::Single};
            return {};
        case 5:
            state_ = 6;  // the second click held too long
            return {};
        default:
            return {};
    }
}

}  // namespace coffee
