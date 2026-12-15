// WardriveESP — drawing primitives shared by the small color screens drawn a strip at a time (stick_draw.c 240x135,
// dongle_draw.c 160x80). Included, not compiled on its own: the includer defines W, H and SH (screen width, height,
// strip rows) first, so every helper stays static and the compiler keeps only what each screen uses.
// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "lcd_fonts.h"

#pragma GCC diagnostic ignored "-Wunused-function"   // each screen uses a different subset

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BLACK  RGB(0, 0, 0)
#define C_NAVY   RGB(8, 18, 34)
#define C_HEAD0  RGB(12, 28, 50)
#define C_HEAD1  RGB(4, 10, 20)
#define C_PANEL  RGB(14, 24, 38)
#define C_EDGE   RGB(34, 52, 76)
#define C_DIM    RGB(122, 142, 164)
#define C_WHITE  RGB(255, 255, 255)
#define C_CYAN   RGB(0, 229, 255)
#define C_MAG    RGB(255, 46, 214)
#define C_GREEN  RGB(60, 255, 140)
#define C_AMBER  RGB(255, 178, 36)
#define C_BLUE   RGB(86, 146, 255)
#define C_RED    RGB(255, 36, 60)

static uint16_t *s_px;
static int s_y0;

static inline uint16_t sw(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
static inline bool in_strip(int x, int y) { return (unsigned)x < (unsigned)W && y >= s_y0 && y < s_y0 + SH; }

static uint16_t mix(uint16_t a, uint16_t b, int t, int n) {   // a → b, step t of n
    if (n <= 0 || t <= 0) return a;
    if (t >= n) return b;
    int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31, br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ar + (br - ar) * t / n) << 11) | ((ag + (bg - ag) * t / n) << 5) | (ab + (bb - ab) * t / n));
}
static inline void blend(int x, int y, uint16_t c, int a) {   // a: 0-16
    if (!in_strip(x, y) || a <= 0) return;
    uint16_t *p = &s_px[(y - s_y0) * W + x];
    *p = a >= 16 ? sw(c) : sw(mix(sw(*p), c, a, 16));
}
static void fill(int x, int y, int w, int h, uint16_t c) {
    int y1 = y + h, x1 = x + w;
    if (y < s_y0) y = s_y0;
    if (y1 > s_y0 + SH) y1 = s_y0 + SH;
    if (x < 0) x = 0;
    if (x1 > W) x1 = W;
    uint16_t v = sw(c);
    for (int j = y; j < y1; j++) for (int i = x; i < x1; i++) s_px[(j - s_y0) * W + i] = v;
}
static void vgrad(int x, int y, int w, int h, uint16_t c1, uint16_t c2) {
    for (int j = 0; j < h; j++) if (y + j >= s_y0 && y + j < s_y0 + SH) fill(x, y + j, w, 1, mix(c1, c2, j, h - 1));
}
// Rounded rectangle, filled (`t` = 0) or outlined `t` px thick, with 4x4 supersampled corners.
static int rr_in(int px, int py, int x, int y, int w, int h, int r) {   // px, py in quarter pixels
    int cx = px < (x + r) * 4 ? (x + r) * 4 : px > (x + w - r) * 4 ? (x + w - r) * 4 : px;
    int cy = py < (y + r) * 4 ? (y + r) * 4 : py > (y + h - r) * 4 ? (y + h - r) * 4 : py;
    int dx = px - cx, dy = py - cy;
    return px >= x * 4 && px < (x + w) * 4 && py >= y * 4 && py < (y + h) * 4 && dx * dx + dy * dy <= r * r * 16;
}
static void rrect(int x, int y, int w, int h, int r, int t, uint16_t c, int a) {
    for (int j = y; j < y + h; j++) {
        if (j < s_y0 || j >= s_y0 + SH) continue;
        bool corner_row = j < y + r || j >= y + h - r || (t && (j < y + t + r || j >= y + h - t - r));
        for (int i = x; i < x + w; i++) {
            bool corner = corner_row && (i < x + r + t || i >= x + w - r - t);
            if (!corner && !t) { blend(i, j, c, a); continue; }
            if (!corner && t && i >= x + t && i < x + w - t && j >= y + t && j < y + h - t) continue;
            int n = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    int px = i * 4 + sx, py = j * 4 + sy;
                    bool in = rr_in(px, py, x, y, w, h, r);
                    if (in && t) in = !rr_in(px, py, x + t, y + t, w - 2 * t, h - 2 * t, r > t ? r - t : 0);
                    n += in;
                }
            if (n) blend(i, j, c, n * a / 16);
        }
    }
}

// ── text ──
static const lcd_glyph_t *glyph_of(const lcd_font_t *f, char c) {
    if ((uint8_t)c < f->first || (uint8_t)c > f->last) c = '?';
    if ((uint8_t)c < f->first || (uint8_t)c > f->last) return NULL;
    return &f->g[(uint8_t)c - f->first];
}
static int text_w(const lcd_font_t *f, const char *s) {
    int w = 0;
    for (; *s; s++) { const lcd_glyph_t *g = glyph_of(f, *s); if (g) w += g->adv; }
    return w;
}
// Text with its baseline at `base`.
static void text_a(const lcd_font_t *f, int x, int base, const char *s, uint16_t c, int a) {
    int top = base - f->ascent;
    bool bold = f == &font_small;   // its 1 px strokes read better doubled
    if (top + f->height <= s_y0 || top >= s_y0 + SH) return;
    for (; *s; s++) {
        const lcd_glyph_t *g = glyph_of(f, *s);
        if (!g) continue;
        int gy = top + g->yo, gx = x + g->xo;
        if (g->w && gy < s_y0 + SH && gy + g->h > s_y0) {
            int ra = s_y0 - gy > 0 ? s_y0 - gy : 0, rb = s_y0 + SH - gy < g->h ? s_y0 + SH - gy : g->h;
            for (int row = ra; row < rb; row++)
                for (int col = 0; col < g->w; col++) {
                    int k = row * g->w + col;
                    int v = (f->bits[g->off + k / 2] >> ((k & 1) ? 0 : 4)) & 15;
                    if (!v) continue;
                    blend(gx + col, gy + row, c, (v * a + 7) / 15);
                    if (bold) blend(gx + col + 1, gy + row, c, (v * a + 7) / 15);
                }
        }
        x += g->adv;
    }
}
static void text(const lcd_font_t *f, int x, int base, const char *s, uint16_t c) { text_a(f, x, base, s, c, 16); }
static void text_r(const lcd_font_t *f, int xr, int base, const char *s, uint16_t c) { text(f, xr - text_w(f, s), base, s, c); }
static void text_c(const lcd_font_t *f, int cx, int base, const char *s, uint16_t c) { text(f, cx - text_w(f, s) / 2, base, s, c); }

// "12,345", or "123K" past 99,999 (the digit fonts have no letters: the K is drawn apart).
static const char *count_str(char *b, size_t n, uint32_t v, bool *k) {
    *k = v > 99999;
    if (*k) v /= 1000;
    if (v >= 1000) snprintf(b, n, "%lu,%03lu", (unsigned long)(v / 1000), (unsigned long)(v % 1000));
    else snprintf(b, n, "%lu", (unsigned long)v);
    return b;
}
static void big_count(int x, int base, uint32_t v, uint16_t c) {
    char b[16];
    bool k;
    count_str(b, sizeof(b), v, &k);
    text(&font_num, x, base, b, c);
    if (k) text(&font_title, x + text_w(&font_num, b) + 2, base, "K", c);
}

static uint16_t mode_color(const char *m) {
    return !strcmp(m, "BT") ? C_BLUE : !strcmp(m, "CAP") ? C_MAG : !strcmp(m, "CSI") ? C_AMBER : C_CYAN;
}
static uint16_t rgb888(uint32_t v) { return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255); }

// The splash in the owner's colors (Martini): navy, sky blue, red and gold.
#define C_MNAVY  RGB(30, 36, 52)
#define C_MSKY   RGB(147, 210, 234)
#define C_MRED   RGB(190, 30, 45)
#define C_MGOLD  RGB(249, 183, 26)

static void fmt_dur(char *b, size_t n, uint32_t s) {
    unsigned long h = s / 3600, m = (s / 60) % 60, sec = s % 60;
    if (h >= 100) snprintf(b, n, "%luh %02lum", h, m);
    else snprintf(b, n, "%lu:%02lu:%02lu", h, m, sec);
}

// A right-aligned pill in the alert's color with its label, its text baseline at `base` (font_small): what stays on
// the dashboard after an alert's flash, for as long as the app says the alert lasts.
// Too wide for `max_w`: its first word ("FLOCK CAMERA" -> "FLOCK"), then cut short.
static void alert_tag(int xr, int base, const char *label, uint32_t rgb, int max_w) {
    uint16_t c = rgb ? rgb888(rgb) : C_RED;
    char b[24];
    snprintf(b, sizeof(b), "%s", label);
    if (text_w(&font_small, b) + 12 > max_w) { char *sp = strchr(b, ' '); if (sp) *sp = '\0'; }
    for (size_t n = strlen(b); n > 1 && text_w(&font_small, b) + 12 > max_w; ) b[--n] = '\0';
    int w = text_w(&font_small, b) + 12;
    rrect(xr - w, base - 12, w, 16, 5, 0, c, 16);
    text(&font_small, xr - w + 5, base, b, C_BLACK);
}
