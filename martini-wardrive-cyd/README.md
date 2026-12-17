# Martini WardriveESP — CYD (ESP32 2.8" touch display)

WardriveESP 1.7.12 on the original ESP32, with the CYD's touch screen. It links to Wardrive Go and scans like any
WardriveESP board. Tested on ELEGOO's 2.8" ILI9341 board (E32R28T); the common ESP32-2432S028R shares its wiring.

![Screens](https://raw.githubusercontent.com/TheJamesMartini/Martini-Wardrive-ESP/main/wardriveesp-martini/docs/previews/cyd-all.png)

**On screen (320x240):** a dashboard with the mode and channel, phone link and link time, the scan count (unique
Wi-Fi APs, or Bluetooth devices in BT mode), what's in range now, a 2.4 GHz channel activity graph, uptime and this
run's count; a system page; update progress. The screen turns off after 10 s. **The RGB LED and speaker stay off.**

**Alerts from the app** (a Flock camera, say) wake the screen and flash for 2.5 s, then stay as a small tag on
the dashboard while the alert lasts. The same alert again within a minute updates the tag without flashing.

## Controls

- **Tap anywhere:** wake the screen; when it's on, next page.
- **Hold 1 s:** toggle "always on".

No touch calibration needed. Settings from the app's console: `display timeout <s>` (0 = always on),
`display bright <10-100>`, `display flip`, `display invert`.

## Notes

- **Unofficial chip port:** stock WardriveESP targets the ESP32-S3, C3, C5 and C6. This build adds the original
  ESP32 (Bluetooth 4.2 is enough for the app link).
- **Screen stays dark?** Pick the board by hand: `board cyd`, then `reboot`.
- **Colors look like a negative?** Some CYD batches use a different screen chip: send `display invert`.
- **The SD slot isn't used** by this build.
- **Firmware updates from Wardrive Go** install stock WardriveESP, which has no build for this chip.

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
