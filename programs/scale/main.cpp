// coffee-scale: the scale read by hand, ten times a second, while our system is up.
//
//   coffee-scale [--root DIR] [--config FILE] [--seconds N] [--tare]
//
// The calibration is the stock's, from FILE (default /run/stock-db/HsgConfig.json, the stock settings mounted
// read-only by rcS). --tare takes the weight as 0 once it is first stable. Each line: seconds, grams, the trend in
// g/s, and whether it is stable. --root DIR puts DIR before every path; there the converter's device is a file of
// samples, read to its end.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../board/board.hpp"
#include "scale.hpp"

using namespace coffee;

int main(int argc, char** argv) {
    std::string config = "/run/stock-db/HsgConfig.json";
    double seconds = 5;
    bool tare = false;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--tare") tare = true;
        else if (i + 1 < argc && flag == "--root") root = argv[++i];
        else if (i + 1 < argc && flag == "--config") config = argv[++i];
        else if (i + 1 < argc && flag == "--seconds") seconds = std::atof(argv[++i]);
        else {
            std::fprintf(stderr, "usage: coffee-scale [--root DIR] [--config FILE] [--seconds N] [--tare]\n");
            return 2;
        }
    }
    if (seconds <= 0 || seconds > 3600) return std::fprintf(stderr, "--seconds is above 0 and at most 3600\n"), 2;
    std::string error;
    const auto calibration = stock_calibration(config, error);
    if (!calibration) return std::printf("scale = FAILED: %s\n", error.c_str()), 1;
    Scale scale;
    if (error = scale.open(*calibration); !error.empty()) return std::printf("scale = FAILED: %s\n", error.c_str()), 1;

    bool tared = false;
    scale.on_value = [&] {
        if (tare && !tared && scale.filter().stable()) {
            scale.tare();
            tared = true;
            std::printf("tare = %.2f g\n", scale.filter().grams());
        }
        if (scale.filter().samples() % (WeightFilter::rate_hz / 10) == 0)
            std::printf("%6.1f s  %8.2f g  %7.2f g/s  %s  (%.0f counts)\n", static_cast<double>(scale.filter().samples()) / WeightFilter::rate_hz,
                        scale.grams(), scale.filter().slope(), scale.filter().stable() ? "stable" : "      ", scale.counts());
    };
    const auto t0 = std::chrono::steady_clock::now();
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds) {
        if (!scale.read(100)) break;
    }
    std::printf("samples = %ld in %.1f s\n", scale.filter().samples(),
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    return 0;
}
