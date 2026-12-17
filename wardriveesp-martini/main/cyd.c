// WardriveESP — CYD (ESP32 "Cheap Yellow Display", ELEGOO E32R28T / ESP32-2432S028R): ILI9341 240x320 panel on HSPI
// (MOSI 13, MISO 12, SCLK 14, CS 15, DC 2; reset tied to the ESP32's EN; backlight on 21, high = lit), XPT2046 touch
// on its own pins (CLK 25, MOSI 32, MISO 39, CS 33) with its pen-down line on 36 (low while touched), RGB LED on
// 22 / 16 / 17 (ELEGOO; 4 / 16 / 17 on the 2432S028R; common anode, low = lit) and the speaker amp's enable on 4
// (ELEGOO, low = on). Pin facts: the E32R28T specification (LCDWIKI / ELEGOO) and the 2432S028R's published pinout.
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ESP32

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/ledc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "nvs.h"
#include "cyd.h"
#include "cyd_draw.h"

static const char *TAG = "WardriveESP";

#define PIN_MOSI   13
#define PIN_MISO   12
#define PIN_SCLK   14
#define PIN_CS     15
#define PIN_DC     2
#define PIN_BL     21    // high = backlight on
#define PIN_TOUCH  36    // XPT2046 PENIRQ: low while the screen is pressed (input only, pulled up on the board)
#define PIN_TP_CS  33    // the touch controller's select: held high, it's never spoken to
#define HOST       SPI2_HOST   // HSPI: 12-15 are its own pins
#define CLK_HZ     40000000

#define FRAME_MS   200
#define POLL_MS    20
#define LONG_MS    1000
#define SPLASH_MS  1500
#define TOAST_MS   1500
#define ALERT_BLINK_MS 250
#define ALERT_FLASH_MS 2500     // an alert flashes this long, then shows as a tag on the dashboard
#define ALERT_REPEAT_MS 60000   // the same alert again within this: no second flash
#ifndef CONFIG_WARDRIVEESP_STICK_TIMEOUT_S
#define CONFIG_WARDRIVEESP_STICK_TIMEOUT_S 10
#endif
#define NVS_NS     "iosesp"

static spi_device_handle_t s_dev;
static uint16_t *s_strip;
static uint32_t s_hash[CYD_STRIPS];
static TaskHandle_t s_task;
static stick_fill_fn s_fill;
static const char *s_version = "";
static uint32_t s_t0;

static volatile uint16_t s_timeout_s = CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;   // 0 = always on
static uint16_t s_timeout_prev = CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;
static volatile bool s_flip, s_invert;
static volatile uint8_t s_bright = 200;

static volatile bool s_stealth, s_wake_req, s_orient_req;
static volatile uint32_t s_alert_since, s_alert_until, s_alert_flash_until, s_alert_flashed_at;
static char s_alert_label[16];
static char s_alert_sub[24] = "ALERT FROM THE APP";
static volatile uint32_t s_alert_rgb;
static volatile bool s_alert_police;
static volatile uint8_t s_act[CYD_CH];

static uint32_t now_ms(void) { uint32_t t = (uint32_t)(esp_timer_get_time() / 1000); return t ? t : 1; }

// ── unique Bluetooth devices (BT mode's count): a 1024-register HyperLogLog, as in stick.c ──
static uint8_t s_bt_reg[1024];
static uint64_t mix64(const uint8_t b[6]) {
    uint64_t z = 0;
    for (int i = 0; i < 6; i++) z = (z << 8) | b[i];
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
void cyd_note_bt(const uint8_t mac[6]) {
    if (!s_task) return;
    uint64_t h = mix64(mac);
    uint32_t idx = (uint32_t)(h >> 54);
    uint64_t w = (h << 10) | (1ull << 9);
    uint8_t rank = (uint8_t)(__builtin_clzll(w) + 1);
    if (rank > s_bt_reg[idx]) s_bt_reg[idx] = rank;
}
static uint32_t bt_unique(void) {
    float sum = 0;
    uint32_t zeros = 0;
    for (int i = 0; i < 1024; i++) { sum += ldexpf(1.0f, -(int)s_bt_reg[i]); zeros += !s_bt_reg[i]; }
    if (zeros == 1024) return 0;
    float m = 1024.0f, e = 0.7213f / (1.0f + 1.079f / m) * m * m / sum;
    if (e <= 2.5f * m && zeros) e = m * logf(m / (float)zeros);
    return (uint32_t)(e + 0.5f);
}

void cyd_note_ap(uint8_t channel) {
    if (!s_task || channel < 1 || channel > CYD_CH) return;
    uint8_t *a = (uint8_t *)&s_act[channel - 1];
    *a = *a > 226 ? 250 : *a + 24;
}

bool cyd_probe(bool stored) {
    gpio_config_t io = { .pin_bit_mask = 1ULL << PIN_TOUCH, .mode = GPIO_MODE_INPUT };   // 34-39 have no internal pulls
    gpio_config(&io);
    int high = 0;
    for (int i = 0; i < 10; i++) { high += gpio_get_level(PIN_TOUCH); esp_rom_delay_us(200); }
    bool ok = high == 10;
    ESP_LOGI(TAG, "cyd probe: touch pen-down line %d read high %d/10 -> %s%s", PIN_TOUCH, high,
             ok ? "CYD" : "none", stored ? " (picked by hand)" : "");
    return ok || stored;
}

// ── panel ──
static esp_err_t send(bool data, const void *p, size_t n) {
    if (!n) return ESP_OK;
    gpio_set_level(PIN_DC, data);
    spi_transaction_t t = { .length = n * 8, .tx_buffer = p };
    return spi_device_polling_transmit(s_dev, &t);
}
static esp_err_t cmd(uint8_t c, const uint8_t *p, size_t n) {
    esp_err_t e = send(false, &c, 1);
    return e == ESP_OK ? send(true, p, n) : e;
}

// Landscape, BGR: MADCTL MV (the ILI9341's rotation 1) or MY|MX|MV (flipped).
static void orient(void) {
    uint8_t m = s_flip ? 0xE8 : 0x28;
    cmd(0x36, &m, 1);
    cmd(s_invert ? 0x21 : 0x20, NULL, 0);   // inversion: off for the ILI9341, on for the ST7789 some CYDs carry
}
static void window(int y0, int y1) {
    const uint8_t ca[] = { 0, 0, (uint8_t)((CYD_W - 1) >> 8), (uint8_t)(CYD_W - 1) };
    const uint8_t ra[] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
    cmd(0x2A, ca, 4);
    cmd(0x2B, ra, 4);
    cmd(0x2C, NULL, 0);
}

static void render(const cyd_frame_t *f) {
    for (int k = 0; k < CYD_STRIPS; k++) {
        int y0 = k * CYD_SH;
        cyd_draw_strip(s_strip, y0, f);
        uint32_t h = 2166136261u;
        const uint32_t *px = (const uint32_t *)s_strip;
        for (int i = 0; i < CYD_W * CYD_SH / 2; i++) h = (h ^ px[i]) * 16777619u;
        if (h == s_hash[k]) continue;
        window(y0, y0 + CYD_SH - 1);
        if (send(true, s_strip, (size_t)CYD_W * CYD_SH * 2) == ESP_OK) s_hash[k] = h;
    }
}

static void backlight(int duty) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_2, (uint32_t)duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_2);
}

static void panel_sleep(bool sleep) {
    if (sleep) {
        backlight(0);
        cmd(0x28, NULL, 0);
        cmd(0x10, NULL, 0);
        vTaskDelay(pdMS_TO_TICKS(5));
    } else {
        cmd(0x11, NULL, 0);
        vTaskDelay(pdMS_TO_TICKS(120));
        memset(s_hash, 0, sizeof(s_hash));
    }
}

static void settings_load(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint16_t v16;
    uint8_t v8;
    if (nvs_get_u16(h, "cydtmo", &v16) == ESP_OK && v16 <= 3600) s_timeout_s = v16;
    if (nvs_get_u16(h, "cydtmop", &v16) == ESP_OK && v16 && v16 <= 3600) s_timeout_prev = v16;
    if (nvs_get_u8(h, "cydflip", &v8) == ESP_OK) s_flip = v8 != 0;
    if (nvs_get_u8(h, "cydinv", &v8) == ESP_OK) s_invert = v8 != 0;
    if (nvs_get_u8(h, "cydbl", &v8) == ESP_OK && v8 >= 16) s_bright = v8;
    nvs_close(h);
}
static void settings_save(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u16(h, "cydtmo", s_timeout_s);
    nvs_set_u16(h, "cydtmop", s_timeout_prev);
    nvs_set_u8(h, "cydflip", s_flip ? 1 : 0);
    nvs_set_u8(h, "cydinv", s_invert ? 1 : 0);
    nvs_set_u8(h, "cydbl", s_bright);
    nvs_commit(h);
    nvs_close(h);
}

// ── the screen task: touch every 20 ms, a frame every 200 ms while the screen is on ──
static void cyd_task(void *arg) {
    (void)arg;
    cyd_frame_t f;
    bool on = true, splash = true, stealth_was = false;
    int page = CYD_PAGE_DASH;
    uint32_t off_at = s_t0 + SPLASH_MS + (uint32_t)s_timeout_s * 1000;
    uint32_t last_frame = 0, last_fill = 0, last_sec = 0, toast_until = 0;
    uint32_t session_at[10] = { 0 };
    char toast[24] = "";
    bool down = false, long_done = false, woke = false;
    int lows = 0, highs = 0;
    uint32_t since = 0;
    int bl = -1;
    stick_status_t st;
    memset(&st, 0, sizeof(st));

    for (;;) {
        uint32_t now = now_ms();
        bool wake = false;

        // touch: two matching reads of the pen-down line (40 ms) make a press or a release
        if (!gpio_get_level(PIN_TOUCH)) { lows++; highs = 0; } else { highs++; lows = 0; }
        bool d = down ? highs < 2 : lows >= 2;
        if (d && !down) { down = true; since = now; long_done = false; woke = !on; if (!on) wake = true; }
        else if (!d && down) {
            down = false;
            if (!long_done && !woke && on) { page = (page + 1) % CYD_PAGES; splash = false; }
            wake = true;
        } else if (d && !long_done && now - since >= LONG_MS) {   // held: always on, or back to the timeout
            long_done = true;
            if (s_timeout_s) { s_timeout_prev = s_timeout_s; s_timeout_s = 0; strcpy(toast, "SCREEN ALWAYS ON"); }
            else { s_timeout_s = s_timeout_prev ? s_timeout_prev : CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;
                   snprintf(toast, sizeof(toast), "SCREEN OFF AFTER %us", (unsigned)s_timeout_s); }
            toast_until = now + TOAST_MS;
            settings_save();
            wake = true;
        }
        if (s_wake_req) { s_wake_req = false; wake = true; }
        if (s_orient_req) { s_orient_req = false; orient(); memset(s_hash, 0, sizeof(s_hash)); wake = true; }

        if (on ? now - last_frame >= FRAME_MS : now - last_fill >= 1000) {
            memset(&st, 0, sizeof(st));
            if (s_fill) s_fill(&st);
            last_fill = now;
            if (st.ota) wake = true;
        }
        if (now - last_sec >= 1000) {
            last_sec = now;
            session_at[(now / 1000) % 10] = st.aps_session;
            for (int i = 0; i < CYD_CH; i++) s_act[i] = (uint8_t)(s_act[i] * 3 / 4);
        }
        bool alerting = !st.ota && (int32_t)(s_alert_flash_until - now) > 0;
        bool alert_tag = !st.ota && !alerting && (int32_t)(s_alert_until - now) > 0;

        if (wake) {
            uint32_t until = now + (uint32_t)s_timeout_s * 1000;
            if (alerting && (int32_t)(s_alert_flash_until + (uint32_t)s_timeout_s * 1000 - until) > 0)
                until = s_alert_flash_until + (uint32_t)s_timeout_s * 1000;
            if ((int32_t)(until - off_at) > 0 || !on) off_at = until;
            if (!on) { panel_sleep(false); on = true; last_frame = 0; }
        }
        if (on && splash && now - s_t0 >= SPLASH_MS) splash = false;
        bool hold = st.ota || alerting || s_timeout_s == 0 || splash || down;
        if (on && !hold && (int32_t)(now - off_at) >= 0) { panel_sleep(true); on = false; page = CYD_PAGE_DASH; bl = -1; }
        if (s_stealth && !stealth_was && on && !st.ota) { panel_sleep(true); on = false; bl = -1; }   // stealth: dark at once
        stealth_was = s_stealth;

        if (on && (now - last_frame >= (alerting ? ALERT_BLINK_MS / 2 : FRAME_MS) || wake)) {
            last_frame = now;
            memset(&f, 0, sizeof(f));
            f.st = st;
            f.now = now;
            f.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
            f.page = page;
            f.splash = splash;
            uint32_t then = session_at[(now / 1000 + 1) % 10];
            f.fresh = st.aps_session > then ? st.aps_session - then : 0;
            f.bt_session = bt_unique();
            for (int i = 0; i < CYD_CH; i++) f.act[i] = s_act[i];
            f.alerting = alerting;
            f.alert_tag = alert_tag;
            f.alert_on = !(((now - s_alert_since) / ALERT_BLINK_MS) & 1);
            memcpy(f.alert, s_alert_label, sizeof(f.alert));
            memcpy(f.alert_sub, s_alert_sub, sizeof(f.alert_sub));
            f.alert_rgb = s_alert_rgb;
            f.alert_police = s_alert_police;
            if ((int32_t)(toast_until - now) > 0) strlcpy(f.toast, toast, sizeof(f.toast));
            f.version = s_version;
            render(&f);
            if (bl != s_bright) { bl = s_bright; cmd(0x29, NULL, 0); backlight(s_bright); }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

// ILI9341 power-up (the usual values for this panel; an ST7789 ignores the ones it doesn't have), 16-bit color.
typedef struct { uint8_t c, n; uint8_t p[15]; uint16_t ms; } init_t;
static const init_t INIT[] = {
    { 0x01, 0, { 0 }, 150 },                                    // software reset (the panel's reset pin is the ESP32's EN)
    { 0xEF, 3, { 0x03, 0x80, 0x02 }, 0 },
    { 0xCF, 3, { 0x00, 0xC1, 0x30 }, 0 },
    { 0xED, 4, { 0x64, 0x03, 0x12, 0x81 }, 0 },
    { 0xE8, 3, { 0x85, 0x00, 0x78 }, 0 },
    { 0xCB, 5, { 0x39, 0x2C, 0x00, 0x34, 0x02 }, 0 },
    { 0xF7, 1, { 0x20 }, 0 },
    { 0xEA, 2, { 0x00, 0x00 }, 0 },
    { 0xC0, 1, { 0x23 }, 0 },                                   // power control
    { 0xC1, 1, { 0x10 }, 0 },
    { 0xC5, 2, { 0x3E, 0x28 }, 0 },                             // VCOM
    { 0xC7, 1, { 0x86 }, 0 },
    { 0x3A, 1, { 0x55 }, 0 },                                   // 16 bits per pixel
    { 0xB1, 2, { 0x00, 0x18 }, 0 },                             // frame rate
    { 0xB6, 3, { 0x08, 0x82, 0x27 }, 0 },
    { 0xF2, 1, { 0x00 }, 0 },
    { 0x26, 1, { 0x01 }, 0 },                                   // gamma curve 1
    { 0xE0, 15, { 0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00 }, 0 },
    { 0xE1, 15, { 0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F }, 0 },
    { 0x11, 0, { 0 }, 120 },                                    // sleep out
};

void cyd_start(const char *version, stick_fill_fn fill) {
    if (s_task) return;
    s_version = version;
    s_fill = fill;
    settings_load();

    // RGB LED off (both boards' red, green and blue pins: common anode, high = dark) and the ELEGOO's amp off
    static const int DARK[] = { 22, 16, 17, 4, PIN_TP_CS };
    for (size_t i = 0; i < sizeof(DARK) / sizeof(DARK[0]); i++) {
        gpio_reset_pin(DARK[i]);
        gpio_set_direction(DARK[i], GPIO_MODE_OUTPUT);
        gpio_set_level(DARK[i], 1);
    }
    gpio_config_t touch = { .pin_bit_mask = 1ULL << PIN_TOUCH, .mode = GPIO_MODE_INPUT };
    gpio_config(&touch);
    gpio_config_t dc = { .pin_bit_mask = 1ULL << PIN_DC, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&dc);

    s_strip = heap_caps_malloc((size_t)CYD_W * CYD_SH * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_strip) { ESP_LOGW(TAG, "lcd: no memory"); return; }
    spi_bus_config_t bc = { .mosi_io_num = PIN_MOSI, .miso_io_num = PIN_MISO, .sclk_io_num = PIN_SCLK,
                            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = CYD_W * CYD_SH * 2 + 16 };
    spi_device_interface_config_t dv = { .clock_speed_hz = CLK_HZ, .mode = 0, .spics_io_num = PIN_CS, .queue_size = 1 };
    if (spi_bus_initialize(HOST, &bc, SPI_DMA_CH_AUTO) != ESP_OK || spi_bus_add_device(HOST, &dv, &s_dev) != ESP_OK) {
        ESP_LOGW(TAG, "lcd didn't take its setup");
        free(s_strip); s_strip = NULL;
        return;
    }

    ledc_timer_config_t tc = { .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT,
                               .timer_num = LEDC_TIMER_2, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK };
    ledc_channel_config_t cc = { .gpio_num = PIN_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_2,
                                 .timer_sel = LEDC_TIMER_2, .duty = 0 };
    if (ledc_timer_config(&tc) != ESP_OK || ledc_channel_config(&cc) != ESP_OK) ESP_LOGW(TAG, "lcd: backlight PWM failed");
    backlight(0);

    for (size_t i = 0; i < sizeof(INIT) / sizeof(INIT[0]); i++) {
        cmd(INIT[i].c, INIT[i].p, INIT[i].n);
        if (INIT[i].ms) vTaskDelay(pdMS_TO_TICKS(INIT[i].ms));
    }
    orient();

    s_t0 = now_ms();
    if (xTaskCreate(cyd_task, "wd_lcd", 4096, NULL, 1, &s_task) != pdPASS) { s_task = NULL; return; }
    ESP_LOGI(TAG, "lcd: CYD 320x240 running (screen off after %us)", (unsigned)s_timeout_s);
}

bool cyd_running(void) { return s_task != NULL; }
const char *cyd_size(void) { return s_task ? "320x240" : ""; }

void cyd_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police) {
    if (!s_task) return;
    uint32_t now = now_ms();
    if (!ms) { s_alert_until = s_alert_flash_until = now; return; }
    if (soft && (int32_t)(s_alert_until - now) > 0) return;
    char next[sizeof(s_alert_label)];
    size_t n = 0;
    for (; label[n] && n < sizeof(next) - 1; n++) next[n] = label[n] == '_' ? ' ' : (char)toupper((unsigned char)label[n]);
    next[n] = '\0';
    if (!n) strcpy(next, "ALERT");
    // The same alert again within a minute (something travelling with you keeps re-triggering it): keep its tag up,
    // don't flash or wake the screen again.
    bool repeat = !strcmp(next, s_alert_label) && s_alert_flashed_at && now - s_alert_flashed_at < ALERT_REPEAT_MS;
    memcpy(s_alert_label, next, sizeof(next));
    strcpy(s_alert_sub, "ALERT FROM THE APP");
    s_alert_rgb = rgb;
    s_alert_police = police;
    s_alert_until = now + ms;
    if (repeat) return;
    s_alert_since = s_alert_flashed_at = now;
    s_alert_flash_until = now + (ms < ALERT_FLASH_MS ? ms : ALERT_FLASH_MS);
    if (!s_stealth) s_wake_req = true;
}

void cyd_set_stealth(bool on) { s_stealth = on; }

void cyd_command(const char *arg, void (*out)(const char *fmt, ...)) {
    while (*arg == ' ') arg++;
    if (!s_task) { out("no CYD screen on this board"); return; }
    if (!strncmp(arg, "timeout", 7)) {
        const char *v = arg + 7;
        while (*v == ' ') v++;
        if (*v) {
            int s = atoi(v);
            if (s < 0 || s > 3600) { out("display timeout 0-3600 (seconds, 0 = always on)"); return; }
            if (s) s_timeout_prev = (uint16_t)s;
            s_timeout_s = (uint16_t)s;
            settings_save();
            s_wake_req = true;
        }
        out("display timeout %us%s", (unsigned)s_timeout_s, s_timeout_s ? "" : " (always on)");
        return;
    }
    if (!strncmp(arg, "bright", 6)) {
        const char *v = arg + 6;
        while (*v == ' ') v++;
        if (*v) {
            int p = atoi(v);
            if (p < 10 || p > 100) { out("display bright 10-100"); return; }
            s_bright = (uint8_t)(p * 255 / 100);
            settings_save();
            s_wake_req = true;
        }
        out("display bright %u%%", (unsigned)(s_bright * 100 + 127) / 255);
        return;
    }
    if (!strcmp(arg, "flip")) { s_flip = !s_flip; settings_save(); s_orient_req = true; out("display flip %s", s_flip ? "on" : "off"); return; }
    if (!strcmp(arg, "invert")) { s_invert = !s_invert; settings_save(); s_orient_req = true; out("display invert %s", s_invert ? "on" : "off"); return; }
    if (!strcmp(arg, "wake")) { s_wake_req = true; out("display wake"); return; }
    out("CYD screen 320x240  ·  off after %us%s  ·  bright %u%%  ·  flip %s  ·  invert %s  ·  LED off  ·  %lu BT devices",
        (unsigned)s_timeout_s, s_timeout_s ? "" : " (always on)", (unsigned)(s_bright * 100 + 127) / 255,
        s_flip ? "on" : "off", s_invert ? "on" : "off", (unsigned long)bt_unique());
    out("  display timeout <s> | display bright <10-100> | display flip | display invert | display wake  ·  tap: wake / next page, hold 1 s: always on");
}

#else   // not the original ESP32: no CYD

#include "cyd.h"
bool cyd_probe(bool stored) { (void)stored; return false; }
void cyd_start(const char *version, stick_fill_fn fill) { (void)version; (void)fill; }
bool cyd_running(void) { return false; }
const char *cyd_size(void) { return ""; }
void cyd_note_ap(uint8_t channel) { (void)channel; }
void cyd_note_bt(const uint8_t mac[6]) { (void)mac; }
void cyd_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police) { (void)label; (void)ms; (void)soft; (void)rgb; (void)police; }
void cyd_set_stealth(bool on) { (void)on; }
void cyd_command(const char *arg, void (*out)(const char *fmt, ...)) { (void)arg; (void)out; }

#endif
