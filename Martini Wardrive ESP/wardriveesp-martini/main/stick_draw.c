// WardriveESP — the M5StickS3's screens: splash, stats dashboard, system page, alerts and firmware updates, drawn into
// one strip of rows at a time (stick_draw.h). Same palette and fonts as the other color screens (lcd_draw.c).
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <string.h>
#include "stick_draw.h"
#include "stick_fonts.h"

#define W  STICK_W
#define H  STICK_H
#define SH STICK_SH

#include "gfx_prims.inc"

// ── pieces ──
static void background(void) { vgrad(0, s_y0, W, SH, mix(C_NAVY, C_BLACK, s_y0, H), mix(C_NAVY, C_BLACK, s_y0 + SH - 1, H)); }

static void battery(const stick_frame_t *f, int xr, int y) {
    if (f->batt_pct < 0) return;
    char b[16];
    snprintf(b, sizeof(b), "%d%%", f->batt_pct);
    uint16_t c = f->charging ? C_GREEN : f->batt_pct <= 15 ? C_RED : f->batt_pct <= 30 ? C_AMBER : C_WHITE;
    int bw = 20, bh = 10, bx = xr - bw - 2;
    rrect(bx, y, bw, bh, 2, 1, C_DIM, 16);
    fill(bx + bw, y + 3, 2, 4, C_DIM);
    int lw = (bw - 4) * (f->batt_pct > 100 ? 100 : f->batt_pct) / 100;
    if (lw > 0) fill(bx + 2, y + 2, lw, bh - 4, c);
    if (f->charging) text(&font_small, bx + 6, y + 9, "+", C_BLACK);
    text_r(&font_small, bx - 4, y + 10, b, c);
}

static void header(const stick_frame_t *f) {
    const stick_status_t *st = &f->st;
    vgrad(0, 0, W, 22, C_HEAD0, C_HEAD1);
    fill(0, 22, W, 1, C_EDGE);
    // mode pill: what the radio is doing
    char m[16];
    if (st->scanning && st->channel && strcmp(st->mode, "BT")) snprintf(m, sizeof(m), "%s CH%u", st->mode, st->channel);
    else snprintf(m, sizeof(m), "%s", st->scanning ? st->mode : "IDLE");
    int mw = text_w(&font_small, m) + 12;
    rrect(4, 3, mw, 16, 5, 0, st->scanning ? mode_color(st->mode) : C_EDGE, 16);
    text(&font_small, 10, 15, m, st->scanning ? C_BLACK : C_DIM);
    // link: who holds the board
    const char *l = st->ble ? "PHONE" : st->usb ? "USB" : "WAITING";
    uint16_t lc = st->ble || st->usb ? C_GREEN : C_AMBER;
    int lx = 4 + mw + 8;
    bool dot = st->ble || st->usb || ((f->now / 500) & 1);
    rrect(lx, 8, 6, 6, 3, 0, lc, dot ? 16 : 4);
    text(&font_small, lx + 10, 15, l, lc);
    battery(f, W - 4, 6);
}

static void panel(int x, int y, int w, int h, uint16_t accent) {
    rrect(x, y, w, h, 6, 0, C_PANEL, 16);
    rrect(x, y, w, h, 6, 1, C_EDGE, 16);
    fill(x + 6, y, w - 12, 2, accent);
}


// 2.4 GHz channel activity: one bar per channel, the one being scanned lit in the mode's color.
static void channels(const stick_frame_t *f, int x, int y, int w, int h) {
    const stick_status_t *st = &f->st;
    int bw = 5, gap = (w - STICK_CH * bw) / (STICK_CH - 1), x0 = x + (w - (STICK_CH * bw + (STICK_CH - 1) * gap)) / 2;
    uint16_t hot = mode_color(st->mode);
    for (int i = 0; i < STICK_CH; i++) {
        int bx = x0 + i * (bw + gap), a = f->act[i];
        int bh = 2 + (h - 2) * (a > 250 ? 250 : a) / 250;
        bool cur = st->scanning && st->channel == i + 1;
        fill(bx, y, bw, h, C_HEAD1);   // the empty track
        vgrad(bx, y + h - bh, bw, bh, cur ? C_WHITE : mix(C_BLUE, C_CYAN, a, 250), cur ? hot : C_EDGE);
        if (cur) fill(bx, y + h + 2, bw, 2, hot);
    }
    static const struct { uint8_t ch; const char *s; } L[] = { { 1, "1" }, { 6, "6" }, { 11, "11" } };
    for (size_t i = 0; i < sizeof(L) / sizeof(L[0]); i++)
        text_c(&font_small, x0 + (L[i].ch - 1) * (bw + gap) + bw / 2, y + h + 15, L[i].s, C_DIM);
}

static void dashboard(const stick_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[32];
    bool bt = !strcmp(st->mode, "BT");
    header(f);
    // the mode's count: Wi-Fi APs (Wi-Fi, capture) or Bluetooth devices (BT mode)
    uint16_t accent = bt ? C_BLUE : C_CYAN;
    panel(4, 27, 128, 72, accent);
    text(&font_small, 11, 43, bt ? "BLUETOOTH" : "WI-FI APS", C_DIM);
    big_count(10, 75, bt ? f->bt_session : st->aps_session, accent);
    text(&font_small, 11, 92, bt ? "LAST" : "NOW", C_DIM);
    snprintf(b, sizeof(b), "%lu", (unsigned long)(bt ? st->bt_window : st->aps_live));
    text(&font_small, bt ? 49 : 41, 92, b, C_WHITE);
    if (!bt && f->fresh) {
        snprintf(b, sizeof(b), "+%lu", (unsigned long)f->fresh);
        text_r(&font_small, 124, 92, b, C_GREEN);
    }
    // channel activity (Wi-Fi sightings; in BT mode it shows what was heard before, fading)
    panel(136, 27, 100, 72, C_EDGE);
    text(&font_small, 143, 43, "CHANNELS", C_DIM);
    channels(f, 142, 50, 88, 30);
    // footer: uptime, then captures (capture mode) or this run's count
    text(&font_small, 6, 124, "UP", C_DIM);
    fmt_dur(b, sizeof(b), f->uptime_s);
    text(&font_mid, 28, 126, b, C_WHITE);
    if (f->alert_tag) alert_tag(W - 6, 124, f->alert, f->alert_rgb, 130);
    else if (!strcmp(st->mode, "CAP")) {
        snprintf(b, sizeof(b), "HS %lu  PMKID %lu", (unsigned long)st->hs, (unsigned long)st->pmkid);
        text_r(&font_small, W - 6, 124, b, C_MAG);
    } else if (!bt) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)st->aps_run);
        int vw = text_w(&font_mid, b);
        text_r(&font_mid, W - 6, 126, b, C_WHITE);
        text_r(&font_small, W - 10 - vw, 124, "THIS RUN", C_DIM);
    }
}

static void row(int y, const char *label, const char *value, uint16_t c) {
    text(&font_small, 8, y, label, C_DIM);
    text_r(&font_mid, W - 8, y + 2, value, c);
    fill(8, y + 6, W - 16, 1, C_PANEL);
}

static void system_page(const stick_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[40], d[20];
    header(f);
    fmt_dur(d, sizeof(d), f->uptime_s);
    row(42, "UPTIME", d, C_WHITE);
    if (f->batt_pct >= 0) {
        snprintf(b, sizeof(b), "%d%%  %d.%02dV%s", f->batt_pct, f->batt_mv / 1000, (f->batt_mv % 1000) / 10,
                 f->charging ? "  CHG" : "");
        row(63, "BATTERY", b, f->charging ? C_GREEN : f->batt_pct <= 15 ? C_RED : C_WHITE);
    } else row(63, "BATTERY", "--", C_DIM);
    if (st->ble) {
        fmt_dur(d, sizeof(d), st->link_s);
        snprintf(b, sizeof(b), "PHONE %s", d);   // never the app's nickname: it can be a real name
        row(84, "LINK", b, C_GREEN);
    } else row(84, "LINK", st->usb ? "USB" : "WAITING", st->usb ? C_GREEN : C_AMBER);
    snprintf(b, sizeof(b), "%lu KB  (LOW %lu)", (unsigned long)st->heap_kb, (unsigned long)st->heap_min_kb);
    row(105, "MEMORY", b, C_WHITE);
    snprintf(b, sizeof(b), "%s  v%s", st->name[0] ? st->name : "WardriveESP", f->version ? f->version : "?");
    text_c(&font_small, W / 2, 129, b, C_DIM);
}

// The splash in the owner's colors: navy, sky blue, red and gold, on the name alone.

static void splash(const stick_frame_t *f) {
    vgrad(0, s_y0, W, SH, mix(C_MNAVY, C_BLACK, s_y0, H), mix(C_MNAVY, C_BLACK, s_y0 + SH - 1, H));
    int nw = text_w(&font_stick_logo, "MARTINI"), nx = (W - nw) / 2;
    text(&font_stick_logo, nx + 2, 62, "MARTINI", C_MRED);   // offset shadow
    text(&font_stick_logo, nx, 60, "MARTINI", C_WHITE);
    fill(nx, 70, nw, 2, C_MGOLD);
    text_c(&font_title, W / 2, 94, "WARDRIVE ESP", C_MSKY);
    char b[32];
    snprintf(b, sizeof(b), "%s  v%s", f->model ? f->model : "M5STICKS3", f->version ? f->version : "?");
    text_c(&font_small, W / 2, 124, b, C_DIM);
}

static void alert(const stick_frame_t *f) {
    uint16_t c = f->alert_rgb ? rgb888(f->alert_rgb) : C_RED;
    if (f->alert_police) c = ((f->now / 250) & 1) ? C_BLUE : C_RED;
    uint16_t bg = f->alert_on ? c : mix(c, C_BLACK, 3, 4);
    fill(0, 0, W, H, bg);
    uint16_t fg = f->alert_on ? C_BLACK : C_WHITE;
    const lcd_font_t *lf = text_w(&font_head, f->alert) <= W - 12 ? &font_head : &font_title;
    text_c(lf, W / 2, 76, f->alert, fg);
    text_c(&font_small, W / 2, 112, f->alert_sub, fg);
}

static void update(const stick_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[32];
    text_c(&font_title, W / 2, 30, st->ota_installing ? "INSTALLING" : "FIRMWARE UPDATE", C_CYAN);
    snprintf(b, sizeof(b), "%u", st->ota_pct);
    int nw = text_w(&font_num, b);
    text(&font_num, W / 2 - (nw + 14) / 2, 72, b, C_WHITE);
    text(&font_title, W / 2 - (nw + 14) / 2 + nw + 2, 72, "%", C_WHITE);
    rrect(20, 84, W - 40, 12, 6, 1, C_EDGE, 16);
    int pw = (W - 44) * (st->ota_pct > 100 ? 100 : st->ota_pct) / 100;
    if (pw > 4) rrect(22, 86, pw, 8, 4, 0, C_CYAN, 16);
    snprintf(b, sizeof(b), "%lu / %lu KB", (unsigned long)st->ota_kb, (unsigned long)st->ota_total_kb);
    text_c(&font_small, W / 2, 114, b, C_DIM);
    text_c(&font_small, W / 2, 130, "KEEP POWER ON", C_AMBER);
}

static void toast(const stick_frame_t *f) {
    int tw = text_w(&font_small, f->toast) + 20;
    rrect((W - tw) / 2, 52, tw, 24, 8, 0, C_HEAD0, 16);
    rrect((W - tw) / 2, 52, tw, 24, 8, 1, C_CYAN, 16);
    text_c(&font_small, W / 2, 69, f->toast, C_WHITE);
}

void stick_draw_strip(uint16_t *strip, int y0, const stick_frame_t *f) {
    s_px = strip;
    s_y0 = y0;
    background();
    if (f->st.ota) update(f);
    else if (f->alerting) alert(f);
    else if (f->splash) splash(f);
    else if (f->page == STICK_PAGE_SYS) system_page(f);
    else dashboard(f);
    if (f->toast[0] && !f->st.ota) toast(f);
}
