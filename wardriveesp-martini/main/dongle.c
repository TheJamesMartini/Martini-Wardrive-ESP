// WardriveESP — LilyGO T-Dongle-C5: ST7735 80x160 panel on SPI2 (MOSI 2, SCLK 6, CS 10, DC 3, RST 1; backlight on 0,
// low = lit), microSD on the same bus (MISO 7, CS 23: kept deselected), APA102 LED (clock 4, data 5), BOOT key on 28
// (low when pressed). Pin facts: LilyGO's T-Dongle-C5 repository (include/pin_config.h, lib/lcd_st7735).
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ESP32C5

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
#include "dongle.h"
#include "dongle_draw.h"

static const char *TAG = "WardriveESP";

#define PIN_MOSI   2
#define PIN_MISO   7
#define PIN_SCLK   6
#define PIN_CS     10
#define PIN_DC     3
#define PIN_RST    1
#define PIN_BL     0     // low = backlight on
#define PIN_SD_CS  23
#define PIN_LED_CK 4
#define PIN_LED_DI 5
#define PIN_KEY    28    // BOOT
#define HOST       SPI2_HOST
#define CLK_READ_HZ  500000
#define CLK_WRITE_HZ 26000000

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
static bool s_bus;
static uint16_t *s_strip;
static uint32_t s_hash[DONGLE_STRIPS];
static TaskHandle_t s_task;
static stick_fill_fn s_fill;
static const char *s_version = "";
static uint32_t s_t0;

static volatile uint16_t s_timeout_s = CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;   // 0 = always on
static uint16_t s_timeout_prev = CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;
static volatile bool s_flip;
static volatile uint8_t s_bright = 200;

static volatile bool s_stealth, s_wake_req, s_flip_req;
static volatile uint32_t s_alert_since, s_alert_until, s_alert_flash_until, s_alert_flashed_at;
static char s_alert_label[16];
static char s_alert_sub[24] = "ALERT FROM THE APP";
static volatile uint32_t s_alert_rgb;
static volatile bool s_alert_police;
static volatile uint8_t s_act[DONGLE_CH];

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
void dongle_note_bt(const uint8_t mac[6]) {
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

void dongle_note_ap(uint8_t channel) {
    if (!s_task || channel < 1 || channel > DONGLE_CH) return;
    uint8_t *a = (uint8_t *)&s_act[channel - 1];
    *a = *a > 226 ? 250 : *a + 24;
}

// ── APA102: one LED, written dark (it powers up showing whatever its latch held) ──
static void apa102_byte(uint8_t v) {
    for (int i = 7; i >= 0; i--) {
        gpio_set_level(PIN_LED_DI, (v >> i) & 1);
        esp_rom_delay_us(1);
        gpio_set_level(PIN_LED_CK, 1);
        esp_rom_delay_us(1);
        gpio_set_level(PIN_LED_CK, 0);
    }
}
static void led_off(void) {
    gpio_config_t io = { .pin_bit_mask = (1ULL << PIN_LED_CK) | (1ULL << PIN_LED_DI), .mode = GPIO_MODE_OUTPUT };
    gpio_config(&io);
    gpio_set_level(PIN_LED_CK, 0);
    for (int i = 0; i < 4; i++) apa102_byte(0x00);                          // start frame
    apa102_byte(0xE0); apa102_byte(0); apa102_byte(0); apa102_byte(0);     // brightness 0, black
    for (int i = 0; i < 4; i++) apa102_byte(0xFF);                          // end frame
    gpio_set_level(PIN_LED_DI, 0);   // both stay driven low: a floating clock line could latch noise
}

// ── bus and panel ──
static bool pulled_up(int gpio) {   // input with the internal pull-down: still high means a pull-up on the board
    gpio_config_t io = { .pin_bit_mask = 1ULL << gpio, .mode = GPIO_MODE_INPUT, .pull_down_en = GPIO_PULLDOWN_ENABLE };
    gpio_config(&io);
    esp_rom_delay_us(200);
    int high = 0;
    for (int i = 0; i < 5; i++) { high += gpio_get_level(gpio); esp_rom_delay_us(50); }
    gpio_reset_pin(gpio);
    return high >= 4;
}

static esp_err_t add_device(int hz, bool three_wire) {
    if (s_dev) { spi_bus_remove_device(s_dev); s_dev = NULL; }
    spi_device_interface_config_t dc = { .clock_speed_hz = hz, .mode = 0, .spics_io_num = PIN_CS, .queue_size = 1,
                                         .flags = three_wire ? SPI_DEVICE_3WIRE | SPI_DEVICE_HALFDUPLEX : 0 };
    return spi_bus_add_device(HOST, &dc, &s_dev);
}

static void bus_release(void) {
    if (s_dev) { spi_bus_remove_device(s_dev); s_dev = NULL; }
    if (s_bus) { spi_bus_free(HOST); s_bus = false; }
    static const int PINS[] = { PIN_MOSI, PIN_MISO, PIN_SCLK, PIN_CS, PIN_DC, PIN_RST, PIN_SD_CS };
    for (size_t i = 0; i < sizeof(PINS) / sizeof(PINS[0]); i++) gpio_reset_pin(PINS[i]);
}

static esp_err_t read_reg(uint8_t c, uint8_t *out, size_t n) {   // 3-wire: the answer comes back on MOSI
    if (spi_device_acquire_bus(s_dev, portMAX_DELAY) != ESP_OK) return ESP_FAIL;
    gpio_set_level(PIN_DC, 0);
    spi_transaction_t t = { .length = 8, .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE };
    t.tx_data[0] = c;
    esp_err_t e = spi_device_polling_transmit(s_dev, &t);
    if (e == ESP_OK) {
        gpio_set_level(PIN_DC, 1);
        spi_transaction_t r = { .length = 0, .rxlength = n * 8, .flags = SPI_TRANS_USE_RXDATA };
        e = spi_device_polling_transmit(s_dev, &r);
        memcpy(out, r.rx_data, n);
    }
    spi_device_release_bus(s_dev);
    return e;
}

bool dongle_probe(bool stored) {
    if (s_bus) return true;
    // The microSD socket's lines carry 10K pull-ups on this board (schematic V1.1: SD_CS, MOSI/SD-CMD, SD_CLK), the
    // panel's own select doesn't: a pattern read with nothing driven. It counts on its own, because the ID read below
    // shares its data line with the card's CMD line and can come back garbled.
    bool cs = pulled_up(PIN_CS), sdcs = pulled_up(PIN_SD_CS), mosi = pulled_up(PIN_MOSI), sclk = pulled_up(PIN_SCLK);
    bool pattern = sdcs && mosi && sclk && !cs;
    ESP_LOGI(TAG, "t-dongle probe: pulled up CS %d=%d, SD CS %d=%d, MOSI %d=%d, SCLK %d=%d -> pattern %s%s", PIN_CS, cs,
             PIN_SD_CS, sdcs, PIN_MOSI, mosi, PIN_SCLK, sclk, pattern ? "matches" : "no", stored ? " (stored)" : "");
    if (!cs && !sdcs && !stored) return false;
    // The card stays deselected, and gets clocks with every select high: a card a warm reset left in SPI mode lets go
    // of the bus. Then a hardware reset for the panel.
    gpio_config_t out = { .pin_bit_mask = (1ULL << PIN_SD_CS) | (1ULL << PIN_CS) | (1ULL << PIN_MOSI) | (1ULL << PIN_SCLK) |
                                          (1ULL << PIN_DC) | (1ULL << PIN_RST), .mode = GPIO_MODE_OUTPUT };
    gpio_config(&out);
    gpio_set_level(PIN_SD_CS, 1);
    gpio_set_level(PIN_CS, 1);
    gpio_set_level(PIN_MOSI, 1);
    gpio_set_level(PIN_DC, 1);
    for (int i = 0; i < 80; i++) {
        gpio_set_level(PIN_SCLK, 1); esp_rom_delay_us(4);
        gpio_set_level(PIN_SCLK, 0); esp_rom_delay_us(4);
    }
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
    spi_bus_config_t bc = { .mosi_io_num = PIN_MOSI, .miso_io_num = PIN_MISO, .sclk_io_num = PIN_SCLK,
                            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = DONGLE_W * DONGLE_SH * 2 + 16 };
    if (spi_bus_initialize(HOST, &bc, SPI_DMA_CH_AUTO) != ESP_OK) { bus_release(); return false; }
    s_bus = true;
    // RDID1 (DAh) is one byte, no dummy clock; RDDID (04h) is a dummy clock then 24 bits. Either way an ST7735 says 7C.
    uint8_t r[4] = { 0 };
    bool ok = false;
    if (add_device(CLK_READ_HZ, true) == ESP_OK) {
        read_reg(0xDA, r, 1);
        ok = r[0] == 0x7C;
        ESP_LOGI(TAG, "t-dongle probe: RDID1 %02x", r[0]);
        if (!ok) {
            read_reg(0x04, r, 4);
            uint32_t raw = (uint32_t)r[0] << 24 | (uint32_t)r[1] << 16 | (uint32_t)r[2] << 8 | r[3];
            ok = ((raw >> 23) & 0xFF) == 0x7C;
            ESP_LOGI(TAG, "t-dongle probe: RDDID raw %08lx", (unsigned long)raw);
        }
    }
    ESP_LOGI(TAG, "t-dongle probe: %s", ok ? "ST7735 ID (T-Dongle-C5)" : pattern ? "no ID, pull-up pattern says T-Dongle-C5"
                                        : stored ? "no ID, stored identity says T-Dongle-C5" : "none");
    if ((!ok && !pattern && !stored) || add_device(CLK_WRITE_HZ, false) != ESP_OK) { bus_release(); return false; }
    return true;
}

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

// Landscape, BGR. MADCTL MY|MV (LilyGO's rotation 3, the default) or MX|MV (flipped); the 80 rows sit 26 down the
// controller's 132, the 160 columns 1 in.
static void orient(void) {
    uint8_t m = s_flip ? 0x68 : 0xA8;
    cmd(0x36, &m, 1);
}
static void window(int y0, int y1) {
    int x0 = 1, x1 = 1 + DONGLE_W - 1;
    y0 += 26; y1 += 26;
    const uint8_t ca[] = { (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 };
    const uint8_t ra[] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
    cmd(0x2A, ca, 4);
    cmd(0x2B, ra, 4);
    cmd(0x2C, NULL, 0);
}

static void render(const dongle_frame_t *f) {
    for (int k = 0; k < DONGLE_STRIPS; k++) {
        int y0 = k * DONGLE_SH;
        dongle_draw_strip(s_strip, y0, f);
        uint32_t h = 2166136261u;
        const uint32_t *px = (const uint32_t *)s_strip;
        for (int i = 0; i < DONGLE_W * DONGLE_SH / 2; i++) h = (h ^ px[i]) * 16777619u;
        if (h == s_hash[k]) continue;
        window(y0, y0 + DONGLE_SH - 1);
        if (send(true, s_strip, (size_t)DONGLE_W * DONGLE_SH * 2) == ESP_OK) s_hash[k] = h;
    }
}

static void backlight(int duty) {   // the channel's output is inverted: duty 255 = full on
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

// ── settings (their own keys: a board is only ever one or the other, but keep them apart anyway) ──
static void settings_load(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint16_t v16;
    uint8_t v8;
    if (nvs_get_u16(h, "dngtmo", &v16) == ESP_OK && v16 <= 3600) s_timeout_s = v16;
    if (nvs_get_u16(h, "dngtmop", &v16) == ESP_OK && v16 && v16 <= 3600) s_timeout_prev = v16;
    if (nvs_get_u8(h, "dngflip", &v8) == ESP_OK) s_flip = v8 != 0;
    if (nvs_get_u8(h, "dngbl", &v8) == ESP_OK && v8 >= 16) s_bright = v8;
    nvs_close(h);
}
static void settings_save(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u16(h, "dngtmo", s_timeout_s);
    nvs_set_u16(h, "dngtmop", s_timeout_prev);
    nvs_set_u8(h, "dngflip", s_flip ? 1 : 0);
    nvs_set_u8(h, "dngbl", s_bright);
    nvs_commit(h);
    nvs_close(h);
}

// ── the screen task: the key every 20 ms, a frame every 200 ms while the screen is on ──
static void dongle_task(void *arg) {
    (void)arg;
    dongle_frame_t f;
    bool on = true, splash = true, stealth_was = false;
    int page = DONGLE_PAGE_DASH;
    uint32_t off_at = s_t0 + SPLASH_MS + (uint32_t)s_timeout_s * 1000;
    uint32_t last_frame = 0, last_fill = 0, last_sec = 0, toast_until = 0;
    uint32_t session_at[10] = { 0 };
    char toast[24] = "";
    bool down = false, long_done = false, woke = false;
    uint32_t since = 0;
    int bl = -1;
    stick_status_t st;
    memset(&st, 0, sizeof(st));

    for (;;) {
        uint32_t now = now_ms();
        bool wake = false;

        bool d = !gpio_get_level(PIN_KEY);
        if (d && !down) { down = true; since = now; long_done = false; woke = !on; if (!on) wake = true; }
        else if (!d && down) {
            down = false;
            if (!long_done && !woke && on) { page = (page + 1) % DONGLE_PAGES; splash = false; }
            wake = true;
        } else if (d && !long_done && now - since >= LONG_MS) {   // held: always on, or back to the timeout
            long_done = true;
            if (s_timeout_s) { s_timeout_prev = s_timeout_s; s_timeout_s = 0; strcpy(toast, "SCREEN ALWAYS ON"); }
            else { s_timeout_s = s_timeout_prev ? s_timeout_prev : CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;
                   snprintf(toast, sizeof(toast), "OFF AFTER %us", (unsigned)s_timeout_s); }
            toast_until = now + TOAST_MS;
            settings_save();
            wake = true;
        }
        if (s_wake_req) { s_wake_req = false; wake = true; }
        if (s_flip_req) { s_flip_req = false; orient(); memset(s_hash, 0, sizeof(s_hash)); wake = true; }

        if (on ? now - last_frame >= FRAME_MS : now - last_fill >= 1000) {
            memset(&st, 0, sizeof(st));
            if (s_fill) s_fill(&st);
            last_fill = now;
            if (st.ota) wake = true;
        }
        if (now - last_sec >= 1000) {
            last_sec = now;
            session_at[(now / 1000) % 10] = st.aps_session;
            for (int i = 0; i < DONGLE_CH; i++) s_act[i] = (uint8_t)(s_act[i] * 3 / 4);
        }
        bool alerting = !st.ota && (int32_t)(s_alert_flash_until - now) > 0;           // the short full-screen flash
        bool alert_tag = !st.ota && !alerting && (int32_t)(s_alert_until - now) > 0;  // then a tag while it lasts

        if (wake) {
            uint32_t until = now + (uint32_t)s_timeout_s * 1000;
            if (alerting && (int32_t)(s_alert_flash_until + (uint32_t)s_timeout_s * 1000 - until) > 0)
                until = s_alert_flash_until + (uint32_t)s_timeout_s * 1000;
            if ((int32_t)(until - off_at) > 0 || !on) off_at = until;
            if (!on) { panel_sleep(false); on = true; last_frame = 0; }
        }
        if (on && splash && now - s_t0 >= SPLASH_MS) splash = false;
        bool hold = st.ota || alerting || s_timeout_s == 0 || splash || down;
        if (on && !hold && (int32_t)(now - off_at) >= 0) { panel_sleep(true); on = false; page = DONGLE_PAGE_DASH; bl = -1; }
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
            for (int i = 0; i < DONGLE_CH; i++) f.act[i] = s_act[i];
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

// ST7735 power-up: LilyGO's register values for this panel (lib/lcd_st7735), 16-bit color, inversion on.
typedef struct { uint8_t c, n; uint8_t p[16]; uint16_t ms; } init_t;
static const init_t INIT[] = {
    { 0x01, 0, { 0 }, 150 },                                    // software reset
    { 0x11, 0, { 0 }, 255 },                                    // sleep out
    { 0xB1, 3, { 0x01, 0x2C, 0x2D }, 0 },
    { 0xB2, 3, { 0x01, 0x2C, 0x2D }, 0 },
    { 0xB3, 6, { 0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D }, 0 },
    { 0xB4, 1, { 0x07 }, 0 },
    { 0xC0, 3, { 0xA2, 0x02, 0x84 }, 0 },
    { 0xC1, 1, { 0xC5 }, 0 },
    { 0xC2, 2, { 0x0A, 0x00 }, 0 },
    { 0xC3, 2, { 0x8A, 0x2A }, 0 },
    { 0xC4, 2, { 0x8A, 0xEE }, 0 },
    { 0xC5, 1, { 0x0E }, 0 },
    { 0x21, 0, { 0 }, 0 },                                      // inversion on
    { 0x3A, 1, { 0x05 }, 0 },                                   // 16 bits per pixel
    { 0xE0, 16, { 0x02, 0x1c, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2d, 0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10 }, 0 },
    { 0xE1, 16, { 0x03, 0x1d, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10 }, 0 },
    { 0x13, 0, { 0 }, 10 },                                     // normal display
};

void dongle_start(const char *version, stick_fill_fn fill) {
    if (!s_bus || s_task) return;
    s_version = version;
    s_fill = fill;
    settings_load();
    led_off();

    gpio_config_t key = { .pin_bit_mask = 1ULL << PIN_KEY, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&key);
    gpio_config_t out = { .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST) | (1ULL << PIN_SD_CS), .mode = GPIO_MODE_OUTPUT };
    gpio_config(&out);
    gpio_set_level(PIN_SD_CS, 1);   // the card stays off the bus
    gpio_set_level(PIN_RST, 1);

    s_strip = heap_caps_malloc((size_t)DONGLE_W * DONGLE_SH * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_strip) { ESP_LOGW(TAG, "lcd: no memory"); return; }

    ledc_timer_config_t tc = { .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT,
                               .timer_num = LEDC_TIMER_2, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK };
    ledc_channel_config_t cc = { .gpio_num = PIN_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_2,
                                 .timer_sel = LEDC_TIMER_2, .duty = 0, .flags.output_invert = 1 };
    if (ledc_timer_config(&tc) != ESP_OK || ledc_channel_config(&cc) != ESP_OK) ESP_LOGW(TAG, "lcd: backlight PWM failed");
    backlight(0);

    for (size_t i = 0; i < sizeof(INIT) / sizeof(INIT[0]); i++) {
        cmd(INIT[i].c, INIT[i].p, INIT[i].n);
        if (INIT[i].ms) vTaskDelay(pdMS_TO_TICKS(INIT[i].ms));
    }
    orient();

    s_t0 = now_ms();
    if (xTaskCreate(dongle_task, "wd_lcd", 4096, NULL, 1, &s_task) != pdPASS) { s_task = NULL; return; }
    ESP_LOGI(TAG, "lcd: 160x80 ST7735 running (screen off after %us)", (unsigned)s_timeout_s);
}

bool dongle_running(void) { return s_task != NULL; }
const char *dongle_size(void) { return s_task ? "160x80" : ""; }

void dongle_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police) {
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

void dongle_set_stealth(bool on) { s_stealth = on; }

void dongle_command(const char *arg, void (*out)(const char *fmt, ...)) {
    while (*arg == ' ') arg++;
    if (!s_task) { out("no T-Dongle-C5 screen on this board"); return; }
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
    if (!strcmp(arg, "flip")) { s_flip = !s_flip; settings_save(); s_flip_req = true; out("display flip %s", s_flip ? "on" : "off"); return; }
    if (!strcmp(arg, "wake")) { s_wake_req = true; out("display wake"); return; }
    out("T-Dongle-C5 screen 160x80  ·  off after %us%s  ·  bright %u%%  ·  flip %s  ·  LED off  ·  %lu BT devices",
        (unsigned)s_timeout_s, s_timeout_s ? "" : " (always on)", (unsigned)(s_bright * 100 + 127) / 255,
        s_flip ? "on" : "off", (unsigned long)bt_unique());
    out("  display timeout <s> | display bright <10-100> | display flip | display wake  ·  BOOT key: wake / next page, hold 1 s: always on");
}

#else   // not an ESP32-C5: no T-Dongle-C5

#include "dongle.h"
bool dongle_probe(bool stored) { (void)stored; return false; }
void dongle_start(const char *version, stick_fill_fn fill) { (void)version; (void)fill; }
bool dongle_running(void) { return false; }
const char *dongle_size(void) { return ""; }
void dongle_note_ap(uint8_t channel) { (void)channel; }
void dongle_note_bt(const uint8_t mac[6]) { (void)mac; }
void dongle_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police) { (void)label; (void)ms; (void)soft; (void)rgb; (void)police; }
void dongle_set_stealth(bool on) { (void)on; }
void dongle_command(const char *arg, void (*out)(const char *fmt, ...)) { (void)arg; (void)out; }

#endif
