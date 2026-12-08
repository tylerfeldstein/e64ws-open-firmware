// A Bookoo scale's Bluetooth LE protocol, written from Bookoo's own documents (github.com/BooKooCode/OpenSource,
// bookoo_mini_scale/protocols.md and bookoo_ultra_scale/protocols.md, as of 2026-11-17; MIT License, Copyright (c)
// 2024 BooKoo) [community]: the service 0x0FFE; on 0xFF11, notified, the weight frames, 20 bytes, `03 0B`, and on the
// Ultra its auto-mode events `03 0D`; on 0xFF12 the commands, 6 bytes, `03 0A op d4 d5`; every frame's last byte the
// XOR of the bytes before it. What no document settles and only a scale can is marked [open] where it is used.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace coffee::bookoo {

using Bytes = std::vector<uint8_t>;

constexpr uint16_t service = 0x0FFE, weight_characteristic = 0xFF11, command_characteristic = 0xFF12;

// A scale by its advertised name: BOOKOO_SC and more (the Themis Mini and Ultra, "BOOKOO_SC_U 896058" reported of
// an Ultra [community]); BOOKOO_EM, Bookoo's espresso monitor, a pressure sensor, is not one.
inline bool is_scale(const std::string& name) { return name.rfind("BOOKOO_SC", 0) == 0; }

inline uint8_t checksum(const uint8_t* b, size_t n) {
    uint8_t x = 0;
    for (size_t i = 0; i < n; ++i) x ^= b[i];
    return x;
}

// One weight frame: the scale's timer in ms, the weight in g, the flow in g/s, the battery in % (none above 100).
struct Sample {
    long timer_ms = 0;
    double weight_g = 0, flow_gs = 0;
    std::optional<int> battery;
};

// The sign bytes are given only as "+/-": '-' (0x2D) is negative, '+', ' ' and 0x00 positive, anything else no frame.
// Other decoders take 0x2D for '-', and the Ultra's 0x2B or 0x00 for '+' (aiobookoo-Ultra) [community].
inline std::optional<int> sign_of(uint8_t b) {
    if (b == 0x2D) return -1;
    if (b == 0x2B || b == 0x20 || b == 0x00) return 1;
    return std::nullopt;
}

// A notification of 0xFF11 as a weight frame; nothing when it is another frame, a short one, or its checksum is wrong.
inline std::optional<Sample> read_weight(const Bytes& f) {
    if (f.size() < 20 || f[0] != 0x03 || f[1] != 0x0B || checksum(f.data(), 19) != f[19]) return std::nullopt;
    const auto ws = sign_of(f[6]), fs = sign_of(f[10]);
    if (!ws || !fs) return std::nullopt;
    Sample s;
    s.timer_ms = long(f[2]) << 16 | long(f[3]) << 8 | f[4];
    s.weight_g = *ws * double(long(f[7]) << 16 | long(f[8]) << 8 | f[9]) / 100.0;
    s.flow_gs = *fs * double(f[11] << 8 | f[12]) / 100.0;
    if (f[13] <= 100) s.battery = f[13];
    return s;
}

// The commands that every Bookoo scale takes (opcodes 01, 04 to 07): the timer ones act only in the scale's timing
// mode, which only its own buttons choose. The scale answers none; its next weight frames show what it did.
enum class Command : uint8_t { Tare = 0x01, StartTimer = 0x04, StopTimer = 0x05, ResetTimer = 0x06, TareAndStart = 0x07 };

inline Bytes command(Command c) {
    Bytes b = {0x03, 0x0A, uint8_t(c), 0x00, 0x00};
    b.push_back(checksum(b.data(), b.size()));
    return b;
}

}  // namespace coffee::bookoo
