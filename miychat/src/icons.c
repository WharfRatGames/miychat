/* Small game icons for the recent-games lists. The server fetches them from RetroAchievements; here they are asked for once, decoded, and kept
 * (the newest 24). gicon_get() never waits: it returns NULL until the picture has arrived and the screen is redrawn when it does. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

unsigned char *stbi_load_from_memory(const unsigned char *buf, int len, int *x, int *y, int *comp, int req);
void stbi_image_free(void *p);

#define NG 24
typedef struct { char key[14]; SDL_Surface *img; } GIcon;
static GIcon g_ic[NG]; static int g_n, g_next;

static GIcon *find(const char *key) { for (int i = 0; i < g_n; i++) if (!strcmp(g_ic[i].key, key)) return &g_ic[i]; return NULL; }
static int b64v(int c) { if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26; if (c >= '0' && c <= '9') return c - '0' + 52; return c == '+' ? 62 : c == '/' ? 63 : -1; }
static int b64dec(const char *s, unsigned char *out, int cap) {
    int n = 0, acc = 0, bits = 0;
    for (; *s; s++) { int v = b64v((unsigned char)*s); if (v < 0) continue; acc = (acc << 6) | v; bits += 6; if (bits >= 8) { bits -= 8; if (n >= cap) return -1; out[n++] = (acc >> bits) & 255; } }
    return n;
}
static SDL_Surface *make(const unsigned char *png, int len) {
    int w, h, c; unsigned char *px = stbi_load_from_memory(png, len, &w, &h, &c, 4);
    if (!px) return NULL;
    SDL_Surface *s = SDL_CreateRGBSurface(SDL_SWSURFACE, GICON, GICON, 32, 0xff0000, 0x00ff00, 0x0000ff, 0);
    if (s) {
        uint32_t *d = (uint32_t *)s->pixels; int pitch = s->pitch / 4;
        for (int y = 0; y < GICON; y++) for (int x = 0; x < GICON; x++) {
            const unsigned char *p = px + 4 * ((y * h / GICON) * w + (x * w / GICON)); int a = p[3];
            d[y * pitch + x] = (((p[0] * a + 0xf2 * (255 - a)) / 255) << 16) | (((p[1] * a + 0xfa * (255 - a)) / 255) << 8) | ((p[2] * a + 0xff * (255 - a)) / 255);
        }
    }
    stbi_image_free(px); return s;
}

SDL_Surface *gicon_get(const char *id) {
    if (!id || (id[0] != 'g' && id[0] != 'u') || strlen(id) < 2 || strlen(id) > 11) return NULL;       /* "g" + RetroAchievements id, or "u" + number for a picture a Miyoo uploaded */
    for (const char *p = id + 1; *p; p++) if (*p < '0' || *p > '9') return NULL;
    char key[14]; snprintf(key, sizeof key, "%s", id);
    GIcon *g = find(key); if (g) return g->img;
    if (g_n < NG) g = &g_ic[g_n++]; else { g = &g_ic[g_next++ % NG]; if (g->img) SDL_FreeSurface(g->img); }
    memset(g, 0, sizeof *g); snprintf(g->key, sizeof g->key, "%s", key);
    char line[64]; snprintf(line, sizeof line, "{\"t\":\"ra_badge\",\"badge\":\"%s\"}", key); ipc_send(line);
    return NULL;
}

void gicon_event(const J *ev) {
    if (strcmp(j_str(ev, "t", ""), "ra_badge")) return;
    const char *k = j_str(ev, "badge", ""); if (k[0] != 'g' && k[0] != 'u') return;
    GIcon *g = find(k); if (!g || g->img) return;
    static unsigned char buf[48000]; int n = b64dec(j_str(ev, "png", ""), buf, sizeof buf);
    if (n > 0) { g->img = make(buf, n); app_dirty(); }
}

/* the frame and picture (or an empty frame) for one list row */
void gicon_draw(SDL_Surface *s, int x, int y, const char *id) {
    gfx_rect(s, x - 3, y - 3, GICON + 6, GICON + 6, C_INK);
    SDL_Surface *im = gicon_get(id);
    if (im) { SDL_Rect r = { x, y, GICON, GICON }; SDL_BlitSurface(im, NULL, s, &r); } else gfx_rect(s, x, y, GICON, GICON, C_ROWLINE);
}

/* ---------- upload: a game RetroAchievements has no icon for gets our cover picture (Roms/<system>/Imgs/<game>.png, 40x40) ---------- */
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <stdint.h>
#include <strings.h>

static uint32_t crc32_(const unsigned char *d, size_t n, uint32_t c) {
    c = ~c; for (size_t i = 0; i < n; i++) { c ^= d[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); } return ~c;
}
static void put32(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static size_t chunk(unsigned char *o, const char *type, const unsigned char *d, uint32_t n) {
    put32(o, n); memcpy(o + 4, type, 4); if (n) memcpy(o + 8, d, n); put32(o + 8 + n, crc32_(o + 4, 4 + n, 0)); return 12 + n;
}
/* RGB 40x40 -> PNG with stored (uncompressed) zlib blocks: no compressor needed, about 4.9 KB */
static size_t png_encode(const unsigned char *rgb, unsigned char *out) {
    unsigned char raw[GICON * (GICON * 3 + 1)]; size_t rn = 0;
    for (int y = 0; y < GICON; y++) { raw[rn++] = 0; memcpy(raw + rn, rgb + y * GICON * 3, GICON * 3); rn += GICON * 3; }
    unsigned char z[sizeof raw + 16]; size_t zn = 0; z[zn++] = 0x78; z[zn++] = 0x01;
    z[zn++] = 1; z[zn++] = rn & 255; z[zn++] = rn >> 8; z[zn++] = ~rn & 255; z[zn++] = (~rn >> 8) & 255; memcpy(z + zn, raw, rn); zn += rn;
    uint32_t a = 1, b = 0; for (size_t i = 0; i < rn; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; } put32(z + zn, (b << 16) | a); zn += 4;
    size_t o = 0; memcpy(out, "\x89PNG\r\n\x1a\n", 8); o = 8;
    unsigned char ih[13]; put32(ih, GICON); put32(ih + 4, GICON); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    o += chunk(out + o, "IHDR", ih, 13); o += chunk(out + o, "IDAT", z, (uint32_t)zn); o += chunk(out + o, "IEND", NULL, 0); return o;
}
static size_t b64enc(const unsigned char *s, size_t n, char *o) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; size_t k = 0;
    for (size_t i = 0; i < n; i += 3) { uint32_t v = s[i] << 16 | (i + 1 < n ? s[i + 1] << 8 : 0) | (i + 2 < n ? s[i + 2] : 0);
        o[k++] = T[v >> 18]; o[k++] = T[(v >> 12) & 63]; o[k++] = i + 1 < n ? T[(v >> 6) & 63] : '='; o[k++] = i + 2 < n ? T[v & 63] : '='; }
    o[k] = 0; return k;
}
static void jesc(char *o, size_t cap, const char *s) { size_t k = 0; for (; *s && k + 3 < cap; s++) { if (*s == '"' || *s == '\\') o[k++] = '\\'; if ((unsigned char)*s >= 32) o[k++] = *s; } o[k] = 0; }

/* the cover picture for a game (any system folder's Imgs/<game>.png) or an app (its config.json icon); area-averaged down to 40x40 RGB */
/* "Mario Tennis (U) [C][!]" and "Mario Tennis" meet at "mariotennis": no case, no (..) or [..] tags, letters and digits only */
static void norm_name(const char *in, char *out, size_t cap) {
    size_t k = 0; int depth = 0;
    for (; *in && k + 1 < cap; in++) {
        if (*in == '(' || *in == '[') { depth++; continue; }
        if (*in == ')' || *in == ']') { if (depth) depth--; continue; }
        if (depth) continue;
        unsigned char c = (unsigned char)*in;
        if (c >= 'A' && c <= 'Z') c += 32;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[k++] = (char)c;
    }
    out[k] = 0;
}
static const char *sd_root(void) { const char *r = getenv("MC_ROOT"); return r && *r ? r : "/mnt/SDCARD"; }
/* an app's picture: App/<folder>/config.json has "label" (what is shown as the game name; older helpers recorded the folder name for some apps) and "icon" (relative to the folder, or absolute) */
static int app_icon_path(const char *label, char *path, size_t cap) {
    char dir[300]; snprintf(dir, sizeof dir, "%s/App", sd_root()); DIR *d = opendir(dir); if (!d) return 0; struct dirent *e; int found = 0;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char cf[700]; snprintf(cf, sizeof cf, "%s/%s/config.json", dir, e->d_name); FILE *f = fopen(cf, "r"); if (!f) continue;
        char buf[3000]; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0; J *j = j_parse(buf);
        if (j) { const char *lb = j_str(j, "label", ""), *ic = j_str(j, "icon", "");
                 if ((!strcmp(lb, label) || !strcmp(e->d_name, label)) && ic[0]) { if (ic[0] == '/') snprintf(path, cap, "%s", ic); else snprintf(path, cap, "%s/%s/%s", dir, e->d_name, ic); found = 1; }
                 j_free(j); }
    }
    closedir(d); return found;
}
static int cover(const char *game, const char *system, unsigned char *rgb) {
    char dir[300], path[1100]; int found = 0; struct stat st;
    if (!strcmp(system, "APP")) { found = app_icon_path(game, path, sizeof path) && stat(path, &st) == 0 && st.st_size > 0 && st.st_size < 3000000; }
    else {
        snprintf(dir, sizeof dir, "%s/Roms", sd_root());
        DIR *d = opendir(dir); if (!d) return 0; struct dirent *e;
        char want[80]; norm_name(game, want, sizeof want);
        while (!found && (e = readdir(d))) {                                   /* every system folder's Imgs: the file is named like the ROM, with region tags the game name has lost */
            if (e->d_name[0] == '.') continue;
            char id[600]; snprintf(id, sizeof id, "%s/%s/Imgs", dir, e->d_name); DIR *di = opendir(id); if (!di) continue; struct dirent *f;
            while (!found && (f = readdir(di))) {
                size_t fl = strlen(f->d_name); if (fl < 5 || strcasecmp(f->d_name + fl - 4, ".png")) continue;
                char nm[80], base[300]; snprintf(base, sizeof base, "%.*s", (int)fl - 4, f->d_name); norm_name(base, nm, sizeof nm);
                if (!strcmp(nm, want)) { snprintf(path, sizeof path, "%s/%s", id, f->d_name); if (stat(path, &st) == 0 && st.st_size > 0 && st.st_size < 3000000) found = 1; }
            }
            closedir(di);
        }
        closedir(d);
    }
    if (!found) return 0;
    FILE *f = fopen(path, "rb"); if (!f) return 0; long n = 0; static unsigned char *buf; static size_t cap;
    if ((size_t)st.st_size > cap) { free(buf); buf = malloc(cap = st.st_size); }
    if (!buf) { fclose(f); cap = 0; return 0; }
    n = (long)fread(buf, 1, st.st_size, f); fclose(f);
    int w, h, c; unsigned char *px = stbi_load_from_memory(buf, (int)n, &w, &h, &c, 4); if (!px || w < 8 || h < 8) { if (px) stbi_image_free(px); return 0; }
    for (int y = 0; y < GICON; y++) for (int x = 0; x < GICON; x++) {
        int x0 = x * w / GICON, x1 = (x + 1) * w / GICON, y0 = y * h / GICON, y1 = (y + 1) * h / GICON; if (x1 <= x0) x1 = x0 + 1; if (y1 <= y0) y1 = y0 + 1;
        long sr = 0, sg = 0, sb = 0, cnt = 0;
        for (int yy = y0; yy < y1 && yy < h; yy++)
            for (int xx = x0; xx < x1 && xx < w; xx++) { const unsigned char *p = px + 4 * (yy * w + xx); int a = p[3];
            sr += (p[0] * a + 0xf2 * (255 - a)) / 255; sg += (p[1] * a + 0xfa * (255 - a)) / 255; sb += (p[2] * a + 0xff * (255 - a)) / 255; cnt++; }
        if (!cnt) cnt = 1;
        unsigned char *o = rgb + (y * GICON + x) * 3; o[0] = (unsigned char)(sr / cnt); o[1] = (unsigned char)(sg / cnt); o[2] = (unsigned char)(sb / cnt);
    }
    stbi_image_free(px); return 1;
}

/* called when my recent games arrive: for up to three that have no icon yet (and were not tried before), send the cover picture if there is one */
void gicon_scan(void) {
    static char tried[48][64]; static int ntried;
    int sent = 0;
    for (int i = 0; i < M.my_nrecent && sent < 3; i++) {
        const Played *p = &M.my_recent[i];
        if (p->icon[0] || !p->game[0] || !p->system[0]) continue;
        int seen = 0; for (int k = 0; k < ntried; k++) if (!strcmp(tried[k], p->game)) seen = 1; if (seen) continue;
        snprintf(tried[ntried++ % 48], sizeof tried[0], "%s", p->game);
        static unsigned char rgb[GICON * GICON * 3], png[GICON * (GICON * 3 + 1) + 200]; static char b64[8000], eg[200], es[40], line[8400];
        if (!cover(p->game, p->system, rgb)) continue;
        size_t n = png_encode(rgb, png); b64enc(png, n, b64); jesc(eg, sizeof eg, p->game); jesc(es, sizeof es, p->system);
        snprintf(line, sizeof line, "{\"t\":\"game_icon\",\"game\":\"%s\",\"system\":\"%s\",\"png\":\"%s\"}", eg, es, b64); ipc_send(line); sent++;
    }
    if (sent) ipc_send("{\"t\":\"roster\"}");                          /* the list again, now with these pictures (and then the next three) */
}
