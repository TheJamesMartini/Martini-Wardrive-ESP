// Bench preview of the LilyGO T-Dongle-C5's 160x80 screens: renders sample frames to raw RGB565 files, then
// tools/stick_preview.py <dir> 160 80 <names...> turns them into PNGs.
// cc -I../main dongle_preview.c ../main/dongle_draw.c -o dongle_preview && ./dongle_preview out/
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>
#include "dongle_draw.h"

static void dump(const char *dir, const char *name, const dongle_frame_t *f) {
    static uint16_t strip[DONGLE_W * DONGLE_SH];
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.rgb565", dir, name);
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    for (int y = 0; y < DONGLE_H; y += DONGLE_SH) { dongle_draw_strip(strip, y, f); fwrite(strip, 2, DONGLE_W * DONGLE_SH, fp); }
    fclose(fp);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    static const uint8_t ACT[DONGLE_CH] = { 180, 40, 30, 60, 90, 250, 120, 40, 70, 30, 210, 60, 10 };
    dongle_frame_t f;
    memset(&f, 0, sizeof(f));
    f.version = "1.7.12+martini";
    strcpy(f.st.name, "WardriveESP-3F2A");

    f.splash = true;
    dump(dir, "splash", &f);
    f.splash = false;

    f.now = 1000;
    strcpy(f.st.mode, "WIFI");
    f.st.scanning = true; f.st.channel = 6; f.st.ble = true; f.st.link_s = 2 * 3600 + 14 * 60;
    f.st.aps_session = 1284; f.st.aps_live = 37; f.st.aps_run = 912; f.fresh = 4;
    f.uptime_s = 2 * 3600 + 23 * 60 + 45;
    f.st.heap_kb = 61; f.st.heap_min_kb = 44;
    memcpy(f.act, ACT, sizeof(ACT));
    dump(dir, "dashboard", &f);

    strcpy(f.st.mode, "BT"); f.bt_session = 2471; f.st.bt_window = 31; f.fresh = 0;
    dump(dir, "dashboard_bt", &f);
    strcpy(f.st.mode, "WIFI"); f.fresh = 4;

    f.page = DONGLE_PAGE_SYS;
    dump(dir, "system", &f);
    f.page = DONGLE_PAGE_DASH;

    strcpy(f.alert, "FLOCK CAMERA");
    strcpy(f.alert_sub, "ALERT FROM THE APP");
    f.alert_rgb = 0;
    f.alerting = true; f.alert_on = true;
    dump(dir, "alert_flock", &f);
    f.alerting = false; f.alert_tag = true;
    dump(dir, "alert_tag", &f);
    f.alert_tag = false;

    strcpy(f.toast, "SCREEN ALWAYS ON");
    dump(dir, "always_on", &f);
    f.toast[0] = 0;

    f.st.ota = true; f.st.ota_pct = 42; f.st.ota_kb = 540; f.st.ota_total_kb = 1270;
    dump(dir, "update", &f);
    return 0;
}
