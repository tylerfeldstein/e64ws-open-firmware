// The grinder's attributes as an ARES has them (../../research/wendougee-link.md, "What the grinder must be"), and the
// Attribute Protocol that serves them (Bluetooth Core, Vol 3, Part F): what a Bluedroid client, the Data S's radio,
// asks to find the service FFE0 and its characteristics, read them, write FFE1 and subscribe to FFE2. Bytes in, bytes
// out, so that it is tried with no radio (test.cpp).
//
//   handle  type    what
//   1       0x2800  GAP service 0x1800
//   2       0x2803  its Device Name, read
//   3       0x2A00  the name
//   4       0x2800  service 0xFFE0
//   5       0x2803  FFE1: write, write without response
//   6       0xFFE1  the machine's frames to the grinder
//   7       0x2803  FFE2: read, notify
//   8       0xFFE2  the grinder's frames to the machine, by notification
//   9       0x2902  FFE2's client configuration: 01 00 to subscribe
//   10      0x2803  FFE3: read, write, write without response
//   11      0xFFE3  nothing the machine uses [firmware]
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace coffee::ares {

class Att {
public:
    using Bytes = std::vector<uint8_t>;
    static constexpr uint16_t ffe1 = 6, ffe2 = 8, ffe2_cccd = 9;
    // The ATT MTU ours keeps: the least, 23, which every frame of the link fits [firmware: 8 + 6 bytes at most].
    static constexpr uint16_t mtu = 23;

    explicit Att(const std::string& name);

    // A PDU from the client; the answer to send back, empty when none is due (a command, a confirmation).
    Bytes handle(const Bytes& pdu);
    // The notification of FFE2 carrying `value`, or nothing while the client has not subscribed.
    Bytes notification(const Bytes& value);

    bool subscribed() const { return cccd_ & 1; }
    // The link's start: the client's subscription forgotten, as a new connection begins with none.
    void reset() { cccd_ = 0; }

    std::function<void(const Bytes&)> on_ffe1;      // each write to FFE1
    std::function<void(bool)> on_subscription;      // each write of FFE2's 0x2902, notifications on or off

private:
    struct Attribute {
        uint16_t handle;
        uint16_t type;
        Bytes value;
        bool readable, writable;
        uint16_t group_end;  // a service's last handle
    };
    Bytes error(uint8_t request, uint16_t handle, uint8_t code) const;
    Attribute* find(uint16_t handle);
    Bytes write(uint16_t handle, const Bytes& value, bool respond);
    std::vector<Attribute> attributes_;
    uint16_t cccd_ = 0;
};

}  // namespace coffee::ares
