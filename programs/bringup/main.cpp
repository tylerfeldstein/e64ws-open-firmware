// coffee-bringup: the first program of ours on the grinder. It reads every input of the hardware map under our
// own kernel, draws a test picture on the panel, and writes what it found to a report. It never wakes the
// adjustment's driver or the grind motor: the discs keep their place. Every device is found by its name, never by
// its number.
//
//   coffee-bringup [--root DIR] [--report FILE] [--seconds N]
//
// --root DIR puts DIR before every path, so that it can be tried on a made-up tree that touches nothing.

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <linux/gpio.h>
#include <linux/input.h>
#include <linux/watchdog.h>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "../board/board.hpp"

using namespace coffee;

namespace {

// ---- the report ----

struct Report {
    std::ostringstream text;
    int failed = 0;
    void section(const std::string& name) { text << "\n[" << name << "]\n"; }
    void say(const std::string& key, const std::string& value) { text << key << " = " << value << "\n"; }
    void fail(const std::string& key, const std::string& why) {
        ++failed;
        text << key << " = FAILED: " << why << "\n";
    }
};

std::string number(double value, int places = 3) {
    char s[64];
    std::snprintf(s, sizeof s, "%.*f", places, value);
    return s;
}

// ---- the watchdog: fed from the first moment to the last ----

class Watchdog {
public:
    void start(Report& r) {
        fd_ = open(at("/dev/watchdog").c_str(), O_WRONLY | O_CLOEXEC);
        if (fd_ < 0) {
            r.fail("watchdog", std::string("cannot open /dev/watchdog: ") + std::strerror(errno));
            return;
        }
        watchdog_info info{};
        if (ioctl(fd_, WDIOC_GETSUPPORT, &info) == 0) r.say("watchdog.identity", reinterpret_cast<const char*>(info.identity));
        int timeout = 0;
        if (ioctl(fd_, WDIOC_GETTIMEOUT, &timeout) == 0) r.say("watchdog.timeout_s", std::to_string(timeout));
        running_ = true;
        thread_ = std::thread([this] {
            while (running_) {
                (void)!write(fd_, "1", 1);
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        });
        r.say("watchdog", "fed every second");
    }
    ~Watchdog() {
        running_ = false;
        if (thread_.joinable()) thread_.join();
        if (fd_ >= 0) close(fd_);  // no magic close: the reboot that follows is what ends it
    }

private:
    int fd_ = -1;
    bool running_ = false;
    std::thread thread_;
};

// ---- what is read ----

void system_facts(Report& r) {
    r.section("system");
    utsname u{};
    if (uname(&u) == 0) r.say("kernel", std::string(u.release) + " " + u.version);
    r.say("cmdline", read_text("/proc/cmdline").value_or("?"));
    r.say("model", read_text("/proc/device-tree/model").value_or("?"));
    r.say("cpus.possible", read_text("/sys/devices/system/cpu/possible").value_or("?"));
    for (const char* f : {"bname", "brev", "sernr"}) r.say(std::string("hde.") + f, read_text(std::string("/proc/device-tree/hde/") + f).value_or("absent"));
    if (auto mem = read_text("/proc/meminfo")) r.say("meminfo", mem->substr(0, mem->find('\n')));
    if (auto parts = read_text("/proc/partitions")) {
        int count = 0;
        for (char c : *parts) count += c == '\n';
        r.say("partitions.lines", std::to_string(count));
    }
}

// Each line of research/hardware.md, "Buttons, knob and switches".
void keys(Report& r) {
    r.section("keys");
    const auto dev = input_device("gpio-keys");
    if (!dev) return r.fail("gpio-keys", "no input device named gpio-keys");
    r.say("gpio-keys.device", *dev);
    const int fd = open(at(*dev).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return r.fail("gpio-keys", std::strerror(errno));
    std::array<unsigned char, KEY_MAX / 8 + 1> state{};
    if (ioctl(fd, EVIOCGKEY(state.size()), state.data()) < 0) {
        r.fail("gpio-keys.state", std::strerror(errno));
    } else {
        const std::pair<int, const char*> named[] = {{KEY_1, "top"}, {KEY_2, "bottom"}, {KEY_3, "knob"}, {KEY_5, "disc_sensor_conf"},
                                                     {KEY_6, "hopper"}, {KEY_7, "adjustment_fault"}};
        for (const auto& [code, name] : named) r.say(std::string("key.") + name, (state[code / 8] >> (code % 8)) & 1 ? "1" : "0");
    }
    close(fd);
    // Mainline's rotary-encoder driver names its device after the node: "rotary-encoder" in our device tree.
    const auto knob = input_device("rotary-encoder");
    r.say("knob.device", knob.value_or("absent"));
    if (!knob) ++r.failed;
}

// A sysfs reading taken n times: the mean, the lowest, the highest.
struct Spread {
    double mean = 0, low = 0, high = 0;
    int n = 0;
};

std::optional<Spread> sample(const std::string& path, int n) {
    Spread s;
    for (int i = 0; i < n; ++i) {
        const auto t = read_text(path);
        if (!t) return std::nullopt;
        const double v = std::strtod(t->c_str(), nullptr);
        if (s.n == 0) s.low = s.high = v;
        s.low = std::min(s.low, v);
        s.high = std::max(s.high, v);
        s.mean += v;
        ++s.n;
    }
    s.mean /= s.n;
    return s;
}

// research/hardware.md, "The load cell" and "Four slow analog inputs". Each read is one conversion, as sysfs gives it.
void converters(Report& r) {
    r.section("load-cell");
    if (const auto cell = iio_device("48003000.adc:adc@0")) {
        r.say("device", *cell);
        const auto s = sample(*cell + "/in_voltage1-voltage1_raw", 50);
        if (!s) {
            r.fail("in_voltage1-voltage1_raw", "not readable");
        } else {
            r.say("counts.mean", number(s->mean, 1));
            r.say("counts.low_high", number(s->low, 0) + " " + number(s->high, 0));
            // This grinder's own pair, from the stock /db/HsgConfig.json [live, 2026-12-03]: counts after the stock
            // 64-fold oversampling. A single conversion here is not oversampled, so this is a first look only.
            const double c0 = 2316.4773611327214, c1 = -0.0777967947720554;
            r.say("grams.with_stock_pair", number(c0 + c1 * s->mean, 2));
        }
        r.say("scale", read_text(*cell + "/in_voltage-voltage_scale").value_or(read_text(*cell + "/in_voltage1-voltage1_scale").value_or("?")));
    } else {
        r.fail("adc@0", "no converter named 48003000.adc:adc@0");
    }

    r.section("analog");
    if (const auto aux = iio_device("48003000.adc:adc@100")) {
        r.say("device", *aux);
        const double scale = std::strtod(read_text(*aux + "/in_voltage_scale").value_or("0").c_str(), nullptr);
        r.say("scale_mV", number(scale, 9));
        const std::pair<int, const char*> channels[] = {{2, "adjustment_current"}, {9, "disc_sensor"}, {10, "board_ntc"}, {12, "cpu_temperature"}};
        for (const auto& [channel, name] : channels) {
            const std::string file = *aux + "/in_voltage" + std::to_string(channel) + "_raw";
            if (const auto s = sample(file, 20)) {
                r.say(std::string(name) + ".counts", number(s->mean, 1) + " (" + number(s->low, 0) + ".." + number(s->high, 0) + ")");
                if (scale > 0) r.say(std::string(name) + ".mV", number(s->mean * scale, 1));
            } else {
                r.fail(name, "no " + file);
            }
        }
    } else {
        r.fail("adc@100", "no converter named 48003000.adc:adc@100");
    }
    for (const auto& zone : entries("/sys/class/thermal")) {
        if (zone.rfind("thermal_zone", 0) == 0)
            r.say(zone + ".temp_mC", read_text("/sys/class/thermal/" + zone + "/temp").value_or("?") + " (" +
                                         read_text("/sys/class/thermal/" + zone + "/type").value_or("?") + ")");
    }
}

// The hall counter as first read, to see at the end whether the discs moved.
std::optional<long> first_hall_count;

// research/hardware.md, "The adjustment's position": TIM8 as a quadrature counter.
void hall_counter(Report& r) {
    r.section("hall-counter");
    const auto counter = by_parent("/sys/bus/counter/devices", "counter", "44001000.timer");
    if (!counter) return r.fail("tim8", "no counter under 44001000.timer");
    r.say("device", *counter);
    const std::string c = *counter + "/count0";
    r.say("functions", read_text(c + "/function_available").value_or("?"));
    if (!write_text(c + "/function", "quadrature x2 b")) r.fail("function", "cannot set quadrature x2 b");
    if (!write_text(c + "/enable", "1")) r.fail("enable", "cannot enable");
    r.say("function", read_text(c + "/function").value_or("?"));
    const auto count = read_text(c + "/count");
    r.say("count", count.value_or("?"));
    if (count) first_hall_count = std::stol(*count);
}

// research/hardware.md, "The rest": the timers that trigger the converters are there as IIO triggers.
void triggers(Report& r) {
    r.section("triggers");
    std::string names;
    for (const auto& e : entries("/sys/bus/iio/devices")) {
        if (e.rfind("trigger", 0) == 0) names += read_text("/sys/bus/iio/devices/" + e + "/name").value_or("?") + " ";
    }
    r.say("iio_triggers", names.empty() ? "none" : names);
    if (names.find("tim3_trgo") == std::string::npos) r.fail("tim3_trgo", "absent");
    if (names.find("tim6_trgo") == std::string::npos) r.fail("tim6_trgo", "absent");
    for (const char* t : {"40000000.timer", "40001000.timer", "40002000.timer", "40004000.timer", "44000000.timer", "44001000.timer"}) {
        const std::string driver = link_target(std::string("/sys/bus/platform/devices/") + t + "/driver");
        r.say(std::string("timer.") + t, driver.empty() ? "no driver" : driver.substr(driver.rfind('/') + 1));
    }
    r.say("pwmchips", [] {
        std::string s;
        for (const auto& e : entries("/sys/class/pwm")) s += e + "->" + link_target("/sys/class/pwm/" + e) + " ";
        return s;
    }());
}

// research/hardware.md, "The screen": a test picture, so that a look at the grinder says whether the panel works.
void screen(Report& r) {
    r.section("screen");
    r.say("fb0.name", read_text("/sys/class/graphics/fb0/name").value_or("absent"));
    const auto size = read_text("/sys/class/graphics/fb0/virtual_size");
    const auto bpp = read_text("/sys/class/graphics/fb0/bits_per_pixel");
    const auto stride = read_text("/sys/class/graphics/fb0/stride");
    r.say("fb0.size_bpp_stride", size.value_or("?") + " " + bpp.value_or("?") + " " + stride.value_or("?"));
    if (const auto bl = by_parent("/sys/class/backlight", "", "backlight")) {
        r.say("backlight", *bl + " max " + read_text(*bl + "/max_brightness").value_or("?") + " now " + read_text(*bl + "/brightness").value_or("?"));
        write_text(*bl + "/bl_power", "0");
        write_text(*bl + "/brightness", "7");
    } else {
        r.fail("backlight", "absent");
    }
    // [live] 2026-12-03: our kernel gives 16 bits a pixel (RGB565, the panel's bus format); the stock gave 32.
    if (!size || !bpp || (*bpp != "32" && *bpp != "16")) return r.fail("fb0", "neither a 16-bit nor a 32-bit framebuffer");
    const int depth = std::atoi(bpp->c_str()) / 8;
    const int width = std::atoi(size->c_str()), height = std::atoi(size->substr(size->find(',') + 1).c_str());
    const int pitch = stride ? std::atoi(stride->c_str()) : width * depth;
    const int fd = open(at("/dev/fb0").c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return r.fail("fb0", std::strerror(errno));
    const size_t bytes = static_cast<size_t>(pitch) * height;
    void* map = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return r.fail("fb0", std::string("mmap: ") + std::strerror(errno));
    }
    // Eight bars top to bottom (the panel is upright: 320 wide, 480 high), a white frame, and a black corner
    // square at the top left, so that a photo says which way is up.
    const std::uint32_t bars[] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x000000};
    auto* pixels = static_cast<std::uint8_t*>(map);
    for (int y = 0; y < height; ++y) {
        auto* row = pixels + static_cast<size_t>(y) * pitch;
        for (int x = 0; x < width; ++x) {
            std::uint32_t c = bars[std::min(7, y * 8 / height)];
            if (x < 4 || y < 4 || x >= width - 4 || y >= height - 4) c = 0xFFFFFF;
            if (x >= 8 && x < 48 && y >= 8 && y < 48) c = 0x000000;
            if (depth == 4) {
                reinterpret_cast<std::uint32_t*>(row)[x] = c;
            } else {  // RGB565: five bits red, six green, five blue
                reinterpret_cast<std::uint16_t*>(row)[x] =
                    static_cast<std::uint16_t>(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
            }
        }
    }
    munmap(map, bytes);
    close(fd);
    r.say("fb0.drawn", "eight bars, white frame, black square at the top left, at " + *bpp + " bits");
}

// research/hardware.md, "The radio module": the SDIO card, and the module's JSON line once it is out of reset.
bool gpio_line(const std::string& chip, unsigned offset, int value, Report& r, const std::string& name) {
    const std::string error = set_gpio_line(chip, offset, value, "coffee-bringup");
    if (!error.empty()) r.fail(name, error);
    return error.empty();
}

void radio(Report& r) {
    r.section("radio");
    for (const auto& e : entries("/sys/bus/mmc/devices")) {
        r.say("mmc." + e, read_text("/sys/bus/mmc/devices/" + e + "/type").value_or("?") + " vendor " +
                              read_text("/sys/bus/mmc/devices/" + e + "/vendor").value_or("?") + " device " +
                              read_text("/sys/bus/mmc/devices/" + e + "/device").value_or("?") + " at " + link_target("/sys/bus/mmc/devices/" + e));
    }
    // The stock S50esp: boot line high, then the reset line low and high again [firmware].
    if (const auto chip = gpio_chip("GPIOD")) {
        gpio_line(*chip, 11, 1, r, "esp_boot");
        gpio_line(*chip, 12, 0, r, "esp_reset");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        gpio_line(*chip, 12, 1, r, "esp_reset");
        r.say("esp.reset", "boot high, reset pulsed low for 100 ms");
        std::this_thread::sleep_for(std::chrono::seconds(3));
    } else {
        r.fail("GPIOD", "no gpiochip labelled GPIOD");
    }
    const int fd = open(at("/dev/ttySTM1").c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return r.fail("ttySTM1", std::strerror(errno));
    if (!set_baud(fd, 576000)) r.fail("ttySTM1.baud", "576000 refused");
    const std::string asks[] = {"{\"ping\": true}\n", "{\"type\": \"RequestVersion\"}\n", "{\"type\": \"RequestSdioStatus\"}\n"};
    std::string heard;
    for (const auto& ask : asks) {
        (void)!write(fd, ask.data(), ask.size());
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < until) {
            char buffer[256];
            const ssize_t n = read(fd, buffer, sizeof buffer);
            if (n > 0) heard.append(buffer, static_cast<size_t>(n));
            else std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    close(fd);
    for (char& c : heard) if (c == '\n' || c == '\r') c = ' ';
    r.say("ttySTM1.heard", heard.empty() ? "nothing" : heard.substr(0, 400));
    if (heard.find("pong") == std::string::npos) ++r.failed;
}

void usb(Report& r) {
    r.section("usb");
    std::string s;
    for (const auto& e : entries("/sys/bus/usb/devices")) s += e + " ";
    r.say("devices", s.empty() ? "none" : s);
}

// research/hardware.md, "The adjustment motor". This program never wakes the adjustment's driver: the discs must keep
// their place, which the stock system carries across a reboot only if nothing turns them while it is not running
// (the decompiled stock's notes/burr-distance-2.md, 3.4). It reports the driver's lines, which our device tree
// starts low, and how far the hall counter moved while it ran.
void adjustment_held(Report& r, const std::optional<long>& first_count) {
    r.section("adjustment-held");
    for (const char* line : {"AGSA_DRV_nSLEEP", "AGSA_DRV_PHASE", "AGSA_DRV_MODE1", "AGSA_DRV_MODE2"}) {
        const auto v = read_text(std::string("/sys/class/leds/") + line + "/brightness");
        r.say(std::string(line), v.value_or("absent"));
        if (!v) ++r.failed;
        else if (std::string(line) == "AGSA_DRV_nSLEEP" && *v != "0") r.fail("driver", "awake: AGSA_DRV_nSLEEP is not 0");
    }
    const auto counter = by_parent("/sys/bus/counter/devices", "counter", "44001000.timer");
    const auto last = counter ? read_text(*counter + "/count0/count") : std::nullopt;
    if (!first_count || !last) return r.fail("counts_moved", "the hall counter was not read at the start and the end");
    const long moved = std::stol(*last) - *first_count;
    r.say("counts_moved", std::to_string(moved) + " (45 counts a micrometre)");
    if (moved != 0) r.fail("discs", "the hall counter moved while our system ran");
}

}  // namespace

int main(int argc, char** argv) {
    std::string report_file = "/boot/firmware/coffee-bringup.txt";
    int seconds = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string flag = argv[i], value = argv[i + 1];
        if (flag == "--root") root = value;
        else if (flag == "--report") report_file = value;
        else if (flag == "--seconds") seconds = std::atoi(value.c_str());
        else {
            std::fprintf(stderr, "usage: coffee-bringup [--root DIR] [--report FILE] [--seconds N]\n");
            return 2;
        }
    }
    Report r;
    r.text << "coffee-bringup: what our system found on the grinder\n";
    Watchdog watchdog;
    r.section("start");
    watchdog.start(r);
    const std::function<void(Report&)> reads[] = {system_facts, keys, converters, triggers, hall_counter, screen, radio, usb};
    for (const auto& read : reads) {
        read(r);
        std::ofstream(at(report_file)) << r.text.str() << "\n(not finished)\n";  // what is known so far survives a crash
    }
    if (seconds > 0) std::this_thread::sleep_for(std::chrono::seconds(seconds));  // time to look at the panel
    adjustment_held(r, first_hall_count);
    r.section("end");
    r.say("failed", std::to_string(r.failed));
    std::ofstream out(at(report_file));
    out << r.text.str();
    out.flush();
    std::fputs(r.text.str().c_str(), stdout);
    return out ? 0 : 1;
}
