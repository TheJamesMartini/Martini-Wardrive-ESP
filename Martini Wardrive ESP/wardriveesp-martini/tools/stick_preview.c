// Bench preview of the 240x135 screens (M5Stack StickS3, Cardputer ADV): renders sample frames to raw RGB565 files,
// then tools/stick_preview.py turns them into PNGs.
// cc -I../main stick_preview.c ../main/stick_draw.c -o stick_preview && ./stick_preview out/
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>
#include "stick_draw.h"

static void dump(const char *dir, const char *name, const stick_frame_t *f) {
    static uint16_t strip[STICK_W * STICK_SH];
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.rgb565", dir, name);
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    for (int y = 0; y < STICK_H; y += STICK_SH) { stick_draw_strip(strip, y, f); fwrite(strip, 2, STICK_W * STICK_SH, fp); }
    fclose(fp);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    static const uint8_t ACT[STICK_CH] = { 180, 40, 30, 60, 90, 250, 120, 40, 70, 30, 210, 60, 10 };
    stick_frame_t f;
    memset(&f, 0, sizeof(f));
    f.version = "1.7.12+martini";
    f.model = "M5STICKS3";
    strcpy(f.st.name, "WardriveESP-3F2A");

    f.splash = true;
    dump(dir, "splash", &f);
    f.model = "CARDPUTER ADV";
    dump(dir, "splash_cardputer", &f);
    f.model = "M5STICKS3";
    f.splash = false;

    // a drive in progress, linked to the phone
    f.now = 1000;
    strcpy(f.st.mode, "WIFI");
    f.st.scanning = true; f.st.channel = 6; f.st.ble = true; f.st.link_s = 2 * 3600 + 14 * 60;
    f.st.aps_session = 1284; f.st.aps_live = 37; f.st.aps_run = 912; f.fresh = 4;
    f.bt_session = 356; f.uptime_s = 2 * 3600 + 23 * 60 + 45;
    f.st.heap_kb = 61; f.st.heap_min_kb = 44;
    f.batt_pct = 82; f.batt_mv = 3990;
    memcpy(f.act, ACT, sizeof(ACT));
    dump(dir, "dashboard", &f);

    strcpy(f.st.mode, "BT"); f.st.bt_window = 31; f.bt_session = 2471; f.fresh = 0;
    dump(dir, "dashboard_bt", &f);
    strcpy(f.st.mode, "WIFI"); f.fresh = 4;

    f.page = STICK_PAGE_SYS;
    dump(dir, "system", &f);
    f.page = STICK_PAGE_DASH;

    // a Flock camera alert: the short flash, then the tag it leaves on the dashboard
    strcpy(f.alert, "FLOCK CAMERA");
    strcpy(f.alert_sub, "ALERT FROM THE APP");
    f.alert_rgb = 0;   // the default red
    f.alerting = true; f.alert_on = true;
    dump(dir, "alert_flock", &f);
    f.alerting = false; f.alert_tag = true;
    dump(dir, "alert_tag", &f);
    f.alert_tag = false;

    strcpy(f.alert, "SHUTTING DOWN"); strcpy(f.alert_sub, "BATTERY TOO LOW");
    f.alerting = true; f.alert_on = true; f.batt_pct = 3; f.batt_mv = 3440;
    dump(dir, "battery_shutdown", &f);
    f.alerting = false; f.batt_pct = 82; f.batt_mv = 3990;

    strcpy(f.toast, "SCREEN ALWAYS ON");
    dump(dir, "always_on", &f);
    f.toast[0] = 0;

    f.st.ota = true; f.st.ota_pct = 42; f.st.ota_kb = 540; f.st.ota_total_kb = 1270;
    dump(dir, "update", &f);
    return 0;
}
