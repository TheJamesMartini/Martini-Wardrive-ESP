// WardriveESP — the 240x135 ST7789 boards, one module (their screens are the same panel at the same offsets):
//   M5Stack StickS3: M5PM1 power chip on I2C (G47 SDA / G48 SCL, 0x6E), panel on SPI (MOSI 39, SCLK 40, CS 41, DC 45,
//     RST 21; backlight PWM on 38, panel power from PM1 GPIO2), keys on G11 (front, "M5") and G12 (side).
//   M5Stack Cardputer ADV: TCA8418 keyboard controller on I2C (G8 SDA / G9 SCL, 0x34; 7x8 matrix), panel on SPI (MOSI 35,
//     SCLK 36, CS 37, DC 34, RST 33; backlight PWM on 38), G0 key, battery on G10 through a 1:2 divider.
// Keys read low when pressed. Pin facts: M5GFX board data, M5Unified and M5Cardputer (github.com/m5stack).
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ESP32S3

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "driver/ledc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_sleep.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "nvs.h"
#include "stick.h"
#include "stick_draw.h"

static const char *TAG = "WardriveESP";

typedef struct {
    stick_model_t model;
    const char *name;          // on the splash
    int sda, scl;              // the board's own I2C pair (pulled up on the board)
    uint8_t chip;              // what answers there: the PM1, or the keyboard controller
    int mosi, sclk, cs, dc, rst, bl;
    int key_a, key_b;          // -1 = none
} hw_t;
static const hw_t HW_STICKS3   = { STICK_M5STICKS3, "M5STICKS3", 47, 48, 0x6E, 39, 40, 41, 45, 21, 38, 11, 12 };
static const hw_t HW_CARDPUTER = { STICK_CARDPUTER_ADV, "CARDPUTER ADV", 8, 9, 0x34, 35, 36, 37, 34, 33, 38, 0, -1 };
static const hw_t *s_hw = &HW_STICKS3;
#define PIN_SDA   (s_hw->sda)
#define PIN_SCL   (s_hw->scl)
#define PIN_MOSI  (s_hw->mosi)
#define PIN_SCLK  (s_hw->sclk)
#define PIN_CS    (s_hw->cs)
#define PIN_DC    (s_hw->dc)
#define PIN_RST   (s_hw->rst)
#define PIN_BL    (s_hw->bl)
#define PIN_KEY_A (s_hw->key_a)
#define PIN_KEY_B (s_hw->key_b)
#define IS_PM1    (s_hw->model == STICK_M5STICKS3)
#define PIN_BATT_ADC 10   // Cardputer ADV
#define LCD_HOST  SPI3_HOST
#define LCD_HZ    40000000

#define PM1_ADDR      0x6E
#define PM1_ID        0x2050
#define PM1_I2C_CFG   0x09
#define PM1_WDT_CNT   0x0A
#define PM1_GPIO_MODE 0x10   // bit = 1: output
#define PM1_GPIO_OUT  0x11
#define PM1_GPIO_IN   0x12
#define PM1_GPIO_DRV  0x13   // bit = 1: open drain
#define PM1_GPIO_FN0  0x16   // bit = 1: alternate function (0: plain GPIO)
#define PM1_VBAT_L    0x22
#define PM1_SYS_CMD   0x0C
#define PM1_CMD_OFF   0xA1   // power everything off; the power button turns it back on
#define PM1_G_CHG     (1 << 0)   // CHG_STAT input, low = charging
#define PM1_G_LCD     (1 << 2)   // L3B_EN: the panel's power rail
#define PM1_G_SPK     (1 << 3)   // speaker amplifier enable (kept off)
#define TCA_CFG       0x01
#define TCA_INT_STAT  0x02
#define TCA_KEY_LCK_EC 0x03
#define TCA_KEY_EVENT 0x04
#define TCA_KP_GPIO1  0x1D
#define TCA_KP_GPIO2  0x1E
#define TCA_KP_GPIO3  0x1F

#define FRAME_MS      200
#define POLL_MS       20
#define LONG_MS       1000
#define SPLASH_MS     1500
#define TOAST_MS      1500
#define BATT_MS       10000
#define ALERT_BLINK_MS 250
#define ALERT_FLASH_MS 2500     // an alert flashes this long, then shows as a tag on the dashboard
#define ALERT_REPEAT_MS 60000   // the same alert again within this: no second flash
#ifndef CONFIG_WARDRIVEESP_STICK_TIMEOUT_S
#define CONFIG_WARDRIVEESP_STICK_TIMEOUT_S 10
#endif
#define NVS_NS        "iosesp"

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_pm1;
static spi_device_handle_t s_dev;
static uint16_t *s_strip;
static uint32_t s_hash[STICK_STRIPS];
static TaskHandle_t s_task;
static stick_fill_fn s_fill;
static const char *s_version = "";
static uint32_t s_t0;

// settings (NVS)
static volatile uint16_t s_timeout_s = CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;   // 0 = always on
static uint16_t s_timeout_prev = CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;         // what a long press goes back to
static volatile bool s_flip;
static volatile uint8_t s_bright = 160;
#define LOWBATT_DEFAULT_MV 3450   // shut down below this (held 30 s, not while charging)
#define LOWBATT_WARN_MV    3600   // "LOW BATTERY" once below this, again after it climbs past LOWBATT_REARM_MV
#define LOWBATT_REARM_MV   3700
#define LOWBATT_HOLD_MS    30000
#define LOWBATT_NOTICE_MS  5000   // "SHUTTING DOWN" shows this long before the power goes
static volatile uint16_t s_lowbatt_mv = LOWBATT_DEFAULT_MV;   // 0 = never shut down

// state shared with other tasks
static volatile bool s_stealth;
static volatile bool s_wake_req, s_flip_req;
static volatile uint32_t s_alert_since, s_alert_until, s_alert_flash_until, s_alert_flashed_at;
static char s_alert_label[16];
static char s_alert_sub[24] = "ALERT FROM THE APP";
static volatile uint32_t s_alert_rgb;
static volatile bool s_alert_police;
static volatile int s_batt_pct = -1, s_batt_mv;
static volatile bool s_charging;
static volatile uint8_t s_act[STICK_CH];   // channel activity from AP sightings, fades each second

static uint32_t now_ms(void) { uint32_t t = (uint32_t)(esp_timer_get_time() / 1000); return t ? t : 1; }

// ── unique Bluetooth devices: a 1024-register HyperLogLog (the same sketch apcount.c uses for APs) ──
static uint8_t s_bt_reg[1024];
static uint64_t mix64(const uint8_t b[6]) {
    uint64_t z = 0;
    for (int i = 0; i < 6; i++) z = (z << 8) | b[i];
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
void stick_note_bt(const uint8_t mac[6]) {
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

void stick_note_ap(uint8_t channel) {
    if (!s_task || channel < 1 || channel > STICK_CH) return;
    uint8_t *a = (uint8_t *)&s_act[channel - 1];
    *a = *a > 226 ? 250 : *a + 24;
}

// ── PM1 ──
static bool pm1_read(uint8_t reg, uint8_t *v, size_t n) {
    for (int i = 0; i < 3; i++) {   // the first transfer after an idle spell can be NACKed: the next one answers
        if (i2c_master_transmit_receive(s_pm1, &reg, 1, v, n, 50) == ESP_OK) return true;
        vTaskDelay(1);
    }
    return false;
}
static bool pm1_write(uint8_t reg, uint8_t v) {
    uint8_t b[2] = { reg, v };
    for (int i = 0; i < 3; i++) {
        if (i2c_master_transmit(s_pm1, b, 2, 50) == ESP_OK) return true;
        vTaskDelay(1);
    }
    return false;
}
static bool pm1_bits(uint8_t reg, uint8_t mask, bool on) {
    uint8_t v;
    if (!pm1_read(reg, &v, 1)) return false;
    return pm1_write(reg, on ? (v | mask) : (v & ~mask));
}

static void bus_close(void) {
    if (s_pm1) { i2c_master_bus_rm_device(s_pm1); s_pm1 = NULL; }
    if (s_bus) { i2c_del_master_bus(s_bus); s_bus = NULL; }
    gpio_reset_pin(PIN_SDA);
    gpio_reset_pin(PIN_SCL);
}

/// Both lines read high against the internal pull-downs: the board's own pull-ups (nothing is ever driven).
static bool pair_pulled_up(void) {
    gpio_config_t io = { .pin_bit_mask = (1ULL << PIN_SDA) | (1ULL << PIN_SCL), .mode = GPIO_MODE_INPUT,
                         .pull_down_en = GPIO_PULLDOWN_ENABLE };
    gpio_config(&io);
    esp_rom_delay_us(200);
    int high = 0;
    for (int i = 0; i < 5; i++) { high += gpio_get_level(PIN_SDA) && gpio_get_level(PIN_SCL); esp_rom_delay_us(50); }
    gpio_reset_pin(PIN_SDA);
    gpio_reset_pin(PIN_SCL);
    return high >= 4;
}

// One board: its pair pulled up, then its chip answering (the PM1 its ID, the keyboard controller an ACK).
static bool probe_one(const hw_t *hw) {
    s_hw = hw;
    if (!pair_pulled_up()) { ESP_LOGI(TAG, "%s probe: I2C %d/%d not pulled up", hw->name, PIN_SDA, PIN_SCL); return false; }
    i2c_master_bus_config_t bc = { .i2c_port = -1, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
                                   .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7 };
    if (i2c_new_master_bus(&bc, &s_bus) != ESP_OK) { s_bus = NULL; return false; }
    bool ok = false;
    if (hw->model == STICK_CARDPUTER_ADV) {
        ok = i2c_master_probe(s_bus, hw->chip, 50) == ESP_OK;
        ESP_LOGI(TAG, "%s probe: keyboard controller at %02x %s", hw->name, hw->chip, ok ? "answers" : "silent");
        i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = hw->chip, .scl_speed_hz = 400000 };
        if (ok && i2c_master_bus_add_device(s_bus, &dc, &s_pm1) != ESP_OK) { s_pm1 = NULL; ok = false; }
    } else {
        i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = PM1_ADDR, .scl_speed_hz = 100000 };
        if (i2c_master_bus_add_device(s_bus, &dc, &s_pm1) != ESP_OK) { s_pm1 = NULL; bus_close(); return false; }
        uint8_t id[2] = { 0 };
        for (uint32_t t = now_ms(); !ok && now_ms() - t < 200; ) {   // a PM1 waking from I2C sleep: keep asking briefly
            uint8_t reg = 0x00;
            ok = i2c_master_transmit_receive(s_pm1, &reg, 1, id, 2, 20) == ESP_OK && ((id[1] << 8) | id[0]) == PM1_ID;
            if (!ok) vTaskDelay(pdMS_TO_TICKS(2));
        }
        ESP_LOGI(TAG, "%s probe: PM1 id %02x%02x %s", hw->name, id[1], id[0], ok ? "(M5StickS3)" : "(not a StickS3)");
    }
    if (!ok) bus_close();
    return ok;
}

stick_model_t stick_probe(void) {
    if (probe_one(&HW_STICKS3)) return STICK_M5STICKS3;
    if (probe_one(&HW_CARDPUTER)) return STICK_CARDPUTER_ADV;
    s_hw = &HW_STICKS3;
    return STICK_NONE;
}

// ── battery: the PM1's reading (StickS3), or G10 through its 1:2 divider (Cardputer ADV) ──
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_adc_cali;
static void adc_setup(void) {
    adc_oneshot_unit_init_cfg_t uc = { .unit_id = ADC_UNIT_1 };
    if (adc_oneshot_new_unit(&uc, &s_adc) != ESP_OK) { s_adc = NULL; return; }
    adc_oneshot_chan_cfg_t cc = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    adc_channel_t ch;
    adc_unit_t unit;
    if (adc_oneshot_io_to_channel(PIN_BATT_ADC, &unit, &ch) != ESP_OK || adc_oneshot_config_channel(s_adc, ch, &cc) != ESP_OK) {
        adc_oneshot_del_unit(s_adc); s_adc = NULL; return;
    }
    adc_cali_curve_fitting_config_t cf = { .unit_id = ADC_UNIT_1, .chan = ch, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    if (adc_cali_create_scheme_curve_fitting(&cf, &s_adc_cali) != ESP_OK) s_adc_cali = NULL;
}
static int adc_batt_mv(void) {
    if (!s_adc) return -1;
    adc_channel_t ch;
    adc_unit_t unit;
    adc_oneshot_io_to_channel(PIN_BATT_ADC, &unit, &ch);
    int sum = 0, n = 0;
    for (int i = 0; i < 8; i++) {
        int raw, mv;
        if (adc_oneshot_read(s_adc, ch, &raw) != ESP_OK) continue;
        if (s_adc_cali && adc_cali_raw_to_voltage(s_adc_cali, raw, &mv) == ESP_OK) sum += mv;
        else sum += raw * 3100 / 4095;
        n++;
    }
    return n ? sum / n * 2 : -1;   // 1:2 divider
}

static void battery_read(void) {
    uint8_t b[2], in;
    int mv;
    if (IS_PM1) {
        if (!pm1_read(PM1_VBAT_L, b, 2)) return;
        mv = b[0] | (b[1] << 8);
    } else mv = adc_batt_mv();
    if (mv < 2500 || mv > 4500) { s_batt_pct = -1; return; }   // no cell
    static const int16_t CURVE[][2] = { { 3400, 0 }, { 3610, 10 }, { 3670, 20 }, { 3710, 30 }, { 3750, 40 }, { 3790, 50 },
                                        { 3840, 60 }, { 3900, 70 }, { 3970, 80 }, { 4050, 90 }, { 4150, 100 } };
    static int avg;   // smooths the radio's load steps
    avg = avg ? (avg * 3 + mv) / 4 : mv;
    int pct = avg <= CURVE[0][0] ? 0 : 100;
    for (size_t i = 1; i < sizeof(CURVE) / sizeof(CURVE[0]); i++)
        if (avg < CURVE[i][0]) {
            pct = CURVE[i - 1][1] + (avg - CURVE[i - 1][0]) * (CURVE[i][1] - CURVE[i - 1][1]) / (CURVE[i][0] - CURVE[i - 1][0]);
            break;
        }
    s_batt_mv = avg;
    s_batt_pct = pct;
    if (IS_PM1 && pm1_read(PM1_GPIO_IN, &in, 1)) s_charging = !(in & PM1_G_CHG);   // the Cardputer has no charge signal
}

bool stick_battery(int *pct, int *mv, bool *charging) {
    if (!s_task || s_batt_pct < 0) return false;
    if (pct) *pct = s_batt_pct;
    if (mv) *mv = s_batt_mv;
    if (charging) *charging = s_charging;
    return true;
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

// Landscape. MADCTL MV|MX (key on the right) or MV|MY (key on the left), and where 240x135 sits in the 240x320 memory.
static void orient(void) {
    uint8_t m = s_flip ? 0xA0 : 0x60;
    cmd(0x36, &m, 1);
}
static void window(int y0, int y1) {
    int xo = 40, yo = s_flip ? 52 : 53;
    int x0 = xo, x1 = xo + STICK_W - 1;
    y0 += yo; y1 += yo;
    const uint8_t ca[] = { (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 };
    const uint8_t ra[] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
    cmd(0x2A, ca, 4);
    cmd(0x2B, ra, 4);
    cmd(0x2C, NULL, 0);
}

static void render(const stick_frame_t *f) {
    for (int k = 0; k < STICK_STRIPS; k++) {
        int y0 = k * STICK_SH;
        stick_draw_strip(s_strip, y0, f);
        uint32_t h = 2166136261u;
        const uint32_t *px = (const uint32_t *)s_strip;
        for (int i = 0; i < STICK_W * STICK_SH / 2; i++) h = (h ^ px[i]) * 16777619u;
        if (h == s_hash[k]) continue;
        window(y0, y0 + STICK_SH - 1);
        if (send(true, s_strip, (size_t)STICK_W * STICK_SH * 2) == ESP_OK) s_hash[k] = h;
    }
}

static void backlight(int duty) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_2, (uint32_t)duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_2);
}

static void panel_sleep(bool sleep) {
    if (sleep) {
        backlight(0);
        cmd(0x28, NULL, 0);                 // display off
        cmd(0x10, NULL, 0);                 // sleep in: the panel draws microamps
        vTaskDelay(pdMS_TO_TICKS(5));
    } else {
        cmd(0x11, NULL, 0);                 // sleep out
        vTaskDelay(pdMS_TO_TICKS(120));
        memset(s_hash, 0, sizeof(s_hash));  // redraw everything on the way back
    }
}

// ── settings ──
static void settings_load(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint16_t v16;
    uint8_t v8;
    if (nvs_get_u16(h, "stktmo", &v16) == ESP_OK && v16 <= 3600) s_timeout_s = v16;
    if (nvs_get_u16(h, "stktmop", &v16) == ESP_OK && v16 && v16 <= 3600) s_timeout_prev = v16;
    if (nvs_get_u8(h, "stkflip", &v8) == ESP_OK) s_flip = v8 != 0;
    if (nvs_get_u8(h, "stkbl", &v8) == ESP_OK && v8 >= 16) s_bright = v8;
    if (nvs_get_u16(h, "stklowmv", &v16) == ESP_OK && (v16 == 0 || (v16 >= 3200 && v16 <= 3800))) s_lowbatt_mv = v16;
    nvs_close(h);
}
static void settings_save(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u16(h, "stktmo", s_timeout_s);
    nvs_set_u16(h, "stktmop", s_timeout_prev);
    nvs_set_u8(h, "stkflip", s_flip ? 1 : 0);
    nvs_set_u8(h, "stkbl", s_bright);
    nvs_set_u16(h, "stklowmv", s_lowbatt_mv);
    nvs_commit(h);
    nvs_close(h);
}

// ── low battery: a warning, then a clean power-off before the cell runs too low ──
static void set_alert(const char *label, const char *sub, uint32_t ms, uint32_t rgb, uint32_t now) {
    strlcpy(s_alert_label, label, sizeof(s_alert_label));
    strlcpy(s_alert_sub, sub, sizeof(s_alert_sub));
    s_alert_rgb = rgb;
    s_alert_police = false;
    s_alert_since = now;
    s_alert_until = s_alert_flash_until = now + ms;   // battery notices stay up their whole length
}
/// Called after each battery read (every 10 s). Returns the time to cut the power (0 = not yet).
static uint32_t lowbatt_check(uint32_t now) {
    static bool warned;
    static uint32_t low_since;
    int mv = s_batt_mv;
    if (s_batt_pct < 0 || s_charging) { low_since = 0; if (s_charging) warned = false; return 0; }   // no cell, or on USB
    if (mv > LOWBATT_REARM_MV) warned = false;
    if (!warned && mv < LOWBATT_WARN_MV) {
        warned = true;
        ESP_LOGW(TAG, "battery low: %d mV (%d%%)", mv, s_batt_pct);
        set_alert("LOW BATTERY", "CHARGE SOON", 4000, 0xFF243C, now);
        if (!s_stealth) s_wake_req = true;
    }
    if (!s_lowbatt_mv || mv >= s_lowbatt_mv) { low_since = 0; return 0; }
    if (!low_since) { low_since = now; return 0; }
    if (now - low_since < LOWBATT_HOLD_MS) return 0;
    ESP_LOGW(TAG, "battery %d mV under %u mV for %us: powering off", mv, (unsigned)s_lowbatt_mv, LOWBATT_HOLD_MS / 1000);
    set_alert("SHUTTING DOWN", "BATTERY TOO LOW", LOWBATT_NOTICE_MS + 2000, 0xFF243C, now);
    s_wake_req = true;   // even in stealth: say why it is going dark
    return now + LOWBATT_NOTICE_MS;
}

// ── Cardputer ADV keyboard: the TCA8418's event FIFO, polled (each key gives a press and a release event) ──
static void kbd_setup(void) {
    pm1_write(TCA_KP_GPIO1, 0x7F);   // rows 0-6
    pm1_write(TCA_KP_GPIO2, 0xFF);   // columns 0-7
    pm1_write(TCA_KP_GPIO3, 0x00);
    for (int i = 0; i < 16; i++) { uint8_t e; if (!pm1_read(TCA_KEY_EVENT, &e, 1) || !e) break; }   // drop old events
    pm1_write(TCA_INT_STAT, 0x1F);
}
static int kbd_presses(void) {
    if (IS_PM1 || !s_pm1) return 0;
    uint8_t n;
    if (!pm1_read(TCA_KEY_LCK_EC, &n, 1) || !(n & 0x0F)) return 0;
    int presses = 0;
    for (int i = 0; i < 16; i++) {
        uint8_t e;
        if (!pm1_read(TCA_KEY_EVENT, &e, 1) || !e) break;
        presses += (e & 0x80) != 0;   // bit 7: pressed
    }
    pm1_write(TCA_INT_STAT, 0x1F);
    return presses;
}

// ── the screen task: keys every 20 ms, a frame every 200 ms while the screen is on ──
typedef struct { bool down; uint32_t since; bool long_done; bool woke; } stick_key_t;

static void stick_task(void *arg) {
    (void)arg;
    stick_frame_t f;
    bool on = true, splash = true;
    int page = STICK_PAGE_DASH;
    uint32_t off_at = s_t0 + SPLASH_MS + (uint32_t)s_timeout_s * 1000;
    uint32_t last_frame = 0, last_batt = 0, last_sec = 0, toast_until = 0;
    uint32_t session_at[10] = { 0 };
    char toast[24] = "";
    stick_key_t ka = { 0 }, kb = { 0 };
    stick_status_t st;
    memset(&st, 0, sizeof(st));
    uint32_t last_fill = 0, power_off_at = 0;

    for (;;) {
        uint32_t now = now_ms();
        bool wake = false;

        // keys (low = pressed; two matching reads 20 ms apart count)
        stick_key_t *keys[2] = { &ka, &kb };
        const int pins[2] = { PIN_KEY_A, PIN_KEY_B };
        for (int i = 0; i < 2; i++) {
            stick_key_t *k = keys[i];
            if (pins[i] < 0) continue;
            bool d = !gpio_get_level(pins[i]);
            if (d && !k->down) { k->down = true; k->since = now; k->long_done = false; k->woke = !on; if (!on) wake = true; }
            else if (!d && k->down) {
                k->down = false;
                if (!k->long_done && !k->woke && on) {   // a short press on a lit screen: flip pages
                    page = (page + (i == 0 ? 1 : STICK_PAGES - 1)) % STICK_PAGES;
                    splash = false;
                }
                wake = true;   // any press restarts the timer
            } else if (d && i == 0 && !k->long_done && now - k->since >= LONG_MS) {   // front key held: always on, or back
                k->long_done = true;
                if (s_timeout_s) { s_timeout_prev = s_timeout_s; s_timeout_s = 0; strcpy(toast, "SCREEN ALWAYS ON"); }
                else { s_timeout_s = s_timeout_prev ? s_timeout_prev : CONFIG_WARDRIVEESP_STICK_TIMEOUT_S;
                       snprintf(toast, sizeof(toast), "SCREEN OFF AFTER %us", (unsigned)s_timeout_s); }
                toast_until = now + TOAST_MS;
                settings_save();
                wake = true;
            }
        }
        // Cardputer keyboard: any key press wakes the screen, or flips pages while it's lit
        for (int n = kbd_presses(); n > 0; n--) {
            if (!on) wake = true;
            else if (!wake) { page = (page + 1) % STICK_PAGES; splash = false; wake = true; }
        }
        if (s_wake_req) { s_wake_req = false; wake = true; }
        if (s_flip_req) { s_flip_req = false; orient(); memset(s_hash, 0, sizeof(s_hash)); wake = true; }

        if (now - last_batt >= BATT_MS) {
            last_batt = now;
            battery_read();
            if (!power_off_at) power_off_at = lowbatt_check(now);
        }
        if (power_off_at && s_charging) { power_off_at = 0; s_alert_until = s_alert_flash_until = now; }   // plugged in just in time
        if (power_off_at && (int32_t)(now - power_off_at) >= 0) {
            panel_sleep(true);
            if (!IS_PM1) {
                // No power chip to cut the power: deep sleep with nothing to wake it (the power switch or reset does),
                // the backlight held dark. Draws a tiny fraction of running.
                gpio_set_direction(PIN_BL, GPIO_MODE_OUTPUT);
                gpio_set_level(PIN_BL, 0);
                gpio_hold_en(PIN_BL);
                gpio_deep_sleep_hold_en();
                esp_deep_sleep_start();
            }
            for (int i = 0; i < 5; i++) { pm1_write(PM1_SYS_CMD, PM1_CMD_OFF); vTaskDelay(pdMS_TO_TICKS(200)); }
            ESP_LOGE(TAG, "power-off command didn't take");   // still running: try again on the next read
            power_off_at = 0;
            on = false;
        }

        // the app's state: every frame while lit, once a second while dark (an update must light the screen)
        if (on ? now - last_frame >= FRAME_MS : now - last_fill >= 1000) {
            memset(&st, 0, sizeof(st));
            if (s_fill) s_fill(&st);
            last_fill = now;
            if (st.ota) wake = true;
        }
        if (now - last_sec >= 1000) {
            last_sec = now;
            session_at[(now / 1000) % 10] = st.aps_session;
            for (int i = 0; i < STICK_CH; i++) s_act[i] = (uint8_t)(s_act[i] * 3 / 4);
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
        bool hold = st.ota || alerting || s_timeout_s == 0 || splash || ka.down || kb.down;
        if (on && !hold && (int32_t)(now - off_at) >= 0) { panel_sleep(true); on = false; page = STICK_PAGE_DASH; }
        static bool stealth_was;
        if (s_stealth && !stealth_was && on && !st.ota) { panel_sleep(true); on = false; }   // stealth: dark at once
        stealth_was = s_stealth;

        if (on && (now - last_frame >= (alerting ? ALERT_BLINK_MS / 2 : FRAME_MS) || wake)) {
            last_frame = now;
            memset(&f, 0, sizeof(f));
            f.st = st;
            f.now = now;
            f.t0 = s_t0;
            f.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
            f.page = page;
            f.splash = splash;
            uint32_t then = session_at[(now / 1000 + 1) % 10];
            f.fresh = st.aps_session > then ? st.aps_session - then : 0;
            f.bt_session = bt_unique();
            for (int i = 0; i < STICK_CH; i++) f.act[i] = s_act[i];
            f.batt_pct = s_batt_pct;
            f.batt_mv = s_batt_mv;
            f.charging = s_charging;
            f.alerting = alerting;
            f.alert_tag = alert_tag;
            f.alert_on = !(((now - s_alert_since) / ALERT_BLINK_MS) & 1);
            memcpy(f.alert, s_alert_label, sizeof(f.alert));
            memcpy(f.alert_sub, s_alert_sub, sizeof(f.alert_sub));
            f.alert_rgb = s_alert_rgb;
            f.alert_police = s_alert_police;
            if ((int32_t)(toast_until - now) > 0) strlcpy(f.toast, toast, sizeof(f.toast));
            f.version = s_version;
            f.model = s_hw->name;
            render(&f);
            static int bl = -1;
            if (bl != s_bright || wake) { bl = s_bright; cmd(0x29, NULL, 0); backlight(s_bright); }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void stick_start(const char *version, stick_fill_fn fill) {
    if (!s_pm1 || s_task) return;
    s_version = version;
    s_fill = fill;
    settings_load();

    if (IS_PM1) {
        // PM1: keep its I2C awake, no watchdog, panel rail on, speaker amp off, charge status as an input
        pm1_write(PM1_I2C_CFG, 0x00);
        pm1_write(PM1_WDT_CNT, 0x00);
        pm1_bits(PM1_GPIO_FN0, PM1_G_LCD | PM1_G_SPK | PM1_G_CHG, false);
        pm1_bits(PM1_GPIO_DRV, PM1_G_LCD | PM1_G_SPK, false);
        pm1_bits(PM1_GPIO_OUT, PM1_G_SPK, false);
        pm1_bits(PM1_GPIO_OUT, PM1_G_LCD, true);
        pm1_bits(PM1_GPIO_MODE, PM1_G_LCD | PM1_G_SPK, true);
        pm1_bits(PM1_GPIO_MODE, PM1_G_CHG, false);
        vTaskDelay(pdMS_TO_TICKS(20));
    } else {
        kbd_setup();
        adc_setup();
    }
    battery_read();

    gpio_config_t keys = { .pin_bit_mask = (1ULL << PIN_KEY_A) | (PIN_KEY_B >= 0 ? 1ULL << PIN_KEY_B : 0),
                           .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&keys);
    gpio_config_t out = { .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST), .mode = GPIO_MODE_OUTPUT };
    gpio_config(&out);

    s_strip = heap_caps_malloc((size_t)STICK_W * STICK_SH * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_strip) { ESP_LOGW(TAG, "lcd: no memory"); return; }
    spi_bus_config_t bus = { .mosi_io_num = PIN_MOSI, .miso_io_num = -1, .sclk_io_num = PIN_SCLK,
                             .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = STICK_W * STICK_SH * 2 + 16 };
    spi_device_interface_config_t dev = { .clock_speed_hz = LCD_HZ, .mode = 0, .spics_io_num = PIN_CS, .queue_size = 1 };
    if (spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK ||
        spi_bus_add_device(LCD_HOST, &dev, &s_dev) != ESP_OK) {
        ESP_LOGW(TAG, "lcd didn't take its setup");
        free(s_strip); s_strip = NULL;
        return;
    }

    ledc_timer_config_t tc = { .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT,
                               .timer_num = LEDC_TIMER_2, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK };
    ledc_channel_config_t cc = { .gpio_num = PIN_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_2,
                                 .timer_sel = LEDC_TIMER_2, .duty = 0 };
    if (ledc_timer_config(&tc) != ESP_OK || ledc_channel_config(&cc) != ESP_OK) ESP_LOGW(TAG, "lcd: backlight PWM failed");

    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
    cmd(0x01, NULL, 0);                         // software reset
    vTaskDelay(pdMS_TO_TICKS(150));
    cmd(0x11, NULL, 0);                         // sleep out
    vTaskDelay(pdMS_TO_TICKS(120));
    const uint8_t colmod = 0x55;
    cmd(0x3A, &colmod, 1);                      // 16 bits per pixel
    orient();
    cmd(0x21, NULL, 0);                         // this panel needs inversion on
    cmd(0x13, NULL, 0);                         // normal display

    s_t0 = now_ms();
    if (xTaskCreate(stick_task, "wd_lcd", 4096, NULL, 1, &s_task) != pdPASS) { s_task = NULL; return; }
    ESP_LOGI(TAG, "lcd: %s 240x135 ST7789 running (screen off after %us)", s_hw->name, (unsigned)s_timeout_s);
}

bool stick_running(void) { return s_task != NULL; }
const char *stick_size(void) { return s_task ? "240x135" : ""; }

void stick_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police) {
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

void stick_set_stealth(bool on) { s_stealth = on; }

void stick_command(const char *arg, void (*out)(const char *fmt, ...)) {
    while (*arg == ' ') arg++;
    if (!s_task) { out("no StickS3 screen on this board"); return; }
    if (!strncmp(arg, "timeout", 7)) {
        const char *v = arg + 7;
        while (*v == ' ') v++;
        if (*v) {
            int s = atoi(v);
            if (s < 0 || s > 3600) { out("stick timeout 0-3600 (seconds, 0 = always on)"); return; }
            if (s) s_timeout_prev = (uint16_t)s;
            s_timeout_s = (uint16_t)s;
            settings_save();
            s_wake_req = true;
        }
        out("stick timeout %us%s", (unsigned)s_timeout_s, s_timeout_s ? "" : " (always on)");
        return;
    }
    if (!strncmp(arg, "bright", 6)) {
        const char *v = arg + 6;
        while (*v == ' ') v++;
        if (*v) {
            int p = atoi(v);
            if (p < 10 || p > 100) { out("stick bright 10-100"); return; }
            s_bright = (uint8_t)(p * 255 / 100);
            settings_save();
            s_wake_req = true;
        }
        out("stick bright %u%%", (unsigned)(s_bright * 100 + 127) / 255);
        return;
    }
    if (!strncmp(arg, "lowbatt", 7)) {
        const char *v = arg + 7;
        while (*v == ' ') v++;
        if (*v) {
            int mv = !strcmp(v, "off") ? 0 : atoi(v);
            if (mv && (mv < 3200 || mv > 3800)) { out("stick lowbatt 3200-3800 (mV) | off"); return; }
            s_lowbatt_mv = (uint16_t)mv;
            settings_save();
        }
        if (s_lowbatt_mv) out("stick lowbatt %u mV: powers off below it for %us (not while charging)", (unsigned)s_lowbatt_mv, LOWBATT_HOLD_MS / 1000);
        else out("stick lowbatt off: never powers itself off");
        return;
    }
    if (!strcmp(arg, "flip")) { s_flip = !s_flip; settings_save(); s_flip_req = true; out("stick flip %s", s_flip ? "on" : "off"); return; }
    if (!strcmp(arg, "wake")) { s_wake_req = true; out("stick wake"); return; }
    int pct = s_batt_pct, mv = s_batt_mv;
    char lowbuf[16];
    if (s_lowbatt_mv) snprintf(lowbuf, sizeof(lowbuf), "%u mV", (unsigned)s_lowbatt_mv);
    else strcpy(lowbuf, "off");
    out("%s screen 240x135  ·  off after %us%s  ·  bright %u%%  ·  flip %s  ·  battery %d%% (%d mV)%s  ·  low-battery off %s  ·  %lu BT devices",
        s_hw->name, (unsigned)s_timeout_s, s_timeout_s ? "" : " (always on)", (unsigned)(s_bright * 100 + 127) / 255,
        s_flip ? "on" : "off", pct, mv, s_charging ? " charging" : "", lowbuf, (unsigned long)bt_unique());
    out("  stick timeout <s> | stick bright <10-100> | stick lowbatt <mV>|off | stick flip | stick wake");
    out(IS_PM1 ? "  front key: wake / next page, hold 1 s: always on"
               : "  any key: wake / next page  ·  G0 key held 1 s: always on  ·  low battery: deep sleep (power switch to wake)");
}

#else   // not an ESP32-S3: no StickS3

#include "stick.h"
stick_model_t stick_probe(void) { return STICK_NONE; }
void stick_start(const char *version, stick_fill_fn fill) { (void)version; (void)fill; }
bool stick_running(void) { return false; }
const char *stick_size(void) { return ""; }
void stick_note_bt(const uint8_t mac[6]) { (void)mac; }
void stick_note_ap(uint8_t channel) { (void)channel; }
void stick_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police) { (void)label; (void)ms; (void)soft; (void)rgb; (void)police; }
void stick_set_stealth(bool on) { (void)on; }
bool stick_battery(int *pct, int *mv, bool *charging) { (void)pct; (void)mv; (void)charging; return false; }
void stick_command(const char *arg, void (*out)(const char *fmt, ...)) { (void)arg; (void)out; }

#endif
