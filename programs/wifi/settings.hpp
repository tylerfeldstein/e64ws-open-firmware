// What the control program uses of the Wi-Fi: its settings, in the stock's wifiConfig.json shape
// (main.cpp reads it to apply it), ours once changed, else the stock's, read-only on its partition; an interface's
// state as the stock's get_wifi_info reads it with ifconfig [firmware]; and a command such as coffee-wifi run bounded.
// Every path is under the board's root (../board/board.hpp).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace coffee::wifi {

// The settings: OURS when it reads as a JSON object, else STOCK's; none when neither does.
std::optional<nlohmann::json> read_settings(const std::string& ours, const std::string& stock);
// CONFIG written to OURS whole, mode 0600, by a new file renamed over it. Empty when written, else why not.
std::string write_settings(const std::string& ours, const nlohmann::json& config);

// The access point's own password, ours: made once per grinder from the kernel's
// random numbers (getrandom), ap_password_length characters of letters and digits that cannot be taken for one another,
// kept in ap_password_file, mode 0600, and never made from the serial number, which the access point's name says. It is
// the access point's password whenever the settings give none of their own. The panel shows it (physical access is
// trusted); the web app never has it.
inline constexpr const char* ap_password_file = "/var/lib/coffee/ap-password";
inline constexpr std::size_t ap_password_length = 16;   // within the 17 bytes the module is sent (main.cpp)
// The password kept, none when there is none or it is not one.
std::optional<std::string> read_ap_password();
// The password kept, made and kept first when there is none. Empty, with WHY, when it could not be made or kept.
std::string make_ap_password(std::string& why);

// An interface by its name: up and running (IFF_RUNNING), its first IPv4 address, its MAC address.
struct Interface {
    bool running = false;
    std::string ip, mac;
};
Interface interface(const std::string& name);

// A command, bounded: what it printed (stdout), and its exit status, -1 when it did not end in time. Its standard input
// is the file `input` when one is named, else /dev/null.
int run(const std::vector<std::string>& argv, int seconds, std::string* output = nullptr, const std::string& input = "");

}  // namespace coffee::wifi
