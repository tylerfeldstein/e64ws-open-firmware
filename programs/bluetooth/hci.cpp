#include "hci.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace coffee::bluetooth {

namespace {

// The kernel's Bluetooth socket interface, as include/net/bluetooth/{bluetooth,hci,l2cap}.h define it: BlueZ's headers
// are not on the grinder, and these few are a fixed ABI.
constexpr int af_bluetooth = 31, btproto_l2cap = 0, btproto_hci = 1, sol_hci = 0, hci_filter_opt = 2;
constexpr unsigned long hcidevup = 0x400448c9;       // _IOW('H', 201, int)
constexpr unsigned long hcigetdevlist = 0x800448d2;  // _IOR('H', 210, int)
constexpr unsigned long hcigetdevinfo = 0x800448d3;  // _IOR('H', 211, int)
struct __attribute__((packed)) bdaddr_t_ {
    uint8_t b[6];
};
constexpr unsigned long hcigetconnlist = 0x800448d4; // _IOR('H', 212, int)
constexpr int sol_l2cap = 6, l2cap_conninfo = 0x02;
constexpr uint32_t hci_lm_master = 0x0004;

// include/net/bluetooth/hci_sock.h and l2cap.h.
struct l2cap_conninfo_t {
    uint16_t hci_handle;
    uint8_t dev_class[3];
};
struct hci_conn_info {
    uint16_t handle;
    bdaddr_t_ bdaddr;
    uint8_t type;
    uint8_t out;
    uint16_t state;
    uint32_t link_mode;
};
static_assert(sizeof(hci_conn_info) == 16, "hci_conn_info as the kernel lays it out");
constexpr uint8_t hci_sdio = 6;                      // the bus a controller sits on, hci_dev_info's type & 0x0f

struct sockaddr_hci {
    sa_family_t family;
    unsigned short dev;
    unsigned short channel;  // 0: raw
};
struct __attribute__((packed)) bdaddr {
    uint8_t b[6];
};
struct sockaddr_l2 {
    sa_family_t family;
    unsigned short psm;
    bdaddr addr;
    unsigned short cid;
    uint8_t addr_type;
};
struct hci_dev_req {
    uint16_t dev_id;
    uint32_t dev_opt;
};
struct hci_dev_list_req {
    uint16_t dev_num;
    hci_dev_req dev_req[16];
};
struct hci_dev_info {
    uint16_t dev_id;
    char name[8];
    bdaddr addr;
    uint32_t flags;
    uint8_t type;
    uint8_t features[8];
    uint32_t pkt_type, link_policy, link_mode;
    uint16_t acl_mtu, acl_pkts, sco_mtu, sco_pkts;
    uint32_t stats[10];
};
struct hci_filter {
    uint32_t type_mask;
    uint32_t event_mask[2];
    uint16_t opcode;
};

std::string err(const std::string& what) { return what + ": " + std::strerror(errno); }

}  // namespace

std::string Address::text() const {
    char t[24];
    std::snprintf(t, sizeof t, "%02X:%02X:%02X:%02X:%02X:%02X", b[5], b[4], b[3], b[2], b[1], b[0]);
    return t;
}

std::optional<Address> Address::parse(const std::string& text, uint8_t type) {
    if (text.size() != 17 || (type != 1 && type != 2)) return std::nullopt;
    Address a;
    a.type = type;
    for (int i = 0; i < 6; ++i) {
        if (i < 5 && text[i * 3 + 2] != ':') return std::nullopt;
        unsigned v = 0;
        for (int k = 0; k < 2; ++k) {
            const char c = text[i * 3 + k];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) return std::nullopt;
            v = v * 16 + unsigned(d);
        }
        a.b[5 - i] = uint8_t(v);
    }
    return a;
}

bool Address::operator==(const Address& o) const { return type == o.type && std::memcmp(b, o.b, 6) == 0; }

void read_advertising_data(const uint8_t* data, size_t length, Advert& advert) {
    size_t i = 0;
    while (i < length) {
        const size_t n = data[i];
        if (n == 0 || i + 1 + n > length) return;
        const uint8_t type = data[i + 1];
        const uint8_t* v = data + i + 2;
        const size_t vn = n - 1;
        if (type == 0x09 || (type == 0x08 && advert.name.empty())) advert.name.assign(reinterpret_cast<const char*>(v), vn);
        if (type == 0x02 || type == 0x03)
            for (size_t k = 0; k + 1 < vn; k += 2) advert.services.push_back(uint16_t(v[k] | v[k + 1] << 8));
        i += 1 + n;
    }
}

std::optional<Advert> read_device_found(const uint8_t* params, size_t length) {
    if (length < 14) return std::nullopt;
    const size_t n = size_t(params[12] | params[13] << 8);
    if (14 + n > length || (params[6] != 1 && params[6] != 2)) return std::nullopt;
    Advert a;
    std::memcpy(a.address.b, params, 6);
    a.address.type = params[6];
    a.rssi = int8_t(params[7]);
    read_advertising_data(params + 14, n, a);
    return a;
}

Controller::~Controller() {
    if (hci_ >= 0) close(hci_);
    if (mgmt_ >= 0) close(mgmt_);
}

std::string Controller::open(int wait_s) {
    hci_ = socket(af_bluetooth, SOCK_RAW | SOCK_CLOEXEC, btproto_hci);
    if (hci_ < 0) return err("an HCI socket");
    // The controller on the SDIO bus: the radio module's, the grinder's only one. Its sysfs entry has no parent
    // (/sys/devices/virtual/bluetooth [live]), so it is found by its bus, through the kernel's list of controllers.
    for (int i = 0; i <= wait_s * 2 && index_ < 0; ++i) {
        hci_dev_list_req list{};
        list.dev_num = 16;
        if (ioctl(hci_, hcigetdevlist, &list) == 0) {
            for (int d = 0; d < list.dev_num && d < 16; ++d) {
                hci_dev_info info{};
                info.dev_id = list.dev_req[d].dev_id;
                if (ioctl(hci_, hcigetdevinfo, &info) == 0 && (info.type & 0x0f) == hci_sdio) {
                    index_ = info.dev_id;
                    name_ = std::string(info.name, strnlen(info.name, sizeof info.name));
                    break;
                }
            }
        }
        if (index_ < 0 && i < wait_s * 2) std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (index_ < 0) return "no Bluetooth controller on the SDIO bus within " + std::to_string(wait_s) + " s";
    if (ioctl(hci_, hcidevup, index_) < 0 && errno != EALREADY) return err(name_ + " switched on");
    sockaddr_hci a{af_bluetooth, uint16_t(index_), 0};
    if (bind(hci_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) return err("the HCI socket bound to " + name_);
    // Events only, and of them the two that end a command, Command Complete 0x0E and Command Status 0x0F.
    hci_filter f{};
    f.type_mask = 1u << 4;
    f.event_mask[0] = (1u << 0x0E) | (1u << 0x0F);
    if (setsockopt(hci_, sol_hci, hci_filter_opt, &f, sizeof f) < 0) return err("the HCI filter");
    return "";
}

// Events read for at most WAIT_MS: OPCODE's Command Complete's or Command Status's result put in RESULT and DONE set,
// which ends the reading.
void Controller::read_events(int wait_ms, uint16_t opcode, std::string* result, bool* done) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    char what[24];
    std::snprintf(what, sizeof what, "HCI command %04x", opcode);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
        if (left <= 0) return;
        pollfd pf{hci_, POLLIN, 0};
        if (poll(&pf, 1, int(left)) <= 0) continue;
        uint8_t b[300];
        const ssize_t n = read(hci_, b, sizeof b);
        if (n < 3 || b[0] != 0x04) continue;
        if (!opcode) continue;
        if (b[1] == 0x0E && n >= 7 && uint16_t(b[4] | b[5] << 8) == opcode) {
            *result = b[6] == 0 ? "" : std::string(what) + ": status " + std::to_string(b[6]);
            *done = true;
            return;
        }
        if (b[1] == 0x0F && n >= 7 && uint16_t(b[5] | b[6] << 8) == opcode) {
            *result = b[3] == 0 ? "" : std::string(what) + ": status " + std::to_string(b[3]);
            *done = true;
            return;
        }
    }
}

std::string Controller::command(uint16_t opcode, const Bytes& params) {
    Bytes p = {0x01, uint8_t(opcode), uint8_t(opcode >> 8), uint8_t(params.size())};
    p.insert(p.end(), params.begin(), params.end());
    char what[24];
    std::snprintf(what, sizeof what, "HCI command %04x", opcode);
    if (write(hci_, p.data(), p.size()) != ssize_t(p.size())) return err(what);
    std::string result;
    bool done = false;
    read_events(2000, opcode, &result, &done);
    return done ? result : std::string(what) + ": no answer within 2 s";
}

// The management channel (3) on no controller, its commands a header of opcode, controller and parameters' length,
// little-endian, then the parameters; their answers Command Complete (0x0001) or Command Status (0x0002) with the
// opcode and a status, 0 success; and its events, of them Device Found (0x0012) and Discovering (0x0013).
std::string Controller::manage(uint16_t opcode, const Bytes& params, uint8_t* status) {
    if (mgmt_ < 0) {
        mgmt_ = socket(af_bluetooth, SOCK_RAW | SOCK_CLOEXEC, btproto_hci);
        if (mgmt_ < 0) return err("a management socket");
        sockaddr_hci a{af_bluetooth, 0xFFFF, 3};
        if (bind(mgmt_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) {
            const auto e = err("the management socket bound");
            close(mgmt_);
            mgmt_ = -1;
            return e;
        }
    }
    Bytes p = {uint8_t(opcode), uint8_t(opcode >> 8), uint8_t(index_), uint8_t(index_ >> 8), uint8_t(params.size()),
               uint8_t(params.size() >> 8)};
    p.insert(p.end(), params.begin(), params.end());
    char what[40];
    std::snprintf(what, sizeof what, "management command %04x", opcode);
    if (write(mgmt_, p.data(), p.size()) != ssize_t(p.size())) return err(what);
    std::string result = std::string(what) + ": no answer within 2 s";
    bool done = false;
    read_management(2000, opcode, &result, status, &done);
    return result;
}

void Controller::read_management(int wait_ms, uint16_t opcode, std::string* result, uint8_t* status, bool* done) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
        if (left <= 0) return;
        pollfd pf{mgmt_, POLLIN, 0};
        if (poll(&pf, 1, int(left)) <= 0) continue;
        uint8_t b[512];
        const ssize_t n = read(mgmt_, b, sizeof b);
        if (n < 6) continue;
        const uint16_t event = b[0] | b[1] << 8, index = b[2] | b[3] << 8;
        if (index != index_) continue;
        if (event == 0x0012) {
            if (auto a = read_device_found(b + 6, size_t(n) - 6); a && heard_.size() < 256) heard_.push_back(std::move(*a));
            if (!opcode) return;
        } else if (event == 0x0013 && n >= 8) {
            discovering_ = b[7] != 0;
        } else if ((event == 1 || event == 2) && opcode && n >= 9 && uint16_t(b[6] | b[7] << 8) == opcode) {
            if (status) *status = b[8];
            char what[48];
            std::snprintf(what, sizeof what, "management command %04x: status %u", opcode, b[8]);
            *result = b[8] == 0 ? "" : what;
            *done = true;
            return;
        }
    }
}

std::string Controller::enable_le() { return manage(0x000D, {0x01}); }

std::optional<bool> Controller::central(int fd) const {
    l2cap_conninfo_t info{};
    socklen_t n = sizeof info;
    if (hci_ < 0 || getsockopt(fd, sol_l2cap, l2cap_conninfo, &info, &n) < 0) return std::nullopt;
    struct {
        uint16_t dev_id;
        uint16_t conn_num;
        hci_conn_info conns[16];
    } list{};
    list.dev_id = static_cast<uint16_t>(index_);
    list.conn_num = 16;
    if (ioctl(hci_, hcigetconnlist, &list) < 0) return std::nullopt;
    for (int i = 0; i < list.conn_num && i < 16; ++i)
        if (list.conns[i].handle == info.hci_handle) return (list.conns[i].link_mode & hci_lm_master) != 0;
    return std::nullopt;
}

std::string Controller::allow_both_roles() {
    // Set Experimental Feature, 671b10b5-42c0-4696-9227-eb28d1b049d6 (mgmt.c, le_simultaneous_roles_uuid), on.
    return manage(0x004A, {0xd6, 0x49, 0xb0, 0xd1, 0x28, 0xeb, 0x27, 0x92, 0x96, 0x46, 0xc0, 0x42, 0xb5, 0x10, 0x1b, 0x67, 0x01});
}

std::string Controller::discover(bool on) {
    if (!on) {
        heard_.clear();
        uint8_t status = 0;
        auto e = manage(0x0024, {0x06}, &status);
        return status == 0x0B ? "" : e;  // Rejected: none was running
    }
    heard_.clear();
    uint8_t status = 0;
    auto e = manage(0x0023, {0x06}, &status);
    if (status == 0x0A) {
        // Busy: a discovery the kernel holds to be running, a raw scan's that never ended among them (its type 0).
        manage(0x0024, {0x00});
        manage(0x0024, {0x06});
        e = manage(0x0023, {0x06});
    }
    if (e.empty()) discovering_ = true;
    return e;
}

std::vector<Advert> Controller::found(int wait_ms) {
    if (heard_.empty() && mgmt_ >= 0) {
        std::string result;
        bool done = false;
        read_management(wait_ms, 0, &result, nullptr, &done);
    }
    std::vector<Advert> out(heard_.begin(), heard_.end());
    heard_.clear();
    return out;
}

int Controller::start_att(const Address& address, std::string& why) {
    const int fd = socket(af_bluetooth, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, btproto_l2cap);
    if (fd < 0) {
        why = err("an L2CAP socket");
        return -1;
    }
    sockaddr_l2 local{};
    local.family = af_bluetooth;
    local.cid = 4;        // the Attribute Protocol, little-endian on the grinder as in the protocol
    local.addr_type = 1;  // ours, public
    if (bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof local) < 0) {
        why = err("the ATT channel bound");
        close(fd);
        return -1;
    }
    sockaddr_l2 remote{};
    remote.family = af_bluetooth;
    remote.cid = 4;
    remote.addr_type = address.type;
    std::memcpy(remote.addr.b, address.b, 6);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&remote), sizeof remote) < 0 && errno != EINPROGRESS) {
        why = err("the ATT channel to " + address.text());
        close(fd);
        return -1;
    }
    return fd;
}

bool Controller::att_connected(int fd, std::string& why) {
    int e = 0;
    socklen_t en = sizeof e;
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &en) < 0 || e != 0) {
        why = std::string("the ATT channel: ") + std::strerror(e ? e : errno);
        close(fd);
        return false;
    }
    // Blocking from here: its reads are polled by the caller.
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    return true;
}

}  // namespace coffee::bluetooth
