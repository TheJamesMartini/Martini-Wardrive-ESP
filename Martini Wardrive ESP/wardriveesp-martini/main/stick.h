// WardriveESP — M5Stack StickS3 (M5StickS3): its 1.14" 135x240 ST7789P3 screen, shown landscape (240x135), the M5PM1
// power chip (battery, LCD power rail) and the two front/side keys. Only ever driven once stick_probe() has read the
// PM1's device ID on its own pulled-up I2C pair (G47/G48); every other S3 board never touches these pins.
//
// Screen: a live stats dashboard (the mode's count, plus a 2.4 GHz channel activity graph) and a system page. It turns itself off after a few seconds (backlight off, panel
// asleep) to save the battery; a short press of the front (M5) key wakes it, and while it is on, a short press flips
// pages. A long press (1 s) toggles "always on". Alerts from the app wake it (unless stealth is on).
// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// What the screen shows, filled by wardrive_bridge.c a few times a second while the screen is on.
typedef struct {
    char     mode[5];        // "WIFI", "CAP", "BT", "CSI"
    uint8_t  channel;        // channel being scanned (0 = none)
    bool     scanning;       // a scan task is running (a host holds the board)
    bool     ble, usb;       // who holds the board
    char     holder[17];     // the app's nickname ("" = didn't say)
    uint32_t link_s;         // how long the phone has been linked (0 = not linked)
    uint32_t aps_live;       // Wi-Fi APs heard in the last 20-30 s
    uint32_t aps_session;    // unique Wi-Fi APs since boot
    uint32_t aps_run;        // unique this run (since the board last linked or lost its host)
    uint32_t bt_window;      // Bluetooth devices heard in the last scan window (BT mode)
    uint32_t hs, pmkid, clients;   // capture mode counts
    uint32_t heap_kb, heap_min_kb;
    bool     ota, ota_installing;
    uint8_t  ota_pct;
    uint32_t ota_kb, ota_total_kb;
    char     name[24];       // what the board advertises as (WardriveESP-XXXX)
} stick_status_t;

typedef void (*stick_fill_fn)(stick_status_t *st);

typedef enum { STICK_NONE = 0, STICK_M5STICKS3, STICK_CARDPUTER_ADV } stick_model_t;
/// Which 240x135 board this is: a StickS3 (G47/G48 pulled up, an M5PM1 answering 0x6E with its ID), or a Cardputer
/// ADV (G8/G9 pulled up, its TCA8418 keyboard controller acknowledging 0x34). Leaves that I2C bus open on success, and
/// closes it (pins reset) otherwise.
stick_model_t stick_probe(void);
/// Powers the LCD rail, sets up the panel and its backlight, then runs the screen and keys on a low-priority task.
void stick_start(const char *version, stick_fill_fn fill);
bool stick_running(void);
/// "240x135" while the screen runs, else "".
const char *stick_size(void);
/// A Wi-Fi AP sighting on `channel`: the channel activity graph.
void stick_note_ap(uint8_t channel);
/// A Bluetooth device sighting (BT mode): unique count since boot.
void stick_note_bt(const uint8_t mac[6]);
/// Full-screen flashing banner for `ms` (0 ends it). `soft` banners never replace one already showing. Wakes the
/// screen unless stealth is on.
void stick_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police);
/// Stealth: the screen stays dark until the front key is pressed.
void stick_set_stealth(bool on);
/// Battery from the PM1 (cached, read every 10 s). False until the first good read.
bool stick_battery(int *pct, int *mv, bool *charging);
/// `stick` command: status, `stick timeout <s>` (0 = always on), `stick flip`, `stick wake`. Replies through `out`.
void stick_command(const char *arg, void (*out)(const char *fmt, ...));
