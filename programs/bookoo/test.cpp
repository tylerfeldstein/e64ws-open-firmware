// coffee-bookoo's checks, with no radio: the frames of Bookoo's documents (protocol.hpp), the advertisements a scale
// sends (../bluetooth/hci.hpp), the attribute client against a made-up scale that answers as the documents say its
// GATT table is (gatt.hpp), and shots found from made-up streams of frames (shot.hpp). Each check that something is
// found has one beside it where it must not be.
#include <cstdio>
#include <deque>
#include <string>

#include "../bluetooth/hci.hpp"
#include "gatt.hpp"
#include "protocol.hpp"
#include "shot.hpp"

using namespace coffee::bookoo;
using coffee::bluetooth::Address;
using coffee::bluetooth::Advert;

namespace {

int failed = 0;
void check(const std::string& what, bool ok, const std::string& detail = "") {
    std::printf("%s  %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), ok || detail.empty() ? "" : (": " + detail).c_str());
    if (!ok) failed = 1;
}

Bytes frame(long timer_ms, double weight_g, double flow_gs = 0, int battery = 87, uint8_t plus = 0x2B) {
    const long w = long(std::abs(weight_g) * 100 + 0.5), f = long(std::abs(flow_gs) * 100 + 0.5);
    Bytes b = {0x03, 0x0B, uint8_t(timer_ms >> 16), uint8_t(timer_ms >> 8), uint8_t(timer_ms), 0x01,
               uint8_t(weight_g < 0 ? 0x2D : plus), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w),
               uint8_t(flow_gs < 0 ? 0x2D : plus), uint8_t(f >> 8), uint8_t(f), uint8_t(battery), 0x00, 0x96, 0x03, 0x01, 0x00};
    b.push_back(checksum(b.data(), b.size()));
    return b;
}

std::string hex(const Bytes& b) {
    std::string s;
    char t[4];
    for (auto x : b) std::snprintf(t, sizeof t, "%02X ", x), s += t;
    if (!s.empty()) s.pop_back();
    return s;
}

// A made-up scale's GATT server: its handles as a Bookoo's could be [open: a real scale's handles are found, not
// known]: the service 0x0FFE at 0x0010 to 0x0016, FF11 notify at 0x0012 with its 0x2902 at 0x0013, FF12 write at 0x0015.
struct FakeScale {
    std::deque<Bytes> to_grinder;
    std::vector<Bytes> written;
    bool cccd_on = false, write_without_response = true, has_cccd = true;
    bool answer(const Bytes& p) {
        written.push_back(p);
        const auto u16 = [&](size_t i) { return uint16_t(p[i] | p[i + 1] << 8); };
        switch (p[0]) {
            case 0x06:  // Find By Type Value
                if (u16(7) == 0x0FFE) to_grinder.push_back({0x07, 0x10, 0x00, 0x16, 0x00});
                else to_grinder.push_back({0x01, 0x06, p[1], p[2], 0x0A});
                break;
            case 0x08:  // Read By Type 0x2803
                if (u16(1) <= 0x0011) to_grinder.push_back({0x09, 7, 0x11, 0x00, 0x10, 0x12, 0x00, 0x11, 0xFF,
                                                            0x14, 0x00, uint8_t(write_without_response ? 0x0C : 0x08), 0x15, 0x00, 0x12, 0xFF});
                else to_grinder.push_back({0x01, 0x08, p[1], p[2], 0x0A});
                break;
            case 0x04:  // Find Information
                if (has_cccd && u16(1) <= 0x0013) to_grinder.push_back({0x05, 0x01, 0x13, 0x00, 0x02, 0x29});
                else to_grinder.push_back({0x01, 0x04, p[1], p[2], 0x0A});
                break;
            case 0x12:  // Write Request
                if (u16(1) == 0x0013) cccd_on = p[3] == 1;
                to_grinder.push_back({0x13});
                break;
        }
        return true;
    }
    void notify(const Bytes& f) {
        Bytes p = {0x1B, 0x12, 0x00};
        p.insert(p.end(), f.begin(), f.end());
        to_grinder.push_back(p);
    }
};

void wire(Gatt& g, FakeScale& s) {
    g.send = [&s](const Bytes& b) { return s.answer(b); };
    g.receive = [&s](int) -> std::optional<Bytes> {
        if (s.to_grinder.empty()) return std::nullopt;
        auto b = s.to_grinder.front();
        s.to_grinder.pop_front();
        return b;
    };
}

// A stream of frames at 10 Hz: one shot's samples, from T0 ms of the scale's time.
std::vector<Shot> run(ShotFinder& f, long& now, const std::vector<std::pair<long, double>>& timer_weight) {
    std::vector<Shot> out;
    for (const auto& [t, w] : timer_weight) {
        Sample s;
        s.timer_ms = t, s.weight_g = w;
        if (auto shot = f.heard(now, s)) out.push_back(*shot);
        now += 100;
    }
    return out;
}

}  // namespace

int main() {
    std::printf("-- the frames\n");
    const Bytes example = {0x03, 0x0B, 0x00, 0x30, 0x39, 0x01, 0x2B, 0x00, 0x0E, 0x42, 0x2B, 0x00, 0xB9, 0x57, 0x00, 0x96, 0x03, 0x01, 0x00, 0x36};
    auto s = read_weight(example);
    check("the documents' layout: 12.345 s, 36.50 g, 1.85 g/s, 87 %",
          s && s->timer_ms == 12345 && s->weight_g == 36.5 && s->flow_gs == 1.85 && s->battery == 87);
    Bytes bad = example;
    bad[19] ^= 1;
    check("  a wrong checksum: no frame", !read_weight(bad));
    check("  a short frame: none", !read_weight(Bytes(example.begin(), example.begin() + 19)));
    Bytes event = example;
    event[1] = 0x0D, event[19] = checksum(event.data(), 19);
    check("  the Ultra's auto-mode event 03 0D: not a weight", !read_weight(event));
    s = read_weight(frame(500, -1.25, -0.5));
    check("'-' is negative, weight and flow", s && s->weight_g == -1.25 && s->flow_gs == -0.5);
    check("a weight of 3 bytes: 1234.56 g, past 655.35", read_weight(frame(0, 1234.56)) && read_weight(frame(0, 1234.56))->weight_g == 1234.56);
    check("'+', ' ' and 0x00 all positive", read_weight(frame(0, 2, 0, 50, 0x20)) && read_weight(frame(0, 2, 0, 50, 0x00)));
    Bytes odd = frame(0, 2);
    odd[6] = 0x41, odd[19] = checksum(odd.data(), 19);
    check("  any other sign byte: no frame", !read_weight(odd));
    check("a battery above 100 is none", read_weight(frame(0, 1, 0, 200)) && !read_weight(frame(0, 1, 0, 200))->battery);
    check("tare: 03 0A 01 00 00 08", hex(command(Command::Tare)) == "03 0A 01 00 00 08", hex(command(Command::Tare)));
    check("start, stop, reset and tare-and-start with the documents' corrected checksums",
          command(Command::StartTimer)[5] == 0x0D && command(Command::StopTimer)[5] == 0x0C && command(Command::ResetTimer)[5] == 0x0F &&
              command(Command::TareAndStart)[5] == 0x0E);
    check("BOOKOO_SC_U 896058 is a scale", is_scale("BOOKOO_SC_U 896058") && is_scale("BOOKOO_SC 1A2B3C"));
    check("  BOOKOO_EM (the espresso monitor) and others are not", !is_scale("BOOKOO_EM 123") && !is_scale("WDGm_E64WS0001") && !is_scale(""));

    std::printf("-- the advertisements\n");
    // A Device Found event's parameters: the address, random, -60 dBm, no flags, the EIR data the flags, the service
    // 0FFE and the name.
    const std::string name = "BOOKOO_SC_U 896058";
    Bytes data = {0x02, 0x01, 0x06, 0x03, 0x03, 0xFE, 0x0F, uint8_t(name.size() + 1), 0x09};
    data.insert(data.end(), name.begin(), name.end());
    Bytes found = {0x58, 0x60, 0x89, 0x11, 0x22, 0xC3, 0x02, 0xC4, 0, 0, 0, 0, uint8_t(data.size()), 0};
    found.insert(found.end(), data.begin(), data.end());
    auto heard = coffee::bluetooth::read_device_found(found.data(), found.size());
    check("a device found: its address, random, its name, its service, its RSSI",
          heard && heard->address.text() == "C3:22:11:89:60:58" && heard->address.type == 2 && heard->name == name &&
              heard->services == std::vector<uint16_t>{0x0FFE} && heard->rssi == -60,
          heard ? heard->address.text() + " " + heard->name : "none");
    Bytes cut = found;
    cut.resize(found.size() - 5);
    Bytes classic = found;
    classic[6] = 0;  // BR/EDR
    check("  one cut short, or not LE: none", !coffee::bluetooth::read_device_found(cut.data(), cut.size()) &&
                                                  !coffee::bluetooth::read_device_found(classic.data(), classic.size()));
    auto a = Address::parse("C3:22:11:89:60:58", 2);
    check("an address read back as written", a && a->text() == "C3:22:11:89:60:58" && a->b[0] == 0x58 && a->type == 2);
    check("  a malformed one or another type: none", !Address::parse("C3:22:11:89:60", 2) && !Address::parse("C3-22-11-89-60-58", 2) &&
                                                         !Address::parse("G3:22:11:89:60:58", 1) && !Address::parse("C3:22:11:89:60:58", 3));

    std::printf("-- the attribute client against a made-up scale\n");
    {
        FakeScale scale;
        Gatt g;
        wire(g, scale);
        std::vector<Gatt::Characteristic> chars;
        auto e = g.discover(service, chars);
        check("service 0FFE found, FF11 notifying at 0x0012, FF12 at 0x0015", e.empty() && chars.size() == 2 && chars[0].uuid == 0xFF11 &&
              chars[0].value == 0x12 && chars[0].notifies() && chars[0].end == 0x13 && chars[1].uuid == 0xFF12 && chars[1].value == 0x15, e);
        if (chars.size() < 2) return 1;
        e = g.subscribe(chars[0]);
        check("FF11 subscribed to: 01 00 written to its 0x2902 at 0x0013", e.empty() && scale.cccd_on, e);
        scale.written.clear();
        e = g.write(chars[1], command(Command::Tare));
        check("tare written to FF12 by a Write Command", e.empty() && scale.written.size() == 1 && hex(scale.written[0]) == "52 15 00 03 0A 01 00 00 08",
              scale.written.empty() ? e : hex(scale.written[0]));
        scale.notify(frame(1000, 18.2));
        scale.to_grinder.push_back({0x02, 0xF7, 0x00});  // the scale asks our MTU in between
        scale.notify(frame(1100, 18.4));
        auto n1 = g.next(10), n2 = g.next(10), n3 = g.next(10);
        check("two notifications taken, the MTU asked between them answered 23", n1 && n2 && !n3 && read_weight(n2->value)->weight_g == 18.4 &&
              hex(scale.written.back()) == "03 17 00");
        scale.to_grinder.push_back({0x10, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28});  // and our services
        g.next(10);
        check("  its question for our services: none, attribute not found", hex(scale.written.back()) == "01 10 01 00 0A");
    }
    {
        FakeScale other;
        Gatt g;
        wire(g, other);
        std::vector<Gatt::Characteristic> chars;
        auto e = g.discover(0x180A, chars);
        check("  a service it does not have: not found", !e.empty() && chars.empty(), e);
        other.has_cccd = false;
        g.discover(service, chars);
        if (chars.size() < 2) return 1;
        e = g.subscribe(chars[0]);
        check("  FF11 with no 0x2902: refused, nothing written", !e.empty() && !other.cccd_on, e);
        other.write_without_response = false;
        g.discover(service, chars);
        other.written.clear();
        e = g.write(chars[1], command(Command::Tare));
        check("  FF12 that takes only Write Requests: one, answered", e.empty() && hex(other.written[0]).rfind("12 15 00", 0) == 0, e);
        Gatt silent;
        silent.send = [](const Bytes&) { return true; };
        silent.receive = [](int) -> std::optional<Bytes> { return std::nullopt; };
        e = silent.discover(service, chars);
        check("  a scale that answers nothing: said within 3 s", e.find("no answer") != std::string::npos, e);
    }

    std::printf("-- shots\n");
    {
        // Timer at 0, started; 4 s of nothing, then 36 g over 24 s; the timer stopped at 28.0 s.
        ShotFinder f;
        long now = 0;
        std::vector<std::pair<long, double>> st;
        for (int i = 0; i < 10; ++i) st.push_back({0, 0.0});
        for (long t = 100; t <= 28000; t += 100) st.push_back({t, t < 4000 ? 0.0 : std::min(36.0, (t - 4000) * 0.0015)});
        for (int i = 0; i < 20; ++i) st.push_back({28000, 36.0});
        auto shots = run(f, now, st);
        check("the timer stopped: one shot, its time the timer's, 28.0 s, 36 g",
              shots.size() == 1 && shots[0].brew_ms == 28000 && shots[0].weight_g == 36.0 && shots[0].end == "timer stopped",
              shots.empty() ? "none" : std::to_string(shots[0].brew_ms) + " " + shots[0].end);
        for (int i = 0; i < 30; ++i) st.push_back({28000, 36.0});
        check("  the stopped timer left as it is: no second shot", run(f, now, std::vector<std::pair<long, double>>(st.end() - 30, st.end())).empty());
    }
    {
        // The timer left running: the weight stops rising at 27.0 s.
        ShotFinder f;
        long now = 0;
        std::vector<std::pair<long, double>> st = {{0, 0.0}};
        for (long t = 100; t <= 40000; t += 100) st.push_back({t, t < 5000 ? 0.0 : std::min(38.0, (t - 5000) * 0.0017272)});
        auto shots = run(f, now, st);
        check("the weight settled with the timer running: its time when the weight last rose",
              shots.size() == 1 && shots[0].end == "weight settled" && shots[0].brew_ms >= 26900 && shots[0].brew_ms <= 27100,
              shots.empty() ? "none" : std::to_string(shots[0].brew_ms) + " " + shots[0].end);
        check("  and no second one while the timer runs on", shots.size() == 1);
    }
    {
        ShotFinder f;
        long now = 0;
        std::vector<std::pair<long, double>> st = {{0, 0.0}};
        for (long t = 100; t <= 25000; t += 100) st.push_back({t, std::min(34.0, t * 0.0015)});
        for (long t = 25100; t <= 25500; t += 100) st.push_back({t, -380.0});  // the cup lifted off
        auto shots = run(f, now, st);
        check("the cup taken away: the shot as it was before",
              shots.size() == 1 && shots[0].end == "cup removed" && shots[0].weight_g == 34.0 && shots[0].brew_ms <= 22700,
              shots.empty() ? "none" : std::to_string(shots[0].brew_ms) + " " + shots[0].end);
    }
    {
        ShotFinder f;
        long now = 0;
        std::vector<std::pair<long, double>> st = {{0, 0.0}};
        for (long t = 100; t <= 6000; t += 100) st.push_back({t, 0.0});
        for (int i = 0; i < 20; ++i) st.push_back({6000, 0.0});
        check("  the timer started and stopped with nothing in the cup: no shot", run(f, now, st).empty());
    }
    {
        ShotFinder f;
        long now = 0;
        std::vector<std::pair<long, double>> st;
        for (long t = 12000; t <= 30000; t += 100) st.push_back({t, std::min(36.0, (t - 12000) * 0.002)});
        for (int i = 0; i < 20; ++i) st.push_back({30000, 36.0});
        check("  a shot already running when the scale is first heard: not counted", run(f, now, st).empty());
        st.clear();
        st.push_back({0, 0.0});
        for (long t = 100; t <= 26000; t += 100) st.push_back({t, std::min(36.0, t * 0.00144)});
        for (int i = 0; i < 20; ++i) st.push_back({26000, 36.0});
        const auto shots = run(f, now, st);
        check("  after the timer's reset, the next one is", shots.size() == 1 && shots[0].brew_ms == 26000);
    }
    return failed;
}
