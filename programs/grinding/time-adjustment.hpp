// GrindTimeAdjustmentService of libNgxUi.so [firmware]: a recipe's time by time, adjusted to another disc distance.
// The control program uses it where the stock's C++ does (a recipe's new distance, its grind) and the screen program
// where its QML does (MainRecipeValue.qml's adjustedTimeOrZero).
#pragma once

#include <cmath>

namespace coffee {

// grindVelocity(µm) @0x361754 is fma(µm, 0.0022017, 1.0); adjustTime @0x361770, for a recipe by time only, is
// lround(v(its distance) / v(the new one) × its time in s × 1000): the recipe's distance in whole µm as the binary
// takes it (× 10 × 0.1), the new one in tenths of a µm (× 0.1). The time in ms.
inline long adjusted_time_ms(long time_ms, long recipe_um, long new_dum) {
    auto velocity = [](double um) { return std::fma(um, 0.0022017, 1.0); };
    const double ratio = velocity(static_cast<double>(recipe_um * 10) * 0.1) / velocity(static_cast<double>(new_dum) * 0.1);
    return std::lround(ratio * (static_cast<double>(time_ms) * 0.001) * 1000.0);
}

}  // namespace coffee
