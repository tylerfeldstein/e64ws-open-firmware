// The checks of the radio module's line and nozzle light (radio.hpp) on a socket pair with a made-up clock, and of
// the load cell's calibration and its reminder (calibration.hpp) on made-up values. Exits 1 on any failure.
//
//   coffee-devices-test

#include <cmath>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>

#include "calibration.hpp"
#include "radio.hpp"

using namespace coffee;

namespace {

int failures = 0;

void check(bool good, const std::string& what) {
    std::cout << (good ? "ok    " : "FAIL  ") << what << "\n";
    if (!good) ++failures;
}

// The module's end of the line: everything the program sent since the last call.
std::string heard(int fd) {
    std::string s;
    char b[4096];
    for (ssize_t n; (n = read(fd, b, sizeof b)) > 0;) s.append(b, static_cast<size_t>(n));
    return s;
}

int count(const std::string& s, const std::string& what) {
    int n = 0;
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += what.size()) ++n;
    return n;
}

void radio_checks() {
    long now = 1000;
    int fds[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    fcntl(fds[1], F_SETFL, O_NONBLOCK);
    Radio r;
    r.clock = [&] { return now; };
    std::string events;
    r.on_alert = [&](const std::string& t, bool on) { events += (on ? "+" : "-") + t + " "; };
    r.attach(fds[0], false);
    bool answering = false;  // the module answers a pong every 500 ms
    auto run = [&](long ms) {
        for (long t = 0; t < ms; t += 20) {
            now += 20;
            if (answering && now % 500 == 0) (void)!write(fds[1], "{\"pong\":true}", 13), r.read();
            r.tick();
        }
    };
    auto say = [&](const std::string& s) {
        (void)!write(fds[1], s.data(), s.size());
        r.read();
    };

    run(1000);
    std::string h = heard(fds[1]);
    check(count(h, "{\"ping\":true}") == 2 && h.find('\n') == std::string::npos, "a ping every 500 ms while not alive, compact, no end of line: " + h);
    check(events.empty(), "not alive at the start: no alert yet, it has not answered: " + events);
    say("{\"versionNo\":\"01.11\"}");
    check(r.state()["version_no"] == "", "while not alive, anything but a pong is dropped");
    say("{\"pong\":true}");
    check(r.state()["alive"] == true && events.empty(), "a pong: alive: " + events);
    run(1040);
    h = heard(fds[1]);
    check(count(h, "RequestVersion") == 1, "RequestVersion 1 s after alive: " + h);
    say("{\"versionNo\":\"01.10\",\"versionDate\":\"16.12.2025\"}");
    check(r.state()["firmware_update_required"] == true, "a version other than 01.11 needs the stock's flashing, which ours only says");
    say("{\"versionNo\":\"01.11\"}");
    check(r.state()["firmware_update_required"] == false && r.state()["version_date"] == "16.12.2025", "01.11 is the one wanted");
    say("{\"pong\":true}{\"wifiRssi\":-61,\"wifiApConnected\":1}");
    check(r.state()["wifi_rssi"] == -61 && r.state()["wifi_ap_connected"] == true, "two objects in one read: both taken");
    say("{\"fuseFa");
    run(20);
    say("iled\":true}");
    check(r.state()["fuse_failed"] == true, "an object in two reads within 50 ms: taken");
    run(600);
    check(events.find("+EspFuseFailed") != std::string::npos && r.state()["esp_state"] == "FuseFailed", "fuseFailed: EspFuseFailed after 500 ms, the state FuseFailed");
    say("{\"fuseFailed\":false}");
    say("{\"garbage");
    run(100);
    say("{\"pong\":true}");
    check(r.state()["pongs"] == 3, "a frame not completed within 50 ms is thrown away, the next taken");
    say("{\"sdioStatus\":4}");
    check(r.state()["alive"] == false, "sdioStatus 4 (Restart): not alive");
    say("{\"pong\":true}");

    // The light, the module answering.
    answering = true;
    heard(fds[1]);
    r.set_permanent_color(*grb_of("#d9d9d9"));
    r.set_permanent_on(true);
    run(40);
    h = heard(fds[1]);
    check(h.find("\"function\":1,") != std::string::npos && h.find("\"color\":14277081") != std::string::npos &&
              h.find("\"function\":2,") != std::string::npos,
          "permanent light on: its colour, #d9d9d9 as 0xd9d9d9, set, then faded in: " + h);
    check(*grb_of("#800000") == 0x008000, "a colour goes as 0xGGRRBB: #800000 is 0x008000");
    r.start_grinding();
    run(20);
    h = heard(fds[1]);
    check(h.find("{\"brightnessIncrement\":2,\"brightnessPhase\":0,\"color\":16777215,\"function\":2,\"maxBrightness\":100,\"minBrightness\":50") != std::string::npos,
          "grinding: white faded in, 50 to 100 %, 2 % every 20 ms: " + h);
    r.stop_grinding();
    run(2900);
    check(r.state()["light"]["state"] == "Grinding" && heard(fds[1]).find("StartFunction") == std::string::npos, "for 3 s after, nothing changes");
    run(200);
    h = heard(fds[1]);
    check(r.state()["light"]["state"] == "Idle" && h.find("\"color\":14277081,\"function\":2") != std::string::npos, "then the idle colour fades in: " + h);
    r.set_permanent_fading(true);
    run(20);
    check(heard(fds[1]).find("\"function\":6") != std::string::npos, "fading on: ColorFade");
    r.set_permanent_fading(false);
    r.set_standby_color(*grb_of("#800000"));
    r.set_standby_enabled(true);
    heard(fds[1]);
    r.start_standby();
    run(20);
    h = heard(fds[1]);
    check(h.find("\"brightnessIncrement\":1,\"brightnessPhase\":0,\"color\":32768,\"function\":2") != std::string::npos, "standby: its colour faded in by 1 %: " + h);
    run(1000);
    check(heard(fds[1]).find("\"function\":3") != std::string::npos, "1 s later, faded out");
    run(1000);
    check(r.state()["light"]["standby_step"] == 3, "1 s later, the 0.5 s pause");
    run(540);
    check(heard(fds[1]).find("\"function\":2") != std::string::npos && r.state()["light"]["standby_step"] == 1, "then in again");
    r.start_color_adjust();
    check(r.state()["light"]["state"] == "Standby", "the colour picker does not start in standby");
    r.stop_standby();
    run(100);
    h = heard(fds[1]);
    check(h.find("\"function\":0") != std::string::npos && r.state()["light"]["state"] == "Idle", "standby stopped: off, then idle: " + h);
    r.set_standby_enabled(false);
    r.start_standby();
    run(100);
    check(heard(fds[1]).find("\"function\":0") != std::string::npos, "standby with its LED off: Off");
    r.stop_standby();
    r.start_color_adjust();
    r.set_adjust_color(*grb_of("#0000ff"));
    run(200);
    h = heard(fds[1]);
    check(r.state()["light"]["state"] == "Adjust" && h.find("\"color\":255,\"function\":1") != std::string::npos, "the colour picker: its colour at once: " + h);
    r.stop_color_adjust();
    r.set_led_test(true);
    run(20);
    check(r.state()["light"]["state"] == "Grinding", "the LED test is a grind's light");
    r.set_led_test(false);
    run(3100);
    check(r.state()["light"]["state"] == "Idle", "and ends as one");

    // Not alive: the light's messages are dropped, the pings not.
    answering = false;
    run(5100);
    heard(fds[1]);
    r.start_grinding();
    run(600);
    h = heard(fds[1]);
    check(r.state()["alive"] == false && h.find("StartFunction") == std::string::npos && count(h, "ping") >= 1,
          "5 s without a pong: not alive, the light's messages dropped, the pings sent: " + h);
    check(events.find("+EspAliveFailed") != std::string::npos, "and EspAliveFailed raised 500 ms after: " + events);
    say("{\"pong\":true}");
    check(events.find("-EspAliveFailed") != std::string::npos, "a pong again: revoked at once");
    close(fds[1]);

    Radio closed;
    std::string e2;
    closed.clock = [&] { return now; };
    closed.on_alert = [&](const std::string& t, bool on) { e2 += (on ? "+" : "-") + t + " "; };
    closed.attach(-1, true);
    for (int i = 0; i < 30; ++i) now += 20, closed.tick();
    check(closed.state()["esp_state"] == "UartFailed" && e2 == "+EspUartFailed ", "no line: UartFailed, EspUartFailed raised: " + e2);
    now += 31000;
    closed.tick();
    now += 500;
    closed.tick();
    check(closed.state()["firmware_update_required"] == false && e2.find("+EspAliveFailed") != std::string::npos,
          "the initial check, never alive: EspAliveFailed; disabled, it asks for no flashing: " + e2);
}

// Made-up counts: 29776 empty, 12.85 a gram, as the bench's scale (../trees.sh).
std::uint16_t counts_of(double grams) { return static_cast<std::uint16_t>(std::lround(29776 - grams * 12.854)); }

void calibration_checks() {
    LoadcellCalibrationConfig c;
    c.rate_hz = 1000;  // a ring of 2000 values
    c.tara_timeout_s = 8;
    LoadcellCalibration cal(c);
    std::optional<std::pair<double, double>> got;
    cal.on_done = [&](double c0, double c1) { got = {c0, c1}; };
    cal.start(1000000);
    check(cal.state()["state"] == "WaitTara", "started: waiting for the tara");
    for (int i = 0; i < 2000; ++i) cal.step(counts_of(0), true);
    check(cal.state()["state"] == "WaitTara", "a ring of values is not enough: more than a ring");
    cal.step(counts_of(0), true);
    check(cal.state()["state"] == "WaitInsertWeight" && cal.state()["tara_counts"] == 29776, "then the tara, the mean counts: " + cal.state().dump());
    for (int i = 0; i < 3000; ++i) cal.step(counts_of(200), true);
    check(cal.state()["state"] == "WaitInsertWeight", "200 g is under the 3501 counts a reference must be");
    int n = 0;
    while (cal.state()["state"] == "WaitInsertWeight" && n < 3000) cal.step(counts_of(1000), true), ++n;
    check(cal.state()["state"] == "WaitStableReference" && n > 170 && n < 190,
          "1000 g put on: once the mean of the ring, 200 g and then 1000 g, is 3501 counts under the tara, 9 % of it (" + std::to_string(n) + " values), waiting for it to settle");
    for (int i = 0; i < 2001; ++i) cal.step(counts_of(1000), i % 2 == 0);
    check(got.has_value(), "settled, more than 20 % stable: done");
    if (got) {
        const double c1 = got->second, c0 = got->first;
        check(std::abs(c1 - 1000.0 / (counts_of(1000) - 29776.0)) < 1e-12 && std::abs(c0 + c1 * 29776) < 1e-9,
              "C1 = 1000 g / (reference − tara), C0 = −C1 × tara: " + std::to_string(c0) + ", " + std::to_string(c1));
    }
    check(cal.state()["state"] == "Done" && !cal.running(), "and idle again");

    cal.start(1000000);
    for (int i = 0; i < 2001; ++i) cal.step(counts_of(0), i % 10 == 0);
    check(cal.state()["state"] == "WaitTara", "10 % stable is not enough for the tara");
    for (int i = 0; i < 9000; ++i) cal.step(counts_of(0), false);
    check(cal.state()["state"] == "Failed" && cal.state()["failed"] == "CalibrationWaitTaraTimeout", "after 8 s: CalibrationWaitTaraTimeout");
    cal.start(1000000);
    for (int i = 0; i < 2001; ++i) cal.step(counts_of(0), true);
    for (int i = 0; i < 21000; ++i) cal.step(counts_of(0), true);
    check(cal.state()["failed"] == "CalibrationWaitInsertWeightTimeout", "no reference in 20 s: CalibrationWaitInsertWeightTimeout");
    cal.start(1000000);
    for (int i = 0; i < 2001; ++i) cal.step(counts_of(0), true);
    cal.step(counts_of(1000), true);
    for (int i = 0; i < 20000; ++i) cal.step(counts_of(1000), false);
    check(cal.state()["failed"] == "CalibrationAverageReferenceWeightTimeout", "a reference that never settles: CalibrationAverageReferenceWeightTimeout at 20 s: " + cal.state().dump());
    cal.start(1000000);
    cal.stop();
    check(cal.state()["state"] == "Idle" && !cal.running(), "stopped: idle");

    check(reminder_due("2025-09-10", 1) == "2025-09-11", "the reminder daily: the next day");
    check(reminder_due("2025-12-28", 2) == "2026-01-04", "weekly: 7 days on, over the year");
    check(reminder_due("2026-01-31", 3) == "2026-02-28", "monthly: the month's last day when it is shorter");
    check(!reminder_due("2025-09-10", 0) && !reminder_due("", 2), "never, or no date: none");
}

}  // namespace

int main() {
    radio_checks();
    calibration_checks();
    return failures ? 1 : 0;
}
