// Portafilter detection: the stock's PortafilterDetection, carried into ours [firmware] (libNgxUi.so,
// the decompiled stock's application/by-namespace/PortafilterDetection.c; grinding-2.md 4, whose state 3 the code
// shows is "Free", not "no portafilter"). A portafilter put on the scale is a rise of more than 150 g between two
// stable weights; which one it is, the stored portafilter whose weight it is within that portafilter's own
// tolerance; taken off, a fall of more than 150 g, or the stock's quick drop of 50 g.
//
// Like the routine it owns no clock: its four timers run on the time the caller gives it.
#pragma once

#include <functional>
#include <optional>
#include <vector>

namespace coffee {

struct Portafilter {
    int id = 0;
    long weight_mg = 0;
    long tolerance_mg = 2000;
    int recipe_index = -1;  // -1: none
};

// PortafilterState, the stock's numbers where they are known [firmware]; None is ours, for an empty scale.
enum class PortafilterState { None = 0, Unknown = 1, Overlapping = 2, Free = 3, Recipe = 4 };
const char* name(PortafilterState s);

class PortafilterDetection {
public:
    // The stored portafilters, and whether a recipe is active.
    void set_portafilters(std::vector<Portafilter> portafilters, std::function<bool(int recipe)> active);
    void set_enabled(bool on) { enabled_ = on; }  // Grinding.Portafilter.DetectionEnabled
    // The weight is reliable only while nothing grinds and the discs rest [inferred]: unreliable, nothing is taken.
    void set_reliable(bool on) { reliable_ = on; }

    // handleStableWeight @0x3dccec: each new stable weight, in grams.
    void stable_weight(double grams, long now_ms);
    // The grinding controller's quick drop and quick raise of 50 g (weigh.hpp), as they begin.
    void quick_drop(long now_ms);
    void quick_raise(long now_ms);
    // unstablePortaFilterInsertionAssumed, as it changes: held 3 s, an insertion that never settled.
    void unstable_assumed(bool on, long now_ms);
    void tick(long now_ms);
    // A scan for a new portafilter's weight, as the stock's teach-in weighs it, the scale only: startWeightScan
    // @0x3dd064 sets the rise to 0 and says it; each stable weight after says the rise again (weightScanProgress); a
    // rise of more than 150 g starts a 2 s timer, a fall of more than 150 g stops it; at its end handleScanTimeout
    // @0x3dc3ec gives the rise, good when it is between 150 and 1000 g. stopWeightScan @0x3dd084 ends it; its timer
    // is stopped too, so that no result comes after.
    void start_scan(long now_ms);
    void stop_scan();

    PortafilterState state() const { return state_; }
    std::optional<int> recipe() const { return recipe_; }
    std::optional<int> id() const { return id_; }  // the stored portafilter recognised, in Recipe and Free
    // detectedPortafilterIndex: where the recognised one stands among the stored ones, in their order.
    std::optional<int> index() const;
    double jump_g() const { return static_cast<double>(jump_mg_) / 1000; }
    bool scanning() const { return scanning_; }

    // portafilterInserted(recipe, unstable): the recipe only when the state is Recipe.
    std::function<void(std::optional<int> recipe, bool unstable)> on_inserted;
    std::function<void()> on_removed;
    std::function<void()> on_fast_swap;  // portafilerFastSwapDetected, the stock's spelling
    std::function<void(bool ok, double grams)> on_scan;
    std::function<void(double grams)> on_scan_progress;

private:
    void detect(long weight_mg);
    void removed();
    static void start(long& timer, long now_ms, long after_ms) { timer = now_ms + after_ms; }
    static void stop(long& timer) { timer = -1; }

    std::vector<Portafilter> portafilters_;
    std::function<bool(int)> active_;
    bool enabled_ = true, reliable_ = true;
    bool has_ref_ = false, swap_ = false, scanning_ = false;
    long ref_mg_ = 0, jump_mg_ = 0;
    int fast_ = 2;  // the fast-swap state, +0x98; 2 at the start [firmware]
    PortafilterState state_ = PortafilterState::None;
    std::optional<int> recipe_, id_;
    // The constructor's four single-shot timers (@0x3e011c): their deadlines, -1 when stopped.
    long scan_timer_ = -1;      // +0x34, 2000 ms: a scan's end
    long insert_timer_ = -1;    // +0x4c, 0 ms: the insertion checked on the next pass
    long remove_timer_ = -1;    // +0x64, 50 ms: handlePortafilterRemoved
    long unstable_timer_ = -1;  // +0x80, 3000 ms: processUnstableInsertionConfirmed
};

}  // namespace coffee
