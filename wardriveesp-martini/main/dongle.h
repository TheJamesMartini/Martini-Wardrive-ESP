// WardriveESP — LilyGO T-Dongle-C5: its 0.96" 80x160 ST7735 screen, shown landscape (160x80), its BOOT key and its
// APA102 LED (kept dark). Only driven once dongle_probe() has read the panel's ID on the dongle's own pins, after every
// other ESP32-C5 board's probe came up empty; `board lilygo_t_dongle_c5` stands in for an ID that won't read.
//
// Same screens and keys as the StickS3 (stick.h), cut down for 160x80: a live dashboard (the mode's count, channel
// activity), a system page, alerts and update progress. Off after a few seconds; the BOOT key wakes it, flips pages
// while it's on, and held for a second toggles "always on". `display ...` changes the settings.
// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "stick.h"   // stick_status_t, stick_fill_fn

/// True when this is a T-Dongle-C5: its pull-up pattern (SD CS 23, MOSI 2 and SCLK 6 pulled up, panel CS 10 not), or
/// its ST7735 answering the ID read on MOSI 2 / SCK 6 / CS 10 / DC 3, or `stored` says it is one. Only tries when
/// GPIO 10 or 23 reads pulled up. Leaves the bus open on success, releases every pin otherwise.
bool dongle_probe(bool stored);
/// Turns the LED off, sets up the panel and its backlight, then runs the screen and the key on a low-priority task.
void dongle_start(const char *version, stick_fill_fn fill);
bool dongle_running(void);
/// "160x80" while the screen runs, else "".
const char *dongle_size(void);
void dongle_note_ap(uint8_t channel);
void dongle_note_bt(const uint8_t mac[6]);
void dongle_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police);
void dongle_set_stealth(bool on);
/// `display` command: status, `display timeout <s>`, `display bright <10-100>`, `display flip`, `display wake`.
void dongle_command(const char *arg, void (*out)(const char *fmt, ...));
