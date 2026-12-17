// WardriveESP — the "Cheap Yellow Display" (CYD): an ESP32-WROOM-32 with a 2.8" 240x320 ILI9341 screen, shown
// landscape (320x240), and an XPT2046 resistive touch controller. ELEGOO's E32R28T and the common ESP32-2432S028R share
// the screen and touch wiring; only the ESP32 (original) build drives it.
//
// Same screens as the StickS3 (stick.h), given room: a live dashboard (the mode's count, channel activity), a system
// page, alerts and update progress. Off after a few seconds. Touch is read from the controller's pen-down line only:
// a tap wakes the screen and turns pages, holding 1 s toggles "always on". The RGB LED and the speaker amp are kept off.
// `display ...` changes the settings.
// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "stick.h"   // stick_status_t, stick_fill_fn

/// True on a CYD: the touch controller's pen-down line (GPIO 36) idles high on its pull-up. `stored` (picked by hand)
/// skips the check.
bool cyd_probe(bool stored);
/// Turns the LED and amp off, sets up the panel and its backlight, then runs the screen and touch on a low-priority task.
void cyd_start(const char *version, stick_fill_fn fill);
bool cyd_running(void);
/// "320x240" while the screen runs, else "".
const char *cyd_size(void);
void cyd_note_ap(uint8_t channel);
void cyd_note_bt(const uint8_t mac[6]);
void cyd_alert(const char *label, uint32_t ms, bool soft, uint32_t rgb, bool police);
void cyd_set_stealth(bool on);
/// `display` command: status, `display timeout <s>`, `display bright <10-100>`, `display flip`, `display invert`,
/// `display wake`.
void cyd_command(const char *arg, void (*out)(const char *fmt, ...));
