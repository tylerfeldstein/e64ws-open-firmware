// The nozzle light, as the stock module drives it (the hardware map, "The module's own pins" and "The module's
// firmware" [firmware]): 7 WS2812 LEDs on GPIO16 through the RMT at 10 MHz, each byte's bit 0 as 0.3 µs high and
// 0.9 µs low, bit 1 as 0.9 µs high and 0.3 µs low, most significant first; the colour 0xGGRRBB, each channel times the
// brightness over 100, at most 255, then through a gamma 2.8 table; the seven functions stepped by a periodic timer.
// All LEDs show the same: the stock's brightnessPhase offsets each LED's brightness, and its host always sends 0.
#include "light.h"

#include <math.h>
#include <string.h>

#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define LIGHT_GPIO 16
#define LIGHT_LEDS 7

static const char *TAG = "coffee-light";

static rmt_channel_handle_t channel;
static rmt_encoder_handle_t encoder;
static esp_timer_handle_t timer;
static SemaphoreHandle_t lock;
static uint8_t gamma8[256];

static struct {
    int function;
    uint32_t color;     // 0xGGRRBB
    int min, max, increment;
    int brightness;     // 0..100
    float hue;          // ColorFade's, in degrees
} state;

static uint32_t hsv_grb(float hue) {
    const float h = hue / 60.0f;
    const int i = (int)h % 6;
    const float f = h - floorf(h);
    const uint8_t v = 255, p = 0, q = (uint8_t)(255 * (1 - f)), t = (uint8_t)(255 * f);
    uint8_t r = 0, g = 0, b = 0;
    switch (i) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    return (uint32_t)g << 16 | (uint32_t)r << 8 | b;
}

// One step of the function, as the stock's FunctionLed step does it.
static void step(void) {
    int b = state.brightness;
    switch (state.function) {
        case COFFEE_LIGHT_OFF: b = 0; break;
        case COFFEE_LIGHT_ON: b = state.max; break;
        case COFFEE_LIGHT_FADE_IN:
            b += state.increment;
            if (b >= state.max) { b = state.max; state.increment = 0; }
            break;
        case COFFEE_LIGHT_FADE_OUT:
            b -= state.increment;
            if (b <= state.min) { b = state.min; state.increment = 0; }
            break;
        case COFFEE_LIGHT_TRIANGLE:
            if (b + state.increment > state.max || b + state.increment < state.min) state.increment = -state.increment;
            else b += state.increment;
            break;
        case COFFEE_LIGHT_SAWTOOTH:
            b += state.increment;
            if (b > state.max) b = state.min;
            break;
        case COFFEE_LIGHT_COLOR_FADE:
            b = state.max;
            state.hue += state.increment / 10.0f;
            while (state.hue >= 360.0f) state.hue -= 360.0f;
            break;
        default: b = 0; break;
    }
    state.brightness = b;
}

static void render(void) {
    const uint32_t color = state.function == COFFEE_LIGHT_COLOR_FADE ? hsv_grb(state.hue) : state.color;
    uint8_t one[3];
    for (int i = 0; i < 3; ++i) {
        int c = (int)((color >> (16 - 8 * i)) & 0xff) * state.brightness / 100;
        one[i] = gamma8[c > 255 ? 255 : c];
    }
    uint8_t frame[LIGHT_LEDS * 3];
    for (int led = 0; led < LIGHT_LEDS; ++led) memcpy(frame + 3 * led, one, 3);
    const rmt_transmit_config_t config = {.loop_count = 0};
    if (rmt_transmit(channel, encoder, frame, sizeof frame, &config) == ESP_OK) rmt_tx_wait_all_done(channel, 100);
}

static void tick(void *unused) {
    (void)unused;
    xSemaphoreTake(lock, portMAX_DELAY);
    step();
    render();
    xSemaphoreGive(lock);
}

void coffee_light_function(int function, uint32_t color, int min, int max, int increment, int period_ms) {
    if (!channel) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_timer_stop(timer);
    min = min < 0 ? 0 : min > 100 ? 100 : min;
    max = max < min ? min : max > 100 ? 100 : max;
    state.function = function;
    state.color = color & 0xffffff;
    state.min = min;
    state.max = max;
    state.increment = increment;
    state.hue = 0;
    step();
    render();
    if (period_ms > 0) esp_timer_start_periodic(timer, (uint64_t)period_ms * 1000);
    xSemaphoreGive(lock);
}

void coffee_light_start(void) {
    for (int i = 0; i < 256; ++i) gamma8[i] = (uint8_t)(powf(i / 255.0f, 2.8f) * 255.0f + 0.5f);
    lock = xSemaphoreCreateMutex();
    const rmt_tx_channel_config_t config = {
        .gpio_num = LIGHT_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
        .mem_block_symbols = 64,
        .trans_queue_depth = 4,
    };
    const rmt_bytes_encoder_config_t bits = {
        .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9},
        .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3},
        .flags.msb_first = 1,
    };
    const esp_timer_create_args_t timer_args = {.callback = tick, .name = "coffee-light"};
    if (rmt_new_tx_channel(&config, &channel) != ESP_OK || rmt_new_bytes_encoder(&bits, &encoder) != ESP_OK ||
        rmt_enable(channel) != ESP_OK || esp_timer_create(&timer_args, &timer) != ESP_OK) {
        ESP_LOGE(TAG, "the light could not be set up: it stays dark");
        channel = NULL;
        return;
    }
    // At its start the stock's light breathes white until the host's first ping [firmware].
    coffee_light_function(COFFEE_LIGHT_TRIANGLE, 0xffffff, 0, 100, 2, 20);
}
