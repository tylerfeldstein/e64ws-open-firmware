#include "radio.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>


namespace coffee::ares {

namespace {

constexpr int af_bluetooth = 31, btproto_l2cap = 0;
constexpr uint8_t bdaddr_le_public = 1;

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

std::string err(const std::string& what) { return what + ": " + std::strerror(errno); }

}  // namespace

std::vector<uint8_t> advertising_data(const std::string& name) {
    std::vector<uint8_t> d = {0x02, 0x01, 0x06};
    d.push_back(uint8_t(name.size() + 1));
    d.push_back(0x09);
    d.insert(d.end(), name.begin(), name.end());
    for (uint8_t b : {0x03, 0x03, 0xE0, 0xFF}) d.push_back(b);
    return d;
}

Radio::~Radio() {
    // Advertising stopped, so that the machine finds no grinder while nothing serves it.
    if (advertising_) controller_.command(0x200A, {0x00});
    if (listen_fd_ >= 0) close(listen_fd_);
}

std::string Radio::advertise(const std::string& name) {
    if (name.size() + 9 > 31) return "the name is too long for the advertisement: " + name;
    controller_.command(0x200A, {0x00});   // off first; refused when it already is, which is fine
    // ADV_IND every 100 ms on all three channels, from the public address, anyone may connect.
    if (auto e = controller_.command(0x2006, {0xA0, 0x00, 0xA0, 0x00, 0x00, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0x07, 0x00}); !e.empty()) return e;
    std::vector<uint8_t> data = advertising_data(name);
    std::vector<uint8_t> params = {uint8_t(data.size())};
    params.insert(params.end(), data.begin(), data.end());
    params.resize(32, 0);
    if (auto e = controller_.command(0x2008, params); !e.empty()) return e;
    controller_.command(0x2009, std::vector<uint8_t>(32, 0));   // no scan response
    if (auto e = controller_.command(0x200A, {0x01}); !e.empty()) return e;
    advertising_ = true;
    return "";
}

void Radio::stop_advertising() {
    if (advertising_) controller_.command(0x200A, {0x00});
    advertising_ = false;
}

std::string Radio::listen() {
    listen_fd_ = socket(af_bluetooth, SOCK_SEQPACKET | SOCK_CLOEXEC, btproto_l2cap);
    if (listen_fd_ < 0) return err("an L2CAP socket");
    sockaddr_l2 a{};
    a.family = af_bluetooth;
    a.cid = 4;   // the Attribute Protocol, little-endian on the grinder as in the protocol
    a.addr_type = bdaddr_le_public;
    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) return err("the ATT channel bound");
    if (::listen(listen_fd_, 1) < 0) return err("the ATT channel listened on");
    return "";
}

int Radio::accept(std::string& peer, std::string& why) {
    sockaddr_l2 a{};
    socklen_t n = sizeof a;
    const int fd = ::accept4(listen_fd_, reinterpret_cast<sockaddr*>(&a), &n, SOCK_CLOEXEC);
    char t[24];
    std::snprintf(t, sizeof t, "%02X:%02X:%02X:%02X:%02X:%02X", a.addr.b[5], a.addr.b[4], a.addr.b[3], a.addr.b[2], a.addr.b[1], a.addr.b[0]);
    peer = t;
    if (fd < 0) return fd;
    const auto central = controller_.central(fd);
    if (central.value_or(false)) {
        close(fd);
        why = "the grinder is its central, so it is not the machine's";
        return -2;
    }
    if (!central) why = "its role not found; taken as the machine's";
    return fd;
}

}  // namespace coffee::ares
