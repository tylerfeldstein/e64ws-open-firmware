// The radio module's serial line and the nozzle light on it, as the stock's EspUartDriver and EspNozzleLightDriver
// run them (the decompiled stock's notes/radio-module.md 1 and 2, by-namespace/EspDriver__*.c) [firmware], less
// the cloud and less the module's flashing.
//
// The line is uart5 (40011000.serial), found by name under /sys/class/tty [dt]; 576000 baud 8N1 [firmware]. Each
// message is one compact JSON object with no end of line. Ours sends:
//   {"ping":true}                  every 500 ms, also while the module is not alive
//   {"type":"RequestVersion"}      1 s after the module became alive
//   {"type":"StartFunction",...}   the nozzle light, only while it is alive
// one message every 20 ms at most, and reads pong, sdioStatus, fuseFailed, sdioError, wifiRssi, wifiApConnected,
// versionNo, versionDate and requestConfig; only a pong while the module is not alive. Alive ends 5 s after the last
// pong, or with sdioStatus 4 (Restart). EspUartFailed (20), EspAliveFailed (21) and EspFuseFailed (23) are raised
// after 500 ms, as AlertManager::setAlertActiveDelayed does, and revoked at once. EspSdioFailed (22) is the SDIO
// driver's monitor's (radio-module.md 3.1): not this line's.
//
// The light: white while grinding and 3 s after; idle, the permanent colour, its rainbow or off by the settings
// System.PermanentLed*; in standby, the standby colour breathing, or off; the colour picker's preview while it is
// open; the LED test as a grind. Alerts have no part in it [firmware].
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace coffee {

// A colour as the stock's settings write it, "#rrggbb" (QColor::name), as the module takes it: 0xGGRRBB
// (createGrbColor, WS2812's order). None when it is not such a colour.
std::optional<std::uint32_t> grb_of(const std::string& rgb);

class Radio {
public:
    // The time in ms, steady; a check gives its own.
    std::function<long()> clock;
    // An alert to raise (true) or revoke (false): EspUartFailed, EspAliveFailed, EspFuseFailed.
    std::function<void(const std::string& type, bool active)> on_alert;

    Radio();
    ~Radio();
    // EspUartDriver::create: the line found by name, opened and set; the alive and initial-check timers started.
    // Empty when it is open, else why not, and EspUartFailed is on its way: the program runs without it, as the stock's.
    std::string open(bool disable_initial_check);
    // The same on a line a check has opened.
    void attach(int fd, bool disable_initial_check);
    int fd() const { return fd_; }
    // What has come on the line.
    void read();
    // Every 20 ms: the timers.
    void tick();
    nlohmann::json state() const;

    // EspNozzleLightDriver's: the grind controller's start and stop, StandbyController's, the colour picker's, the
    // LED test's, and the settings'.
    void start_grinding();
    void stop_grinding();
    void start_standby();
    void stop_standby();
    void start_color_adjust();
    void set_adjust_color(std::uint32_t grb);
    void stop_color_adjust();
    void set_led_test(bool on);
    void set_permanent_on(bool on);
    void set_permanent_fading(bool on);
    void set_permanent_color(std::uint32_t grb);
    void set_standby_color(std::uint32_t grb);
    void set_standby_enabled(bool on);

private:
    void send(const nlohmann::json& message, bool force);
    void dequeue();
    void take(const nlohmann::json& message);
    void set_alive(bool alive);
    void start_function(int function, std::uint32_t grb, int least, int most, int step, int period_ms);
    void fade_in(std::uint32_t grb) { start_function(2, grb, 50, 100, 2, 20); }
    void set_color(std::uint32_t grb) { start_function(1, grb, 0, 100, 0, 0); }
    void off() { start_function(0, 0, 0, 100, 0, 0); }
    void update_idle_color(bool fade);
    void standby_step(int action);
    void alert(const std::string& type, bool active);

    int fd_ = -1;
    bool owned_ = false;
    std::string buffer_;
    long buffer_since_ = -1;  // the 50 ms after an incomplete frame
    std::deque<std::string> queue_;
    long next_send_ = 0;
    long next_ping_ = 0;
    long alive_until_ = 0;
    long version_at_ = -1;       // the request of the version, 1 s after alive
    long initial_check_at_ = -1;  // 30 s after the start
    bool disable_initial_check_ = false;
    bool alive_ = false, uart_failed_ = false, fuse_failed_ = false, firmware_update_required_ = false;
    bool initially_working_ = false;
    int sdio_state_ = 0, sdio_error_ = 0, wifi_rssi_ = 0, esp_state_ = 0;
    bool wifi_ap_connected_ = false, config_requested_ = false;
    std::string version_no_, version_date_;
    long pongs_ = 0, sent_ = 0;

    // The alerts' 500 ms: when each was asked to be raised; -1 none pending.
    struct Pending {
        const char* type;
        long since = -1;
        bool active = false;
    };
    Pending alerts_[3] = {{"EspUartFailed"}, {"EspAliveFailed"}, {"EspFuseFailed"}};

    // The light (EspNozzleLightDriver's members, radio-module.md 2.1).
    int led_state_ = 0;  // 0 Idle, 1 Standby, 2 Grinding, 3 Adjust
    int standby_ = 0;
    long standby_at_ = -1;
    long post_grind_at_ = -1;
    bool permanent_on_ = false, permanent_fading_ = false, standby_enabled_ = true, led_test_ = false;
    std::uint32_t permanent_ = 0x7f7f7f, standby_color_ = 0x7f7f7f, adjust_ = 0, idle_ = 0;
    nlohmann::json last_light_;  // the last StartFunction, sent or dropped
};

}  // namespace coffee
