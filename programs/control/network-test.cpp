// The checks of the network's watch (network.hpp, GatewayWatch): when a gateway's silence makes the network lost, and
// when it does not. Exits 1 on any failure.
//
//   coffee-network-test

#include <iostream>
#include <string>

#include "network.hpp"

using namespace coffee;

namespace {

int failures = 0;

void check(bool good, const std::string& what) {
    std::cout << (good ? "ok    " : "FAIL  ") << what << "\n";
    if (!good) ++failures;
}

// N checks of GATEWAY, each ANSWERED or not; what the last said.
std::string hear(GatewayWatch& w, const std::string& gateway, bool answered, int n) {
    std::string said;
    for (int i = 0; i < n; ++i) said = w.heard(gateway, answered);
    return said;
}

}  // namespace

int main() {
    const int lose = GatewayWatch::misses_to_lose;
    {
        GatewayWatch w;
        hear(w, "10.0.0.1", true, 1);
        hear(w, "10.0.0.1", false, lose - 1);
        check(!w.lost(), "a gateway that answered, then missed fewer checks than it takes: not lost");
        const std::string said = hear(w, "10.0.0.1", false, 1);
        check(w.lost(), "  one more: lost");
        check(said.find("lost") != std::string::npos, "  and it says so, once: " + said);
        check(hear(w, "10.0.0.1", false, 5).empty(), "  it does not say it again while it stays lost");
        const std::string back = hear(w, "10.0.0.1", true, 1);
        check(!w.lost(), "it answers again: not lost");
        check(back.find("answers again") != std::string::npos, "  and it says so: " + back);
    }
    {
        GatewayWatch w;
        hear(w, "10.0.0.1", false, 10);
        check(!w.lost(), "a gateway that never answered (one that refuses pings) is never lost");
    }
    {
        GatewayWatch w;
        hear(w, "10.0.0.1", true, 1);
        hear(w, "10.0.0.1", false, lose - 1);
        hear(w, "10.0.0.1", true, 1);
        hear(w, "10.0.0.1", false, lose - 1);
        check(!w.lost(), "misses broken by an answer are counted afresh");
    }
    {
        GatewayWatch w;
        hear(w, "10.0.0.1", true, 1);
        hear(w, "10.0.0.1", false, lose);
        hear(w, "", false, 1);
        check(!w.lost(), "no gateway any more (the station gone, or another network): not lost, it starts afresh");
        hear(w, "192.168.1.1", false, lose);
        check(!w.lost(), "  a new gateway that has not answered yet is not lost");
    }
    {
        // A case that must fail: a watch that loses at the first miss would be seen.
        GatewayWatch w;
        hear(w, "10.0.0.1", true, 1);
        hear(w, "10.0.0.1", false, 1);
        check(!w.lost() || lose == 1, "a single miss never makes it lost");
    }
    return failures == 0 ? 0 : 1;
}
