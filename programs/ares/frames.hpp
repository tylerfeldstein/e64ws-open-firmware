// The ARES's frame, both ways (../../research/wendougee-link.md, "The frame, both ways"):
//   FF 55 <station hi> <station lo> <type> 00 <length> <payload> <sum>
// the sum the 8-bit sum of every byte after the first FF, to the payload's last [firmware] (the Data S radio's sum8 and
// grinder_send_from_mainboard @ 4200e94e). Written for ours from what the machine's firmware does.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace coffee::ares {

using Bytes = std::vector<uint8_t>;

// The types the link uses [firmware].
constexpr uint8_t station_id = 0x03;   // grinder -> machine: its station id
constexpr uint8_t values = 0x20;       // both ways: three 16-bit values
constexpr uint8_t station_ack = 0x8A;  // machine -> grinder: the station id taken

inline uint8_t sum8(const uint8_t* b, size_t n) {
    uint8_t s = 0;
    for (size_t i = 0; i < n; ++i) s = uint8_t(s + b[i]);
    return s;
}

inline Bytes frame(uint16_t station, uint8_t type, const Bytes& payload) {
    Bytes f = {0xFF, 0x55, uint8_t(station >> 8), uint8_t(station), type, 0x00, uint8_t(payload.size())};
    f.insert(f.end(), payload.begin(), payload.end());
    f.push_back(sum8(f.data() + 1, f.size() - 1));
    return f;
}

// Three values big-endian, as type 0x20 carries them.
inline Bytes three(uint16_t a, uint16_t b, uint16_t c) {
    return {uint8_t(a >> 8), uint8_t(a), uint8_t(b >> 8), uint8_t(b), uint8_t(c >> 8), uint8_t(c)};
}

struct Frame {
    uint16_t station = 0;
    uint8_t type = 0;
    Bytes payload;
    bool sum_good = false;
    uint16_t value(size_t i) const { return payload.size() >= 2 * i + 2 ? uint16_t(payload[2 * i] << 8 | payload[2 * i + 1]) : 0; }
};

// Nothing when it is not an FF 55 frame or is cut short; a wrong sum is said, not refused, as the machine's radio does
// not check it either [firmware] RA-BUG-13.
inline std::optional<Frame> parse(const Bytes& f) {
    if (f.size() < 8 || f[0] != 0xFF || f[1] != 0x55) return std::nullopt;
    const size_t n = f[6];
    if (f.size() < 8 + n) return std::nullopt;
    Frame p;
    p.station = uint16_t(f[2] << 8 | f[3]);
    p.type = f[4];
    p.payload.assign(f.begin() + 7, f.begin() + 7 + long(n));
    p.sum_good = sum8(f.data() + 1, 6 + n) == f[7 + n];
    return p;
}

}  // namespace coffee::ares
