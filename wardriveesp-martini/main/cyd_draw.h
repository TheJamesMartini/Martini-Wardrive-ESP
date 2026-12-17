// WardriveESP — what the CYD's (ESP32 "Cheap Yellow Display") 2.8" 320x240 screen draws, one strip at a time. Plain C
// with no ESP-IDF calls, so the same code renders the panel and a bench preview on a PC (tools/cyd_preview.c).
// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "stick.h"   // stick_status_t: the same state, filled by the same function

#define CYD_W  320
#define CYD_H  240
#define CYD_SH 16                       // rows per strip: 15 strips, 10 KB of DMA buffer
#define CYD_STRIPS (CYD_H / CYD_SH)
#define CYD_CH 13                       // 2.4 GHz channels 1-13 on the activity graph

enum { CYD_PAGE_DASH = 0, CYD_PAGE_SYS, CYD_PAGES };

typedef struct {
    stick_status_t st;
    uint32_t now;
    uint32_t uptime_s;
    int page;
    bool splash;
    uint32_t fresh;                     // Wi-Fi APs new to the session in the last 10 s
    uint32_t bt_session;                // unique Bluetooth devices since boot (BT mode's count)
    uint8_t act[CYD_CH];                // channel activity, 0-250 (index 0 = channel 1)
    bool alerting, alert_on;            // the short full-screen flash, and its blink phase
    bool alert_tag;                     // the flash is over but the alert lasts: a tag on the dashboard
    char alert[16];
    char alert_sub[24];
    uint32_t alert_rgb;
    bool alert_police;
    char toast[24];
    const char *version;
} cyd_frame_t;

void cyd_draw_strip(uint16_t *strip, int y0, const cyd_frame_t *f);
