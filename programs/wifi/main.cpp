// coffee-wifi: the grinder's Wi-Fi the way the stock system sets it up: a station on a network, an access point of
// its own, both, or neither, from the stock's own settings or ours.
//
//   coffee-wifi [--root DIR] [--settings FILE] [--dry-run] [--apply | --scan]
//
// The stock (the decompiled stock's notes/radio-module.md, 4; the hardware map, "The radio module") resets the
// module (S50esp), loads Espressif's ESP-Hosted host driver, which makes the station ethsta0, the access point ethap0
// and the control device /dev/esps0, and runs EspWifiConfig -f /db/wifiConfig.json, built on ESP-Hosted FG's control
// library: for a station it sets the module's mode, joins the network, gives ethsta0 the module's MAC address and
// brings it up, then udhcpc; for an access point it starts the module's soft AP, gives ethap0 its address and serves
// it with dnsmasq. This is the same, written for ourselves on that library (../CMakeLists.txt).
//
// With no --apply, at a boot: the module reset and the driver loaded first. --apply, when the settings have changed
// (the control program runs it): the driver is already loaded; what runs is let go of, then the settings applied.
// --scan: the networks in reach, as a JSON array on the standard output.
//
// --settings FILE is a wifiConfig.json in the stock's shape (default: ours, /var/lib/coffee/wifiConfig.json, which
// the control program writes, once there is one; else the stock's, /run/stock-db/wifiConfig.json, on the stock settings
// partition, mounted read-only by rcS). --dry-run reads and checks the settings, says what it would do, and touches
// nothing. --root DIR puts DIR before every other path. Neither the station's network name nor any password is ever
// printed; the access point's name is.
//
// Exit: 0 the station joined or the access point up, 1 failed, 2 the settings ask for mode Off.

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <iostream>
#include <netinet/in.h>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <thread>
#include <variant>
#include <unistd.h>
#include <vector>

#include <nlohmann/json.hpp>

#include "../board/board.hpp"
#include "settings.hpp"

extern "C" {
#include <ctrl_api.h>
}

using namespace coffee;

namespace {

constexpr const char* station = "ethsta0";  // the driver's first station interface, "ethsta%d" [firmware]
constexpr const char* access_point = "ethap0";  // and its access point's, "ethap%d" [firmware]
constexpr size_t max_copied = MAX_MAC_STR_LEN - 1;
constexpr const char* ours = "/var/lib/coffee/wifiConfig.json";  // the settings as the control program changes them
// Ours, in /run: what the stock keeps as /db/dnsmasq.conf, and the daemons' process numbers.
constexpr const char* dnsmasq_conf = "/run/coffee-dnsmasq.conf";
constexpr const char* dnsmasq_pid = "/run/coffee-dnsmasq.pid";
constexpr const char* udhcpc_pid = "/run/udhcpc.ethsta0.pid";  // the stock's own name for it [firmware]

void say(const std::string& key, const std::string& value) { std::cout << key << " = " << value << std::endl; }
int fail(const std::string& key, const std::string& why) {
    say(key, "FAILED: " + why);
    return 1;
}

// ---- the settings ----

struct Settings {
    std::string mode;  // Off, Ap, Sta, ApSta [firmware]
    std::string ssid;
    std::string password;
    bool dhcp = true;
    std::string ip, netmask, gateway, dns;
    std::string ap_ssid, ap_password, ap_ip;
    bool ap_password_ours = false;   // ours, the settings giving none of their own
};

// The access point's name when the settings have none, or have the stock's own: "E64WS-" and the serial number. The
// stock's factoryReset names it by that same number, a word, "-" and the number (the decompiled stock's
// notes/radio-module.md, 4.1) [firmware], and settings brought over from the stock keep that name: a name whose part
// after its last "-" is the serial number, or the start of it in a name cut to the 17 bytes the module is sent, is
// taken as the stock's and made ours. Its password is not the stock's, "king" and the
// end of that same number, which the name gives away: a password the settings give wins,
// and with none, or with the stock's own, it is ours, made once per grinder (settings.hpp, make_ap_password). The serial
// number is the board's, the device tree's hde/sernr with its colons taken out: the grinder's own access point is
// E64WS-35659A, its sernr 35:65:9A [live].
std::string board_serial() {
    auto v = read_text("/sys/firmware/devicetree/base/hde/sernr").value_or("");
    v = v.substr(0, v.find('\0'));
    std::erase(v, ':');
    return v;
}

bool ipv4(const std::string& text) {
    in_addr a{};
    return inet_pton(AF_INET, text.c_str(), &a) == 1;
}

// The settings, or what is wrong with them.
// OWN_PASSWORD: ours, "" when there is none yet; a dry run, which makes nothing, then checks with a stand-in.
std::variant<Settings, std::string> read_settings(const std::string& path, const std::string& own_password, bool dry_run) {
    std::ifstream in(path);  // as given, not under --root
    if (!in) return path + ": " + std::strerror(errno);
    const auto json = nlohmann::json::parse(in, nullptr, false);
    if (json.is_discarded() || !json.is_object()) return path + ": not a JSON object";
    Settings s;
    const auto text = [&](const char* key) {
        const auto it = json.find(key);
        return it != json.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    s.mode = text("mode");
    s.ssid = text("staSsid");
    s.password = text("staPassword");
    if (const auto it = json.find("staDhcp"); it != json.end() && it->is_boolean()) s.dhcp = it->get<bool>();
    s.ip = text("staStaticIp");
    s.netmask = text("staStaticNetmask");
    s.gateway = text("staStaticGateway");
    s.dns = text("staStaticDns");
    s.ap_ssid = text("apSsid");
    s.ap_password = text("apPassword");
    s.ap_ip = text("apIp");
    if (s.mode != "Off" && s.mode != "Ap" && s.mode != "Sta" && s.mode != "ApSta") return "mode \"" + s.mode + "\" is none of Off, Ap, Sta, ApSta";
    if (s.mode == "Sta" || s.mode == "ApSta") {
        // ESP-Hosted's own limits: SSID_LENGTH and PASSWORD_LENGTH, each with its terminating NUL.
        if (s.ssid.empty() || s.ssid.size() >= SSID_LENGTH) return "staSsid must be 1 to " + std::to_string(SSID_LENGTH - 1) + " bytes";
        if (s.password.size() >= PASSWORD_LENGTH) return "staPassword must be under " + std::to_string(PASSWORD_LENGTH) + " bytes";
        if (!s.dhcp && !(ipv4(s.ip) && ipv4(s.netmask) && ipv4(s.gateway))) return "a static address, netmask or gateway is not an IPv4 address";
    }
    if (s.mode == "Ap" || s.mode == "ApSta") {
        const auto serial = board_serial();
        if (!serial.empty()) {
            const auto dash = s.ap_ssid.rfind('-');
            const std::string tail = dash == std::string::npos ? "" : s.ap_ssid.substr(dash + 1);
            if (!tail.empty() && (tail == serial || (s.ap_ssid.size() == max_copied && serial.starts_with(tail))))
                s.ap_ssid.clear();
            if (s.ap_ssid.empty()) s.ap_ssid = "E64WS-" + serial;
        }
        if (!serial.empty() && s.ap_password == "king" + serial.substr(serial.size() > 4 ? serial.size() - 4 : 0)) s.ap_password.clear();
        s.ap_password_ours = s.ap_password.empty();
        if (s.ap_password.empty()) {
            if (!own_password.empty()) s.ap_password = own_password;
            else if (dry_run) s.ap_password = std::string(wifi::ap_password_length, 'x');
            else return "the access point has no password, and ours could not be made";
        }
        if (s.ap_ip.empty()) s.ap_ip = "192.168.4.1";  // the stock's default [firmware]
        // The stock copies the name and the password into the module's request with strncpy, 17 bytes at most, as
        // ESP-Hosted's own example test_softap_mode_start does [firmware]: so does this.
        if (s.ap_ssid.size() > max_copied) s.ap_ssid.resize(max_copied);
        if (s.ap_password.size() > max_copied) s.ap_password.resize(max_copied);
        if (s.ap_ssid.empty()) return "the access point has no name, and the board no serial number to make one of";
        // WPA2 takes 8 characters at the least; an empty password is an open access point, as the stock's.
        if (!s.ap_password.empty() && s.ap_password.size() < 8) return "apPassword must be empty or 8 bytes at the least";
        if (!ipv4(s.ap_ip) || s.ap_ip.ends_with(".0") || s.ap_ip.ends_with(".255")) return "apIp is not the IPv4 address of a host";
    }
    return s;
}

int prefix_length(const std::string& netmask) {
    in_addr a{};
    inet_pton(AF_INET, netmask.c_str(), &a);
    return __builtin_popcount(ntohl(a.s_addr));
}

// ---- other programs, each bounded ----

// Runs argv, waits at most `seconds`, and kills it after that. Its exit status, or -1. A program that stays on as a
// daemon is given /dev/null for its output: what we write to may be a log that must be let go of later.
int run(const std::vector<std::string>& argv, int seconds, bool daemon = false) {
    const pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        const int null = open("/dev/null", O_RDWR);
        dup2(null, STDIN_FILENO);
        if (daemon) {
            dup2(null, STDOUT_FILENO);
            dup2(null, STDERR_FILENO);
        }
        std::vector<char*> args;
        for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    int status = 0;
    while (waitpid(pid, &status, WNOHANG) == 0) {
        if (std::chrono::steady_clock::now() > end) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            return -1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool wait_for(const std::string& path, int seconds) {
    for (int i = 0; i < seconds * 10; ++i) {
        if (access(at(path).c_str(), F_OK) == 0) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

// A device that opens: the node can be there before the driver behind it is.
bool opens(const std::string& path, int seconds) {
    for (int i = 0; i < seconds * 10; ++i) {
        if (const int fd = open(at(path).c_str(), O_RDWR | O_CLOEXEC); fd >= 0) {
            close(fd);
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

std::optional<std::string> ipv4_of(const std::string& interface) {
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return std::nullopt;
    std::optional<std::string> found;
    for (auto* i = list; i; i = i->ifa_next) {
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && interface == i->ifa_name) {
            char text[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr, text, sizeof text);
            found = text;
        }
    }
    freeifaddrs(list);
    return found;
}

// ---- the steps ----

// The stock S50esp [firmware]: the boot line PD11 high, the reset line PD12 low and high again, a second's wait.
int reset_module() {
    const auto chip = gpio_chip("GPIOD");
    if (!chip) return fail("module.reset", "no gpiochip labelled GPIOD");
    for (const auto& [offset, value] : {std::pair{11u, 1}, {12u, 0}, {12u, 1}}) {
        if (const auto error = set_gpio_line(*chip, offset, value, "coffee-wifi"); !error.empty()) return fail("module.reset", error);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
    say("module.reset", "boot line high, reset line pulsed low");
    return 0;
}

// The driver's control device is not made by the driver itself: the stock S50esp makes it, c 221 0 [firmware].
int load_driver() {
    const std::string device = at("/dev/esps0");
    struct stat st{};
    if (stat(device.c_str(), &st) != 0 && mknod(device.c_str(), S_IFCHR | 0600, makedev(221, 0)) != 0) {
        return fail("driver.esps0", std::strerror(errno));
    }
    if (run({"modprobe", "esp32_sdio"}, 30) != 0) return fail("driver", "modprobe esp32_sdio failed");
    if (!wait_for(std::string("/sys/class/net/") + station, 20)) return fail("driver", std::string("no ") + station + " within 20 s");
    // ESP-Hosted FG registers the control device only once the module's INIT event is in (process_event, then
    // esp_serial_reinit, main.c [firmware]); until then opening it fails. Opening it does nothing else.
    if (!opens("/dev/esps0", 20)) return fail("driver", "/dev/esps0 does not open within 20 s: no INIT event from the module");
    say("driver", std::string("esp32_sdio loaded, ") + station + " present, /dev/esps0 open");
    return 0;
}

// A request as the library's own examples make one: synchronous, answered within its default 30 s.
ctrl_cmd_t request() {
    ctrl_cmd_t r{};
    r.msg_type = CTRL_REQ;
    r.cmd_timeout_sec = DEFAULT_CTRL_RESP_TIMEOUT;
    return r;
}

// A response from the library, freed as its examples free one.
struct Response {
    ctrl_cmd_t* p;
    explicit Response(ctrl_cmd_t* response) : p(response) {}
    Response(const Response&) = delete;
    Response& operator=(const Response&) = delete;
    ~Response() {
        if (!p) return;
        if (p->free_buffer_handle && p->free_buffer_func) p->free_buffer_func(p->free_buffer_handle);
        std::free(p);
    }
    bool ok() const { return p && p->msg_type == CTRL_RESP && p->resp_event_status == SUCCESS; }
    int status() const { return p ? p->resp_event_status : FAILURE; }
    bool answered() const { return p != nullptr; }
};

bool no_answer(const Response& answer) {
    return !answer.answered() || answer.status() == CTRL_ERR_REQUEST_TIMEOUT || answer.status() == CTRL_ERR_TRANSPORT_SEND;
}

// An interface's IFF_UP set or cleared, its other flags kept. ESP-Hosted's own interface_up() and interface_down()
// (ctrl_core.c) send a zeroed request with IFF_UP alone, which takes away the IFF_MULTICAST that ether_setup gave the
// interface, as the stock's esp32_sdio.ko gives it [firmware]: without it avahi does not publish there [live].
bool set_up(int sock, const char* interface, bool up) {
    ifreq request{};
    std::strncpy(request.ifr_name, interface, IFNAMSIZ - 1);
    if (ioctl(sock, SIOCGIFFLAGS, &request) != 0) return false;
    request.ifr_flags = static_cast<short>(up ? request.ifr_flags | IFF_UP : request.ifr_flags & ~IFF_UP);
    return ioctl(sock, SIOCSIFFLAGS, &request) == 0;
}

// An interface given the module's address for it and brought up, or taken down, as ESP-Hosted's examples do
// (process_resp_connect_ap, process_resp_start_softap, process_resp_disconnect_ap in test_utils.c) [firmware].
bool bring_up(const char* interface, std::string mac) {
    int sock = -1;
    if (create_socket(AF_INET, SOCK_DGRAM, IPPROTO_IP, &sock) != SUCCESS) return false;
    const bool up = set_up(sock, interface, false) && set_hw_addr(sock, const_cast<char*>(interface), mac.data()) == SUCCESS &&
                    set_up(sock, interface, true);
    close_socket(sock);
    return up;
}

void take_down(const char* interface) {
    int sock = -1;
    if (create_socket(AF_INET, SOCK_DGRAM, IPPROTO_IP, &sock) != SUCCESS) return;
    set_up(sock, interface, false);
    close_socket(sock);
}

// A daemon of ours stopped by its process number's file: asked, then after 3 s killed.
void stop_daemon(const char* pid_file) {
    const auto text = read_text(pid_file);
    if (!text) return;
    const int pid = std::atoi(text->c_str());
    if (pid > 1 && kill(pid, SIGTERM) == 0) {
        for (int i = 0; i < 30 && kill(pid, 0) == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (kill(pid, 0) == 0) kill(pid, SIGKILL);
    }
    unlink(at(pid_file).c_str());
}

// The station joined. `set_mode`: station mode asked for first, as the stock's initSta does; beside an access point
// it is not, as the module's connect makes AP into AP and station itself (req_connect_ap_handler, ESP-Hosted FG's
// slave_control.c) where asking for station mode would end the access point [open: what the stock's module does].
int join(const Settings& s, bool set_mode) {
    if (set_mode) {
        auto mode = request();
        mode.u.wifi_mode.mode = WIFI_MODE_STA;
        // The stock EspWifiConfig logs the answer and goes on to connect whatever it is (test_set_wifi_mode, then
        // test_station_mode_connect [firmware]); the module's connect sets station mode itself. No answer at all,
        // though, is a control channel that does not work.
        if (const Response answer(wifi_set_mode(mode)); !answer.ok()) {
            if (no_answer(answer)) return fail("control.mode", "no answer from the module (" + std::to_string(answer.status()) + ")");
            say("control.mode", "the module refused station mode (" + std::to_string(answer.status()) + "); its connect sets it");
        } else {
            say("control.mode", "station");
        }
    }

    auto connect = request();
    std::memcpy(connect.u.wifi_ap_config.ssid, s.ssid.data(), s.ssid.size());
    std::memcpy(connect.u.wifi_ap_config.pwd, s.password.data(), s.password.size());
    std::string mac;
    for (int attempt = 1; attempt <= 5 && mac.empty(); ++attempt) {
        Response joined(wifi_connect_ap(connect));
        if (joined.ok()) {
            // The module's own station address, which the network knows the grinder by.
            mac = joined.p->u.wifi_ap_config.out_mac;
            break;
        }
        if (joined.status() == CTRL_ERR_INVALID_PASSWORD) return fail("join", "the module says the password is wrong");
        say("join.attempt." + std::to_string(attempt), joined.status() == CTRL_ERR_NO_AP_FOUND ? "the network was not found" : "failed, status " + std::to_string(joined.status()));
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
    if (mac.empty()) return fail("join", "five attempts failed");
    say("join", "joined the network");

    // The interface takes the module's own station address, as the stock's does.
    if (!bring_up(station, mac)) return fail("interface", std::string("could not give ") + station + " the module's address and bring it up");
    say("interface", std::string(station) + " up, " + mac);
    return 0;
}

int address(const Settings& s) {
    if (s.dhcp) {
        // In the background once it has a lease, or if it has none yet: it keeps renewing, and keeps trying.
        if (run({"udhcpc", "-i", station, "-b", "-t", "10", "-T", "3", "-p", at(udhcpc_pid)}, 60, true) != 0) return fail("address", "udhcpc failed");
    } else {
        const std::string cidr = s.ip + "/" + std::to_string(prefix_length(s.netmask));
        if (run({"ip", "addr", "add", cidr, "dev", station}, 10) != 0) return fail("address", "ip addr add " + cidr);
        if (run({"ip", "route", "add", "default", "via", s.gateway}, 10) != 0) return fail("address", "ip route add default via " + s.gateway);
        if (!s.dns.empty() && !write_text("/etc/resolv.conf", "nameserver " + s.dns + "\n")) return fail("address", "cannot write /etc/resolv.conf");
    }
    for (int i = 0; i < 300; ++i) {
        if (const auto ip = ipv4_of(station)) {
            say("address", *ip + (s.dhcp ? " (DHCP)" : " (static)"));
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return fail("address", std::string("no IPv4 address on ") + station + " within 30 s; udhcpc keeps trying");
}

// The station let go: its DHCP client stopped, its addresses taken away, the module disconnected, the interface down
// (the stock's stopSta and restartDhcpClient) [firmware].
void stop_station() {
    stop_daemon(udhcpc_pid);
    run({"ip", "addr", "flush", "dev", station}, 10);
    { const Response answer(wifi_disconnect_ap(request())); }
    take_down(station);
    say("station", "stopped");
}

// What the stock writes to /db/dnsmasq.conf for an access point at `ip` (createDhcpConfigFile) [firmware]: leases from
// .10 to .250 for 5 minutes, the access point the clients' gateway. The stock also has it answer every name in its maker's
// domain with the access point [firmware]; nothing of ours is reached by those names, so that line is left out.
std::string dnsmasq_settings(const std::string& ip) {
    const std::string prefix = ip.substr(0, ip.rfind('.'));
    return "interface=" + std::string(access_point) + "\ndhcp-range=" + prefix + ".10," + prefix + ".250,5m\ndhcp-option=3," + ip + "\n";
}

// The access point, as the stock's initAp starts it [firmware]: access point mode, the soft AP on channel 1, WPA2 with
// a password and open without, at most 4 clients, its name broadcast, 40 MHz (the stock's third argument and the
// remaining fields are ESP-Hosted's example values, which the stock takes [firmware]); then ethap0 at the access
// point's address and dnsmasq serving it.
int start_access_point(const Settings& s) {
    auto mode = request();
    mode.u.wifi_mode.mode = WIFI_MODE_AP;
    if (const Response answer(wifi_set_mode(mode)); !answer.ok()) {
        if (no_answer(answer)) return fail("access_point.mode", "no answer from the module (" + std::to_string(answer.status()) + ")");
        say("access_point.mode", "the module refused access point mode (" + std::to_string(answer.status()) + "); its start sets it");
    } else {
        say("access_point.mode", "access point");
    }
    auto ap = request();
    std::memcpy(ap.u.wifi_softap_config.ssid, s.ap_ssid.data(), s.ap_ssid.size());
    std::memcpy(ap.u.wifi_softap_config.pwd, s.ap_password.data(), s.ap_password.size());
    ap.u.wifi_softap_config.channel = 1;
    ap.u.wifi_softap_config.encryption_mode = s.ap_password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    ap.u.wifi_softap_config.max_connections = 4;
    ap.u.wifi_softap_config.ssid_hidden = false;
    ap.u.wifi_softap_config.bandwidth = WIFI_BW_HT40;
    std::string mac;
    {
        const Response started(wifi_start_softap(ap));
        if (!started.ok()) return fail("access_point", "the module did not start it (" + std::to_string(started.status()) + ")");
        mac = started.p->u.wifi_softap_config.out_mac;
    }
    if (!wait_for(std::string("/sys/class/net/") + access_point, 5)) return fail("access_point", std::string("no ") + access_point);
    if (!bring_up(access_point, mac)) return fail("access_point", std::string("could not give ") + access_point + " the module's address and bring it up");
    // ifconfig <ip>, as the stock's, gives a 192.168 address the class C netmask: /24 [inferred].
    stop_daemon(dnsmasq_pid);
    run({"ip", "addr", "flush", "dev", access_point}, 10);
    if (run({"ip", "addr", "add", s.ap_ip + "/24", "dev", access_point}, 10) != 0) return fail("access_point", "ip addr add " + s.ap_ip + "/24");
    if (!write_text(dnsmasq_conf, dnsmasq_settings(s.ap_ip))) return fail("access_point", std::string("cannot write ") + dnsmasq_conf);
    // As the stock's S80dnsmasq starts it, less its hosts folder; it goes into the background itself.
    if (run({"dnsmasq", "--conf-file=" + at(dnsmasq_conf), "--no-resolv", "--pid-file=" + at(dnsmasq_pid)}, 10, true) != 0)
        return fail("access_point", "dnsmasq did not start");
    say("access_point", std::string(access_point) + " up, " + mac + ", " + s.ap_ip + "/24, \"" + s.ap_ssid + "\", " +
                            (s.ap_password.empty() ? "open" : "WPA2") + ", DHCP and DNS by dnsmasq");
    return 0;
}

// The access point let go (the stock's stopAp and stopDhcpDaemon) [firmware].
void stop_access_point() {
    stop_daemon(dnsmasq_pid);
    unlink(at(dnsmasq_conf).c_str());
    { const Response answer(wifi_stop_softap(request())); }
    run({"ip", "addr", "flush", "dev", access_point}, 10);
    take_down(access_point);
    say("access_point", "stopped");
}

// The networks in reach, each name once with its strongest signal, as the stock's EspWifiConfig -u lists them for
// /tmp/wifiScanList.json (readScanList) [firmware]: a JSON array of {ssid, bssid, rssi, channel, encryptionMode}, alone
// on the standard output. Hidden networks, which have no name, are left out [inferred].
int scan() {
    const Response found(wifi_ap_scan_list(request()));
    if (!found.ok()) return fail("scan", "the module did not scan (" + std::to_string(found.status()) + ")");
    auto list = nlohmann::json::array();
    const auto& scan = found.p->u.wifi_ap_scan;
    for (int i = 0; i < scan.count && scan.out_list; ++i) {
        const auto& n = scan.out_list[i];
        const std::string ssid(reinterpret_cast<const char*>(n.ssid), strnlen(reinterpret_cast<const char*>(n.ssid), sizeof n.ssid));
        if (ssid.empty()) continue;
        const auto same = std::find_if(list.begin(), list.end(), [&](const auto& j) { return j["ssid"] == ssid; });
        if (same != list.end() && (*same)["rssi"].template get<int>() >= n.rssi) continue;
        nlohmann::json j = {{"ssid", ssid},
                            {"bssid", std::string(reinterpret_cast<const char*>(n.bssid), strnlen(reinterpret_cast<const char*>(n.bssid), sizeof n.bssid))},
                            {"rssi", n.rssi},
                            {"channel", n.channel},
                            {"encryptionMode", n.encryption_mode}};
        if (same != list.end()) *same = j; else list.push_back(j);
    }
    std::cout << list.dump() << std::endl;
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string settings_path;
    bool dry_run = false, apply = false, scanning = false;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--dry-run") {
            dry_run = true;
        } else if (flag == "--apply") {
            apply = true;
        } else if (flag == "--scan") {
            scanning = true;
        } else if ((flag == "--root" || flag == "--settings") && i + 1 < argc) {
            (flag == "--root" ? root : settings_path) = argv[++i];
        } else {
            std::cerr << "usage: coffee-wifi [--root DIR] [--settings FILE] [--dry-run] [--apply | --scan]\n";
            return 1;
        }
    }
    if (apply && scanning) {
        std::cerr << "coffee-wifi: --apply and --scan are one or the other\n";
        return 1;
    }
    // Bounded as a whole: every call to the module waits at most 30 s, and five attempts to join at most 3 minutes.
    alarm(300);

    // A scan, of a module the boot has started: what it finds, and nothing else on the standard output.
    if (scanning) {
        if (dry_run) return say("dry_run", "would ask the module for the networks in reach"), 0;
        if (!opens("/dev/esps0", 5)) return fail("control", "/dev/esps0 does not open: the driver is not loaded");
        if (init_hosted_control_lib() != SUCCESS) return fail("control", "cannot open /dev/esps0");
        return scan();
    }

    // Ours once the panel or the web app has changed them, else the stock's, which nothing of ours writes.
    if (settings_path.empty()) {
        settings_path = access(at(ours).c_str(), F_OK) == 0 ? at(ours) : "/run/stock-db/wifiConfig.json";
    }
    // Ours, made at the first start, whatever the mode, so that the panel can show it before the access point is on.
    std::string own_password;
    if (dry_run) {
        own_password = wifi::read_ap_password().value_or("");
        if (own_password.empty()) say("access_point.password", "none kept yet: would make ours");
    } else {
        std::string why;
        own_password = wifi::make_ap_password(why);
        say("access_point.password", own_password.empty() ? "FAILED: " + why : std::string("ours, kept in ") + wifi::ap_password_file);
    }
    const auto read = read_settings(settings_path, own_password, dry_run);
    if (const auto* why = std::get_if<std::string>(&read)) return fail("settings", *why);
    const auto& s = std::get<Settings>(read);
    say("settings", settings_path);
    say("settings.mode", s.mode);
    const bool has_station = s.mode == "Sta" || s.mode == "ApSta";
    const bool has_access_point = s.mode == "Ap" || s.mode == "ApSta";
    if (has_station) {
        say("settings.network", "set");
        say("settings.password", s.password.empty() ? "none" : "set");
        say("settings.addressing", s.dhcp ? "DHCP" : s.ip + "/" + std::to_string(prefix_length(s.netmask)) + " via " + s.gateway);
    }
    if (has_access_point) {
        say("settings.access_point", "\"" + s.ap_ssid + "\", " + (s.ap_password.empty() ? "open" : "WPA2") + ", " + s.ap_ip + "/24");
        say("settings.access_point.password", s.ap_password_ours ? "ours" : "the settings' own");
        const auto prefix = s.ap_ip.substr(0, s.ap_ip.rfind('.'));
        say("settings.access_point.dhcp", prefix + ".10 to " + prefix + ".250, 5 minutes");
    }
    if (dry_run) {
        std::string plan = apply ? "would let go of what runs" : "would reset the module, load esp32_sdio";
        if (has_access_point) plan += ", start the access point and dnsmasq";
        if (has_station) plan += ", join, give " + std::string(station) + " the module's address, and address it";
        say("dry_run", plan);
        return s.mode == "Off" ? 2 : 0;
    }
    if (s.mode == "Off" && !apply) {
        say("wifi", "off: the settings ask for mode Off");
        return 2;
    }

    if (apply) {
        if (!opens("/dev/esps0", 5)) return fail("control", "/dev/esps0 does not open: the driver is not loaded");
    } else {
        // At most three tries of the reset and the driver, the driver taken away between them. A module that was
        // running when the board booted is met by the kernel first, and after its reset may come back with no INIT
        // event: once with our firmware on the module, a second reset and load brought it at once [live]. The
        // stock's application restarts the driver too, up to 4 times (EspSdioDriver's monitor) [firmware].
        int r = 1;
        for (int attempt = 1; attempt <= 3 && r != 0; ++attempt) {
            if (attempt > 1) {
                say("driver.retry", "try " + std::to_string(attempt) + " of 3: esp32_sdio taken away, the module reset again");
                run({"rmmod", "esp32_sdio"}, 30);
            }
            r = reset_module();
            if (r == 0) r = load_driver();
            if (r != 0 && !gpio_chip("GPIOD")) break;   // no board to try again on
        }
        if (r != 0) return r;
    }
    if (init_hosted_control_lib() != SUCCESS) return fail("control", "cannot open /dev/esps0");
    // What runs is let go of first when settings change (the stock's handleConfiguration) [firmware]; at a boot
    // nothing runs yet.
    if (apply) {
        if (!has_access_point) stop_access_point();
        stop_station();
    }
    if (s.mode == "Off") {
        say("wifi", "off");
        return 2;
    }
    if (has_access_point) {
        if (const int r = start_access_point(s)) return r;
    }
    if (has_station) {
        if (const int r = join(s, !has_access_point)) return r;
        return address(s);
    }
    return 0;
}
