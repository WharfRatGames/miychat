#include "mon.h"
#include "ui.h"
#include "monicons.h"

int mon_dex(int gen, int species) {
    if (gen == 1) return species > 0 && species < 0xBF ? MON_G1DEX[species] : 0;
    return species >= 1 && species <= (gen == 2 ? 251 : MON_MAX) ? species : 0;
}
static uint32_t mix(uint32_t a, uint32_t b, int pct) {
    uint32_t r = 0; for (int k = 0; k < 24; k += 8) r |= (uint32_t)((((a >> k) & 255) * (100 - pct) + ((b >> k) & 255) * pct + 50) / 100) << k;
    return r;
}
/* colour of one of the 16x16 cells, -1 = empty; the markings are the ones of the mockup (tools/gen_mons.js picks the look so that no two species match) */
typedef struct { const uint8_t *m; uint32_t base, two, dark, light; int top; } Look;
static void look_init(Look *l, int dex) {
    static const int sh[8] = { 0, 38, -32, 62, -16, 20, -46, 50 };
    l->m = MON_ICON[dex - 1]; int p = sh[l->m[3] / 6 % 8]; l->base = mix(MON_COL[l->m[1]], p < 0 ? 0 : 0xffffff, p < 0 ? -p : p);
    l->two = l->m[2] != 255 ? MON_COL[l->m[2]] : mix(l->base, 0, 30); l->dark = mix(l->base, 0, 40); l->light = mix(l->base, 0xffffff, 60); l->top = 0;
}
static int64_t cell(Look *l, int i, int j) {
    int h = i < 15 - i ? i : 15 - i, mk = l->m[3] % 6; char ch = MON_BODY[l->m[0]][j][h];
    switch (ch) {
    case '.': return -1; case 'k': return C_INK; case 'd': return l->two; case 'l': return l->light; case 'e': return 0xffffff; case 'y': return 0xffcc33; case 'p': return 0xf06060; case 'g': return 0x3fae3a;
    }
    if (mk == 1 && j % 4 == 3) return l->dark;
    if (mk == 2 && (h * 5 + j * 3) % 7 == 0) return l->light;
    if (mk == 3 && h > 5) { if (!l->top) l->top = j; if (j < l->top + 3) return 0xffdf4d; }
    if (mk == 4 && j > 9) return l->dark;
    if (mk == 5 && j < 7) return l->light;
    return l->base;
}
static void draw(SDL_Surface *s, int x, int y, int size, int dex, int64_t flat) {
    if (dex < 1 || dex > MON_MAX || size < 4) return;
    Look l; look_init(&l, dex);
    for (int j = 0; j < 16; j++) {
        int y0 = y + j * size / 16, y1 = y + (j + 1) * size / 16; int64_t run = -1; int from = 0;
        for (int i = 0; i <= 16; i++) {                                                  /* neighbours of one colour are drawn as one rectangle */
            int64_t c = i < 16 ? cell(&l, i, j) : -1; if (c >= 0 && flat >= 0) c = flat;
            if (i < 16 && c == run) continue;
            if (run >= 0) gfx_rect(s, x + from * size / 16, y0, (i * size / 16) - (from * size / 16), y1 - y0, (uint32_t)run);
            run = c; from = i;
        }
    }
}
void mon_icon(SDL_Surface *s, int x, int y, int size, int dex) { draw(s, x, y, size, dex, -1); }
void mon_flat(SDL_Surface *s, int x, int y, int size, int dex, uint32_t rgb) { draw(s, x, y, size, dex, rgb); }
void mon_type_tag(SDL_Surface *s, int right_x, int y, int dex) {
    if (dex < 1 || dex > MON_MAX) return;
    int t = MON_ICON[dex - 1][1]; const char *n = MON_TYPE[t]; uint32_t c = MON_COL[t]; int w = text_width(F.s16, n) + 14, h = font_height(F.s16) + 4;
    int lum = ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10;
    gfx_selband(0, 0); gfx_box(s, right_x - w, y, w, h, 2, C_INK, c, 0); text_draw(s, F.s16, right_x - w + 7, y + 2, n, lum < 125 ? C_WHITE : C_INK);
}
