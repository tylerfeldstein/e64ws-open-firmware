// The grinder as a peripheral, on the controller of ../bluetooth/hci.hpp: advertising the ARES's name and service with three HCI commands of the LE controller (Core, Vol 4,
// Part E, 7.8.5 to 7.8.9); and the Attribute Protocol's fixed channel, L2CAP CID 4, listened on, the kernel accepting
// the machine's connection as a peripheral.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../bluetooth/hci.hpp"

namespace coffee::ares {

class Radio {
public:
    ~Radio();
    // The controller on the SDIO bus, waited for at most `wait_s`, switched on: empty when done, else what is wrong.
    std::string open(int wait_s) { return controller_.open(wait_s); }
    std::string name() const { return controller_.name(); }
    // Advertising as connectable, with the flags, `name` as the complete local name and the service 0xFFE0 (what the
    // machine's radio reads, ../../research/wendougee-link.md); restarted after each connection ends.
    std::string advertise(const std::string& name);
    // Advertising stopped: the machine finds no grinder.
    void stop_advertising();
    // The ATT channel: a socket listened on, and each connection accepted.
    std::string listen();
    int listen_fd() const { return listen_fd_; }
    // A connection accepted, its peer's address in PEER; -1 when none could be. A link on which the grinder is the
    // central (coffee-bookoo's to a scale, ../bluetooth/hci.hpp, Controller::central) is not the machine's: it is closed,
    // with -2 and WHY said.
    int accept(std::string& peer, std::string& why);

private:
    coffee::bluetooth::Controller controller_;
    bool advertising_ = false;
    int listen_fd_ = -1;
};

// The advertising data: flags 06, the complete local name, the 16-bit service FFE0. At most 31 bytes.
std::vector<uint8_t> advertising_data(const std::string& name);

}  // namespace coffee::ares
