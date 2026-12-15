# Martini WardriveESP — M5Stack StickS3 + Cardputer ADV

WardriveESP 1.7.12 with a screen. One image for both boards: it detects which one it's on at boot. It links to
Wardrive Go and scans like any WardriveESP board.

![Screens](https://raw.githubusercontent.com/TheJamesMartini/Martini-Wardrive-ESP/main/wardriveesp-martini/docs/previews/sticks3-cardputer-adv-all.png)

**On screen (240x135):** a dashboard with the mode and channel, phone link and battery, the scan count (unique
Wi-Fi APs, or Bluetooth devices in BT mode), what's in range now, a 2.4 GHz channel activity graph and uptime;
a system page; update progress. The screen turns off after 10 s.

**Alerts from the app** (a Flock camera, say) wake the screen and flash for 2.5 s, then stay as a small tag on
the dashboard while the alert lasts. The same alert again within a minute updates the tag without flashing.

**Battery:** a LOW BATTERY warning at 3.60 V. Below 3.45 V for 30 s it powers off (StickS3) or goes into deep
sleep (Cardputer ADV), never while charging.

## Controls

| | StickS3 | Cardputer ADV |
|---|---|---|
| Wake / next page | Front key | Any key |
| Previous page | Side key | — |
| Always on (toggle) | Hold front key 1 s | Hold G0 1 s |

Settings from the app's console: `stick timeout <s>` (0 = always on), `stick bright <10-100>`,
`stick lowbatt <mV>|off`, `stick flip`.

## Notes

- **Cardputer ADV with M5Launcher:** this merged image replaces Launcher. To keep Launcher, put the app-only
  `Martini-WDG-CardputerADV.bin` from the source repo (`release-assets/`) on the SD card and install it from Launcher.
  Firmware updates from the app are refused on the Cardputer so they can't overwrite Launcher.
- **Firmware updates from Wardrive Go** install stock WardriveESP, which has no screen support for these boards.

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
