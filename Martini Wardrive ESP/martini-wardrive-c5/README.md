# Martini WardriveESP — LilyGO T-Dongle C5

WardriveESP 1.7.12 with the T-Dongle C5's screen. It links to Wardrive Go and scans like any WardriveESP board.

![Screens](https://raw.githubusercontent.com/TheJamesMartini/Martini-Wardrive-ESP/main/wardriveesp-martini/docs/previews/tdongle-c5-all.png)

**On screen (160x80):** a dashboard with the mode and channel, phone link, the scan count (unique Wi-Fi APs, or
Bluetooth devices in BT mode), what's in range now, a 2.4 GHz channel activity graph and uptime; a system page;
update progress. The screen turns off after 10 s. **The LED is switched off.**

**Alerts from the app** (a Flock camera, say) wake the screen and flash for 2.5 s, then stay as a small tag on
the dashboard while the alert lasts. The same alert again within a minute updates the tag without flashing.

## Controls

- **BOOT, short press:** wake the screen; when it's on, next page.
- **BOOT, hold 1 s:** toggle "always on".

Settings from the app's console: `display timeout <s>` (0 = always on), `display bright <10-100>`, `display flip`.

## Notes

- **Flashing:** hold BOOT while plugging it in if the flasher can't connect.
- **Screen stays dark?** Pick the board by hand: `board lilygo_t_dongle_c5`, then `reboot`.
- **The microSD slot isn't used** by this build.
- **Firmware updates from Wardrive Go** install stock WardriveESP, which has no screen support for this board.

## Disclaimer

This is unofficial community firmware. It isn't made, tested or endorsed by the WardriveESP team, RocketGod,
M5Stack or LilyGO. It's provided as-is, with no warranty, under the MIT license: you flash it at your own risk.

Use it only where and how the law allows. It passively logs the Wi-Fi and Bluetooth broadcasts around you; it
doesn't connect to, attack or disrupt any network. Capture mode records handshakes: use it only on networks you
own or have permission to test. Following local laws on radio, privacy and data collection is up to you.

## Credits and license

Built on [WardriveESP](https://rocketgod.dev/WardriveESP) by RocketGod (MIT), shared with his permission.
Screen support and changes by Martini (MIT). ESP-IDF © Espressif Systems (Apache-2.0). Fonts: Orbitron, Rajdhani
and Share Tech Mono (SIL Open Font License 1.1). Full license and notices are in the source repository.
