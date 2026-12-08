// The JSON line to the grinder's Linux, as the stock module answers it (the hardware map, "The module's own
// pins" and "The module's firmware" [firmware]): UART2, TX GPIO33, RX GPIO25, 576000 8N1; a message is what came
// before 5 ms of silence. Answers, compact JSON with no end of line, at least 25 ms apart, since the host takes one
// object a read [firmware] (the decompiled stock's notes/radio-module.md 1.3):
//   {"ping":true}               -> {"pong":true}; the first after none for 10.5 s makes the module alive
//   {"type":"RequestVersion"}   -> {"versionNo":..., "versionDate":...}
//   {"type":"RequestSdioStatus"} -> {"sdioStatus":N,"sdioError":E,"fuseFailed":B}
//   {"type":"StartFunction",...} -> the nozzle light (light.c)
// On becoming alive: the light off, half a second, then sdioStatus, requestConfig when SDIO runs, wifiRssi; then
// wifiRssi every 5 s. Without a ping for 10.5 s: not alive, and the light breathes red. 6 s after the start, if SDIO
// is not running, sdioStatus 4 is sent whatever. One task does all of it, so nothing here runs at once.
#include "line.h"

#include <string.h>

#include "cJSON.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_efuse.h"
#include "esp_efuse_table.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "light.h"

#ifdef COFFEE_LINE_BENCH
// A bench board's USB serial instead (build.sh --bench-line), its console off.
#define LINE_UART UART_NUM_0
#define LINE_TX 1
#define LINE_RX 3
#else
#define LINE_UART UART_NUM_2
#define LINE_TX 33
#define LINE_RX 25
#endif
#define LINE_BAUD 576000
#define DEBUG_LED 23

// Ours, not the stock's 01.11: the host's control program knows it (../../../programs/control/radio.cpp).
#define VERSION_NO "C1.00"
#define VERSION_DATE "04.12.2026"

static const char *TAG = "coffee-line";
static volatile int sdio_state = COFFEE_SDIO_INIT, sdio_error = 0;
static volatile bool sdio_changed = false;

void coffee_line_sdio(int state, int error) {
    sdio_state = state;
    sdio_error = error;
    sdio_changed = true;
}

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void send_json(cJSON *o) {
    char *text = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!text) return;
    uart_write_bytes(LINE_UART, text, strlen(text));
    uart_wait_tx_done(LINE_UART, pdMS_TO_TICKS(100));
    cJSON_free(text);
    vTaskDelay(pdMS_TO_TICKS(25));
}

static bool fuse_failed(void) {
    return !(esp_efuse_read_field_bit(ESP_EFUSE_XPD_SDIO_REG) && esp_efuse_read_field_bit(ESP_EFUSE_SDIO_TIEH) &&
             esp_efuse_read_field_bit(ESP_EFUSE_SDIO_FORCE));
}

static void send_sdio_status(bool alive) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "sdioStatus", sdio_state);
    cJSON_AddNumberToObject(o, "sdioError", sdio_error & 0xffff);
    cJSON_AddBoolToObject(o, "fuseFailed", fuse_failed());
    send_json(o);
    if (alive && sdio_state == COFFEE_SDIO_RUNNING) {
        o = cJSON_CreateObject();
        cJSON_AddTrueToObject(o, "requestConfig");
        send_json(o);
    }
}

static void send_rssi(void) {
    wifi_ap_record_t ap;
    const bool joined = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "wifiRssi", joined ? ap.rssi : -100);
    cJSON_AddNumberToObject(o, "wifiApConnected", joined ? 1 : 0);
    send_json(o);
}

static int field(const cJSON *o, const char *name) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, name);
    return cJSON_IsNumber(v) ? v->valueint : 0;
}

static void task(void *unused) {
    (void)unused;
    static char buffer[4096];
    size_t used = 0;
    bool alive = false, led = false;
    int64_t last_ping = 0, next_rssi = 0;
    const int64_t sdio_watch = now_ms() + 6000;
    bool watched = false;
    for (;;) {
        uint8_t chunk[256];
        const int n = uart_read_bytes(LINE_UART, chunk, sizeof chunk, pdMS_TO_TICKS(5));
        if (n > 0) {
            if (used + (size_t)n < sizeof buffer - 1) memcpy(buffer + used, chunk, (size_t)n), used += (size_t)n;
            else used = 0;                                   // too long for anything the host sends: dropped
            continue;
        }
        const int64_t now = now_ms();
        if (used > 0) {
            buffer[used] = 0;
            used = 0;
            cJSON *o = cJSON_Parse(buffer);
            const cJSON *ping = o ? cJSON_GetObjectItemCaseSensitive(o, "ping") : NULL;
            const cJSON *type = o ? cJSON_GetObjectItemCaseSensitive(o, "type") : NULL;
            if (!o) {
                ESP_LOGW(TAG, "not JSON: dropped");
            } else if (ping) {
                if (cJSON_IsTrue(ping)) {
                    cJSON *pong = cJSON_CreateObject();
                    cJSON_AddTrueToObject(pong, "pong");
                    send_json(pong);
                    last_ping = now;
                    gpio_set_level(DEBUG_LED, led = !led);
                    if (!alive) {
                        alive = true;
                        coffee_light_function(COFFEE_LIGHT_OFF, 0, 0, 0, 0, 0);
                        vTaskDelay(pdMS_TO_TICKS(500));
                        send_sdio_status(true);
                        send_rssi();
                        next_rssi = now_ms() + 5000;
                    }
                }
            } else if (cJSON_IsString(type)) {
                if (strcmp(type->valuestring, "RequestVersion") == 0) {
                    cJSON *v = cJSON_CreateObject();
                    cJSON_AddStringToObject(v, "versionNo", VERSION_NO);
                    cJSON_AddStringToObject(v, "versionDate", VERSION_DATE);
                    send_json(v);
                } else if (strcmp(type->valuestring, "RequestSdioStatus") == 0) {
                    send_sdio_status(alive);
                } else if (strcmp(type->valuestring, "StartFunction") == 0) {
                    const cJSON *c = cJSON_GetObjectItemCaseSensitive(o, "color");
                    const uint32_t color = cJSON_IsNumber(c) ? (uint32_t)c->valuedouble : 0;
                    coffee_light_function(field(o, "function"), color, field(o, "minBrightness"),
                                          field(o, "maxBrightness"), field(o, "brightnessIncrement"),
                                          field(o, "updatePeriodMs"));
                } else {
                    ESP_LOGW(TAG, "a type not known: %s", type->valuestring);
                }
            }
            cJSON_Delete(o);
            continue;
        }
        if (alive && now - last_ping > 10500) {
            alive = false;
            ESP_LOGW(TAG, "no ping for 10.5 s: not alive");
            coffee_light_function(COFFEE_LIGHT_TRIANGLE, 0x007f00, 0, 100, 2, 20);   // red breathing [firmware]
        }
        if (alive && now >= next_rssi) {
            next_rssi = now + 5000;
            send_rssi();
        }
        if (sdio_changed) {
            sdio_changed = false;
            if (alive) send_sdio_status(true);
        }
        if (!watched && now >= sdio_watch) {
            watched = true;
            if (sdio_state != COFFEE_SDIO_RUNNING) {
                ESP_LOGW(TAG, "SDIO not running 6 s after the start");
                sdio_state = COFFEE_SDIO_RESTART;
                send_sdio_status(false);
            }
        }
        if (!alive && now % 2000 < 6) gpio_set_level(DEBUG_LED, led = !led);
    }
}

void coffee_line_start(void) {
    const uart_config_t config = {
        .baud_rate = LINE_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    gpio_reset_pin(DEBUG_LED);
    gpio_set_direction(DEBUG_LED, GPIO_MODE_OUTPUT);
    coffee_light_start();
    if (uart_driver_install(LINE_UART, 2048, 0, 0, NULL, 0) != ESP_OK || uart_param_config(LINE_UART, &config) != ESP_OK ||
        uart_set_pin(LINE_UART, LINE_TX, LINE_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        ESP_LOGE(TAG, "the line could not be set up");
        return;
    }
    xTaskCreate(task, "coffee-line", 4096, NULL, 5, NULL);
}
