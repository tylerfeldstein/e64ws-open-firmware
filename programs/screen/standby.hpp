// The backlight and the standby, as the stock's BacklightDriver, BrightnessManager and StandbyController do them
// (the decompiled stock's notes/application-and-screens.md 5) [firmware], driven by the screen program.
//
// The backlight is the sysfs class entry named "backlight" (/sys/class/backlight/backlight, the device tree's
// pwm-backlight on PB9, the hardware map) [dt] [live]: `brightness` takes a level, `bl_power` 1 puts it out and 0
// lights it, as BacklightDriver::setPowerEnabled writes the inverse of its argument [firmware].
#pragma once

#include <functional>
#include <optional>
#include <string>

namespace coffee {

// BacklightDriver: the levels 1 to 7 (minBacklightBrightness, maxBacklightBrightness) [firmware].
constexpr int backlight_least = 1, backlight_most = 7;

class Backlight {
public:
    // Finds the class entry by its name; false when there is none.
    bool open();
    // setBrightness: LEVEL clamped to 1..7, written only when it differs from the last one written. False when the
    // write failed.
    bool set_brightness(int level);
    int brightness() const { return level_; }
    // setPowerEnabled(ON): bl_power 0 when ON, 1 when not.
    bool set_power(bool on);
    const std::string& path() const { return path_; }

private:
    std::string path_;
    int level_ = -1;
};

// BrightnessManager::reloadBrightness: the stored System.Brightness.Backlight, or the most (7) with none or one not a
// whole number.
int stored_brightness(const std::optional<std::string>& stored);

// StandbyController: a single-shot timer of the standby time, started again by every press of a control (wakeUp);
// when it runs out, standby (sleep) unless a blocked state holds (a firmware or radio update, a grind, the disc drive
// moving). CHANGED says each change of the standby, as setActive's effects follow it: the backlight's power, the
// nozzle LED's standby pattern, the "Standby Screen" pop-up.
//
// [inferred, as the notes say (application-and-screens.md 5.1, 7.4)] the timeout's sleep when nothing blocks; a block
// that starts wakes it, and a timeout that finds one starts the timer again. Not done: the one-minute timer's wakeUp
// outside shift times, which would end every standby within a minute [open], and the shift times, which the E64 WS's
// Standby Settings do not show.
class Standby {
public:
    // setStandbyTime: the timer's interval; starts it when it is not running.
    void set_time(long seconds, long now_ms);
    long time_s() const { return seconds_; }
    // processUiButton: a press of any control wakes it and starts the timer again.
    void press(long now_ms);
    // The blocked states, as one: whether any holds now.
    void block(bool blocked, long now_ms);
    // The timer, given the time.
    void tick(long now_ms);
    bool active() const { return active_; }
    std::function<void(bool active)> changed;

private:
    void set_active(bool on);
    bool active_ = false;
    bool blocked_ = false;
    long seconds_ = 1200;  // the code's default, until the setting gives its own [firmware]
    long due_ms_ = -1;     // when the timer runs out; -1 while it is stopped
};

}  // namespace coffee
