#include "network.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>

#include "../board/board.hpp"
#include "../wifi/settings.hpp"

namespace coffee {

namespace {

long steady_ms() {
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::string text(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}

// ConfigManager::wifiModeString (@0x2deef4) of the settings' mode, as the screens show it.
std::string mode_name(const std::string& mode) {
    if (mode == "Off") return "Off";
    if (mode == "Ap") return "Accesspoint";
    if (mode == "Sta") return "Station";
    if (mode == "ApSta") return "AP/Station";
    return "unknown";
}

// The default route's gateway, as the stock asks `ip route | grep default | cut -d' ' -f3`
// (ConnectivityDiagnosis::getDefaultGatewayAsync @0x2ee718): /proc/net/route's line with destination 0.
std::string default_gateway() {
    const auto table = read_text("/proc/net/route");
    if (!table) return "";
    std::istringstream in(*table);
    std::string line;
    std::getline(in, line);  // the header
    while (std::getline(in, line)) {
        std::istringstream f(line);
        std::string iface, destination, gateway;
        if (!(f >> iface >> destination >> gateway) || destination != "00000000") continue;
        const unsigned long g = std::stoul(gateway, nullptr, 16);  // little-endian, as the kernel writes it
        return std::to_string(g & 0xff) + "." + std::to_string((g >> 8) & 0xff) + "." + std::to_string((g >> 16) & 0xff) + "." +
               std::to_string((g >> 24) & 0xff);
    }
    return "";
}

}  // namespace

std::string GatewayWatch::heard(const std::string& gateway, bool answered) {
    std::string said;
    if (gateway != gateway_) {
        if (lost_) said = "the network: another gateway, " + (gateway.empty() ? std::string("none") : gateway) + ", checked afresh";
        gateway_ = gateway, answered_once_ = false, lost_ = false, misses_ = 0;
    }
    if (gateway_.empty()) return said;
    if (answered) {
        if (lost_) said = "the network: the gateway " + gateway_ + " answers again";
        answered_once_ = true, lost_ = false, misses_ = 0;
        return said;
    }
    ++misses_;
    if (answered_once_ && !lost_ && misses_ >= misses_to_lose) {
        lost_ = true;
        said = "the network: lost, the gateway " + gateway_ + " unanswered " + std::to_string(misses_) + " checks in a row";
    }
    return said;
}

void Network::watch() {
    if (made_up_ || watching_ || steady_ms() - watched_ms_ < 20000) return;
    watched_ms_ = steady_ms();
    if (watcher_.joinable()) watcher_.join();
    watching_ = true;
    watcher_ = std::thread([this] {
        // Only the station's network: an access point of the grinder's own has no gateway to ask.
        const auto sta = wifi::interface("ethsta0");
        const std::string gateway = sta.running && !sta.ip.empty() ? default_gateway() : "";
        const bool answered = !gateway.empty() && wifi::run({"ping", "-c", "1", "-W", "2", gateway}, 4) == 0;
        std::string said;
        bool lost = false;
        {
            std::lock_guard lock(mutex_);
            const bool was = watch_.lost();
            said = watch_.heard(gateway, answered);
            lost = watch_.lost() && !was;
        }
        if (!said.empty()) {
            const std::time_t now = std::time(nullptr);
            char utc[32];
            std::strftime(utc, sizeof utc, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
            std::cout << "network = " << utc << ", " << said << std::endl;
        }
        if (lost) wifi::run({paths_.logs, "save", "the network lost"}, 30);
        watching_ = false;
    });
}

void Network::open(const NetworkPaths& paths, bool made_up) {
    paths_ = paths;
    made_up_ = made_up;
}

Network::~Network() { join(); }

void Network::join() {
    for (auto* t : {&applier_, &scanner_, &checker_, &watcher_})
        if (t->joinable()) t->join();
}

std::string Network::mode() const {
    const auto s = wifi::read_settings(paths_.ours, paths_.stock);
    return s ? text(*s, "mode") : "";
}

nlohmann::json Network::status(const nlohmann::json& radio) const {
    const auto settings = wifi::read_settings(paths_.ours, paths_.stock).value_or(nlohmann::json::object());
    const std::string mode = text(settings, "mode");
    const bool enabled = !mode.empty() && mode != "Off";
    const auto ap = wifi::interface("ethap0"), sta = wifi::interface("ethsta0"), eth = wifi::interface("eth0");
    const bool ap_up = ap.running && !ap.ip.empty(), sta_up = sta.running && !sta.ip.empty();
    const bool station = mode == "Sta" || mode == "ApSta";
    bool lost = false;
    {
        std::lock_guard lock(mutex_);
        lost = watch_.lost();
    }
    // A station whose gateway stopped answering is not connected, whatever its interface says.
    const bool connected = (station && sta_up && !lost) || (mode == "Ap" && ap_up);
    const int rssi = radio.is_object() && radio.contains("wifi_rssi") && radio["wifi_rssi"].is_number_integer() ? radio["wifi_rssi"].get<int>() : 0;
    // wifiState: 0 Off, 1 Disconnected, 2 Connecting, 3 to 6 connected by the signal. Where the stock puts the
    // signal's steps is [open]: here −55, −67 and −75 dBm.
    int state = 0;
    if (enabled) {
        if (applying_) state = 2;
        else if (!connected) state = 1;
        else if (!station) state = 6;
        else state = rssi >= -55 ? 6 : rssi >= -67 ? 5 : rssi >= -75 ? 4 : 3;
    }
    nlohmann::json n{{"ok", true},
                     {"enabled", enabled},
                     {"mode", mode.empty() ? "unknown" : mode_name(mode)},
                     {"state", state},
                     {"connected", enabled && connected},
                     {"rssi", rssi},
                     {"ap_ssid", ap_up ? text(settings, "apSsid") : ""},
                     {"ap_ip", ap.ip},
                     {"ap_mac", ap.mac},
                     {"sta_ssid", station ? text(settings, "staSsid") : ""},
                     {"sta_ip", sta.ip},
                     {"sta_mac", sta.mac},
                     {"scan_running", scanning_.load()},
                     {"ip_eth0", eth.ip},
                     {"ip_eth_sta0", sta.ip},
                     {"ip_eth_ap0", ap.ip},
                     {"applying", applying_.load()},
                     {"gateway_lost", station && sta_up && lost},
                     // MachineConfig::wifiCertificationEnabled: the factory's alone.
                     {"wifi_certification", false},
                     // quickConnectUrl: the vendor's app, through its cloud: none in ours.
                     {"quick_connect_url", ""}};
    std::lock_guard lock(mutex_);
    n["scan"] = scan_;
    return n;
}

nlohmann::json Network::diagnosis(const nlohmann::json& clock) {
    // updateLiveDiagnosis: the gateway, and whether it and the internet answer. The stock's InternetChecker pings
    // 8.8.8.8 (its string in libNgxUi.so); ours pings the gateway and that, once each, 2 s at most, in the background.
    if (!checking_ && steady_ms() - checked_ms_ >= 2000) {
        checked_ms_ = steady_ms();
        if (checker_.joinable()) checker_.join();
        checking_ = true;
        const bool made_up = made_up_;
        checker_ = std::thread([this, made_up] {
            const std::string gateway = default_gateway();
            const auto answers = [made_up](const std::string& host) {
                return !made_up && !host.empty() && wifi::run({"ping", "-c", "1", "-W", "2", host}, 4) == 0;
            };
            const bool g = answers(gateway), i = answers("8.8.8.8");
            {
                std::lock_guard lock(mutex_);
                gateway_ = gateway, gateway_available_ = g, internet_available_ = i;
            }
            checking_ = false;
        });
    }
    std::lock_guard lock(mutex_);
    return {{"ok", true},           {"gateway_ip", gateway_},  {"gateway_available", gateway_available_}, {"internet_available", internet_available_},
            {"clock", clock}};
}

std::string Network::change(const std::function<void(nlohmann::json&)>& edit) {
    if (applying_) return "the Wi-Fi is being set up: wait until it is done";
    auto settings = wifi::read_settings(paths_.ours, paths_.stock).value_or(nlohmann::json::object());
    edit(settings);
    if (const auto e = wifi::write_settings(paths_.ours, settings); !e.empty()) return e;
    apply();
    return "";
}

// EspWifiConfig -f, as the stock's ConnectivityManager starts it detached.
void Network::apply() {
    if (made_up_) {
        std::cout << "network = a made-up board: coffee-wifi --apply not run" << std::endl;
        return;
    }
    if (applier_.joinable()) applier_.join();
    applying_ = true;
    applier_ = std::thread([this] {
        const int code = wifi::run({paths_.tool, "--apply", "--settings", paths_.ours}, 300);
        std::cout << "network = coffee-wifi --apply: " << code << std::endl;
        applying_ = false;
    });
}

std::string Network::set_mode(const std::string& mode) {
    if (mode != "Off" && mode != "Ap" && mode != "Sta" && mode != "ApSta") return "the Wi-Fi's mode is Off, Ap, Sta or ApSta";
    return change([&](nlohmann::json& s) { s["mode"] = mode; });
}

std::string Network::station(const std::string& ssid, const std::string& password) {
    // ESP-Hosted's limits, as coffee-wifi checks them: a name of 1 to 32 bytes, a password under 64.
    if (ssid.empty() || ssid.size() > 32) return "the network's name takes 1 to 32 bytes";
    if (password.size() > 63) return "the password takes at most 63 bytes";
    return change([&](nlohmann::json& s) {
        s["mode"] = "Sta";
        s["staSsid"] = ssid;
        s["staPassword"] = password;
        s["staDhcp"] = true;
    });
}

std::string Network::reset() {
    // resetWifi (@0x2f3ca4): Wifi.Enabled false, DHCP on, the station's name and password emptied; the mode it comes
    // back in, Accesspoint, is control.cpp's Wifi.Mode.
    return change([](nlohmann::json& s) {
        s["mode"] = "Off";
        s["staSsid"] = "";
        s["staPassword"] = "";
        s["staDhcp"] = true;
        for (const char* k : {"staStaticIp", "staStaticGateway", "staStaticNetmask", "staStaticDns"}) s[k] = "";
    });
}

std::string Network::scan(bool on) {
    // stopWifiScan: the scan that runs ends by its own bound; its list is kept.
    if (!on || scanning_) return "";
    if (made_up_) return "";
    if (scanner_.joinable()) scanner_.join();
    scanning_ = true;
    scanner_ = std::thread([this] {
        std::string said;
        const int code = wifi::run({paths_.tool, "--scan"}, 40, &said);
        auto list = nlohmann::json::parse(said, nullptr, false);
        if (code == 0 && list.is_array()) {
            nlohmann::json found = nlohmann::json::array();
            for (const auto& n : list)
                if (n.is_object() && n.contains("ssid") && n["ssid"].is_string() && !n["ssid"].get<std::string>().empty())
                    found.push_back({{"ssid", n["ssid"]}, {"rssi", n.value("rssi", 0)}});
            std::lock_guard lock(mutex_);
            scan_ = found;
        }
        scanning_ = false;
    });
    return "";
}

}  // namespace coffee
