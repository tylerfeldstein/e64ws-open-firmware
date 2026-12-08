#include "radio.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee {

namespace {

// EspUartDriver::create's line and speed, NgxUiApp's main [firmware]; uart5 is 40011000.serial [dt].
constexpr const char* uart = "40011000.serial";
constexpr int baud = 576000;
// The version the stock's image carries for the module, /usr/local/esp/Ng2EspAppVersion.json's VERSION_NO [firmware]
// (radio-module.md 1.2): a module that says another needs the stock's flashing, which ours does not do. Our own module
// firmware (../../radio) says a version starting with C, and is as good: neither raises firmware_update_required.
constexpr const char* desired_version = "01.11";
bool version_wanted(const std::string& v) { return v == desired_version || (!v.empty() && v[0] == 'C'); }
constexpr long ping_ms = 500, alive_ms = 5000, version_ms = 1000, initial_check_ms = 30000, pace_ms = 20, frame_ms = 50;
constexpr long alert_delay_ms = 500;  // AppDrivers::updateSignalStates' setAlertActiveDelayed
constexpr long post_grind_ms = 3000;

// The end of the first whole JSON object in `s` from its start, braces counted outside strings; npos when it is not
// whole yet. The stock parses its whole buffer at once (QJsonDocument::fromJson) and so loses a second object that
// came in the same read; ours takes each.
size_t object_end(const std::string& s) {
    int depth = 0;
    bool in_string = false, escaped = false;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (in_string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
        } else if (c == '"') {
            in_string = true;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}' && --depth == 0) {
            return i + 1;
        }
    }
    return std::string::npos;
}

}  // namespace

std::optional<std::uint32_t> grb_of(const std::string& rgb) {
    if (rgb.size() != 7 || rgb[0] != '#') return std::nullopt;
    std::uint32_t v = 0;
    for (size_t i = 1; i < 7; ++i) {
        const char c = rgb[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return std::nullopt;
        v = v << 4 | static_cast<std::uint32_t>(d);
    }
    const std::uint32_t r = v >> 16 & 0xff, g = v >> 8 & 0xff, b = v & 0xff;
    return g << 16 | r << 8 | b;
}

Radio::Radio() {
    clock = [] {
        return static_cast<long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
}

Radio::~Radio() {
    if (owned_ && fd_ >= 0) close(fd_);
}

std::string Radio::open(bool disable_initial_check) {
    std::string error;
    const auto entry = by_parent("/sys/class/tty", "ttySTM", uart);
    int fd = -1;
    if (!entry) {
        error = std::string("no tty under ") + uart;
    } else {
        const std::string dev = "/dev/" + entry->substr(entry->rfind('/') + 1);
        fd = ::open(at(dev).c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) error = dev + ": " + std::strerror(errno);
        else if (!set_baud(fd, baud)) error = dev + ": " + std::to_string(baud) + " baud refused", close(fd), fd = -1;
    }
    attach(fd, disable_initial_check);
    owned_ = fd >= 0;
    return error;
}

void Radio::attach(int fd, bool disable_initial_check) {
    const long now = clock();
    fd_ = fd;
    disable_initial_check_ = disable_initial_check;
    // create: setUartFailed(!opened), then the 5 s alive time-out and the 30 s initial check; the ping's 500 ms runs
    // from the constructor. EspAliveFailed follows alive's changes: not at the start, where the module has not yet
    // answered (the stock's log has it far fewer times than its starts [live]), but at the initial check below.
    uart_failed_ = fd < 0;
    alive_until_ = now + alive_ms;
    initial_check_at_ = now + initial_check_ms;
    next_ping_ = now + ping_ms;
    alert("EspUartFailed", uart_failed_);
}

void Radio::alert(const std::string& type, bool active) {
    for (auto& a : alerts_) {
        if (type != a.type) continue;
        if (active) {
            if (!a.active && a.since < 0) a.since = clock();
        } else {
            a.since = -1;
            if (a.active && on_alert) on_alert(a.type, false);
            a.active = false;
        }
    }
}

void Radio::send(const nlohmann::json& message, bool force) {
    // sendJson: nothing when the port is not open, nor, unless forced, while the module is not alive.
    if (fd_ < 0 || (!alive_ && !force)) return;
    queue_.push_back(message.dump());
    dequeue();
}

void Radio::dequeue() {
    const long now = clock();
    if (queue_.empty() || now < next_send_) return;
    const std::string& m = queue_.front();
    if (write(fd_, m.data(), m.size()) < 0 && errno != EAGAIN) {
        // processUartError: any error of the port, for good.
        if (!uart_failed_) uart_failed_ = true, alert("EspUartFailed", true);
    }
    ++sent_;
    queue_.pop_front();
    next_send_ = now + pace_ms;
}

void Radio::read() {
    if (fd_ < 0) return;
    char chunk[512];
    for (;;) {
        const ssize_t n = ::read(fd_, chunk, sizeof chunk);
        if (n <= 0) break;
        buffer_.append(chunk, static_cast<size_t>(n));
    }
    for (size_t end; !buffer_.empty() && (end = object_end(buffer_)) != std::string::npos;) {
        const auto j = nlohmann::json::parse(buffer_.substr(0, end), nullptr, false);
        buffer_.erase(0, end);
        if (j.is_object()) take(j);
    }
    // Between objects, only white space is kept out; anything else waits 50 ms to be completed, then goes.
    const auto first = buffer_.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) buffer_.clear();
    else buffer_.erase(0, first);
    buffer_since_ = buffer_.empty() ? -1 : (buffer_since_ < 0 ? clock() : buffer_since_);
}

// processUartData, one object: only a pong while not alive; then each key the stock reads, in its order.
void Radio::take(const nlohmann::json& j) {
    const long now = clock();
    if (!alive_) {
        if (!(j.contains("pong") && j["pong"].is_boolean())) return;  // "skip message - not alive"
    }
    if (j.contains("pong") && j["pong"].is_boolean() && j["pong"].get<bool>()) {
        ++pongs_;
        alive_until_ = now + alive_ms;
        if (!alive_) set_alive(true);
    }
    if (j.contains("sdioStatus") && j["sdioStatus"].is_number_integer()) {
        sdio_state_ = j["sdioStatus"].get<int>();
        if (sdio_state_ == 4) set_alive(false);  // Restart
    }
    if (j.contains("fuseFailed") && j["fuseFailed"].is_boolean() && j["fuseFailed"].get<bool>() != fuse_failed_) {
        fuse_failed_ = j["fuseFailed"].get<bool>();
        alert("EspFuseFailed", fuse_failed_);
    }
    if (j.contains("sdioError") && j["sdioError"].is_number_integer()) sdio_error_ = j["sdioError"].get<int>();
    if (j.contains("wifiRssi") && j["wifiRssi"].is_number_integer()) {
        wifi_rssi_ = j["wifiRssi"].get<int>();
        if (j.contains("wifiApConnected") && j["wifiApConnected"].is_number_integer()) wifi_ap_connected_ = j["wifiApConnected"].get<int>() != 0;
    }
    bool version = false;
    if (j.contains("versionNo") && j["versionNo"].is_string()) version_no_ = j["versionNo"], version_at_ = -1, version = true;
    if (j.contains("versionDate") && j["versionDate"].is_string()) version_date_ = j["versionDate"], version = true;
    if (version) {
        // The version check (1.7): the date is not compared.
        firmware_update_required_ = !version_date_.empty() && !version_no_.empty() && !version_wanted(version_no_);
    }
    if (j.contains("requestConfig") && j["requestConfig"].is_boolean()) version_at_ = -1, config_requested_ = true;
}

void Radio::set_alive(bool alive) {
    if (alive == alive_) return;
    alive_ = alive;
    alert("EspAliveFailed", !alive);
    if (alive) {
        version_at_ = clock() + version_ms;
        // processUartAliveChanged: the idle colour, faded in, when idle.
        if (led_state_ == 0) update_idle_color(true);
    } else {
        firmware_update_required_ = false;
        version_at_ = -1;
    }
}

void Radio::tick() {
    const long now = clock();
    if (now >= next_ping_) {
        next_ping_ = now + ping_ms;
        send({{"ping", true}}, true);
    }
    if (alive_ && now >= alive_until_) set_alive(false);
    if (version_at_ >= 0 && now >= version_at_) {
        version_at_ = -1;
        if (alive_) send({{"type", "RequestVersion"}}, false);
    }
    if (initial_check_at_ >= 0 && now >= initial_check_at_) {
        // espInitiallyWorkingFine, or the stock's firmwareUpdateRequired, which would flash the module: ours says it.
        initial_check_at_ = -1;
        if (alive_) initially_working_ = true;
        else alert("EspAliveFailed", true);
        if (!alive_ && !disable_initial_check_) firmware_update_required_ = true;
    }
    if (buffer_since_ >= 0 && now - buffer_since_ >= frame_ms) buffer_.clear(), buffer_since_ = -1;
    dequeue();
    for (auto& a : alerts_) {
        if (a.since >= 0 && now - a.since >= alert_delay_ms) {
            a.since = -1;
            a.active = true;
            if (on_alert) on_alert(a.type, true);
        }
    }
    if (standby_at_ >= 0 && now >= standby_at_) {
        standby_at_ = -1;
        standby_step(2);
    }
    if (post_grind_at_ >= 0 && now >= post_grind_at_) {
        // processTimeoutPostGrind
        post_grind_at_ = -1;
        standby_step(3);
        led_state_ = 0;
        update_idle_color(true);
    }
}

nlohmann::json Radio::state() const {
    // updateEspState: uartFailed 3, not alive 2, the SDIO failed 4 (neither 0 nor 2), the fuse 5, else 1.
    int esp = 1;
    if (uart_failed_) esp = 3;
    else if (!alive_) esp = 2;
    else if (sdio_state_ != 0 && sdio_state_ != 2) esp = 4;
    else if (fuse_failed_) esp = 5;
    static const char* esp_names[] = {"", "Ok", "AliveFailed", "UartFailed", "SdioFailed", "FuseFailed"};
    static const char* led_names[] = {"Idle", "Standby", "Grinding", "Adjust"};
    return {{"open", fd_ >= 0},
            {"alive", alive_},
            {"uart_failed", uart_failed_},
            {"esp_state", esp_names[esp]},
            {"sdio_state", sdio_state_},
            {"sdio_error", sdio_error_},
            {"fuse_failed", fuse_failed_},
            {"wifi_rssi", wifi_rssi_},
            {"wifi_ap_connected", wifi_ap_connected_},
            {"version_no", version_no_},
            {"version_date", version_date_},
            {"firmware_update_required", firmware_update_required_},
            {"initially_working", initially_working_},
            {"config_requested", config_requested_},
            {"pongs", pongs_},
            {"sent", sent_},
            {"light", {{"state", led_names[led_state_]}, {"standby_step", standby_}, {"led_test", led_test_}, {"last", last_light_}}}};
}

void Radio::start_function(int function, std::uint32_t grb, int least, int most, int step, int period_ms) {
    last_light_ = {{"type", "StartFunction"}, {"function", function},      {"color", grb},
                   {"brightnessPhase", 0},    {"minBrightness", least},    {"maxBrightness", most},
                   {"brightnessIncrement", step}, {"updatePeriodMs", period_ms}};
    send(last_light_, false);
}

// updateIdleColor @0x1e2ea4.
void Radio::update_idle_color(bool fade) {
    idle_ = permanent_on_ ? permanent_ : 0;
    if (led_state_ != 0) return;
    if (permanent_on_ && permanent_fading_) return start_function(6, 0, 0, 100, 2, 20);
    if (fade) fade_in(idle_);
    else set_color(idle_);
}

// triggerStandbyState @0x1e36c8: action 0 stop, 1 start, 2 the timer, 3 cancel.
void Radio::standby_step(int action) {
    const long now = clock();
    auto breathe = [&](int function) {
        if (standby_enabled_) start_function(function, standby_color_, 50, 100, 1, 20);
        else off();
    };
    if (action == 3) return standby_ = 0, standby_at_ = -1, void();
    if (action == 0) return off(), standby_ = 0, standby_at_ = -1, void();
    if (standby_ == 0 && action == 1) return breathe(2), standby_ = 1, standby_at_ = now + 1000, void();
    if (action != 2) return;
    if (standby_ == 1) breathe(3), standby_ = 2, standby_at_ = now + 1000;
    else if (standby_ == 2) standby_ = 3, standby_at_ = now + 500;
    else if (standby_ == 3) breathe(2), standby_ = 1, standby_at_ = now + 1000;
}

void Radio::start_grinding() {
    post_grind_at_ = -1;
    standby_step(3);
    fade_in(0xffffff);
    led_state_ = 2;
}

void Radio::stop_grinding() { post_grind_at_ = clock() + post_grind_ms; }

void Radio::start_standby() {
    if (led_state_ != 0) return;
    standby_step(1);
    led_state_ = 1;
}

void Radio::stop_standby() {
    if (led_state_ != 1) return;
    standby_step(0);
    led_state_ = 0;
    update_idle_color(true);
}

void Radio::start_color_adjust() {
    if (led_state_ != 0) return;
    fade_in(adjust_);
    led_state_ = 3;
}

void Radio::set_adjust_color(std::uint32_t grb) {
    if (grb == adjust_) return;
    adjust_ = grb;
    if (led_state_ == 3) set_color(adjust_);
}

void Radio::stop_color_adjust() {
    if (led_state_ != 3) return;
    led_state_ = 0;
    update_idle_color(true);
}

void Radio::set_led_test(bool on) {
    if (on == led_test_) return;
    led_test_ = on;
    if (on) return start_grinding();
    stop_grinding();
    update_idle_color(true);
}

void Radio::set_permanent_on(bool on) {
    if (on == permanent_on_) return;
    permanent_on_ = on;
    update_idle_color(true);
}

void Radio::set_permanent_fading(bool on) {
    if (on == permanent_fading_) return;
    permanent_fading_ = on;
    update_idle_color(false);
}

void Radio::set_permanent_color(std::uint32_t grb) {
    if (grb == permanent_) return;
    permanent_ = grb;
    update_idle_color(false);
}

void Radio::set_standby_color(std::uint32_t grb) { standby_color_ = grb; }

void Radio::set_standby_enabled(bool on) { standby_enabled_ = on; }

}  // namespace coffee
