#include "ui.h"
#include <stdio.h>
#include <string.h>

Fonts F;

#include "cfg.h"
void app_animate(void);                              /* app.c: ask for another frame soon */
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

/* the sky is drawn once (bands, pixel clouds, pixel bubbles, grass) into a cached surface and blitted each frame; everything is on a 4px grid like the website */
static void bg_cloud(SDL_Surface *d, int cx, int cy, int w) {
    gfx_rect_alpha(d, cx * 4, cy * 4, w * 4, 16, 0xffffff, 217); gfx_rect_alpha(d, (cx + 3) * 4, (cy - 3) * 4, (w - 8) * 4, 12, 0xffffff, 217);
    gfx_rect_alpha(d, (cx + 8) * 4, (cy - 5) * 4, (w / 2) * 4, 8, 0xffffff, 217); gfx_rect_alpha(d, cx * 4, (cy + 4) * 4, w * 4, 4, 0xb4dcfa, 204);
}
static void bg_bubble(SDL_Surface *d, int bx, int by, int r) {
    for (int yy = -r; yy <= r; yy++) for (int xx = -r; xx <= r; xx++) {
        int d2 = xx * xx + yy * yy; if (d2 <= r * r && d2 > (r - 1) * (r - 1)) gfx_rect_alpha(d, (bx + xx) * 4, (by + yy) * 4, 4, 4, 0xffffff, 204);
    }
    gfx_rect_alpha(d, (bx - r / 2) * 4, (by - r / 2) * 4, 8, 4, 0xffffff, 255); gfx_rect_alpha(d, (bx - r / 2) * 4, (by - r / 2) * 4, 4, 8, 0xffffff, 255);
}
void ui_background(SDL_Surface *s) {
    gfx_selband(0, 0);
    static SDL_Surface *bg;
    if (!bg) {
        bg = SDL_CreateRGBSurface(SDL_SWSURFACE, SCR_W, SCR_H, 32, s->format->Rmask, s->format->Gmask, s->format->Bmask, 0);
        if (bg) {
            static const uint32_t sky[5] = { 0x38a8f0, 0x58b8f4, 0x7cc8f8, 0xa0d8fc, 0xc4e8fe };
            for (int i = 0; i < 5; i++) gfx_rect(bg, 0, i * 96, SCR_W, 96, sky[i]);
            static const int cl[][3] = { { 10, 14, 30 }, { 70, 8, 22 }, { 118, 26, 34 }, { 40, 52, 24 }, { 98, 62, 30 } };
            for (unsigned i = 0; i < sizeof cl / sizeof *cl; i++) bg_cloud(bg, cl[i][0], cl[i][1], cl[i][2]);
            static const int bu[][3] = { { 6, 70, 5 }, { 14, 44, 4 }, { 148, 30, 6 }, { 136, 80, 4 }, { 82, 34, 3 }, { 60, 92, 5 }, { 120, 50, 3 }, { 28, 20, 3 }, { 100, 16, 4 } };
            for (unsigned i = 0; i < sizeof bu / sizeof *bu; i++) bg_bubble(bg, bu[i][0], bu[i][1], bu[i][2]);
            gfx_rect(bg, 0, SCR_H - 70, SCR_W, 70, C_GRASS);                          /* pixel grass strip */
            for (int x = 0; x < SCR_W; x += 32) gfx_rect(bg, x + 16, SCR_H - 70, 16, 14, 0x3fb83a);
        }
    }
    if (bg) SDL_BlitSurface(bg, NULL, s, NULL);
}

void ui_title(SDL_Surface *s, const char *left, const char *right) {
    gfx_rect(s, 0, 0, SCR_W, TITLE_H, C_TITLE); gfx_rect(s, 0, TITLE_H - 4, SCR_W, 4, C_INK);
    int ty = (TITLE_H - 4 - font_height(F.s20b)) / 2;
    text_draw_shadow(s, F.s20b, 12, ty, left, C_WHITE, C_INK);
    if (right && right[0]) text_draw(s, F.s16, SCR_W - 12 - text_width(F.s16, right), (TITLE_H - 4 - font_height(F.s16)) / 2, right, 0xbfe6ff);
}

/* battery: OnionOS's batmon writes the level to /tmp/percBat (the Miyoo has no power_supply); /sys/class/power_supply is the fallback.
 * Test override: MIYCHAT_BATTERY_DIR holding percBat (and optionally status). -1 = nothing reported. Re-read every 30 s. */
static int battery_read(int *charging) {
    static int pct = -2, chg = 0; static Uint32 at = 0;
    if (pct != -2 && SDL_GetTicks() - at < 30000) { *charging = chg; return pct; }
    at = SDL_GetTicks(); pct = -1; chg = 0;
    const char *ov = getenv("MIYCHAT_BATTERY_DIR"); char p[300], b[40];
    const char *d[] = { ov, "/tmp", "/sys/class/power_supply/battery", "/sys/class/power_supply/BAT0" };
    for (int i = 0; i < 4; i++) if (d[i]) {
        if (ov && i > 0) break;                                    /* tests look only where told */
        snprintf(p, sizeof p, "%s/%s", d[i], i < 2 ? "percBat" : "capacity"); FILE *f = fopen(p, "r"); if (!f) continue;
        int v = -1; if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); if (v < 0 || v > 100) continue;
        pct = v; snprintf(p, sizeof p, "%s/status", d[i]); f = fopen(p, "r");
        if (f) { if (fgets(b, sizeof b, f)) chg = !strncmp(b, "Charging", 8) || !strncmp(b, "Full", 4); fclose(f); }
        break;
    }
    *charging = chg; return pct;
}
/* WiFi bars 0..4 from /proc/net/wireless (signal level, dBm); -1 = no wireless interface. Test override: MIYCHAT_WIRELESS (file in the same format). Re-read every 10 s. */
static int wifi_read(void) {
    static int bars = -2; static Uint32 at = 0;
    if (bars != -2 && SDL_GetTicks() - at < 10000) return bars;
    at = SDL_GetTicks(); bars = -1;
    const char *path = getenv("MIYCHAT_WIRELESS"); FILE *f = fopen(path ? path : "/proc/net/wireless", "r"); if (!f) return bars;
    char line[200];
    while (fgets(line, sizeof line, f)) {
        char *c = strstr(line, "wlan0:"); if (!c) continue;
        double q = 0, lv = 0; int st = 0; if (sscanf(c + 6, "%x %lf %lf", &st, &q, &lv) < 3) break;
        bars = q <= 0 || lv >= 0 || lv <= -100 ? 0 : lv >= -55 ? 4 : lv >= -65 ? 3 : lv >= -75 ? 2 : lv >= -85 ? 1 : 0;
        break;
    }
    fclose(f); return bars;
}
/* title bar with WiFi bars + battery icon and % at the LEFT of the right-hand text */
void ui_title_bat(SDL_Surface *s, const char *left, const char *right) {
    ui_title(s, left, right);
    int chg, pct = battery_read(&chg), bars = wifi_read(); if (pct < 0 && bars < 0) return;
    int rw = right && right[0] ? text_width(F.s16, right) + 22 : 0, th = font_height(F.s16), cy = (TITLE_H - 4) / 2;
    int x = SCR_W - 12 - rw;                                       /* everything below grows to the left of this edge */
    if (pct >= 0) {
        char t[16]; snprintf(t, sizeof t, "%d%%", pct);
        x -= text_width(F.s16, t); text_draw(s, F.s16, x, cy - th / 2, t, pct <= 20 && !chg ? 0xffd0cc : C_WHITE);
        int bx = x - 14 - 40;                                       /* cell 40 wide incl. border, nub 4 */
        gfx_rect(s, bx, cy - 11, 38, 22, C_WHITE); gfx_rect(s, bx + 3, cy - 8, 32, 16, C_INK); gfx_rect(s, bx + 38, cy - 5, 4, 10, C_WHITE);
        int fw = 28 * pct / 100; if (pct > 0 && fw < 4) fw = 4;
        uint32_t col = chg ? 0x58e03a : pct <= 20 ? 0xff5a4d : 0x58e03a;
        for (int px = 0; px < fw; px += 7) gfx_rect(s, bx + 5 + px, cy - 6, (px + 5 < fw ? 5 : fw - px), 12, col);
        if (chg) { gfx_rect(s, bx + 17, cy - 8, 4, 8, C_WHITE); gfx_rect(s, bx + 15, cy - 1, 6, 3, C_WHITE); gfx_rect(s, bx + 17, cy + 1, 4, 7, C_WHITE); }
        x = bx;
    }
    if (bars >= 0) {
        static const int H[4] = { 5, 9, 13, 18 }; int wx = x - 14 - 26;
        for (int k = 0; k < 4; k++) gfx_rect(s, wx + k * 7, cy + 9 - H[k], 5, H[k], k < bars ? (bars == 1 ? 0xff5a4d : C_WHITE) : 0x0b3a6b);
    }
}

/* spec "KEY|Label;KEY|Label|Short": when the full labels are wider than the screen, the short ones (if given) are used, then the gaps shrink */
static int hints_width(const char *spec, int use_short, int gap) {
    char buf[256]; snprintf(buf, sizeof buf, "%s", spec); int x = 12;
    for (char *item = strtok(buf, ";"); item; item = strtok(NULL, ";")) {
        char *bar = strchr(item, '|'); if (!bar) continue; *bar = 0; char *label = bar + 1, *sh = strchr(label, '|');
        if (sh) { *sh++ = 0; if (use_short) label = sh; }
        int kw = text_width(F.s16b, item) + 10; if (kw < 22) kw = 22;
        x += kw + (label[0] ? 5 + text_width(F.s16, label) + gap : 4);
    }
    return x - gap;
}
void ui_hints(SDL_Surface *s, const char *spec) {
    gfx_rect(s, 0, SCR_H - HINTS_H, SCR_W, HINTS_H, C_GRASS); gfx_rect(s, 0, SCR_H - HINTS_H, SCR_W, 4, C_INK);
    int x = 12, cy = SCR_H - HINTS_H + 4 + (HINTS_H - 4) / 2, gap = 16, use_short = 0;
    if (hints_width(spec, 0, gap) > SCR_W - 6) use_short = 1;
    if (hints_width(spec, use_short, gap) > SCR_W - 6) gap = 8;
    char buf[256]; snprintf(buf, sizeof buf, "%s", spec);
    for (char *item = strtok(buf, ";"); item; item = strtok(NULL, ";")) {
        char *bar = strchr(item, '|'); if (!bar) continue; *bar = 0;
        const char *key = item; char *label = bar + 1, *sh = strchr(label, '|'); if (sh) { *sh++ = 0; if (use_short) label = sh; }
        int kw = text_width(F.s16b, key) + 10; if (kw < 22) kw = 22;
        gfx_box(s, x, cy - 11, kw, 22, 3, C_INK, C_WHITE, 0);
        text_draw(s, F.s16b, x + (kw - text_width(F.s16b, key)) / 2, cy - 11 + (22 - font_height(F.s16b)) / 2 + 1, key, C_INK);
        if (!label[0]) { x += kw + 4; continue; }
        x += kw + 5;
        text_draw_shadow(s, F.s16, x, cy - font_height(F.s16) / 2, label, C_WHITE, C_INK);
        x += text_width(F.s16, label) + gap;
    }
}

void ui_actionbar(SDL_Surface *s, const char *const *labels, const char *const *tags, int n, int sel) {
    const int M = 12, GAP = 10; int w = (SCR_W - 2 * M - GAP * (n - 1)) / n;
    for (int i = 0; i < n; i++) {
        int x = M + i * (w + GAP), on = i == sel;
        if (on) gfx_box(s, x - 4, BAR_Y - 4, w + 8, BAR_H + 8, 3, 0xffdf4d, 0xffdf4d, 0);                  /* focus ring */
        int dim = labels[i][0] == '~';                                                                   /* greyed out: nothing to open */
        gfx_box(s, x, BAR_Y, w, BAR_H, 3, C_INK, dim ? 0xc9d6df : C_WHITE, 3); if (on) gfx_rect(s, x + 8, BAR_Y + 7, w - 16, BAR_H - 14, C_SELBAR);
        char full[48], shrt[48]; snprintf(full, sizeof full, "%s", labels[i] + dim); shrt[0] = 0;
        char *bar = strchr(full, '|'); if (bar) { *bar = 0; snprintf(shrt, sizeof shrt, "%s", bar + 1); }
        int tagw = 0, room = w - 16;                                                                     /* the tag hangs on the corner: the label keeps the whole button */
        const char *t = full; if (text_width(F.s20b, t) > room && shrt[0]) t = shrt;
        const Font *bf = F.s20b; if (text_width(bf, t) > room) bf = F.s16b;                              /* a long label gets the smaller font before it would be cut with ".." */
        char fit[48]; ui_fit(bf, t, room, fit, sizeof fit);
        int tw = text_width(bf, fit), tx = x + (w - tw - tagw) / 2, ty = BAR_Y + (BAR_H - font_height(bf)) / 2;
        text_draw(s, bf, tx, ty, fit, on ? C_WHITE : dim ? 0x78a0b8 : C_INK);
        if (tags && tags[i]) ui_badge(s, x + w - 4, BAR_Y - 14, tags[i]);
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

#include "avatars.h"
int ui_avatar_count(void) { return AV_COUNT; }
const char *ui_avatar_name(int i) { return i >= 1 && i <= AV_COUNT ? AV_NAME[i - 1] : ""; }
void ui_avatar(SDL_Surface *s, int x, int y, int size, int icon, int bg, const char *name) {
    int fr = 3, in = size - 2 * fr;                 /* sizes 54 and 102 hold the 48 pixel pictures at a whole number of screen pixels per picture pixel */ if (bg < 1 || bg > AV_BGS) bg = 1;
    gfx_rect(s, x, y, size, size, C_INK);
    if (icon < 1 || icon > AV_COUNT) {                                   /* no picture: a colour picked from the name, with its first letter */
        unsigned h = 0; for (const char *p = name ? name : ""; *p; p++) h = h * 31 + (unsigned char)*p;
        gfx_rect(s, x + fr, y + fr, in, in, AV_BG[h % AV_BGS]);
        char t[2] = { name && name[0] ? (char)((name[0] >= 'a' && name[0] <= 'z') ? name[0] - 32 : name[0]) : '?', 0 };
        const Font *f = size >= 54 ? F.s24b : F.s16b; text_draw(s, f, x + (size - text_width(f, t)) / 2, y + (size - font_height(f)) / 2, t, C_INK); return;
    }
    gfx_rect(s, x + fr, y + fr, in, in, AV_BG[bg - 1]);
    int n = AV_SIZE[icon - 1]; const char *px = AV_ROWS[icon - 1]; unsigned bgc = AV_BG[bg - 1];
    for (int dy = 0; dy < in; dy++) for (int dx = 0; dx < in; dx++) {                /* the picture, scaled to the box: each pixel is the average of the picture pixels it covers */
        int sx0 = dx * n / in, sx1 = ((dx + 1) * n + in - 1) / in, sy0 = dy * n / in, sy1 = ((dy + 1) * n + in - 1) / in; if (sx1 <= sx0) sx1 = sx0 + 1; if (sy1 <= sy0) sy1 = sy0 + 1;
        int r = 0, g = 0, b = 0, c = 0, solid = 0;
        for (int yy = sy0; yy < sy1 && yy < n; yy++) for (int xx = sx0; xx < sx1 && xx < n; xx++) {
            char ch = px[yy * n + xx]; unsigned col = ch == '.' ? bgc : AV_PAL[(unsigned char)ch & 127]; solid += ch != '.';
            r += (col >> 16) & 255; g += (col >> 8) & 255; b += col & 255; c++;
        }
        if (solid && c) gfx_rect(s, x + fr + dx, y + fr + dy, 1, 1, ((r / c) << 16) | ((g / c) << 8) | (b / c));
    }
}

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


/* A title that does not fit scrolls: wait, glide to the end, wait, start again. The clock restarts when the text changes (new selection). */
void ui_marquee(SDL_Surface *s, const Font *f, int x, int y, int w, const char *text, uint32_t color) {
    static char last[300]; static unsigned t0 = 0;
    int tw = text_width(f, text);
    if (tw <= w) { text_draw(s, f, x, y, text, color); return; }
    if (strncmp(last, text, sizeof last - 1)) { snprintf(last, sizeof last, "%s", text); t0 = SDL_GetTicks(); }
    const unsigned hold = 900, speed = 55;                          /* ms to wait at each end; pixels per second */
    unsigned travel = (unsigned)(tw - w + 6), glide = travel * 1000 / speed, cycle = hold + glide + hold, ph = (SDL_GetTicks() - t0) % cycle;
    unsigned off = ph < hold ? 0 : ph < hold + glide ? (ph - hold) * speed / 1000 : travel;
    SDL_Rect old, clip = { (Sint16)x, (Sint16)(y - 2), (Uint16)w, (Uint16)(font_height(f) + 4) };
    SDL_GetClipRect(s, &old); SDL_SetClipRect(s, &clip);
    text_draw(s, f, x - (int)off, y, text, color);
    SDL_SetClipRect(s, &old);
    app_animate();
}
