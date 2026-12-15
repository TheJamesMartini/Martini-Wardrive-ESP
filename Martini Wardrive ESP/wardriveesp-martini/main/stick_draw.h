// WardriveESP — what the M5StickS3's 240x135 screen draws, one strip at a time. Plain C with no ESP-IDF calls, so the
// same code renders the panel and a bench preview on a PC (tools/stick_preview.c).
// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "stick.h"

#define STICK_W  240
#define STICK_H  135
#define STICK_SH 15                       // rows per strip: 9 strips, 7.2 KB of DMA buffer
#define STICK_STRIPS (STICK_H / STICK_SH)
#define STICK_CH 13                       // 2.4 GHz channels 1-13 on the activity graph

enum { STICK_PAGE_DASH = 0, STICK_PAGE_SYS, STICK_PAGES };

/// Everything one frame shows, gathered once so every strip of the frame agrees.
typedef struct {
    stick_status_t st;
    uint32_t now, t0;                     // ms
    uint32_t uptime_s;
    int page;
    bool splash;
    uint32_t fresh;                       // Wi-Fi APs new to the session in the last 10 s
    uint32_t bt_session;                  // unique Bluetooth devices since boot (BT mode's count)
    uint8_t act[STICK_CH];                // channel activity, 0-250 (index 0 = channel 1)
    int batt_pct, batt_mv;                // -1 / 0 = unknown
    bool charging;
    bool alerting, alert_on;              // banner showing, and its blink phase
    bool alert_tag;                         // the flash is over but the alert lasts: a tag on the dashboard
    char alert[16];
    char alert_sub[24];                   // the line under it ("ALERT FROM THE APP", battery notes)
    uint32_t alert_rgb;                   // the app's banner color (0 = the default red)
    bool alert_police;
    char toast[24];                       // a short note along the bottom ("" = none)
    const char *version;
    const char *model;                    // "M5STICKS3", "CARDPUTER ADV" (the splash)
} stick_frame_t;

/// Draw rows y0..y0+STICK_SH-1 of the frame into `strip` (STICK_W pixels a row, RGB565, byte-swapped for the wire).
void stick_draw_strip(uint16_t *strip, int y0, const stick_frame_t *f);
