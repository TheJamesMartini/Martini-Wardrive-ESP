# Martini WardriveESP

[WardriveESP](https://rocketgod.dev/WardriveESP) 1.7.12 by RocketGod, with screen support for four boards. It links
to Wardrive Go and scans like any WardriveESP board. Shared with RocketGod's permission.

| Board | Chip | Screen | Image |
|---|---|---|---|
| M5Stack StickS3 | ESP32-S3 | 240x135 | `martini-wardrive-s3` (merged) |
| M5Stack Cardputer ADV | ESP32-S3 | 240x135 | same image, or the app-only `.bin` for M5Launcher |
| LilyGO T-Dongle C5 | ESP32-C5 | 160x80 | `martini-wardrive-c5` (merged) |
| CYD (ESP32 Cheap Yellow Display) | ESP32 | 320x240 touch | `martini-wardrive-cyd` (merged) |

The StickS3 and Cardputer ADV share one image: it detects the board at boot. The CYD build also brings WardriveESP
to the original ESP32, which stock WardriveESP doesn't target.

![StickS3 / Cardputer ADV](wardriveesp-martini/docs/previews/sticks3-cardputer-adv-all.png)

![T-Dongle C5](wardriveesp-martini/docs/previews/tdongle-c5-all.png)

![CYD](wardriveesp-martini/docs/previews/cyd-all.png)

**Screens:** a dashboard (mode and channel, phone link, battery, unique Wi-Fi APs or Bluetooth devices, what's in
range now, a 2.4 GHz channel activity graph, uptime), a system page and update progress. The screen turns off after
10 s; a key press (or a tap, on the CYD) wakes it.

**Alerts from the app** (a Flock camera, say) wake the screen and flash for 2.5 s, then stay as a small tag on
the dashboard while the alert lasts. The same alert again within a minute updates the tag without flashing.

**Battery (StickS3, Cardputer ADV):** a LOW BATTERY warning at 3.60 V; below 3.45 V for 30 s it powers off
(StickS3) or deep-sleeps (Cardputer ADV).

**T-Dongle C5:** the LED is switched off; the microSD slot isn't used.

**CYD:** tested on ELEGOO's 2.8" ILI9341 (E32R28T); the ESP32-2432S028R shares its wiring. A tap wakes the screen
and turns pages, holding 1 s toggles "always on" (no touch calibration needed). The RGB LED and speaker stay off;
the SD slot isn't used. Bluetooth 4.2 is enough for the app link.

## Installing

- **Web flasher:** the WardriveESP community flasher, or Espressif's esptool-js: the merged image at `0x0`.
- **Cardputer ADV under M5Launcher:** copy `Martini-WDG-CardputerADV.bin` (app-only, in `release-assets/`) to the SD card
  and install it from Launcher. Don't use the merged image there: it replaces Launcher. Firmware updates from the
  app are refused on the Cardputer so they can't overwrite Launcher.
- **Firmware updates from Wardrive Go** install stock WardriveESP, which drops the screen support.

## Commands (the app's console)

- StickS3 / Cardputer ADV: `stick`, `stick timeout <s>` (0 = always on), `stick bright <10-100>`,
  `stick lowbatt <mV>|off`, `stick flip`, `stick wake`
- T-Dongle C5 / CYD: `display`, `display timeout <s>`, `display bright <10-100>`, `display flip`, `display wake`;
  CYD only: `display invert` (for CYDs whose screen shows colors inverted)
- Any board: `board <id>` picks the board by hand (`board m5sticks3`, `board m5_cardputer_adv`,
  `board lilygo_t_dongle_c5`, `board cyd`); `board auto` goes back to detection

## Building

ESP-IDF 5.5.6:

```
idf.py -B build -D SDKCONFIG=sdkconfig set-target esp32s3 && idf.py -B build -D SDKCONFIG=sdkconfig build
idf.py -B build_c5 -D SDKCONFIG=sdkconfig.c5 set-target esp32c5 && idf.py -B build_c5 -D SDKCONFIG=sdkconfig.c5 build
idf.py -B build_cyd -D SDKCONFIG=sdkconfig.cyd set-target esp32 && idf.py -B build_cyd -D SDKCONFIG=sdkconfig.cyd build
```

The screen code is `main/stick.c` + `main/stick_draw.c` (StickS3, Cardputer ADV) and `main/dongle.c` +
`main/dongle_draw.c` (T-Dongle C5) and `main/cyd.c` + `main/cyd_draw.c` (CYD); `sdkconfig.defaults.esp32` fits the
original ESP32. `tools/stick_preview.c`, `tools/dongle_preview.c` and `tools/cyd_preview.c` render the screens on a PC
(`docs/previews`). WardriveESP's own README is `README-WardriveESP.md`.

## Disclaimer

This is unofficial community firmware. It isn't made, tested or endorsed by the WardriveESP team, RocketGod,
M5Stack, LilyGO or ELEGOO. It's provided as-is, with no warranty, under the MIT license: you flash it at your own risk.

Use it only where and how the law allows. It passively logs the Wi-Fi and Bluetooth broadcasts around you; it
doesn't connect to, attack or disrupt any network. Capture mode records handshakes: use it only on networks you
own or have permission to test. Following local laws on radio, privacy and data collection is up to you.

## Credits and license

Built on [WardriveESP](https://rocketgod.dev/WardriveESP) by RocketGod (MIT), shared with his permission.
Screen support and changes by Martini (MIT). ESP-IDF © Espressif Systems (Apache-2.0). Fonts: Orbitron, Rajdhani
and Share Tech Mono (SIL Open Font License 1.1). Full license and notices are in the source repository.
