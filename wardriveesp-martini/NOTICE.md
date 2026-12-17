# Notice

WardriveESP is original software under the MIT license. It contains no GhostESP source code; its BLE UUIDs, frame
layout and `WD:AP` line format match GhostESP's GhostLink bridge for interoperability only.

Third-party: ESP-IDF (NimBLE, esp_wifi), Apache-2.0, © Espressif Systems.

Fonts on the color screen (`main/lcd_fonts.h`, glyph bitmaps rasterized by `tools/fonts/gen.py`), each under the SIL
Open Font License 1.1 (full texts in `tools/fonts/`): Orbitron © 2018 The Orbitron Project Authors; Rajdhani © 2014
Indian Type Foundry; Share Tech Mono © 2012 Carrois Type Design, Ralph du Carrois.

## Martini changes

Screen support and changes by Martini (MIT), built on WardriveESP 1.7.12 with RocketGod's permission: the M5Stack
StickS3 and Cardputer ADV screens (`main/stick.c`, `main/stick_draw.c`), the LilyGO T-Dongle-C5 screen
(`main/dongle.c`, `main/dongle_draw.c`), the CYD screen and touch (`main/cyd.c`, `main/cyd_draw.c`) with the
original-ESP32 build settings (`sdkconfig.defaults.esp32`), shared drawing (`main/gfx_prims.inc`) and the splash lettering
(`main/stick_fonts.h`, Orbitron, SIL Open Font License 1.1, rasterized by `tools/fonts/gen.py <dir> <out> stick`).
Board facts from M5Stack's M5GFX, M5Unified and M5Cardputer (MIT), LilyGO's T-Dongle-C5 repository and the
E32R28T (ELEGOO / LCDWIKI) specification.
