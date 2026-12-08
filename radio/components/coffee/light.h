// The nozzle light (light.c).
#pragma once
#include <stdint.h>

// The stock's StartFunction functions, by their numbers [firmware].
enum {
    COFFEE_LIGHT_OFF = 0,
    COFFEE_LIGHT_ON = 1,
    COFFEE_LIGHT_FADE_IN = 2,
    COFFEE_LIGHT_FADE_OUT = 3,
    COFFEE_LIGHT_TRIANGLE = 4,
    COFFEE_LIGHT_SAWTOOTH = 5,
    COFFEE_LIGHT_COLOR_FADE = 6,
};

void coffee_light_start(void);
// A function started: brightness from min to max (0..100) by increment each period_ms (0: one step, no timer).
void coffee_light_function(int function, uint32_t color, int min, int max, int increment, int period_ms);
