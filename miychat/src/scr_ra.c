/* RetroAchievements page: recent games and cheevos (with badge icons) for me or a friend. The server does the lookups. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

unsigned char *stbi_load_from_memory(const unsigned char *buf, int len, int *x, int *y, int *comp, int req);
void stbi_image_free(void *p);

#define ICON 44
#define MAXC 25
#define MAXG 10
#define NBADGE 32

typedef struct { char title[64], game[64]; int points, hc; long long ts; char badge[12]; } Cheevo;
typedef struct { char title[64], console[28], icon[12]; long long ts; } Game;
static struct { char who[20], user[40]; int points, rank, ng, nc; Game g[MAXG]; Cheevo c[MAXC]; } D;
static int g_state;                 /* 0 loading, 1 ready, 2 error */
static char g_err[100], g_who[20];
static int g_top;

typedef struct { char name[12]; SDL_Surface *img; int failed; } Badge;
static Badge g_badge[NBADGE]; static int g_nbadge, g_bnext;

static Badge *badge_find(const char *n) { for (int i = 0; i < g_nbadge; i++) if (!strcmp(g_badge[i].name, n)) return &g_badge[i]; return NULL; }
static Badge *badge_slot(const char *n) {
    Badge *b; if (g_nbadge < NBADGE) b = &g_badge[g_nbadge++]; else { b = &g_badge[g_bnext++ % NBADGE]; if (b->img) SDL_FreeSurface(b->img); }
    memset(b, 0, sizeof *b); snprintf(b->name, sizeof b->name, "%s", n); return b;
}
static int b64v(int c) { if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26; if (c >= '0' && c <= '9') return c - '0' + 52; return c == '+' ? 62 : c == '/' ? 63 : -1; }
static int b64dec(const char *s, unsigned char *out, int cap) {
    int n = 0, acc = 0, bits = 0;
    for (; *s; s++) { int v = b64v((unsigned char)*s); if (v < 0) continue; acc = (acc << 6) | v; bits += 6; if (bits >= 8) { bits -= 8; if (n >= cap) return -1; out[n++] = (acc >> bits) & 255; } }
    return n;
}
static SDL_Surface *make_icon(const unsigned char *png, int len) {
    int w, h, c; unsigned char *px = stbi_load_from_memory(png, len, &w, &h, &c, 4);
    if (!px) return NULL;
    SDL_Surface *s = SDL_CreateRGBSurface(SDL_SWSURFACE, ICON, ICON, 32, 0xff0000, 0x00ff00, 0x0000ff, 0);
    if (s) {
        uint32_t *d = (uint32_t *)s->pixels; int pitch = s->pitch / 4;
        for (int y = 0; y < ICON; y++) for (int x = 0; x < ICON; x++) {      /* nearest-neighbour scale; transparent pixels go cream */
            const unsigned char *p = px + 4 * ((y * h / ICON) * w + (x * w / ICON));
            int a = p[3]; uint32_t r = (p[0] * a + 0xf2 * (255 - a)) / 255, g = (p[1] * a + 0xfa * (255 - a)) / 255, b = (p[2] * a + 0xff * (255 - a)) / 255;
            d[y * pitch + x] = (r << 16) | (g << 8) | b;
        }
    }
    stbi_image_free(px); return s;
}

static void request(void) {
    char line[100]; g_state = 0; g_err[0] = 0; g_top = 0;
    snprintf(line, sizeof line, "{\"t\":\"ra_get\",\"user\":\"%s\"}", g_who); ipc_send(line);
}
static void r_enter(void *arg) { snprintf(g_who, sizeof g_who, "%s", arg ? (const char *)arg : M.user); D.ng = D.nc = 0; request(); }

static void load_data(const J *ev) {
    memset(&D, 0, sizeof D);
    snprintf(D.who, sizeof D.who, "%s", j_str(ev, "who", "")); snprintf(D.user, sizeof D.user, "%s", j_str(ev, "user", ""));
    D.points = (int)j_int(ev, "points", 0); D.rank = (int)j_int(ev, "rank", 0);
    const J *a = j_get(ev, "games");
    for (const J *x = a ? a->child : NULL; x && D.ng < MAXG; x = x->next) { Game *g = &D.g[D.ng++]; snprintf(g->title, sizeof g->title, "%s", j_str(x, "title", "")); snprintf(g->icon, sizeof g->icon, "%s", j_str(x, "icon", "")); snprintf(g->console, sizeof g->console, "%s", j_str(x, "console", "")); g->ts = j_int(x, "ts", 0); }
    a = j_get(ev, "cheevos");
    for (const J *x = a ? a->child : NULL; x && D.nc < MAXC; x = x->next) {
        Cheevo *c = &D.c[D.nc++]; snprintf(c->title, sizeof c->title, "%s", j_str(x, "title", "")); snprintf(c->game, sizeof c->game, "%s", j_str(x, "game", ""));
        c->points = (int)j_int(x, "points", 0); c->hc = j_bool(x, "hc", 0); c->ts = j_int(x, "ts", 0); snprintf(c->badge, sizeof c->badge, "%s", j_str(x, "badge", ""));
        if (c->badge[0] && !badge_find(c->badge)) { badge_slot(c->badge); char line[80]; snprintf(line, sizeof line, "{\"t\":\"ra_badge\",\"badge\":\"%s\"}", c->badge); ipc_send(line); }
    }
    g_state = 1; g_top = 0;
}
/* for the profile screen: the badge picture (44x44) for a cheevo, asked for once; NULL until it has arrived */
SDL_Surface *ra_badge_img(const char *name) {
    if (!name || !name[0]) return NULL;
    Badge *b = badge_find(name);
    if (!b) { b = badge_slot(name); char line[80]; snprintf(line, sizeof line, "{\"t\":\"ra_badge\",\"badge\":\"%s\"}", name); ipc_send(line); }
    return b->img;
}
void ra_badge_event(const J *ev) {
    if (strcmp(j_str(ev, "t", ""), "ra_badge")) return;
    Badge *b = badge_find(j_str(ev, "badge", "")); const char *p = j_str(ev, "png", "");
    if (b && !b->img && !b->failed) { static unsigned char buf[48000]; int n = b64dec(p, buf, sizeof buf); b->img = n > 0 ? make_icon(buf, n) : NULL; b->failed = !b->img; app_dirty(); }
}
static void r_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "ra_data") && !strcmp(j_str(ev, "who", ""), g_who)) { load_data(ev); app_dirty(); }
    else if (!strcmp(t, "ra_badge")) {
        Badge *b = badge_find(j_str(ev, "badge", "")); const char *p = j_str(ev, "png", "");
        if (b && !b->img) { static unsigned char buf[48000]; int n = b64dec(p, buf, sizeof buf); b->img = n > 0 ? make_icon(buf, n) : NULL; b->failed = !b->img; app_dirty(); }
    } else if (!strcmp(t, "error") && g_state == 0) {
        const char *c = j_str(ev, "code", ""); if (strncmp(c, "ra_", 3)) return;
        snprintf(g_err, sizeof g_err, "%s", j_str(ev, "msg", "something went wrong")); g_state = 2; app_dirty();
    }
}

/* rows: 0 header "RECENT GAMES", games, header "RECENT CHEEVOS", cheevos */
static int nrows(void) { return 2 + D.ng + D.nc; }
static int row_h(int i) { if (i == 0 || i == 1 + D.ng) return 26; return i <= D.ng ? (font_height(F.s20b) + font_height(F.s16) + 14 > GICON + 14 ? font_height(F.s20b) + font_height(F.s16) + 14 : GICON + 14) : ICON + 10; }
/* RetroAchievements console name -> the short badge text used on profiles */
static const char *ra_short(const char *c, char *out, size_t cap) {
    static const struct { const char *ra, *tag; } T[] = {
        { "Game Boy Advance", "GBA" }, { "Game Boy Color", "GBC" }, { "Game Boy", "GB" }, { "NES", "NES" }, { "SNES", "SNES" }, { "Genesis", "Mega Drive" }, { "Mega Drive", "Mega Drive" },
        { "Master System", "SMS" }, { "Game Gear", "GG" }, { "PlayStation", "PS1" }, { "Nintendo 64", "N64" }, { "Nintendo DS", "DS" }, { "PC Engine", "PCE" }, { "Sega CD", "Sega CD" },
        { "Saturn", "Saturn" }, { "Atari 2600", "2600" }, { "Atari Lynx", "Lynx" }, { "Neo Geo Pocket", "NGP" }, { "Virtual Boy", "VB" }, { "Arcade", "Arcade" } };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strncmp(c, T[i].ra, strlen(T[i].ra))) { snprintf(out, cap, "%s", T[i].tag); return out; }
    snprintf(out, cap, "%.12s", c); return out;
}
static void r_key(int b) {
    switch (b) {
    case B_UP: if (g_top > 0) g_top--; break;
    case B_DOWN: if (g_state == 1 && g_top < nrows() - 1) g_top++; break;
    case B_X: if (g_state == 2) request(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void r_draw(SDL_Surface *s) {
    ui_background(s);
    const Friend *f = strcasecmp(g_who, M.user) ? model_friend(g_who) : NULL;
    const char *name = f && f->display[0] ? f->display : g_who;
    char right[60] = ""; if (g_state == 1) snprintf(right, sizeof right, "%d pts", D.points); 
    ui_title(s, name, right);
    int x = 12, w = SCR_W - 24, y = TITLE_H + 8, h = SCR_H - TITLE_H - HINTS_H - 16;
    ui_list_frame(s, x, y, w, h);
    if (g_state != 1) {
        text_draw(s, F.s20b, x + 18, y + 24, g_state == 0 ? "Loading..." : g_err, g_state == 0 ? C_SUB : C_RED);
        ui_hints(s, g_state == 2 ? "X|Retry;B|Back" : "B|Back"); return;
    }
    int ry = y + 4, last = g_top;
    for (int i = g_top; i < nrows(); i++) {
        int rh = row_h(i); if (ry + rh > y + h - 2) break;
        char fit[96], ago[24];
        if (i == 0 || i == 1 + D.ng) {
            const char *hd = i == 0 ? "RECENT GAMES" : "RECENT CHEEVOS"; text_draw(s, F.s16b, x + 16, ry + 5, hd, C_SUB);
            if (i == 0 && D.rank) { char rk[32]; snprintf(rk, sizeof rk, "rank %d", D.rank); text_draw(s, F.s16, x + w - 16 - text_width(F.s16, rk), ry + 5, rk, C_SUB); }
        } else if (i <= D.ng) {
            const Game *g = &D.g[i - 1]; fmt_ago_short(g->ts, ago);
            int gx = x + 19 + GICON + 14; gicon_draw(s, x + 19, ry + 5, g->icon);                         /* game icon at the left */
            ui_fit(F.s20b, g->title, x + w - 16 - gx, fit, sizeof fit); text_draw(s, F.s20b, gx, ry + 4, fit, C_INK);
            int ly = ry + 4 + font_height(F.s20b) + 4, lx = gx;                                  /* second line: console badge, when it was played */
            if (g->console[0]) { char tg[16]; ra_short(g->console, tg, sizeof tg); int bw = text_width(F.s16, tg) + 14; gfx_box(s, lx, ly, bw, font_height(F.s16) + 2, 2, C_INK, 0xbfe6ff, 0); text_draw(s, F.s16, lx + 7, ly + 1, tg, C_INK); lx += bw + 10; }
            text_draw(s, F.s16, lx, ly + 1, ago, C_SUB);
        } else {
            const Cheevo *c = &D.c[i - 2 - D.ng]; Badge *b = badge_find(c->badge);
            gfx_rect(s, x + 13, ry + 3, ICON + 6, ICON + 6, C_INK);
            if (b && b->img) { SDL_Rect r = { x + 16, ry + 6, ICON, ICON }; SDL_BlitSurface(b->img, NULL, s, &r); } else gfx_rect(s, x + 16, ry + 6, ICON, ICON, C_ROWLINE);
            int tx = x + 16 + ICON + 12; char pts[24]; snprintf(pts, sizeof pts, "%d pts%s", c->points, c->hc ? " HC" : ""); int pw = text_width(F.s16b, pts);
            ui_fit(F.s20b, c->title, w - (tx - x) - pw - 28, fit, sizeof fit); text_draw(s, F.s20b, tx, ry + 4, fit, C_INK);
            text_draw(s, F.s16b, x + w - 16 - pw, ry + 8, pts, c->hc ? 0x1f8a2c : C_SUB);
            fmt_ago_short(c->ts, ago); char sub[160]; snprintf(sub, sizeof sub, "%s - %s", c->game, ago);
            ui_fit(F.s16, sub, w - (tx - x) - 24, fit, sizeof fit); text_draw(s, F.s16, tx, ry + 28, fit, C_SUB);
        }
        if (i + 1 < nrows() && i != 0 && i != D.ng && i != 1 + D.ng) gfx_rect(s, x + 3, ry + rh - 1, w - 6, 2, C_ROWLINE);
        ry += rh; last = i + 1;
    }
    if (g_top > 0) text_draw(s, F.s16b, SCR_W - 34, y - 2, "^", C_INK);
    if (last < nrows()) text_draw(s, F.s16b, SCR_W - 34, y + h + 2, "v", C_INK);
    ui_hints(s, "Up/Down|Scroll;B|Back");
}
const Screen scr_ra = { "ra", r_enter, r_draw, r_key, r_event };
