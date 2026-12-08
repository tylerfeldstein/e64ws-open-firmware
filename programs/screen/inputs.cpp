#include "inputs.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee {

const char* name(Control c) {
    switch (c) {
        case Control::Top: return "top";
        case Control::Bottom: return "bottom";
        case Control::Knob: return "knob";
    }
    return "?";
}

Inputs::~Inputs() {
    if (keys_ >= 0) close(keys_);
    if (knob_ >= 0) close(knob_);
}

std::string Inputs::open() {
    const auto keys = input_device("gpio-keys"), knob = input_device("rotary-encoder");
    if (!keys) return "no input device gpio-keys";
    if (!knob) return "no input device rotary-encoder";
    keys_ = ::open(at(*keys).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (keys_ < 0) return *keys + ": " + std::strerror(errno);
    knob_ = ::open(at(*knob).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (knob_ < 0) return *knob + ": " + std::strerror(errno);
    return "";
}

bool Inputs::emergency_combination() const {
    unsigned char bits[KEY_MAX / 8 + 1] = {};
    if (keys_ < 0 || ioctl(keys_, EVIOCGKEY(sizeof bits), bits) < 0) return false;
    const auto down = [&](int code) { return (bits[code / 8] >> (code % 8)) & 1; };
    return down(KEY_1) && down(KEY_2) && down(KEY_6);
}

void Inputs::read() {
    input_event e{};
    while (keys_ >= 0 && ::read(keys_, &e, sizeof e) == static_cast<ssize_t>(sizeof e)) {
        if (e.type != EV_KEY || e.value == 2) continue;  // no auto-repeat
        const bool pressed = e.value == 1;
        if (e.code == KEY_1 && on_key) on_key(Control::Top, pressed);
        if (e.code == KEY_2 && on_key) on_key(Control::Bottom, pressed);
        if (e.code == KEY_3 && on_key) on_key(Control::Knob, pressed);
    }
    while (knob_ >= 0 && ::read(knob_, &e, sizeof e) == static_cast<ssize_t>(sizeof e)) {
        if (e.type == EV_REL && e.code == REL_X && e.value != 0 && on_turn) on_turn(-e.value);
    }
}

}  // namespace coffee
