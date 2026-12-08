#include "gatt.hpp"

#include <chrono>
#include <cstdio>

namespace coffee::bookoo {

namespace {

uint16_t u16(const Gatt::Bytes& b, size_t i) { return uint16_t(b[i] | b[i + 1] << 8); }
void put16(Gatt::Bytes& b, uint16_t v) {
    b.push_back(uint8_t(v));
    b.push_back(uint8_t(v >> 8));
}

std::string att_error(const Gatt::Bytes& e) {
    char t[64];
    std::snprintf(t, sizeof t, "ATT error 0x%02X at handle 0x%04X", e.size() >= 5 ? e[4] : 0, e.size() >= 5 ? u16(e, 2) : 0);
    return t;
}

// Requests a client sends (Core, Vol 3, Part F, 3.4): what the scale may ask of us.
bool is_request(uint8_t op) {
    switch (op) {
        case 0x02: case 0x04: case 0x06: case 0x08: case 0x0A: case 0x0C: case 0x0E: case 0x10: case 0x12: case 0x16: case 0x18: case 0x20:
            return true;
        default:
            return false;
    }
}

}  // namespace

bool Gatt::take(const Bytes& pdu) {
    if (pdu.empty()) return true;
    const uint8_t op = pdu[0];
    if (op == 0x1B && pdu.size() >= 3) {  // Handle Value Notification
        kept_.push_back({u16(pdu, 1), Bytes(pdu.begin() + 3, pdu.end())});
        return true;
    }
    if (op == 0x1D && pdu.size() >= 3) {  // Handle Value Indication, confirmed
        kept_.push_back({u16(pdu, 1), Bytes(pdu.begin() + 3, pdu.end())});
        if (!send({0x1E})) broken_ = true;
        return true;
    }
    if (op == 0x02) {  // Exchange MTU: ours is the default
        if (!send({0x03, 23, 0})) broken_ = true;
        return true;
    }
    if (is_request(op)) {  // anything else it asks: we hold no attributes
        Bytes e = {0x01, op};
        put16(e, pdu.size() >= 3 ? u16(pdu, 1) : 0);
        e.push_back(op == 0x12 || op == 0x0A || op == 0x0C || op == 0x16 || op == 0x18 ? 0x01 : 0x0A);  // invalid handle, else not found
        if (!send(e)) broken_ = true;
        return true;
    }
    return false;  // a command or a confirmation from it, or a response to nothing we asked: dropped
}

std::optional<Gatt::Bytes> Gatt::ask(const Bytes& request, uint8_t response, std::string& why) {
    if (!send(request)) {
        broken_ = true;
        why = "the scale's channel could not be written";
        return std::nullopt;
    }
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < until) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
        auto pdu = receive(int(std::max<long long>(left, 1)));
        if (!pdu) {
            if (broken_) break;
            continue;
        }
        if (pdu->empty()) continue;
        if ((*pdu)[0] == response) return pdu;
        if ((*pdu)[0] == 0x01 && pdu->size() >= 5 && (*pdu)[1] == request[0]) {
            why = att_error(*pdu);
            return pdu;
        }
        take(*pdu);
    }
    why = "no answer from the scale within 3 s";
    return std::nullopt;
}

std::string Gatt::discover(uint16_t service_uuid, std::vector<Characteristic>& out) {
    out.clear();
    std::string why;
    // The service's handles: Find By Type Value, the primary service declaration 0x2800 with its UUID.
    Bytes req = {0x06};
    put16(req, 0x0001);
    put16(req, 0xFFFF);
    put16(req, 0x2800);
    put16(req, service_uuid);
    const auto found = ask(req, 0x07, why);
    if (!found || (*found)[0] != 0x07 || found->size() < 5) {
        char t[48];
        std::snprintf(t, sizeof t, "service %04X not found", service_uuid);
        return why.empty() ? t : std::string(t) + ": " + why;
    }
    const uint16_t first = u16(*found, 1), last = u16(*found, 3);
    // Its characteristics: Read By Type of the declaration 0x2803, again after the last one found, until none is left.
    for (uint16_t start = first; start <= last && start != 0;) {
        Bytes r = {0x08};
        put16(r, start);
        put16(r, last);
        put16(r, 0x2803);
        why.clear();
        const auto got = ask(r, 0x09, why);
        if (!got) return why;
        if ((*got)[0] == 0x01) break;  // Attribute Not Found: no more
        const size_t n = got->size() >= 2 ? (*got)[1] : 0;
        if (n < 5) return "a malformed characteristic list";
        uint16_t next = 0;
        for (size_t i = 2; i + n <= got->size(); i += n) {
            Characteristic c;
            c.declaration = u16(*got, i);
            c.properties = (*got)[i + 2];
            c.value = u16(*got, i + 3);
            c.uuid = n == 7 ? u16(*got, i + 5) : n == 21 ? u16(*got, i + 5 + 12) : 0;  // a 128-bit UUID on the base: its 16 bits
            c.end = last;
            if (!out.empty()) out.back().end = uint16_t(c.declaration - 1);
            out.push_back(c);
            next = c.value;
        }
        if (next == 0 || next >= last) break;
        start = uint16_t(next + 1);
    }
    if (out.empty()) return "the service has no characteristics";
    return "";
}

std::string Gatt::subscribe(const Characteristic& c) {
    std::string why;
    uint16_t cccd = 0;
    for (uint16_t start = uint16_t(c.value + 1); start <= c.end && start != 0 && !cccd;) {
        Bytes r = {0x04};
        put16(r, start);
        put16(r, c.end);
        const auto got = ask(r, 0x05, why);
        if (!got) return why;
        if ((*got)[0] == 0x01 || got->size() < 2) break;
        const size_t n = (*got)[1] == 1 ? 4 : 18;
        uint16_t h = 0;
        for (size_t i = 2; i + n <= got->size(); i += n) {
            h = u16(*got, i);
            if (n == 4 && u16(*got, i + 2) == 0x2902) {
                cccd = h;
                break;
            }
        }
        if (h == 0 || h >= c.end) break;
        start = uint16_t(h + 1);
    }
    char t[48];
    std::snprintf(t, sizeof t, "characteristic %04X", c.uuid);
    if (!cccd) return std::string(t) + " has no client configuration" + (why.empty() ? "" : ": " + why);
    Bytes w = {0x12};
    put16(w, cccd);
    put16(w, 0x0001);
    const auto got = ask(w, 0x13, why);
    if (!got) return why;
    if ((*got)[0] == 0x01) return std::string(t) + "'s notifications: " + why;
    return "";
}

std::string Gatt::write(const Characteristic& c, const Bytes& value) {
    Bytes w = {uint8_t(c.writes_without_response() ? 0x52 : 0x12)};
    put16(w, c.value);
    w.insert(w.end(), value.begin(), value.end());
    if (c.writes_without_response()) {
        if (!send(w)) {
            broken_ = true;
            return "the scale's channel could not be written";
        }
        return "";
    }
    std::string why;
    const auto got = ask(w, 0x13, why);
    if (!got) return why;
    return (*got)[0] == 0x01 ? why : "";
}

std::optional<Gatt::Notification> Gatt::next(int wait_ms) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    while (kept_.empty() && !broken_) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
        if (left <= 0) break;
        const auto pdu = receive(int(left));
        if (!pdu) {
            if (broken_) break;
            continue;
        }
        take(*pdu);
    }
    if (kept_.empty()) return std::nullopt;
    auto n = kept_.front();
    kept_.erase(kept_.begin());
    return n;
}

}  // namespace coffee::bookoo
