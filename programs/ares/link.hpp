// The ARES's side of the link with the Data S (../../research/wendougee-link.md), over the frames of frames.hpp: what it sends
// the machine and when, and what it makes of what the machine sends. Time comes in, frames go out, so that it is tried
// with no radio (test.cpp).
//
// Once the machine has subscribed to FFE2: the station id (type 0x03) half a second after, again every 2 s until the
// machine takes it (its 0x8A answer, or its own frames carrying the id), at most 15 times; and every second the three
// values (type 0x20): R449 0, R450 the disc distance in µm, which the main board does not read, R451 the doses ground,
// whose change is what lets the main board adjust once [firmware] MB-GRIND-01, MB-REG-045.
// From the machine, every 200 ms, R452 the direction (0 finer, 1 coarser, 2 none), R453 a counter raised at each
// adjustment, R454 its size [firmware] MB-GRIND-04: the counter's first value after a subscription is only
// remembered; each change after it is an adjustment asked for.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "frames.hpp"

namespace coffee::ares {

struct Adjustment {
    int direction;   // 0 finer, 1 coarser, 2 none
    int size;        // the machine's steps, at most 16 [firmware]
    int counter;
};

class AresLink {
public:
    explicit AresLink(uint16_t station = 1) : station_(station) {}

    void subscribed(bool now, long now_ms);
    void received(const Bytes& data);
    // What is due at `now_ms`, given the grinder's distance in µm and its doses ground: frames to notify, oldest first.
    std::vector<Bytes> tick(long now_ms, double distance_um, uint16_t doses);

    bool station_taken() const { return station_taken_; }
    std::function<void(const std::string&)> say;             // a line for the log
    std::function<void(const Adjustment&)> on_adjustment;    // each adjustment the machine asks for

private:
    void log(const std::string& line) { if (say) say(line); }
    uint16_t station_;
    bool subscribed_ = false, station_taken_ = false;
    long station_due_ms_ = 0, values_due_ms_ = 0;
    int station_tries_ = 0;
    std::optional<uint16_t> machine_station_, counter_;
};

std::string hex(const Bytes& b);

// Whether a machine at PEER may stay connected, PAIRED being Wendougee.Peer: any while none is paired, so that the
// panel can pair it; else the paired address alone, its letters in either case (../../research/wendougee-link.md, "On the grinder's side").
bool peer_allowed(const std::string& paired, const std::string& peer);

}  // namespace coffee::ares
