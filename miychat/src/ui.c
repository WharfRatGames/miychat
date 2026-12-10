#include "ui.h"
#include <stdio.h>
#include <string.h>

Fonts F;

#include "cfg.h"
static char g_assets[300]; static struct { char name[32], label[40]; } g_fl[16]; static int g_nfl, g_cur = -1;

static void list_fonts(void) {
    char p[400]; snprintf(p, sizeof p, "%s/fonts/fonts.txt", g_assets); FILE *f = fopen(p, "r"); char ln[100]; g_nfl = 0;
    while (f && fgets(ln, sizeof ln, f) && g_nfl < 16) {
        ln[strcspn(ln, "\r\n")] = 0; char *bar = strchr(ln, '|'); if (!bar) continue; *bar = 0;
        snprintf(g_fl[g_nfl].name, sizeof g_fl[0].name, "%s", ln); snprintf(g_fl[g_nfl].label, sizeof g_fl[0].label, "%s", bar + 1); g_nfl++;
    }
    if (f) fclose(f);
}
int ui_font_count(void) { return g_nfl; }
const char *ui_font_name(int i) { return i >= 0 && i < g_nfl ? g_fl[i].name : ""; }
const char *ui_font_label(int i) { return i >= 0 && i < g_nfl ? g_fl[i].label : "Default"; }
int ui_font_current(void) { return g_cur < 0 ? 0 : g_cur; }

static int load_set(const char *path) {
    fonts_reset(); if (fonts_load(path)) return -1;
    F.s16 = font_get(16, 400); F.s16b = font_get(16, 700); F.s20 = font_get(20, 400); F.s20b = font_get(20, 700); F.s24b = font_get(24, 700);
    return (F.s16 && F.s16b && F.s20 && F.s20b && F.s24b) ? 0 : -3;
}

int ui_set_font(int i) {
    char p[400]; if (i < 0 || i >= g_nfl) return -1;
    snprintf(p, sizeof p, "%s/fonts/%s.dat", g_assets, g_fl[i].name); if (load_set(p)) return -1;
    g_cur = i; cfg_set_val("font", g_fl[i].name); return 0;
}

int ui_init(const char *assets) {
    char want[40], p[400]; snprintf(g_assets, sizeof g_assets, "%s", assets); list_fonts();
    cfg_get("font", want, sizeof want, "ShareTechMono");
    for (int i = 0; i < g_nfl; i++) if (!strcmp(g_fl[i].name, want)) { snprintf(p, sizeof p, "%s/fonts/%s.dat", g_assets, want); if (!load_set(p)) { g_cur = i; return 0; } }
    snprintf(p, sizeof p, "%s/fonts.dat", g_assets);                    /* old layout / missing font: the single fallback file */
    return load_set(p);
}

void ui_background(SDL_Surface *s) {
    static const uint32_t sky[5] = { 0x38a8f0, 0x58b8f4, 0x7cc8f8, 0xa0d8fc, 0xc4e8fe };
    for (int i = 0; i < 5; i++) gfx_rect(s, 0, i * 96, SCR_W, 96, sky[i]);
    gfx_rect(s, 0, SCR_H - 70, SCR_W, 70, C_GRASS);                              /* pixel grass strip */
    for (int x = 0; x < SCR_W; x += 32) gfx_rect(s, x + 16, SCR_H - 70, 16, 14, 0x3fb83a);
}

void ui_title(SDL_Surface *s, const char *left, const char *right) {
    gfx_rect(s, 0, 0, SCR_W, TITLE_H, C_TITLE); gfx_rect(s, 0, TITLE_H - 4, SCR_W, 4, C_INK);
    int ty = (TITLE_H - 4 - font_height(F.s20b)) / 2;
    text_draw_shadow(s, F.s20b, 12, ty, left, C_WHITE, C_INK);
    if (right && right[0]) text_draw(s, F.s16, SCR_W - 12 - text_width(F.s16, right), (TITLE_H - 4 - font_height(F.s16)) / 2, right, 0xbfe6ff);
}

void ui_hints(SDL_Surface *s, const char *spec) {
    gfx_rect(s, 0, SCR_H - HINTS_H, SCR_W, HINTS_H, C_GRASS); gfx_rect(s, 0, SCR_H - HINTS_H, SCR_W, 4, C_INK);
    int x = 12, cy = SCR_H - HINTS_H + 4 + (HINTS_H - 4) / 2;
    char buf[256]; snprintf(buf, sizeof buf, "%s", spec);
    for (char *item = strtok(buf, ";"); item; item = strtok(NULL, ";")) {
        char *bar = strchr(item, '|'); if (!bar) continue; *bar = 0;
        const char *key = item, *label = bar + 1;
        int kw = text_width(F.s16b, key) + 10; if (kw < 22) kw = 22;
        gfx_box(s, x, cy - 11, kw, 22, 3, C_INK, C_WHITE, 0);
        text_draw(s, F.s16b, x + (kw - text_width(F.s16b, key)) / 2, cy - 11 + (22 - font_height(F.s16b)) / 2 + 1, key, C_INK);
        if (!label[0]) { x += kw + 4; continue; }
        x += kw + 5;
        text_draw_shadow(s, F.s16, x, cy - font_height(F.s16) / 2, label, C_WHITE, C_INK);
        x += text_width(F.s16, label) + 16;
    }
}

void ui_actionbar(SDL_Surface *s, const char *const *labels, const char *const *tags, int n, int sel) {
    const int M = 12, GAP = 10; int w = (SCR_W - 2 * M - GAP * (n - 1)) / n;
    for (int i = 0; i < n; i++) {
        int x = M + i * (w + GAP), on = i == sel;
        if (on) gfx_box(s, x - 4, BAR_Y - 4, w + 8, BAR_H + 8, 3, C_WHITE, C_WHITE, 0);                  /* focus ring */
        int dim = labels[i][0] == '~';                                                                   /* greyed out: nothing to open */
        gfx_box(s, x, BAR_Y, w, BAR_H, 3, C_INK, on ? C_GREEN : dim ? 0x78a0b8 : C_BLUE, 3);
        char full[48], shrt[48]; snprintf(full, sizeof full, "%s", labels[i] + dim); shrt[0] = 0;
        char *bar = strchr(full, '|'); if (bar) { *bar = 0; snprintf(shrt, sizeof shrt, "%s", bar + 1); }
        int tagw = tags && tags[i] ? text_width(F.s16b, tags[i]) + 14 + 6 : 0, room = w - 16 - tagw;
        const char *t = full; if (text_width(F.s20b, t) > room && shrt[0]) t = shrt;
        char fit[48]; ui_fit(F.s20b, t, room, fit, sizeof fit);
        int tw = text_width(F.s20b, fit), tx = x + (w - tw - tagw) / 2, ty = BAR_Y + (BAR_H - font_height(F.s20b)) / 2;
        if (on) text_draw(s, F.s20b, tx, ty, fit, C_INK); else if (dim) text_draw(s, F.s20b, tx, ty, fit, 0xdce8f0); else text_draw_shadow(s, F.s20b, tx, ty, fit, C_WHITE, C_INK);
        if (tagw) ui_badge(s, tx + tw + tagw, BAR_Y + (BAR_H - 24) / 2, tags[i]);
    }
}

void ui_arrow(SDL_Surface *s, int cx, int cy, int up, int on) {          /* scroll arrow, 24 wide: lit when there is more in that direction */
    uint32_t fill = on ? C_WHITE : 0x6f9fc4;
    for (int i = 0; i < 12; i++) {
        int w = 2 + i * 2, y = up ? cy - 7 + i : cy + 7 - i;
        gfx_rect(s, cx - w / 2 - 2, y, w + 4, 1, C_INK); if (w > 2) gfx_rect(s, cx - w / 2, y, w, 1, fill);
    }
}
void ui_list_frame(SDL_Surface *s, int x, int y, int w, int h) { gfx_box(s, x, y, w, h, 3, C_INK, C_PANEL, 3); }

void ui_dot(SDL_Surface *s, int x, int y, int state) {
    uint32_t fill = state == 1 ? 0x3cd246 : state == 2 ? 0xfacd32 : 0xe2483d;
    const int R = 10;
    for (int dy = 0; dy < 2 * R; dy++) {                                 /* a filled circle with a dark outline, a pixel row at a time */
        int yy = 2 * dy - 2 * R + 1, w = R; while (w > 0 && (2 * w - 1) * (2 * w - 1) + yy * yy > 4 * R * R) w--;
        gfx_rect(s, x + R - w, y + dy, 2 * w, 1, C_INK);
        if (w > 3) gfx_rect(s, x + R - w + 3, y + dy, 2 * (w - 3), 1, fill);
    }
    gfx_rect(s, x + 6, y + 5, 3, 3, 0xffffff);                           /* small shine */
}

void ui_badge(SDL_Surface *s, int right_x, int y, const char *text) {
    int w = text_width(F.s16b, text) + 14;
    gfx_box(s, right_x - w, y, w, 24, 3, C_INK, C_RED, 0);
    text_draw(s, F.s16b, right_x - w + 7, y + (24 - font_height(F.s16b)) / 2, text, C_WHITE);
}

void ui_fit(const Font *f, const char *in, int max_w, char *out, int cap) {
    snprintf(out, cap, "%s", in);
    if (text_width(f, out) <= max_w) return;
    int n = (int)strlen(out);
    while (n > 0) {
        n--; while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80) n--;          /* don't cut a UTF-8 char in half */
        out[n] = 0; char t[300]; snprintf(t, sizeof t, "%s..", out);
        if (text_width(f, t) <= max_w) { snprintf(out, cap, "%s", t); return; }
    }
}

/* 7x6 pixel-art check mark; double = two overlapping ticks (delivered). Returns the width drawn. */
int ui_tick(SDL_Surface *s, int x, int y, int dbl, uint32_t rgb) {
    static const char *chk[6] = { "......#", ".....##", "#...##.", "##.##..", ".###...", "..#...." };
    for (int k = 0; k < (dbl ? 2 : 1); k++)
        for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) if (chk[r][c] == '#') gfx_rect(s, x + k * 16 + c * 2, y + r * 2, 2, 2, rgb);
    return dbl ? 30 : 14;
}

