// The grinder as an ATT client of a scale (Core, Vol 3, Part F, the Attribute Protocol, and Part G, GATT's procedures
// built on it): the scale's service found by its UUID (Find By Type Value), its characteristics (Read By Type 0x2803),
// a characteristic's Client Characteristic Configuration (Find Information, 0x2902), written; notifications taken;
// what the scale asks of us answered: our MTU, the default 23, and that we hold no attributes. Over any transport, so
// the checks play the scale with no radio.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace coffee::bookoo {

class Gatt {
public:
    using Bytes = std::vector<uint8_t>;
    struct Characteristic {
        uint16_t uuid = 0, declaration = 0, value = 0, end = 0;  // end: the last handle that may belong to it
        uint8_t properties = 0;
        bool writes_without_response() const { return properties & 0x04; }
        bool notifies() const { return properties & 0x10; }
    };
    struct Notification {
        uint16_t handle = 0;
        Bytes value;
    };

    // SEND writes one PDU, false when it could not; RECEIVE reads one, waiting at most its argument in ms, nothing when
    // none came.
    std::function<bool(const Bytes&)> send;
    std::function<std::optional<Bytes>(int)> receive;

    // The 16-bit service's characteristics with 16-bit UUIDs, in handle order: empty when done, else what failed.
    std::string discover(uint16_t service_uuid, std::vector<Characteristic>& out);
    // Notifications of C switched on: its 0x2902 found and 01 00 written to it.
    std::string subscribe(const Characteristic& c);
    // VALUE written to C: by a Write Command when C allows one, else a Write Request and its response.
    std::string write(const Characteristic& c, const Bytes& value);
    // The next notification, waited for at most WAIT_MS; the scale's own requests answered meanwhile. Nothing when
    // none came; a broken transport is said by `broken()`.
    std::optional<Notification> next(int wait_ms);
    bool broken() const { return broken_; }
    void broke() { broken_ = true; }  // the transport ended, as RECEIVE found

private:
    // A request sent and its response, or the Error Response, within 3 s; notifications that come first are kept.
    std::optional<Bytes> ask(const Bytes& request, uint8_t response, std::string& why);
    bool take(const Bytes& pdu);  // a PDU that is not the awaited response: true when it was handled
    std::vector<Notification> kept_;
    bool broken_ = false;
};

}  // namespace coffee::bookoo
