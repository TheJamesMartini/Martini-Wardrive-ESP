// WardriveESP — the CYD's 320x240 screens: splash, stats dashboard, system page, alerts and firmware updates, drawn
// into one strip of rows at a time (cyd_draw.h). The StickS3's screens, given room: a bigger count and channel graph.
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <string.h>
#include "cyd_draw.h"
#include "stick_fonts.h"

#define W  CYD_W
#define H  CYD_H
#define SH CYD_SH

#include "gfx_prims.inc"

static void background(void) { vgrad(0, s_y0, W, SH, mix(C_NAVY, C_BLACK, s_y0, H), mix(C_NAVY, C_BLACK, s_y0 + SH - 1, H)); }

// The count in the biggest digits that fit `w` (no separators in the digit fonts), thousands with a K past that.
static void count_fit(int x, int base, int w, uint32_t v, uint16_t c) {
    char b[16];
    snprintf(b, sizeof(b), "%lu", (unsigned long)v);
    if (text_w(&font_huge, b) <= w) { text(&font_huge, x, base, b, c); return; }
    if (text_w(&font_big, b) <= w) { text(&font_big, x, base, b, c); return; }
    snprintf(b, sizeof(b), "%lu", (unsigned long)(v / 1000));
    text(&font_big, x, base, b, c);
    text(&font_head, x + text_w(&font_big, b) + 3, base, "K", c);
}

static void header(const cyd_frame_t *f) {
    const stick_status_t *st = &f->st;
    vgrad(0, 0, W, 30, C_HEAD0, C_HEAD1);
    fill(0, 30, W, 1, C_EDGE);
    char m[16];
    if (st->scanning && st->channel && strcmp(st->mode, "BT")) snprintf(m, sizeof(m), "%s CH%u", st->mode, st->channel);
    else snprintf(m, sizeof(m), "%s", st->scanning ? st->mode : "IDLE");
    int mw = text_w(&font_title, m) + 16;
    rrect(6, 4, mw, 22, 7, 0, st->scanning ? mode_color(st->mode) : C_EDGE, 16);
    text(&font_title, 14, 21, m, st->scanning ? C_BLACK : C_DIM);
    const char *l = st->ble ? "PHONE" : st->usb ? "USB" : "WAITING";
    uint16_t lc = st->ble || st->usb ? C_GREEN : C_AMBER;
    bool dot = st->ble || st->usb || ((f->now / 500) & 1);
    int lx = 6 + mw + 12;
    rrect(lx, 11, 8, 8, 4, 0, lc, dot ? 16 : 4);
    text(&font_mid, lx + 14, 22, l, lc);
    if (st->ble && st->link_s) {
        char d[20];
        fmt_dur(d, sizeof(d), st->link_s);
        text_r(&font_mid, W - 8, 22, d, C_DIM);
    }
}

static void panel(int x, int y, int w, int h, uint16_t accent) {
    rrect(x, y, w, h, 8, 0, C_PANEL, 16);
    rrect(x, y, w, h, 8, 1, C_EDGE, 16);
    fill(x + 8, y, w - 16, 2, accent);
}

static void channels(const cyd_frame_t *f, int x, int y, int w, int h) {
    const stick_status_t *st = &f->st;
    int bw = 5, gap = (w - CYD_CH * bw) / (CYD_CH - 1), x0 = x + (w - (CYD_CH * bw + (CYD_CH - 1) * gap)) / 2;
    uint16_t hot = mode_color(st->mode);
    for (int i = 0; i < CYD_CH; i++) {
        int bx = x0 + i * (bw + gap), a = f->act[i];
        int bh = 2 + (h - 2) * (a > 250 ? 250 : a) / 250;
        bool cur = st->scanning && st->channel == i + 1;
        fill(bx, y, bw, h, C_HEAD1);
        vgrad(bx, y + h - bh, bw, bh, cur ? C_WHITE : mix(C_BLUE, C_CYAN, a, 250), cur ? hot : C_EDGE);
        if (cur) fill(bx, y + h + 2, bw, 2, hot);
    }
    static const struct { uint8_t ch; const char *s; } L[] = { { 1, "1" }, { 6, "6" }, { 11, "11" } };
    for (size_t i = 0; i < sizeof(L) / sizeof(L[0]); i++)
        text_c(&font_small, x0 + (L[i].ch - 1) * (bw + gap) + bw / 2, y + h + 16, L[i].s, C_DIM);
}

static void dashboard(const cyd_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[32];
    bool bt = !strcmp(st->mode, "BT");
    uint16_t accent = bt ? C_BLUE : C_CYAN;
    header(f);
    // the mode's count
    panel(6, 38, 190, 126, accent);
    text(&font_title, 16, 60, bt ? "BLUETOOTH" : "WI-FI APS", C_DIM);
    count_fit(14, 122, 174, bt ? f->bt_session : st->aps_session, accent);
    text(&font_small, 16, 152, bt ? "LAST" : "NOW", C_DIM);
    snprintf(b, sizeof(b), "%lu", (unsigned long)(bt ? st->bt_window : st->aps_live));
    text(&font_mid, bt ? 52 : 46, 154, b, C_WHITE);
    if (!bt && f->fresh) {
        snprintf(b, sizeof(b), "+%lu NEW", (unsigned long)f->fresh);
        text_r(&font_mid, 186, 154, b, C_GREEN);
    }
    // channel activity
    panel(202, 38, 112, 126, C_EDGE);
    text(&font_small, 212, 58, "CHANNELS", C_DIM);
    channels(f, 210, 72, 96, 62);
    // footer: uptime, then this run's count, captures (capture mode) or the alert's tag
    text(&font_small, 8, 192, "UP", C_DIM);
    fmt_dur(b, sizeof(b), f->uptime_s);
    text(&font_med, 32, 195, b, C_WHITE);
    if (f->alert_tag) alert_tag(W - 8, 191, f->alert, f->alert_rgb, 150);
    else if (!strcmp(st->mode, "CAP")) {
        snprintf(b, sizeof(b), "HS %lu  PMKID %lu", (unsigned long)st->hs, (unsigned long)st->pmkid);
        text_r(&font_mid, W - 8, 194, b, C_MAG);
    } else if (!bt) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)st->aps_run);
        int vw = text_w(&font_med, b);
        text_r(&font_med, W - 8, 195, b, C_WHITE);
        text_r(&font_small, W - 14 - vw, 192, "THIS RUN", C_DIM);
    }
    fill(8, 210, W - 16, 1, C_PANEL);
    text_c(&font_small, W / 2, 230, "TAP: NEXT PAGE   HOLD 1 S: ALWAYS ON", C_EDGE);
}

static void row(int y, const char *label, const char *value, uint16_t c) {
    text(&font_title, 12, y, label, C_DIM);
    text_r(&font_med, W - 12, y + 2, value, c);
    fill(12, y + 9, W - 24, 1, C_PANEL);
}

static void system_page(const cyd_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[40], d[20];
    header(f);
    fmt_dur(d, sizeof(d), f->uptime_s);
    row(62, "UPTIME", d, C_WHITE);
    if (st->ble) {
        fmt_dur(d, sizeof(d), st->link_s);
        snprintf(b, sizeof(b), "PHONE  %s", d);   // never the app's nickname: it can be a real name
        row(94, "LINK", b, C_GREEN);
    } else row(94, "LINK", st->usb ? "USB" : "WAITING", st->usb ? C_GREEN : C_AMBER);
    snprintf(b, sizeof(b), "%lu KB  (LOW %lu)", (unsigned long)st->heap_kb, (unsigned long)st->heap_min_kb);
    row(126, "MEMORY", b, C_WHITE);
    snprintf(b, sizeof(b), "%lu", (unsigned long)st->aps_session);
    row(158, "WI-FI APS", b, C_CYAN);
    row(190, "BOARD", st->name[0] ? st->name : "WardriveESP", C_WHITE);
    snprintf(b, sizeof(b), "FIRMWARE  v%s", f->version ? f->version : "?");
    text_c(&font_small, W / 2, 230, b, C_DIM);
}

static void splash(const cyd_frame_t *f) {
    vgrad(0, s_y0, W, SH, mix(C_MNAVY, C_BLACK, s_y0, H), mix(C_MNAVY, C_BLACK, s_y0 + SH - 1, H));
    int nw = text_w(&font_stick_logo_lg, "MARTINI"), nx = (W - nw) / 2;
    text(&font_stick_logo_lg, nx + 3, 103, "MARTINI", C_MRED);   // offset shadow
    text(&font_stick_logo_lg, nx, 100, "MARTINI", C_WHITE);
    fill(nx, 114, nw, 3, C_MGOLD);
    text_c(&font_head, W / 2, 150, "WARDRIVE ESP", C_MSKY);
    char b[32];
    snprintf(b, sizeof(b), "CYD  v%s", f->version ? f->version : "?");
    text_c(&font_small, W / 2, 218, b, C_DIM);
}

static void alert(const cyd_frame_t *f) {
    uint16_t c = f->alert_rgb ? rgb888(f->alert_rgb) : C_RED;
    if (f->alert_police) c = ((f->now / 250) & 1) ? C_BLUE : C_RED;
    fill(0, 0, W, H, f->alert_on ? c : mix(c, C_BLACK, 3, 4));
    uint16_t fg = f->alert_on ? C_BLACK : C_WHITE;
    const lcd_font_t *lf = text_w(&font_head, f->alert) <= W - 16 ? &font_head : &font_title;
    text_c(lf, W / 2, 124, f->alert, fg);
    text_c(&font_mid, W / 2, 168, f->alert_sub, fg);
}

static void update(const cyd_frame_t *f) {
    const stick_status_t *st = &f->st;
    char b[32];
    text_c(&font_head, W / 2, 48, st->ota_installing ? "INSTALLING" : "FIRMWARE UPDATE", C_CYAN);
    snprintf(b, sizeof(b), "%u", st->ota_pct);
    int nw = text_w(&font_big, b);
    text(&font_big, W / 2 - (nw + 18) / 2, 118, b, C_WHITE);
    text(&font_head, W / 2 - (nw + 18) / 2 + nw + 3, 118, "%", C_WHITE);
    rrect(24, 136, W - 48, 16, 8, 1, C_EDGE, 16);
    int pw = (W - 52) * (st->ota_pct > 100 ? 100 : st->ota_pct) / 100;
    if (pw > 6) rrect(26, 138, pw, 12, 6, 0, C_CYAN, 16);
    snprintf(b, sizeof(b), "%lu / %lu KB", (unsigned long)st->ota_kb, (unsigned long)st->ota_total_kb);
    text_c(&font_mid, W / 2, 182, b, C_DIM);
    text_c(&font_title, W / 2, 212, "KEEP POWER ON", C_AMBER);
}

static void toast(const cyd_frame_t *f) {
    int tw = text_w(&font_mid, f->toast) + 28;
    rrect((W - tw) / 2, 100, tw, 34, 10, 0, C_HEAD0, 16);
    rrect((W - tw) / 2, 100, tw, 34, 10, 1, C_CYAN, 16);
    text_c(&font_mid, W / 2, 123, f->toast, C_WHITE);
}

void cyd_draw_strip(uint16_t *strip, int y0, const cyd_frame_t *f) {
    s_px = strip;
    s_y0 = y0;
    background();
    if (f->st.ota) update(f);
    else if (f->alerting) alert(f);
    else if (f->splash) splash(f);
    else if (f->page == CYD_PAGE_SYS) system_page(f);
    else dashboard(f);
    if (f->toast[0] && !f->st.ota) toast(f);
}
