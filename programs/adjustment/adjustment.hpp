// The adjustment of the disc distance: its motor, through the driver chip, and its hall counter. The hardware map's
// "The adjustment's position" and "The adjustment motor (AGSA)" are its map; the stock controller it follows is in
// the stock's notes, burr-distance.md and burr-distance-2.md [firmware].
//
// The counter starts at 0 at every boot, where the stored distance is. The stock's limits on a distance (agsaLimitLower
// and agsaLimitUpper, 5 to 391 µm here) are the caller's to keep; this keeps only the counter's own reach. A watcher, a
// process of its own, stops the motor if this program dies or if the counter leaves that reach, whatever this program
// is doing.
#pragma once

#include <optional>
#include <string>
#include <sys/types.h>

namespace coffee {

// The hall counter's counts: 45 a micrometre, rising as the distance grows [firmware] (burr-distance-2.md 3.4).
constexpr int counts_per_um = 45;
// The counter's reach either way of where the discs were at the boot, in counts: about the 16-bit counter's whole
// signed range, 711 µm either way. Nothing drives past it.
constexpr int reach_counts = 32000;
// The swing-back before the last approach, in counts: the stock's 30 µm (the E64 WS's variant, burr-distance-2.md
// 1.3).
constexpr int swing_counts = 30 * counts_per_um;

enum class Way { coarser, finer };
const char* name(Way way);

// One run of the motor: where the counter was at the start, when the motor was stopped, and once it had stopped
// turning; how long it ran; what stopped it.
struct Pulse {
    int start = 0, at_stop = 0, end = 0;
    double ms = 0;
    // "time" or "counts" when it went as asked; else "reach", "wrong way", "fault", "current", "runs at rest",
    // "counter", or "refused: …"
    std::string stopped_by;
    bool ok() const { return stopped_by == "time" || stopped_by == "counts"; }
};

class Adjustment {
public:
    // Finds every line by name and starts the watcher. Empty when all is there, else what is missing.
    std::string open();
    // The counter, signed: counts from where the discs were at the boot.
    std::optional<int> count() const;
    // The driver's fault line, as gpio-keys reports it (its active level is [open]).
    std::optional<bool> fault() const;
    // The motor's current, mA: 1 mA a millivolt [firmware].
    std::optional<double> current_ma() const;
    // Runs the motor `way` for at most `max_ms`, or until the counter has moved `max_counts`, never past the counter's reach.
    Pulse pulse(Way way, int max_ms, int max_counts);
    // Drives the counter to `target` (counts), within `tolerance`, the last approach always toward finer, as the
    // stock's is (burr-distance.md 2.3), in at most `timeout_ms`. Empty when it is there, else why not. As the
    // stock's controller does (Start, DriveToSwingPos, FinalTarget): from below the swing position, target plus the
    // swing-back, the discs go up to it first, then down to the target; from above it, straight down; a target missed
    // is approached again from the swing position.
    std::string go_to(int target, int tolerance = 3, int timeout_ms = 0);
    // The stock's drive timeout for a move of `counts`: 10 s, and half again the time it takes at 24 µm/s
    // (agsaTimeoutTimerStart, burr-distance.md 2.6, burr-distance-2.md 1.4).
    static int stock_timeout_ms(int counts);
    // The motor off, then the driver asleep.
    void stop();
    ~Adjustment();

    // What the last calls found, for the caller to say.
    std::string log;

private:
    std::string counter_, pwm_, keys_, current_;
    double current_scale_ = 0;
    int runout_ = 5;  // counts the motor coasts after a stop: learnt from each pulse
    pid_t watcher_ = -1;
    int watcher_pipe_ = -1;
    void run(bool on);
    void awake(bool on);
};

}  // namespace coffee
