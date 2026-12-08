// The Wi-Fi as the panel's Connectivity menus and wizards ask it of the control program, as the stock's
// ConnectivityManager and ConnectivityDiagnosis give it to its screens (libNgxUi.so; Ghidra addresses, the ELF's +
// 0x10000) [firmware]. The Wi-Fi itself is coffee-wifi's (../wifi/main.cpp): its settings, ours in the stock's
// wifiConfig.json shape (../wifi/settings.hpp), and coffee-wifi --apply and --scan, each
// run on a thread of its own and bounded, so that the control program's loop never waits for the network.
//
//   {"get":"network"}            status(): ConnectivityManager's properties, as the screens bind them; never a password
//   {"get":"network_diagnosis"}  diagnosis(): ConnectivityDiagnosis::updateLiveDiagnosis's, its checks run in the
//                                background at most every 2 s, the last ones answered
//   {"do":"wifi_scan","on":B}    startWifiScan / stopWifiScan
//   {"do":"wifi_enabled","on":B} setWifiEnabled: off, the settings' mode Off, the mode before kept as Wifi.Mode
//                                (control.cpp); on, that mode again, Accesspoint when there is none
//   {"do":"wifi_connect","ssid":S,"password":P}   setWifiStaConfig: the station's network, mode Sta, DHCP
//   {"do":"wifi_reset"}          resetWifi: the Wi-Fi off, the station's network forgotten, DHCP, Accesspoint the
//                                mode it comes back in
// On a made-up board (--root) coffee-wifi is never run: a change is written, and its apply only said.
//
// Whether the network still carries anything: the panel's Wi-Fi can say connected, its interface up with its address,
// while nothing reaches it `[live]`, 2026-12-07. So, ours alone, not the stock's: every 20 s the gateway is pinged once,
// and once it has answered since it was last found, three checks in a row that it does not make the network lost,
// shown as the stock's wifiState 1 until it answers again [my decision, 2026-12-07]. The control program's log says
// when it is lost and when it answers again, and the logs are copied onto the data partition at once (coffee-logs).
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

namespace coffee {

struct NetworkPaths {
    std::string ours = "/var/lib/coffee/wifiConfig.json";  // as coffee-wifi's (../wifi/main.cpp)
    std::string stock = "/run/stock-db/wifiConfig.json";
    std::string tool = "/usr/bin/coffee-wifi";
    std::string logs = "/usr/bin/coffee-logs";  // ../../os/board/rootfs-overlay/usr/bin/coffee-logs
};

// The gateway's answers, one check at a time, and what they mean: lost once a gateway that answered has missed
// `misses_to_lose` checks in a row. A gateway that never answered (one that refuses pings) is never lost; another
// gateway, or none, starts afresh.
class GatewayWatch {
public:
    static constexpr int misses_to_lose = 3;
    // A check of GATEWAY (empty: no default route), ANSWERED whether it did. What changed, to be logged, else empty.
    std::string heard(const std::string& gateway, bool answered);
    bool lost() const { return lost_; }

private:
    std::string gateway_;
    bool answered_once_ = false, lost_ = false;
    int misses_ = 0;
};

class Network {
public:
    void open(const NetworkPaths& paths, bool made_up);
    ~Network();

    // {"ok":true,"enabled","mode","state","connected","rssi","ap_ssid","ap_ip","ap_mac","sta_ssid","sta_ip","sta_mac",
    // "scan_running","scan","ip_eth0","ip_eth_sta0","ip_eth_ap0","applying"}. RADIO is the radio module's state
    // (radio.hpp): its wifi_rssi.
    nlohmann::json status(const nlohmann::json& radio) const;
    // {"ok":true,"gateway_ip","gateway_available","internet_available","clock":{...}}, nothing of a cloud, as ours
    // has none; CLOCK is the clock's part, the control program's (clock.hpp).
    nlohmann::json diagnosis(const nlohmann::json& clock);
    // The gateway checked, every 20 s at most, in the background (GatewayWatch); called at every tick.
    void watch();

    // The settings' mode: Off, Ap, Sta or ApSta; empty with no settings.
    std::string mode() const;
    // Each empty when taken, else why not; the apply runs after the answer.
    std::string set_mode(const std::string& mode);
    std::string station(const std::string& ssid, const std::string& password);
    std::string reset();
    std::string scan(bool on);

private:
    std::string change(const std::function<void(nlohmann::json&)>& edit);
    void apply();
    void join();

    NetworkPaths paths_;
    bool made_up_ = false;
    std::thread applier_, scanner_, checker_, watcher_;
    std::atomic<bool> applying_{false}, scanning_{false}, checking_{false}, watching_{false};
    mutable std::mutex mutex_;
    nlohmann::json scan_ = nlohmann::json::array();
    std::string gateway_;
    bool gateway_available_ = false, internet_available_ = false;
    long checked_ms_ = -1000000;
    GatewayWatch watch_;
    long watched_ms_ = -1000000;
};

}  // namespace coffee
