// coffee-ares's checks with no radio: the attributes as a Bluedroid client finds them (the Data S's radio: services
// by group type, FFE0 by its UUID, the characteristics, the descriptors, FFE2's 0x2902 written), the requests it must
// refuse, the frames, and the link's timing: the station id half a second after the subscription, again every 2 s
// until taken, the values every second, an adjustment only on a change of the counter. Then cases that must fail.
#include <cstdio>
#include <string>

#include "att.hpp"
#include "frames.hpp"
#include "link.hpp"

using namespace coffee::ares;
using B = Att::Bytes;

static int failed = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s%s\n", ok ? "ok    " : "FAIL  ", what.c_str());
    if (!ok) ++failed;
}

int main() {
    Att att("WDGm_E64WS35659A");
    std::vector<B> ffe1;
    std::vector<bool> subs;
    att.on_ffe1 = [&](const B& b) { ffe1.push_back(b); };
    att.on_subscription = [&](bool on) { subs.push_back(on); };

    check(att.handle({0x02, 0xF7, 0x00}) == B{0x03, 23, 0}, "MTU: ours, 23");
    check(att.handle({0x10, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28}) == B{0x11, 6, 1, 0, 3, 0, 0x00, 0x18, 4, 0, 11, 0, 0xE0, 0xFF},
          "primary services: 1800 at 1..3, FFE0 at 4..11");
    check(att.handle({0x10, 0x0C, 0x00, 0xFF, 0xFF, 0x00, 0x28}) == B{0x01, 0x10, 0x0C, 0x00, 0x0A}, "none after 11: not found");
    check(att.handle({0x06, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28, 0xE0, 0xFF}) == B{0x07, 4, 0, 11, 0}, "FFE0 found by its UUID: 4..11");
    // The characteristics of FFE0, as a client reads them, from 4 on: one response holds as many as fit in 23 bytes.
    const B chars = att.handle({0x08, 0x04, 0x00, 0x0B, 0x00, 0x03, 0x28});
    check(chars == B{0x09, 7, 5, 0, 0x0C, 6, 0, 0xE1, 0xFF, 7, 0, 0x12, 8, 0, 0xE2, 0xFF, 10, 0, 0x0E, 11, 0, 0xE3, 0xFF},
          "characteristics: FFE1 write and write without response, FFE2 read and notify, FFE3, in that order");
    // The same with the type as a 128-bit UUID off the Bluetooth base.
    const B c128 = att.handle({0x08, 0x04, 0x00, 0x0B, 0x00, 0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00, 0x03, 0x28, 0x00, 0x00});
    check(c128 == chars, "the characteristic type as a 128-bit UUID: the same");
    check(att.handle({0x04, 0x09, 0x00, 0x09, 0x00}) == B{0x05, 0x01, 9, 0, 0x02, 0x29}, "FFE2's descriptor: 0x2902 at 9");
    check(att.handle({0x0A, 0x03, 0x00}) == (B{0x0B, 'W', 'D', 'G', 'm', '_', 'E', '6', '4', 'W', 'S', '3', '5', '6', '5', '9', 'A'}),
          "the device name read");
    check(att.handle({0x12, 0x09, 0x00, 0x01, 0x00}) == B{0x13} && att.subscribed() && subs == std::vector<bool>{true},
          "FFE2's 0x2902 written 01 00: subscribed");
    check(att.handle({0x52, 0x06, 0x00, 0xFF, 0x55}) == B{} && ffe1.size() == 1 && ffe1[0] == B{0xFF, 0x55},
          "FFE1 written without response: passed on, nothing answered");
    check(att.notification({0xAA, 0xBB}) == B{0x1B, 8, 0, 0xAA, 0xBB}, "a notification of FFE2");
    check(att.handle({0x0A, 0x08, 0x00}) == B{0x0B, 0xAA, 0xBB}, "FFE2 read: what was last notified");

    // What it must refuse.
    check(att.handle({0x0A, 0x06, 0x00}) == B{0x01, 0x0A, 6, 0, 0x02}, "FFE1 read: not permitted");
    check(att.handle({0x12, 0x03, 0x00, 0x41}) == B{0x01, 0x12, 3, 0, 0x03}, "the name written: not permitted");
    check(att.handle({0x0A, 0x30, 0x00}) == B{0x01, 0x0A, 0x30, 0, 0x01}, "a handle that is none: invalid");
    check(att.handle({0x10, 0x05, 0x00, 0x01, 0x00, 0x00, 0x28}) == B{0x01, 0x10, 5, 0, 0x01}, "a range backwards: invalid");
    check(att.handle({0x18, 0x01}) == B{0x01, 0x18, 0, 0, 0x06}, "a request it does not serve: not supported");
    check(att.handle({0xD2, 0x06, 0x00}) == B{}, "a command it does not serve: dropped, unanswered");
    check(att.handle({0x12, 0x09, 0x00, 0x01}) == B{0x01, 0x12, 9, 0, 0x04}, "a 0x2902 of one byte: refused");
    att.reset();
    check(!att.subscribed() && att.notification({1}) == B{}, "a new connection: not subscribed, nothing notified");

    // The frames.
    check(frame(0x0102, 0x8A, {0x04, 0x00}) == B{0xFF, 0x55, 0x01, 0x02, 0x8A, 0x00, 0x02, 0x04, 0x00, 0xE8},
          "the machine's answer: FF 55 01 02 8A 00 02 04 00 E8, its sum by hand");
    check(frame(1, 0x20, three(1, 1, 16)) == B{0xFF, 0x55, 0x00, 0x01, 0x20, 0x00, 0x06, 0x00, 0x01, 0x00, 0x01, 0x00, 0x10, 0x8E},
          "the frame seen from the machine after a 21 s shot [live], made again");
    B bad = frame(1, 0x20, three(0, 7, 3));
    bad.back() ^= 1;
    check(parse(bad) && !parse(bad)->sum_good, "a wrong sum is seen");
    check(!parse(B{0xFF, 0x55, 0, 1, 0x20, 0, 6, 0}), "a frame cut short is none");

    // The link's timing.
    AresLink link(1);
    std::vector<std::string> lines;
    std::vector<Adjustment> asked;
    link.say = [&](const std::string& l) { lines.push_back(l); };
    link.on_adjustment = [&](const Adjustment& a) { asked.push_back(a); };
    check(link.tick(0, 68.8, 0).empty(), "not subscribed: nothing sent");
    link.subscribed(true, 1000);
    check(link.tick(1400, 68.8, 0).empty(), "the station id not at once");
    auto out = link.tick(1500, 68.8, 0);
    check(out.size() == 1 && out[0] == frame(1, 0x03, {0, 1}), "half a second after: the station id, 1");
    out = link.tick(2000, 68.8, 3);
    check(out.size() == 1 && out[0] == frame(1, 0x20, three(0, 69, 3)), "a second after: R449 0, R450 69 µm, R451 3 doses");
    check(link.tick(2100, 68.8, 3).empty(), "nothing more 100 ms on");
    out = link.tick(3500, 68.8, 3);
    check(out.size() == 2 && out[0] == frame(1, 0x03, {0, 1}), "not taken: the station id again 2 s on, with the values");
    link.received(frame(1, 0x8A, {0x04, 0x00}));
    check(link.station_taken(), "the machine's 8A: taken");
    out = link.tick(5600, 68.8, 3);
    check(out.size() == 1 && out[0][4] == 0x20, "taken: values only");
    link.received(frame(1, 0x20, three(1, 1, 16)));
    check(asked.empty(), "the counter's first value: remembered, no adjustment");
    link.received(frame(1, 0x20, three(1, 1, 16)));
    check(asked.empty(), "the same again 200 ms on: none");
    link.received(frame(1, 0x20, three(0, 2, 5)));
    check(asked.size() == 1 && asked[0].direction == 0 && asked[0].size == 5 && asked[0].counter == 2, "the counter changed: finer by 5 asked");
    link.subscribed(false, 6000);
    link.subscribed(true, 7000);
    link.received(frame(1, 0x20, three(0, 2, 5)));
    check(asked.size() == 1, "a new subscription: the counter remembered anew, not taken as an adjustment");
    AresLink fresh(1);
    fresh.received(frame(2, 0x20, three(0, 0, 0)));
    check(!fresh.station_taken(), "frames carrying another station: not taken");

    // The paired Data S alone (../../research/wendougee-link.md, "On the grinder's side").
    check(peer_allowed("", "AA:BB:CC:DD:EE:FF"), "none paired: any machine may connect, to be paired");
    check(peer_allowed("34:CD:B0:E3:7C:F2", "34:cd:b0:e3:7c:f2"), "the paired address, its letters in either case");
    check(!peer_allowed("34:CD:B0:E3:7C:F2", "34:CD:B0:E3:7C:F3"), "another address refused");
    check(!peer_allowed("34:CD:B0:E3:7C:F2", ""), "no address refused");

    // Cases that must fail: a check that passes everything is as broken as one that fails everything.
    std::printf("-- cases that must fail\n");
    const int before = failed;
    check(att.handle({0x0A, 0x06, 0x00}) == B{0x0B}, "(must fail) FFE1 readable");
    check(frame(1, 0x20, three(1, 1, 16)).back() == 0x8F, "(must fail) a sum off by one");
    check(peer_allowed("34:CD:B0:E3:7C:F2", "AA:BB:CC:DD:EE:FF"), "(must fail) a foreign address allowed");
    const bool caught = failed == before + 3;
    failed = before;
    check(caught, "both seen as failures");
    std::printf("%s\n", failed ? "some failed" : "all held");
    return failed ? 1 : 0;
}
