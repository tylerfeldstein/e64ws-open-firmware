// Bluetooth LE through the kernel's own sockets, with no BlueZ: the controller that ESP-Hosted's host driver makes from
// the radio module (hci0 on the grinder [live]), found by its bus, SDIO, not by number, and switched on; one HCI
// command at a time with its result (Core, Vol 4, Part E, 5.4 and 7); the kernel's management interface for what the
// kernel must know of, LE on, discovery and the devices it finds (BlueZ's doc/mgmt-api.txt); and the Attribute
// Protocol's fixed channel, L2CAP CID 4, connected to a device, the kernel making the LE connection as a central.
// Discovery is the kernel's, never raw HCI scanning: the kernel takes a raw active scan for a discovery of its own
// that never ends, and from then on starts no scan to connect (net/bluetooth/hci_event.c,
// le_set_scan_enable_complete; hci_sync.c, hci_update_passive_scan_sync) [live, 2026-12-05]. Used by coffee-ares (the grinder as a peripheral) and coffee-bookoo
// (the grinder as a central to a scale); the kernel shares the one controller between them.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <functional>
#include <string>
#include <vector>

namespace coffee::bluetooth {

using Bytes = std::vector<uint8_t>;

// A device's address as the kernel's sockets take it: its six bytes, least significant first, and its LE type,
// 1 public or 2 random (BDADDR_LE_PUBLIC, BDADDR_LE_RANDOM).
struct Address {
    uint8_t b[6] = {};
    uint8_t type = 1;
    // "AA:BB:CC:DD:EE:FF", most significant first, as it is shown everywhere.
    std::string text() const;
    // From that text; nothing when it is not one.
    static std::optional<Address> parse(const std::string& text, uint8_t type);
    bool operator==(const Address& o) const;
};

// One advertising report: who, its name when the advertisement or the scan response carries one, the 16-bit services
// it names, how strongly it was heard.
struct Advert {
    Address address;
    std::string name;
    std::vector<uint16_t> services;
    int rssi = 0;
};

// An advertisement's data (Core, Vol 3, Part C, 11): its complete or shortened local name and its 16-bit services
// put into ADVERT. Malformed data ends the reading where it goes wrong.
void read_advertising_data(const uint8_t* data, size_t length, Advert& advert);

// A Device Found event of the management interface, its parameters: the address, its type (1 LE public, 2 LE random,
// as the sockets take it), RSSI, flags, the EIR data's length and the data, read as an advertisement's. Nothing when
// it is cut short or not LE.
std::optional<Advert> read_device_found(const uint8_t* params, size_t length);

class Controller {
public:
    ~Controller();
    // The controller on the SDIO bus, waited for at most `wait_s`, switched on: empty when done, else what is wrong.
    std::string open(int wait_s);
    std::string name() const { return name_; }
    // One HCI command and its Command Complete's or Command Status's result, within 2 s: empty when done.
    std::string command(uint16_t opcode, const Bytes& params);
    // The kernel's LE turned on for its own connections, as BlueZ's daemon does it: Set Low Energy. Without it the
    // kernel refuses every LE connection a socket asks for (hci_connect_le_scan: "Let's make sure that le is
    // enabled", ECONNREFUSED) [live]; a peripheral's connections, which the controller takes by itself, need nothing.
    // "" when LE is on, else why not.
    std::string enable_le();
    // The kernel's experimental "LE simultaneous roles" on, where the controller has them: without it the kernel
    // stops all advertising while it connects as a central (hci_sync.c, hci_le_create_conn_sync) and, advertising
    // that coffee-ares set by raw HCI not being its own, never starts it again. "" when on, else why not.
    std::string allow_both_roles();
    // The kernel's discovery of LE devices on or off (Start and Stop Discovery, type 0x06); it ends by itself after
    // about 10 s. A discovery the kernel holds to be running is stopped first.
    std::string discover(bool on);
    bool discovering() const { return discovering_; }
    // The devices found since the last call, waited for at most `wait_ms` when there are none.
    std::vector<Advert> found(int wait_ms);
    // The ATT channel to ADDRESS: an L2CAP socket on CID 4 whose connection is begun, the kernel finding the device
    // and connecting as a central. The socket, not blocking, which becomes writable when the connection is made or
    // has failed; or -1 with WHY said. Closing it gives the connection up.
    static int start_att(const Address& address, std::string& why);
    // Once that socket is writable: true when it connected, the socket then blocking; false with WHY said and the
    // socket closed.
    static bool att_connected(int fd, std::string& why);
    // Whether this controller is the central of the LE link that the connected L2CAP socket FD is on: the link's handle
    // (L2CAP_CONNINFO), found in the kernel's list of the controller's connections (HCIGETCONNLIST), its link mode's
    // HCI_LM_MASTER (net/bluetooth/hci_conn.c, get_link_mode). Nothing when the link is not found. coffee-ares serves
    // only links on which the grinder is the peripheral: the kernel hands a listening ATT socket every new LE link
    // without a client channel of its own, coffee-bookoo's to a scale included when its connection completes after
    // its socket gave it up [live, 2026-12-05].
    std::optional<bool> central(int fd) const;

private:
    void read_events(int wait_ms, uint16_t opcode, std::string* result, bool* done);
    // One management command for this controller and its status, within 2 s: "" when done; events read meanwhile.
    std::string manage(uint16_t opcode, const Bytes& params, uint8_t* status = nullptr);
    void read_management(int wait_ms, uint16_t opcode, std::string* result, uint8_t* status, bool* done);
    std::string name_;
    int index_ = -1, hci_ = -1, mgmt_ = -1;
    bool discovering_ = false;
    std::deque<Advert> heard_;
};

}  // namespace coffee::bluetooth
