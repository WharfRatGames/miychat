#include "gfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t w, h; int8_t xo, yo; uint8_t adv; uint32_t off; } Glyph;
struct Font { int size, weight, height, ascent; Glyph g[95]; uint8_t *pool; };
static Font g_fonts[8]; static int g_nfonts = 0;

static uint16_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

void fonts_reset(void) { g_nfonts = 0; }               /* (the old glyph data stays allocated: a few KB per switch) */

int fonts_load(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc(n); if (!d || fread(d, 1, n, f) != (size_t)n) { fclose(f); free(d); return -1; }
    fclose(f);
    if (n < 6 || memcmp(d, "MCF1", 4)) { free(d); return -2; }
    int count = rd16(d + 4); const uint8_t *p = d + 6;
    for (int i = 0; i < count && g_nfonts < 8; i++) {
        Font *F = &g_fonts[g_nfonts++];
        F->size = p[0]; F->weight = rd16(p + 1); F->height = p[3]; F->ascent = p[4]; p += 5;
        for (int k = 0; k < 95; k++, p += 9) {
            F->g[k].w = p[0]; F->g[k].h = p[1]; F->g[k].xo = (int8_t)p[2]; F->g[k].yo = (int8_t)p[3];
            F->g[k].adv = p[4]; F->g[k].off = rd32(p + 5);
        }
        uint32_t pl = rd32(p); p += 4;
        F->pool = malloc(pl); memcpy(F->pool, p, pl); p += pl;
    }
    free(d); return 0;
}

Font *font_get(int size, int weight) {
    for (int i = 0; i < g_nfonts; i++) if (g_fonts[i].size == size && g_fonts[i].weight == weight) return &g_fonts[i];
    return NULL;
}
int font_height(const Font *f) { return f->height; }

/* decode one UTF-8 char into a glyph index (ASCII only; everything else is '?'), advance the pointer */
static int next_glyph(const unsigned char **p) {
    unsigned c = *(*p)++;
    if (c >= 32 && c < 127) return c - 32;
    if (c >= 0xC0) { while ((**p & 0xC0) == 0x80) (*p)++; return '?' - 32; }
    return -1;                                                  /* control char or stray continuation byte */
}

static void blend(SDL_Surface *s, int x, int y, uint32_t rgb, int a) {
    if (x < s->clip_rect.x || y < s->clip_rect.y || x >= s->clip_rect.x + s->clip_rect.w || y >= s->clip_rect.y + s->clip_rect.h) return;   /* text honours SDL_SetClipRect */
    uint32_t *d = (uint32_t *)((uint8_t *)s->pixels + y * s->pitch + x * 4); uint8_t R, G, B; SDL_GetRGB(*d, s->format, &R, &G, &B);
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    *d = SDL_MapRGB(s->format, (R * (255 - a) + r * a) / 255, (G * (255 - a) + g * a) / 255, (B * (255 - a) + b * a) / 255);
}

int text_width(const Font *f, const char *s) {
    int w = 0; const unsigned char *p = (const unsigned char *)s;
    while (*p) { int g = next_glyph(&p); if (g >= 0) w += f->g[g].adv; }
    return w;
}

static uint32_t map(SDL_Surface *s, uint32_t rgb) { return SDL_MapRGB(s->format, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }

static void put(SDL_Surface *s, int x, int y, uint32_t px) {
    if (x < s->clip_rect.x || y < s->clip_rect.y || x >= s->clip_rect.x + s->clip_rect.w || y >= s->clip_rect.y + s->clip_rect.h) return;
    *(uint32_t *)((uint8_t *)s->pixels + y * s->pitch + x * 4) = px;
}

static int g_band0, g_band1;                                                 /* text with its top inside [g_band0, g_band1) sits on a dark blue selected row */
void gfx_selband(int y0, int y1) { g_band0 = y0; g_band1 = y1; }
static uint32_t on_blue(uint32_t c) {                                         /* the row colours that would vanish on the blue bar */
    switch (c) { case 0x10223a: return 0xffffff; case 0x3a5f80: return 0xcfe6fb; case 0xe2483d: return 0xffb3ad; case 0x1f8a2c: return 0xa9f0b4; case 0x2a9a2f: return 0xa9f0b4; default: return c; }
}
/* tests set MC_TEXTCHECK=file: every text that leaves the screen or is shortened is written there */
void text_check(const char *what, const char *text) {
    static const char *p; static int init; if (!init) { p = getenv("MC_TEXTCHECK"); init = 1; } if (!p) return;
    FILE *f = fopen(p, "a"); if (f) { fprintf(f, "%s\t%s\t%s\n", app_screen_name(), what, text); fclose(f); }
}
void text_draw(SDL_Surface *s, const Font *f, int x, int y, const char *text, uint32_t rgb) {
    if (s->w == 640 && (x + text_width(f, text) > s->w || y + font_height(f) > s->h)) text_check("off", text);
    if (y >= g_band0 && y < g_band1) rgb = on_blue(rgb);
    uint32_t px = map(s, rgb); const unsigned char *p = (const unsigned char *)text;
    if (SDL_MUSTLOCK(s)) SDL_LockSurface(s);
    while (*p) {
        int gi = next_glyph(&p); if (gi < 0) continue;
        const Glyph *g = &f->g[gi]; const uint8_t *bm = f->pool + g->off;
        for (int gy = 0; gy < g->h; gy++)
            for (int gx = 0; gx < g->w; gx++)
                { int a = bm[gy * g->w + gx]; if (!a) continue; int X = x + g->xo + gx, Y = y + f->ascent + g->yo + gy;
                  if (a >= 250) put(s, X, Y, px); else blend(s, X, Y, rgb, a); }      /* smooth fonts carry partial coverage */
        x += g->adv;
    }
    if (SDL_MUSTLOCK(s)) SDL_UnlockSurface(s);
}

void text_draw_shadow(SDL_Surface *s, const Font *f, int x, int y, const char *t, uint32_t rgb, uint32_t shadow) {
    text_draw(s, f, x + 2, y + 2, t, shadow); text_draw(s, f, x, y, t, rgb);
}

/* word-wrap into lines (each < 256 bytes); long words are split */
int text_wrap(const Font *f, const char *text, int max_w, char lines[][256], int max_lines) {
    int n = 0; char cur[256] = ""; const char *p = text;
    while (*p && n < max_lines) {
        char word[128]; int wl = 0;
        while (*p == ' ') p++;
        while (*p && *p != ' ' && wl < 120) word[wl++] = *p++;
        word[wl] = 0; if (!wl) break;
        char trial[256]; snprintf(trial, sizeof trial, "%s%s%s", cur, cur[0] ? " " : "", word);
        if (text_width(f, trial) <= max_w || !cur[0]) {
            if (text_width(f, trial) > max_w) {                 /* a single word wider than the box: cut it */
                int k = (int)strlen(word); while (k > 1) { word[k] = 0; if (text_width(f, word) <= max_w) break; k--; }
                snprintf(lines[n++], 256, "%s", word); cur[0] = 0; continue;
            }
            snprintf(cur, sizeof cur, "%s", trial);
        } else { snprintf(lines[n++], 256, "%s", cur); snprintf(cur, sizeof cur, "%s", word); }
    }
    if (cur[0] && n < max_lines) snprintf(lines[n++], 256, "%s", cur);
    return n;
}

void gfx_rect(SDL_Surface *s, int x, int y, int w, int h, uint32_t rgb) {
    SDL_Rect r = { x, y, w, h }; SDL_FillRect(s, &r, map(s, rgb));
}

void gfx_rect_alpha(SDL_Surface *s, int x0, int y0, int w, int h, uint32_t rgb, int a) {
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    if (SDL_MUSTLOCK(s)) SDL_LockSurface(s);
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) {
        if (x < s->clip_rect.x || y < s->clip_rect.y || x >= s->clip_rect.x + s->clip_rect.w || y >= s->clip_rect.y + s->clip_rect.h) continue;
        uint32_t *p = (uint32_t *)((uint8_t *)s->pixels + y * s->pitch + x * 4); uint8_t R, G, B;
        SDL_GetRGB(*p, s->format, &R, &G, &B);
        *p = SDL_MapRGB(s->format, (R * (255 - a) + r * a) / 255, (G * (255 - a) + g * a) / 255, (B * (255 - a) + b * a) / 255);
    }
    if (SDL_MUSTLOCK(s)) SDL_UnlockSurface(s);
}

void gfx_box(SDL_Surface *s, int x, int y, int w, int h, int border, uint32_t brgb, uint32_t fill, int shadow) {
    if (shadow) { gfx_rect_alpha(s, x + shadow, y + h, w, shadow, 0x10223a, 115); gfx_rect_alpha(s, x + w, y + shadow, shadow, h - shadow, 0x10223a, 115); }
    gfx_rect(s, x, y, w, h, brgb);
    gfx_rect(s, x + border, y + border, w - 2 * border, h - 2 * border, fill);
}

void gfx_present(SDL_Surface *screen, SDL_Surface *back, int rot) {
    if (SDL_MUSTLOCK(screen)) SDL_LockSurface(screen);
    for (int y = 0; y < SCR_H; y++) {
        const uint32_t *src = (const uint32_t *)((uint8_t *)back->pixels + y * back->pitch);
        uint32_t *dst = (uint32_t *)((uint8_t *)screen->pixels + (rot ? SCR_H - 1 - y : y) * screen->pitch);
        if (!rot) memcpy(dst, src, SCR_W * 4); else for (int x = 0; x < SCR_W; x++) dst[SCR_W - 1 - x] = src[x];
    }
    if (SDL_MUSTLOCK(screen)) SDL_UnlockSurface(screen);
    SDL_Flip(screen);
}

int gfx_save_bmp(SDL_Surface *s, const char *path) { return SDL_SaveBMP(s, path); }
