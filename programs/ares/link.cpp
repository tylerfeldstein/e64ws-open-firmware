#include "link.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace coffee::ares {

std::string hex(const Bytes& b) {
    std::string s;
    char t[4];
    for (size_t i = 0; i < b.size(); ++i) {
        std::snprintf(t, sizeof t, i ? " %02X" : "%02X", b[i]);
        s += t;
    }
    return s;
}

bool peer_allowed(const std::string& paired, const std::string& peer) {
    if (paired.empty()) return true;
    if (paired.size() != peer.size()) return false;
    for (size_t i = 0; i < paired.size(); ++i)
        if (std::toupper(static_cast<unsigned char>(paired[i])) != std::toupper(static_cast<unsigned char>(peer[i]))) return false;
    return true;
}

void AresLink::subscribed(bool now, long now_ms) {
    if (now == subscribed_) return;
    subscribed_ = now;
    if (!now) return log("the machine unsubscribed from FFE2");
    log("the machine subscribed to FFE2");
    // Not from inside the subscription's own event: sent there the radio lost it, half a second after it took it
    // at once [live] (../../research/wendougee-link.md).
    station_taken_ = false;
    station_tries_ = 0;
    station_due_ms_ = now_ms + 500;
    values_due_ms_ = now_ms + 1000;
    machine_station_.reset();
    counter_.reset();
}

void AresLink::received(const Bytes& data) {
    const auto f = parse(data);
    if (!f) return log("<- " + hex(data) + "   not an FF 55 frame");
    const std::string sum = f->sum_good ? "" : "   (its sum is wrong)";
    if (machine_station_ != f->station) {
        machine_station_ = f->station;
        if (f->station == station_) station_taken_ = true;
        log("the machine's frames carry station " + std::to_string(f->station) + (f->station == station_ ? ": ours, taken" : ""));
    }
    if (f->type == station_ack) {
        station_taken_ = true;
        return log("<- " + hex(data) + "   the station id taken" + sum);
    }
    if (f->type == values && f->payload.size() == 6) {
        const Adjustment a{f->value(0), f->value(2), f->value(1)};
        if (!counter_) {
            counter_ = uint16_t(a.counter);
            return log("<- " + hex(data) + "   R452 " + std::to_string(a.direction) + ", R453 " + std::to_string(a.counter) +
                       ", R454 " + std::to_string(a.size) + ": the counter as it is, no adjustment" + sum);
        }
        if (*counter_ == a.counter) return;   // the same, sent again every 200 ms
        counter_ = uint16_t(a.counter);
        const char* way = a.direction == 0 ? "finer" : a.direction == 1 ? "coarser" : "none";
        log("<- " + hex(data) + "   the machine asks " + way + " by " + std::to_string(a.size) + ", counter " +
            std::to_string(a.counter) + sum);
        if (on_adjustment) on_adjustment(a);
        return;
    }
    char t[48];
    std::snprintf(t, sizeof t, "   type %02X, station %u", f->type, f->station);
    log("<- " + hex(data) + t + sum);
}

std::vector<Bytes> AresLink::tick(long now_ms, double distance_um, uint16_t doses) {
    std::vector<Bytes> out;
    if (!subscribed_) return out;
    if (!station_taken_ && station_tries_ < 15 && now_ms >= station_due_ms_) {
        out.push_back(frame(station_, station_id, {uint8_t(station_ >> 8), uint8_t(station_)}));
        log("-> " + hex(out.back()) + "   station id " + std::to_string(station_) + ", try " + std::to_string(++station_tries_));
        station_due_ms_ = now_ms + 2000;
    }
    if (now_ms >= values_due_ms_) {
        values_due_ms_ = now_ms + 1000;
        const long um = std::lround(std::isfinite(distance_um) ? distance_um : 0);
        out.push_back(frame(station_, values, three(0, uint16_t(um < 0 ? 0 : um > 65535 ? 65535 : um), doses)));
    }
    return out;
}

}  // namespace coffee::ares
