// WardriveESP — what the LilyGO T-Dongle-C5's 160x80 screen draws, one strip at a time. Plain C with no ESP-IDF calls,
// so the same code renders the panel and a bench preview on a PC (tools/dongle_preview.c).
// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "stick.h"   // stick_status_t: the same state, filled by the same function

#define DONGLE_W  160
#define DONGLE_H  80
#define DONGLE_SH 16                        // rows per strip: 5 strips, 5 KB of DMA buffer
#define DONGLE_STRIPS (DONGLE_H / DONGLE_SH)
#define DONGLE_CH 13                        // 2.4 GHz channels 1-13 on the activity graph

enum { DONGLE_PAGE_DASH = 0, DONGLE_PAGE_SYS, DONGLE_PAGES };

typedef struct {
    stick_status_t st;
    uint32_t now;
    uint32_t uptime_s;
    int page;
    bool splash;
    uint32_t fresh;                         // Wi-Fi APs new to the session in the last 10 s
    uint32_t bt_session;                    // unique Bluetooth devices since boot (BT mode's count)
    uint8_t act[DONGLE_CH];                 // channel activity, 0-250 (index 0 = channel 1)
    bool alerting, alert_on;
    bool alert_tag;                         // the flash is over but the alert lasts: a tag on the dashboard
    char alert[16];
    char alert_sub[24];
    uint32_t alert_rgb;
    bool alert_police;
    char toast[24];
    const char *version;
} dongle_frame_t;

void dongle_draw_strip(uint16_t *strip, int y0, const dongle_frame_t *f);
