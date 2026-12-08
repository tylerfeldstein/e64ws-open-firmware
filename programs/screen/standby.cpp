#include "standby.hpp"

#include <algorithm>
#include <cstdlib>

#include "../board/board.hpp"

namespace coffee {

namespace {
constexpr const char* backlights = "/sys/class/backlight";
}

bool Backlight::open() {
    for (const auto& e : entries(backlights))
        if (e == "backlight") {
            path_ = std::string(backlights) + "/" + e;
            level_ = -1;
            return true;
        }
    path_.clear();
    return false;
}

bool Backlight::set_brightness(int level) {
    level = std::clamp(level, backlight_least, backlight_most);
    if (level == level_) return true;
    if (path_.empty() || !write_text(path_ + "/brightness", std::to_string(level))) return false;
    level_ = level;
    return true;
}

bool Backlight::set_power(bool on) { return !path_.empty() && write_text(path_ + "/bl_power", on ? "0" : "1"); }

int stored_brightness(const std::optional<std::string>& stored) {
    if (!stored || stored->empty()) return backlight_most;
    char* end = nullptr;
    const long v = std::strtol(stored->c_str(), &end, 10);
    if (*end != '\0') return backlight_most;
    return std::clamp(static_cast<int>(v), backlight_least, backlight_most);
}

void Standby::set_time(long seconds, long now_ms) {
    if (seconds <= 0) return;
    seconds_ = seconds;
    if (due_ms_ < 0 && !active_) due_ms_ = now_ms + seconds_ * 1000;
}

void Standby::press(long now_ms) {
    set_active(false);
    due_ms_ = now_ms + seconds_ * 1000;
}

void Standby::block(bool blocked, long now_ms) {
    if (blocked == blocked_) return;
    blocked_ = blocked;
    if (blocked && active_) press(now_ms);
}

void Standby::tick(long now_ms) {
    if (due_ms_ < 0 || now_ms < due_ms_) return;
    if (blocked_) {
        due_ms_ = now_ms + seconds_ * 1000;
        return;
    }
    set_active(true);
}

void Standby::set_active(bool on) {
    if (on) due_ms_ = -1;
    if (active_ == on) return;
    active_ = on;
    if (changed) changed(on);
}

}  // namespace coffee
