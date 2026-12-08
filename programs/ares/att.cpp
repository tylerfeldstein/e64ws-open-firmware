#include "att.hpp"

#include <algorithm>

namespace coffee::ares {

namespace {

// The opcodes and error codes of the Attribute Protocol (Core, Vol 3, Part F, 3.4 and 3.4.1.1).
enum : uint8_t {
    error_rsp = 0x01, mtu_req = 0x02, mtu_rsp = 0x03, find_info_req = 0x04, find_info_rsp = 0x05,
    find_by_type_req = 0x06, find_by_type_rsp = 0x07, read_by_type_req = 0x08, read_by_type_rsp = 0x09,
    read_req = 0x0A, read_rsp = 0x0B, read_blob_req = 0x0C, read_blob_rsp = 0x0D, read_group_req = 0x10,
    read_group_rsp = 0x11, write_req = 0x12, write_rsp = 0x13, notify = 0x1B, confirm = 0x1E, write_cmd = 0x52,
};
enum : uint8_t {
    invalid_handle = 0x01, read_not_permitted = 0x02, write_not_permitted = 0x03, invalid_pdu = 0x04,
    request_not_supported = 0x06, invalid_offset = 0x07, not_found = 0x0A,
};
constexpr uint16_t primary = 0x2800, characteristic = 0x2803, cccd_type = 0x2902;

uint16_t u16(const Att::Bytes& b, size_t at) { return uint16_t(b[at] | b[at + 1] << 8); }
void put16(Att::Bytes& b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
Att::Bytes le16(uint16_t v) { return {uint8_t(v), uint8_t(v >> 8)}; }

// A UUID as a request carries it, 2 or 16 bytes, as a 16-bit one; 0 when it is a 128-bit UUID off the Bluetooth base.
uint16_t uuid16(const Att::Bytes& b, size_t at, size_t n) {
    if (n == 2) return u16(b, at);
    static const uint8_t base[16] = {0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00, 0, 0, 0, 0};
    if (n != 16 || !std::equal(base, base + 12, b.begin() + long(at)) || b[at + 14] || b[at + 15]) return 0;
    return u16(b, at + 12);
}

// A characteristic's declaration: its properties, its value's handle, its UUID.
Att::Bytes declaration(uint8_t properties, uint16_t value_handle, uint16_t uuid) {
    Att::Bytes d = {properties};
    put16(d, value_handle);
    put16(d, uuid);
    return d;
}

}  // namespace

Att::Att(const std::string& name) {
    const Bytes text(name.begin(), name.end());
    attributes_ = {
        {1, primary, le16(0x1800), true, false, 3},
        {2, characteristic, declaration(0x02, 3, 0x2A00), true, false, 0},
        {3, 0x2A00, text, true, false, 0},
        {4, primary, le16(0xFFE0), true, false, 11},
        {5, characteristic, declaration(0x0C, 6, 0xFFE1), true, false, 0},
        {6, 0xFFE1, {}, false, true, 0},
        {7, characteristic, declaration(0x12, 8, 0xFFE2), true, false, 0},
        {8, 0xFFE2, {}, true, false, 0},
        {9, cccd_type, {0, 0}, true, true, 0},
        {10, characteristic, declaration(0x0E, 11, 0xFFE3), true, false, 0},
        {11, 0xFFE3, {}, true, true, 0},
    };
}

Att::Attribute* Att::find(uint16_t handle) {
    for (auto& a : attributes_) if (a.handle == handle) return &a;
    return nullptr;
}

Att::Bytes Att::error(uint8_t request, uint16_t handle, uint8_t code) const {
    Bytes e = {error_rsp, request};
    put16(e, handle);
    e.push_back(code);
    return e;
}

Att::Bytes Att::write(uint16_t handle, const Bytes& value, bool respond) {
    Attribute* a = find(handle);
    if (!a) return respond ? error(write_req, handle, invalid_handle) : Bytes{};
    if (!a->writable) return respond ? error(write_req, handle, write_not_permitted) : Bytes{};
    if (handle == ffe2_cccd) {
        if (value.size() != 2) return respond ? error(write_req, handle, invalid_pdu) : Bytes{};
        cccd_ = u16(value, 0);
        a->value = value;
        if (on_subscription) on_subscription(subscribed());
    } else {
        a->value = value;
        if (handle == ffe1 && on_ffe1) on_ffe1(value);
    }
    return respond ? Bytes{write_rsp} : Bytes{};
}

Att::Bytes Att::handle(const Bytes& p) {
    if (p.empty()) return {};
    const uint8_t op = p[0];
    // A range request: start and end, start not 0 and not past end (3.4.3.1).
    const auto range = [&](size_t n, uint16_t& start, uint16_t& end) -> Bytes {
        if (p.size() < n) return error(op, 0, invalid_pdu);
        start = u16(p, 1);
        end = u16(p, 3);
        if (start == 0 || start > end) return error(op, start, invalid_handle);
        return {};
    };
    uint16_t start = 0, end = 0;
    switch (op) {
    case mtu_req:
        if (p.size() != 3) return error(op, 0, invalid_pdu);
        return {mtu_rsp, uint8_t(mtu), uint8_t(mtu >> 8)};

    case find_info_req: {
        if (Bytes e = range(5, start, end); !e.empty()) return e;
        Bytes r = {find_info_rsp, 0x01};   // format 1: 16-bit UUIDs
        for (const auto& a : attributes_) {
            if (a.handle < start || a.handle > end) continue;
            if (r.size() + 4 > mtu) break;
            put16(r, a.handle);
            put16(r, a.type);
        }
        return r.size() > 2 ? r : error(op, start, not_found);
    }

    case find_by_type_req: {
        if (Bytes e = range(7, start, end); !e.empty()) return e;
        const uint16_t type = u16(p, 5);
        const Bytes value(p.begin() + 7, p.end());
        Bytes r = {find_by_type_rsp};
        for (const auto& a : attributes_) {
            if (a.handle < start || a.handle > end || a.type != type || a.value != value) continue;
            if (r.size() + 4 > mtu) break;
            put16(r, a.handle);
            put16(r, a.type == primary ? a.group_end : a.handle);
        }
        return r.size() > 1 ? r : error(op, start, not_found);
    }

    case read_by_type_req:
    case read_group_req: {
        if (p.size() != 7 && p.size() != 21) return error(op, 0, invalid_pdu);
        if (Bytes e = range(7, start, end); !e.empty()) return e;
        const uint16_t type = uuid16(p, 5, p.size() - 5);
        if (op == read_group_req && type != primary) return error(op, start, 0x10);   // unsupported group type
        Bytes r = {uint8_t(op == read_group_req ? read_group_rsp : read_by_type_rsp), 0};
        size_t each = 0;
        for (const auto& a : attributes_) {
            if (a.handle < start || a.handle > end || a.type != type || type == 0) continue;
            if (!a.readable) return r.size() > 2 ? r : error(op, a.handle, read_not_permitted);
            const size_t n = (op == read_group_req ? 4 : 2) + a.value.size();
            if (each == 0) each = n;
            if (n != each || r.size() + n > mtu) break;   // one length a response (3.4.4.2)
            put16(r, a.handle);
            if (op == read_group_req) put16(r, a.group_end);
            r.insert(r.end(), a.value.begin(), a.value.end());
        }
        if (each == 0) return error(op, start, not_found);
        r[1] = uint8_t(each);
        return r;
    }

    case read_req:
    case read_blob_req: {
        if (p.size() != (op == read_req ? 3u : 5u)) return error(op, 0, invalid_pdu);
        const uint16_t h = u16(p, 1);
        const size_t offset = op == read_blob_req ? u16(p, 3) : 0;
        const Attribute* a = find(h);
        if (!a) return error(op, h, invalid_handle);
        if (!a->readable) return error(op, h, read_not_permitted);
        if (offset > a->value.size()) return error(op, h, invalid_offset);
        Bytes r = {uint8_t(op == read_req ? read_rsp : read_blob_rsp)};
        r.insert(r.end(), a->value.begin() + long(offset), a->value.begin() + long(std::min(a->value.size(), offset + mtu - 1)));
        return r;
    }

    case write_req:
    case write_cmd:
        if (p.size() < 3) return op == write_req ? error(op, 0, invalid_pdu) : Bytes{};
        return write(u16(p, 1), Bytes(p.begin() + 3, p.end()), op == write_req);

    case confirm:
        return {};

    default:
        // A command (bit 6) is dropped; any other request is not one ours serves.
        return op & 0x40 ? Bytes{} : error(op, 0, request_not_supported);
    }
}

Att::Bytes Att::notification(const Bytes& value) {
    if (!subscribed()) return {};
    if (Attribute* a = find(ffe2)) a->value = value;
    Bytes n = {notify};
    put16(n, ffe2);
    n.insert(n.end(), value.begin(), value.begin() + long(std::min<size_t>(value.size(), mtu - 3)));
    return n;
}

}  // namespace coffee::ares
