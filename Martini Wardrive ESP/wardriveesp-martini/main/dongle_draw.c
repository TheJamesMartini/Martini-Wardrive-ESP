// WardriveESP — the LilyGO T-Dongle-C5's 160x80 screens: splash, stats dashboard, system page, alerts and firmware
// updates, drawn into one strip of rows at a time (dongle_draw.h). The StickS3's screens, cut down to fit.
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <string.h>
#include "dongle_draw.h"
#include "stick_fonts.h"

#define W  DONGLE_W
#define H  DONGLE_H
#define SH DONGLE_SH

#include "gfx_prims.inc"

static void background(void) { vgrad(0, s_y0, W, SH, mix(C_NAVY, C_BLACK, s_y0, H), mix(C_NAVY, C_BLACK, s_y0 + SH - 1, H)); }

// The count as plain digits when it fits `w` (the digit font has no separators), else thousands with a K.
static void count_fit(int x, int base, int w, uint32_t v, uint16_t c) {
    char b[16];
    snprintf(b, sizeof(b), "%lu", (unsigned long)v);
    if (text_w(&font_num, b) <= w) { text(&font_num, x, base, b, c); return; }
    snprintf(b, sizeof(b), "%lu", (unsigned long)(v / 1000));
    text(&font_num, x, base, b, c);
    text(&font_title, x + text_w(&font_num, b) + 2, base, "K", c);
}

static void header(const dongle_frame_t *f) {
    const stick_status_t *st = &f->st;
    vgrad(0, 0, W, 16, C_HEAD0, C_HEAD1);
    fill(0, 16, W, 1, C_EDGE);
    char m[16];
    if (st->scanning && st->channel && strcmp(st->mode, "BT")) snprintf(m, sizeof(m), "%s %u", st->mode, st->channel);
    else snprintf(m, sizeof(m), "%s", st->scanning ? st->mode : "IDLE");
    int mw = text_w(&font_small, m) + 8;
    rrect(2, 1, mw, 14, 4, 0, st->scanning ? mode_color(st->mode) : C_EDGE, 16);
    text(&font_small, 6, 12, m, st->scanning ? C_BLACK : C_DIM);
    const char *l = st->ble ? "PHONE" : st->usb ? "USB" : "WAIT";
    uint16_t lc = st->ble || st->usb ? C_GREEN : C_AMBER;
    bool dot = st->ble || st->usb || ((f->now / 500) & 1);
    int lw = text_w(&font_small, l);
    text_r(&font_small, W - 3, 12, l, lc);
    rrect(W - 3 - lw - 9, 5, 6, 6, 3, 0, lc, dot ? 16 : 4);
}

static void channels(const dongle_frame_t *f, int x, int y, int w, int h) {
    const stick_status_t *st = &f->st;
    int bw = 3, gap = (w - DONGLE_CH * bw) / (DONGLE_CH - 1), x0 = x + (w - (DONGLE_CH * bw + (DONGLE_CH - 1) * gap)) / 2;
    uint16_t hot = mode_color(st->mode);
    for (int i = 0; i < DONGLE_CH; i++) {
        int bx = x0 + i * (bw + gap), a = f->act[i];
        int bh = 2 + (h - 2) * (a > 250 ? 250 : a) / 250;
        bool cur = st->scanning && st->channel == i + 1;
        fill(bx, y, bw, h, C_HEAD1);
        vgrad(bx, y + h - bh, bw, bh, cur ? C_WHITE : mix(C_BLUE, C_CYAN, a, 250), cur ? hot : C_EDGE);
        if (cur) fill(bx, y + h + 2, bw, 2, hot);
    }
}

static void dashboard(const dongle_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[32];
    bool bt = !strcmp(st->mode, "BT");
    uint16_t accent = bt ? C_BLUE : C_CYAN;
    header(f);
    // the mode's count
    text(&font_small, 3, 30, bt ? "BLUETOOTH" : "WI-FI APS", C_DIM);
    count_fit(2, 59, 96, bt ? f->bt_session : st->aps_session, accent);
    // channel activity
    channels(f, 100, 22, 57, 34);
    // footer: in range now (and new), then uptime
    fill(0, 63, W, 1, C_PANEL);
    snprintf(b, sizeof(b), "%lu", (unsigned long)(bt ? st->bt_window : st->aps_live));
    text(&font_small, 3, 77, bt ? "LAST" : "NOW", C_DIM);
    int lx = 3 + text_w(&font_small, bt ? "LAST" : "NOW") + 4;
    text(&font_small, lx, 77, b, C_WHITE);
    if (!bt && f->fresh) {
        char n[16];
        snprintf(n, sizeof(n), "+%lu", (unsigned long)f->fresh);
        text(&font_small, lx + text_w(&font_small, b) + 5, 77, n, C_GREEN);
    }
    int used = lx + text_w(&font_small, b) + 4;
    if (!bt && f->fresh) { char n[16]; snprintf(n, sizeof(n), "+%lu", (unsigned long)f->fresh); used += text_w(&font_small, n) + 5; }
    if (f->alert_tag) alert_tag(W - 3, 77, f->alert, f->alert_rgb, W - 3 - used);
    else {
        if (!strcmp(st->mode, "CAP")) snprintf(b, sizeof(b), "HS %lu PM %lu", (unsigned long)st->hs, (unsigned long)st->pmkid);
        else fmt_dur(b, sizeof(b), f->uptime_s);
        text_r(&font_small, W - 3, 77, b, strcmp(st->mode, "CAP") ? C_WHITE : C_MAG);
    }
}

static void row(int y, const char *label, const char *value, uint16_t c) {
    text(&font_small, 3, y, label, C_DIM);
    text_r(&font_small, W - 3, y, value, c);
}

static void system_page(const dongle_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[40], d[20];
    header(f);
    fmt_dur(d, sizeof(d), f->uptime_s);
    row(30, "UP", d, C_WHITE);
    if (st->ble) {
        fmt_dur(d, sizeof(d), st->link_s);
        snprintf(b, sizeof(b), "PHONE %s", d);   // never the app's nickname: it can be a real name
        row(45, "LINK", b, C_GREEN);
    } else row(45, "LINK", st->usb ? "USB" : "WAITING", st->usb ? C_GREEN : C_AMBER);
    snprintf(b, sizeof(b), "%lu KB (LOW %lu)", (unsigned long)st->heap_kb, (unsigned long)st->heap_min_kb);
    row(60, "MEM", b, C_WHITE);
    snprintf(b, sizeof(b), "v%s", f->version ? f->version : "?");
    row(76, "FW", b, C_DIM);
}

static void splash(const dongle_frame_t *f) {
    vgrad(0, s_y0, W, SH, mix(C_MNAVY, C_BLACK, s_y0, H), mix(C_MNAVY, C_BLACK, s_y0 + SH - 1, H));
    int nw = text_w(&font_stick_logo, "MARTINI"), nx = (W - nw) / 2;
    text(&font_stick_logo, nx + 2, 37, "MARTINI", C_MRED);
    text(&font_stick_logo, nx, 35, "MARTINI", C_WHITE);
    fill(nx, 43, nw, 2, C_MGOLD);
    text_c(&font_small, W / 2, 61, "WARDRIVE ESP", C_MSKY);
    char b[32];
    snprintf(b, sizeof(b), "v%s", f->version ? f->version : "?");
    text_c(&font_small, W / 2, 77, b, C_DIM);
}

static void alert(const dongle_frame_t *f) {
    uint16_t c = f->alert_rgb ? rgb888(f->alert_rgb) : C_RED;
    if (f->alert_police) c = ((f->now / 250) & 1) ? C_BLUE : C_RED;
    fill(0, 0, W, H, f->alert_on ? c : mix(c, C_BLACK, 3, 4));
    uint16_t fg = f->alert_on ? C_BLACK : C_WHITE;
    const lcd_font_t *lf = text_w(&font_head, f->alert) <= W - 6 ? &font_head : text_w(&font_title, f->alert) <= W - 6 ? &font_title : &font_small;
    text_c(lf, W / 2, 42, f->alert, fg);
    text_c(&font_small, W / 2, 66, f->alert_sub, fg);
}

static void update(const dongle_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[32];
    text_c(&font_small, W / 2, 13, st->ota_installing ? "INSTALLING" : "FIRMWARE UPDATE", C_CYAN);
    snprintf(b, sizeof(b), "%u%%", st->ota_pct);
    text_c(&font_head, W / 2, 40, b, C_WHITE);
    rrect(8, 47, W - 16, 10, 5, 1, C_EDGE, 16);
    int pw = (W - 20) * (st->ota_pct > 100 ? 100 : st->ota_pct) / 100;
    if (pw > 4) rrect(10, 49, pw, 6, 3, 0, C_CYAN, 16);
    snprintf(b, sizeof(b), "%lu/%lu KB", (unsigned long)st->ota_kb, (unsigned long)st->ota_total_kb);
    text_c(&font_small, W / 2, 75, b, C_DIM);
}

static void toast(const dongle_frame_t *f) {
    int tw = text_w(&font_small, f->toast) + 12;
    if (tw > W - 4) tw = W - 4;
    rrect((W - tw) / 2, 30, tw, 20, 6, 0, C_HEAD0, 16);
    rrect((W - tw) / 2, 30, tw, 20, 6, 1, C_CYAN, 16);
    text_c(&font_small, W / 2, 45, f->toast, C_WHITE);
}

void dongle_draw_strip(uint16_t *strip, int y0, const dongle_frame_t *f) {
    s_px = strip;
    s_y0 = y0;
    background();
    if (f->st.ota) update(f);
    else if (f->alerting) alert(f);
    else if (f->splash) splash(f);
    else if (f->page == DONGLE_PAGE_SYS) system_page(f);
    else dashboard(f);
    if (f->toast[0] && !f->st.ota) toast(f);
}
