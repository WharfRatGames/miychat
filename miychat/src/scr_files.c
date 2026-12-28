/* File sharing screens: send menu, category, file/folder browser, "where to put it", name clash, progress.
 * msgd does the transfers; these screens only drive it (see model.c for the events). Layouts: mockups 17-27. */
#include "app.h"
#include "ipc.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ---------- helpers ---------- */
static const char *sd_root(void) { const char *r = getenv("MIYCHAT_ROOT"); return r && *r ? r : "/mnt/SDCARD"; }

void fmt_size(long long n, char *o, int cap) {
    if (n < 1024) snprintf(o, cap, "%lld B", n);
    else if (n < 1024 * 1024) snprintf(o, cap, "%lld KB", (n + 512) / 1024);
    else if (n < 10LL * 1024 * 1024) snprintf(o, cap, "%.1f MB", (double)n / 1048576.0);
    else if (n < 1024LL * 1024 * 1024) snprintf(o, cap, "%lld MB", (n + 524288) / 1048576);
    else snprintf(o, cap, "%.1f GB", (double)n / 1073741824.0);
}
static void fmt_when(time_t t, char *o, int cap) {
    struct tm a, b; time_t now = (time_t)net_now(); localtime_r(&t, &a); localtime_r(&now, &b); char clk[16]; fmt_clock(t, clk);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) snprintf(o, cap, "today %s", clk);
    else if (now - t < 172800 && now - t > 0 && (b.tm_yday - a.tm_yday == 1 || (b.tm_yday == 0 && a.tm_mon == 11 && a.tm_mday == 31))) snprintf(o, cap, "yesterday");
    else { char m[16]; strftime(m, sizeof m, "%b %d", &a); snprintf(o, cap, "%s", m); }
}
static const char *ext_of(const char *n) { const char *d = strrchr(n, '.'); return d && d != n ? d + 1 : ""; }
static int is_dir(const char *p) { struct stat st; return !stat(p, &st) && S_ISDIR(st.st_mode); }
static int exists(const char *p) { struct stat st; return !stat(p, &st); }
static void join(char *o, int cap, const char *a, const char *b) { snprintf(o, cap, "%s/%s", a, b); }

/* "Saves/gpSP" shown as "Saves / gpSP"; the SD card itself as "SD card" */
static void pretty(const char *path, char *o, int cap) {
    const char *r = sd_root(); size_t rl = strlen(r); const char *p = path;
    if (!strncmp(p, r, rl)) p += rl; while (*p == '/') p++;
    if (!*p) { snprintf(o, cap, "SD card"); return; }
    int k = 0; for (; *p && k < cap - 4; p++) { if (*p == '/') { o[k++] = ' '; o[k++] = '/'; o[k++] = ' '; } else o[k++] = *p; } o[k] = 0;
}
static void why(const char *reason, char *o, int cap) {
    static const struct { const char *r, *m; } t[] = {
        { "bad_path", "That file can't be sent" }, { "bad_dest", "Can't save into that folder" }, { "exists", "A file with that name is already there" },
        { "no_space", "Not enough space on the SD card" }, { "empty", "The file is empty" }, { "offline", "You are offline" }, { "not_friends", "You are not friends" },
        { "bad_checksum", "The file got damaged - discarded" }, { "timeout", "It took too long" }, { "cancelled", "Cancelled" }, { "too_big", "That file is too big to send" },
        { "busy", "Too many transfers at once" }, { "write_error", "Could not write the file" }, { "read_error", "Could not read the file" },
        { "bad_name", "That file name isn't allowed" }, { "bad_type", "Only saves, save states and ROMs can be sent" }, { "not_a_rom", "That file isn't really a save or ROM" }, { "no_such_transfer", "That transfer has expired" } };
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(reason, t[i].r)) { snprintf(o, cap, "%s", t[i].m); return; }
    snprintf(o, cap, "Failed (%s)", reason[0] ? reason : "unknown");
}

/* ---------- directory listing ---------- */
typedef struct { char name[112]; int dir; long long size; time_t mtime; int n; } Ent;
#define MAXE 300
static Ent g_e[MAXE]; static int g_ne;

static int hidden_top(const char *n) {
    static const char *const bad[] = { "app", "miyoo", "retroarch", "emu", "onionos", NULL };
    if (n[0] == '.') return 1;
    for (int i = 0; bad[i]; i++) if (!strcasecmp(n, bad[i])) return 1;
    return 0;
}
static int count_in(const char *path) {
    DIR *d = opendir(path); if (!d) return 0; int n = 0; struct dirent *e;
    while ((e = readdir(d)) && n < 999) if (e->d_name[0] != '.') n++;
    closedir(d); return n;
}
static int ent_cmp(const void *a, const void *b) {
    const Ent *x = a, *y = b; if (x->dir != y->dir) return y->dir - x->dir; return strcasecmp(x->name, y->name);
}
static int send_ok(const char *name);                                    /* only saves, save states and ROMs may be sent */
static int not_a_game(const char *name);
static int g_list_play;                                   /* Play together: only games, never saves or other extras */
static void list_dir(const char *path, int folders_only, int send_only) {
    g_ne = 0; DIR *d = opendir(path); if (!d) return;
    int at_root = !strcmp(path, sd_root()) || (strlen(path) == strlen(sd_root()) + 1 && path[strlen(path) - 1] == '/');
    struct dirent *e;
    while ((e = readdir(d)) && g_ne < MAXE) {
        const char *n = e->d_name; if (n[0] == '.' || strlen(n) > 100) continue;
        if (at_root && hidden_top(n)) continue;
        char full[PATH_MAX]; join(full, sizeof full, path, n); struct stat st; if (stat(full, &st)) continue;
        Ent *x = &g_e[g_ne];
        if (S_ISDIR(st.st_mode)) { x->dir = 1; x->n = count_in(full); }
        else if (S_ISREG(st.st_mode) && !folders_only && (!send_only || (send_ok(n) && !(g_list_play && not_a_game(n))))) x->dir = 0;
        else continue;
        snprintf(x->name, sizeof x->name, "%s", n); x->size = st.st_size; x->mtime = st.st_mtime; g_ne++;
    }
    closedir(d); qsort(g_e, (size_t)g_ne, sizeof(Ent), ent_cmp);
}
static int count_tree(const char *path, int depth, int *budget) {      /* files below path, bounded work */
    DIR *d = opendir(path); if (!d) return 0; int n = 0; struct dirent *e;
    while ((e = readdir(d)) && *budget > 0) {
        if (e->d_name[0] == '.') continue; (*budget)--;
        char full[PATH_MAX]; join(full, sizeof full, path, e->d_name); struct stat st; if (stat(full, &st)) continue;
        if (S_ISREG(st.st_mode)) { if (send_ok(e->d_name)) n++; } else if (S_ISDIR(st.st_mode) && depth > 0) n += count_tree(full, depth - 1, budget);
    }
    closedir(d); return n;
}

/* ---------- where things live on an OnionOS card ---------- */
static void first_dir(char *out, int cap, const char *const *cands) {
    const char *r = sd_root();
    for (int i = 0; cands[i]; i++) { char p[PATH_MAX]; join(p, sizeof p, r, cands[i]); if (is_dir(p)) { snprintf(out, cap, "%s", p); return; } }
    snprintf(out, cap, "%s", r);
}
static void saves_dir(char *o, int cap) { static const char *const c[] = { "Saves/CurrentProfile/saves", "Saves", NULL }; first_dir(o, cap, c); }
static void states_dir(char *o, int cap) { static const char *const c[] = { "Saves/CurrentProfile/states", "States", "Saves", NULL }; first_dir(o, cap, c); }
static void roms_dir(char *o, int cap) { static const char *const c[] = { "Roms", NULL }; first_dir(o, cap, c); }

static int ext_in(const char *e, const char *list) {              /* list: space separated, lower case */
    char l[32]; snprintf(l, sizeof l, "%s", e); for (char *p = l; *p; p++) *p = (char)tolower((unsigned char)*p);
    size_t n = strlen(l); if (!n) return 0;
    for (const char *p = list; (p = strstr(p, l)); p += n) if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return 1;
    return 0;
}
#define SAVE_EXTS "srm sav sa1 sa2 eep fla mcr mcd nvram rtc bsv dsv"
#define ROM_EXTS "rom gba gb gbc nes fds sfc smc fig swc md gen smd bin gg sms pce sgx 32x a26 a78 lnx ws wsc ngp ngc nds n64 z64 v64 cue iso chd pbp zip col int vb"
static int is_state_ext(const char *e);
static int send_ok(const char *name) { const char *e = ext_of(name); return ext_in(e, SAVE_EXTS) || ext_in(e, ROM_EXTS) || is_state_ext(e); }
static int is_state_ext(const char *e) { return !strncasecmp(e, "state", 5) || (strlen(e) == 3 && !strncasecmp(e, "st", 2) && isdigit((unsigned char)e[2])); }

static void best_sub(const char *base, const char *ext, int depth, char *best, int *best_n, int *budget) {   /* folder holding the most files of this type */
    DIR *d = opendir(base); if (!d) return; struct dirent *e; int here = 0; char dirs[40][112]; int nd = 0;
    while ((e = readdir(d)) && *budget > 0) {
        if (e->d_name[0] == '.') continue; (*budget)--;
        char full[PATH_MAX]; join(full, sizeof full, base, e->d_name); struct stat st; if (stat(full, &st)) continue;
        if (S_ISREG(st.st_mode)) { if (!strcasecmp(ext_of(e->d_name), ext)) here++; }
        else if (S_ISDIR(st.st_mode) && depth > 0 && nd < 40) snprintf(dirs[nd++], sizeof dirs[0], "%s", e->d_name);
    }
    closedir(d);
    if (here > *best_n) { *best_n = here; snprintf(best, PATH_MAX, "%s", base); }
    for (int i = 0; i < nd; i++) { char full[PATH_MAX]; join(full, sizeof full, base, dirs[i]); best_sub(full, ext, depth - 1, best, best_n, budget); }
}
/* the folder a received file most likely belongs in (mockup 24) */
static void smart_default(const char *name, char *out, int cap) {
    const char *e = ext_of(name); char base[PATH_MAX]; int pick = 0;
    if (ext_in(e, SAVE_EXTS)) { saves_dir(base, sizeof base); pick = 1; }
    else if (is_state_ext(e)) { states_dir(base, sizeof base); pick = 1; }
    else if (ext_in(e, ROM_EXTS)) { roms_dir(base, sizeof base); pick = 1; }
    if (pick && strcmp(base, sd_root())) {
        char best[PATH_MAX]; snprintf(best, sizeof best, "%s", base); int n = 0, budget = 3000; best_sub(base, e, 3, best, &n, &budget);
        snprintf(out, cap, "%s", best); return;
    }
    join(out, cap, sd_root(), "Miychat Downloads");
}
static void next_free(const char *dir, const char *name, char *out, int cap) {     /* "Zelda (2).srm" */
    const char *dot = strrchr(name, '.'); char base[112], ext[40] = "";
    if (dot && dot != name) { snprintf(base, sizeof base, "%.*s", (int)(dot - name), name); snprintf(ext, sizeof ext, "%s", dot); } else snprintf(base, sizeof base, "%s", name);
    for (int i = 2; i < 1000; i++) { char t[260], p[PATH_MAX]; snprintf(t, sizeof t, "%s (%d)%s", base, i, ext); join(p, sizeof p, dir, t); if (!exists(p)) { snprintf(out, cap, "%s", t); return; } }
    snprintf(out, cap, "%s", name);
}

/* ---------- drawing bits ---------- */
#define LIST_Y (TITLE_H + 12)
void row_bg(SDL_Surface *s, int x, int y, int w, int h, int sel, int line) {
    if (sel) { gfx_rect(s, x, y, w, h, C_SELBAR); gfx_rect(s, x, y, w, 3, C_INK); gfx_rect(s, x, y + h - 3, w, 3, C_INK); gfx_selband(y, y + h); }
    else if (line) gfx_rect(s, x, y + h - 3, w, 3, C_ROWLINE);
}
static void icon_folder(SDL_Surface *s, int x, int y) { gfx_rect(s, x, y, 10, 4, C_INK); gfx_box(s, x, y + 3, 24, 16, 3, C_INK, 0xf2c94c, 0); }
static void icon_file(SDL_Surface *s, int x, int y) { gfx_box(s, x + 3, y, 16, 22, 3, C_INK, C_WHITE, 0); gfx_rect(s, x + 7, y + 8, 8, 2, C_SUB); gfx_rect(s, x + 7, y + 13, 8, 2, C_SUB); }
void bar(SDL_Surface *s, int x, int y, int w, int h, long long done, long long total) {
    gfx_box(s, x, y, w, h, 3, C_INK, C_WHITE, 3);
    int fw = total > 0 ? (int)((long long)(w - 6) * (done > total ? total : done) / total) : 0; if (fw > 0) gfx_rect(s, x + 3, y + 3, fw, h - 6, C_GREEN);
}
static void button(SDL_Surface *s, int x, int y, int w, int h, const char *label, int sel, uint32_t fg) {
    gfx_box(s, x, y, w, h, 3, C_INK, C_WHITE, 3); if (sel) gfx_rect(s, x + 8, y + 6, w - 16, h - 12, C_SELBAR); text_draw(s, F.s20b, x + (w - text_width(F.s20b, label)) / 2, y + (h - font_height(F.s20b)) / 2, label, sel ? C_WHITE : fg);
}
void centered(SDL_Surface *s, const Font *f, int y, const char *t, uint32_t c) { text_draw(s, f, (SCR_W - text_width(f, t)) / 2, y, t, c); }

/* the file panel shared by the offer, save-to and transfer screens: icon, name (wraps to 2 lines), size, and an optional wrapped status line; returns the y below it */
int file_panel(SDL_Surface *s, int y, const char *name, const char *size_txt, const char *status, uint32_t scol) {
    const int tx = 76, tw = SCR_W - 24 - (tx - 12) - 14; char ln[2][256], st[2][256]; int n = text_wrap(F.s20b, name, tw, ln, 2), ns = 0;
    if (n == 2) { const char *rest = strstr(name, ln[1]); if (rest && rest[strlen(ln[1])]) { char tmp[256]; ui_fit(F.s20b, rest, tw, tmp, sizeof tmp); snprintf(ln[1], 256, "%s", tmp); } }
    if (status && status[0]) ns = text_wrap(F.s16b, status, tw, st, 2);
    int fh = font_height(F.s20b), f16 = font_height(F.s16), f16b = font_height(F.s16b);
    int h = 10 + n * (fh + 2) + f16 + 6 + (ns ? 4 + ns * (f16b + 2) : 0) + 8;
    gfx_box(s, 12, y, SCR_W - 24, h, 3, C_INK, C_PANEL, 3); icon_file(s, 28, y + h / 2 - 11);
    int ty = y + 10; for (int i = 0; i < n; i++, ty += fh + 2) text_draw(s, F.s20b, tx, ty, ln[i], C_INK);
    text_draw(s, F.s16, tx, ty + 2, size_txt, C_SUB); ty += f16 + 6;
    for (int i = 0; i < ns; i++, ty += f16b + 2) text_draw(s, F.s16b, tx, ty + 4, st[i], scol);
    return y + h;
}
void wrapped(SDL_Surface *s, const Font *f, int x, int y, int w, const char *t, uint32_t c, int center) {
    char ln[6][256]; int n = text_wrap(f, t, w, ln, 6);
    for (int i = 0; i < n; i++) text_draw(s, f, center ? x + (w - text_width(f, ln[i])) / 2 : x, y + i * (font_height(f) + 2), ln[i], c);
}

/* ---------- the transfer we are looking at (shared by the screens below) ---------- */
static struct { char xid[24]; int cid; } g_xs;
static Xfer *xs_cur(void) { Xfer *x = g_xs.cid ? model_xfer_cid(g_xs.cid) : NULL; return x ? x : model_xfer(g_xs.xid); }
static void open_xfer(const char *xid, int cid) {
    snprintf(g_xs.xid, sizeof g_xs.xid, "%s", xid ? xid : ""); g_xs.cid = cid;
    chat_quiet = 1; while (app_depth() > 1 && app_top() != &scr_chat) app_pop(); chat_quiet = 0;
    app_push(&scr_xfer, &g_xs);
}
void files_open_xfer(const char *xid, int cid) { open_xfer(xid, cid); }

static void note_open(const char *title, const char *text, int waiting);

/* ---------- send menu (X in a chat) ---------- */
static char g_peer[20];
static int g_msel = 0;
static void m_enter(void *arg) { if (arg) { snprintf(g_peer, sizeof g_peer, "%s", (const char *)arg); g_msel = 0; } }
static void m_key(int b) {
    switch (b) {
    case B_UP: if (g_msel > 0) g_msel--; else g_msel = 3; break;
    case B_DOWN: if (g_msel < 3) g_msel++; else g_msel = 0; break;
    case B_A:
        if (g_msel == 0) { app_pop(); chat_compose(); }
        else if (g_msel == 1) app_replace(&scr_quick, g_peer);
        else if (g_msel == 2) app_push(&scr_sendcat, g_peer);
        else { const Friend *f = model_friend(g_peer); if (f && f->online) play_browse(g_peer); else note_open("Play together", "Your friend is offline right now. You can invite them when they are online.", 0); }
        break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void m_draw(SDL_Surface *s) {
    static const char *const lab[4] = { "Type a message", "Quick replies", "Send a file...", "Play together..." };
    static const char *const sub[4] = { "", "", "saves, states, ROMs", "invite to a game" };
    ui_background(s); ui_title(s, "Send to", g_peer);
    const int X = 12, W = SCR_W - 24, RH = 60; ui_list_frame(s, X, LIST_Y, W, 4 * RH + 6);
    for (int i = 0; i < 4; i++) {
        int ry = LIST_Y + 3 + i * RH; row_bg(s, X + 3, ry, W - 6, RH, i == g_msel, i < 3);
        text_draw(s, F.s20b, X + 20, ry + (sub[i][0] ? 6 : 16), lab[i], C_INK); if (sub[i][0]) text_draw(s, F.s16, X + 20, ry + 32, sub[i], i == g_msel ? C_INK : C_SUB);
    }
    ui_hints(s, "A|Choose;B|Cancel");
}
const Screen scr_sendmenu = { "sendmenu", m_enter, m_draw, m_key, NULL };

/* ---------- what kind of file ---------- */
static char g_catdir[3][PATH_MAX]; static int g_catn[3], g_csel = 0;
static void c_enter(void *arg) {
    (void)arg; g_csel = 0; saves_dir(g_catdir[0], PATH_MAX); states_dir(g_catdir[1], PATH_MAX); roms_dir(g_catdir[2], PATH_MAX);
    for (int i = 0; i < 3; i++) { int budget = 2500; g_catn[i] = count_tree(g_catdir[i], 4, &budget); if (budget <= 0) g_catn[i] = -1; }
}
static void c_key(int b) {
    switch (b) {
    case B_UP: if (g_csel > 0) g_csel--; else g_csel = 2; break;
    case B_DOWN: if (g_csel < 2) g_csel++; else g_csel = 0; break;
    case B_A: browse_start(BR_SEND, g_catdir[g_csel], g_catdir[g_csel], g_peer); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void c_draw(SDL_Surface *s) {
    static const char *const lab[3] = { "Save games", "Save states", "ROMs" };
    ui_background(s); ui_title(s, "Send a file", g_peer);
    const int X = 12, W = SCR_W - 24, RH = 60; ui_list_frame(s, X, LIST_Y, W, 3 * RH + 6);
    for (int i = 0; i < 3; i++) {
        int ry = LIST_Y + 3 + i * RH; row_bg(s, X + 3, ry, W - 6, RH, i == g_csel, i < 2); char sub[100], p[100]; pretty(g_catdir[i], p, sizeof p);
        if (g_catn[i] < 0) snprintf(sub, sizeof sub, "%s - lots of files", p); else snprintf(sub, sizeof sub, "%s - %d file%s", p, g_catn[i], g_catn[i] == 1 ? "" : "s");
        text_draw(s, F.s20b, X + 20, ry + 6, lab[i], C_INK); text_draw(s, F.s16, X + 20, ry + 32, sub, i == g_csel ? C_INK : C_SUB);
    }
    wrapped(s, F.s16, 16, LIST_Y + 3 * RH + 18, SCR_W - 32, "Only saves, save states and ROMs can be sent. You are responsible for what you share: only send files you have the legal right to send.", C_INK, 0);
    ui_hints(s, "A|Open;B|Back");
}
const Screen scr_sendcat = { "sendcat", c_enter, c_draw, c_key, NULL };

/* ---------- folder / file browser ---------- */
static struct { int mode, sel, top, up; char base[PATH_MAX], cur[PATH_MAX], peer[20]; } B;
static struct { int fresh, mode; char start[PATH_MAX], base[PATH_MAX], peer[20]; } g_barg;
static char g_dir[PATH_MAX];                          /* the folder chosen for an incoming file */
static int g_dir_set = 0;                             /* the browser set g_dir (the "Where to put it" screen picks it up) */

static void play_start(const char *peer, const char *rom);
static void b_load(void) { g_list_play = B.mode == BR_PLAY; list_dir(B.cur, B.mode == BR_FOLDER, B.mode == BR_SEND || B.mode == BR_PLAY); B.up = strcmp(B.cur, B.base) != 0; }
static int b_rows(void) { return g_ne + B.up; }
static int b_vis(void) { return (SCR_H - HINTS_H - LIST_Y - 14 - (B.mode == BR_FOLDER ? 22 : 0)) / 50; }
static void b_clamp(void) {
    int n = b_rows(); if (B.sel >= n) B.sel = n - 1; if (B.sel < 0) B.sel = 0; int v = b_vis();
    if (B.sel < B.top) B.top = B.sel; if (B.sel >= B.top + v) B.top = B.sel - v + 1; if (B.top < 0) B.top = 0;
}
void browse_start(int mode, const char *start, const char *base, const char *peer) {
    g_barg.fresh = 1; g_barg.mode = mode; snprintf(g_barg.start, sizeof g_barg.start, "%s", start); snprintf(g_barg.base, sizeof g_barg.base, "%s", base); snprintf(g_barg.peer, sizeof g_barg.peer, "%s", peer ? peer : "");
    app_push(&scr_browse, &g_barg);
}
static void b_enter(void *arg) {
    (void)arg;
    if (g_barg.fresh) { g_barg.fresh = 0; B.mode = g_barg.mode; snprintf(B.base, sizeof B.base, "%s", g_barg.base); snprintf(B.cur, sizeof B.cur, "%s", g_barg.start); snprintf(B.peer, sizeof B.peer, "%s", g_barg.peer); B.sel = B.top = 0; }
    b_load(); b_clamp();
}
static void b_up(void) {
    char *sl = strrchr(B.cur, '/'); if (!sl || sl == B.cur) return; char old[112]; snprintf(old, sizeof old, "%s", sl + 1); *sl = 0;
    b_load(); B.sel = 0; for (int i = 0; i < g_ne; i++) if (!strcmp(g_e[i].name, old)) B.sel = i + B.up; B.top = 0; b_clamp();
}
static void b_newfolder_cb(const char *t, int ok, void *ud) {
    (void)ud; if (!ok || !t[0]) return;
    int bad = t[0] == '.' || t[0] == ' ' || strlen(t) > 60 || strpbrk(t, "/\\:*?\"<>|") != NULL;
    char p[PATH_MAX]; if (!bad) { join(p, sizeof p, B.cur, t); if (mkdir(p, 0755) && errno != EEXIST) bad = 1; }
    b_load(); if (!bad) for (int i = 0; i < g_ne; i++) if (!strcmp(g_e[i].name, t)) B.sel = i + B.up; b_clamp();
}
static void b_key(int b) {
    int n = b_rows();
    switch (b) {
    case B_UP: if (B.sel > 0) B.sel--; else B.sel = n - 1; break;
    case B_DOWN: if (B.sel < n - 1) B.sel++; else B.sel = 0; break;
    case B_L: B.sel -= b_vis(); if (B.sel < 0) B.sel = 0; break;
    case B_R: B.sel += b_vis(); if (B.sel > n - 1) B.sel = n > 0 ? n - 1 : 0; break;
    case B_A: {
        if (n == 0) break;
        if (B.up && B.sel == 0) { b_up(); break; }
        const Ent *e = &g_e[B.sel - B.up]; char p[PATH_MAX]; join(p, sizeof p, B.cur, e->name);
        if (e->dir) { snprintf(B.cur, sizeof B.cur, "%s", p); b_load(); B.sel = B.top = 0; }
        else if (B.mode == BR_SEND) { int cid = model_file_send(B.peer, p); open_xfer("", cid); return; }
        else if (B.mode == BR_PLAY) { play_start(B.peer, p); return; }
        break; }
    case B_START: if (B.mode == BR_FOLDER) { snprintf(g_dir, sizeof g_dir, "%s", B.cur); g_dir_set = 1; app_pop(); return; } break;
    case B_X: if (B.mode == BR_FOLDER) { KbdArg a = { "New folder name", "Create", "", 60, 0, b_newfolder_cb, NULL }; kbd_open(&a); } break;
    case B_B: if (B.up) b_up(); else app_pop(); break;
    case B_MENU: app_quit(); break;
    }
    b_clamp();
}
static void b_draw(SDL_Surface *s) {
    b_clamp(); ui_background(s); char pr[200]; pretty(B.cur, pr, sizeof pr);
    ui_title(s, B.mode == BR_FOLDER ? "Choose a folder" : B.mode == BR_PLAY ? "Play together" : "Send a file", pr);
    const int X = 12, W = SCR_W - 24, RH = 50; int vis = b_vis(), n = b_rows(), rows = n - B.top < vis ? n - B.top : vis;
    if (n == 0) {
        gfx_box(s, X, LIST_Y, W, 90, 3, C_INK, C_PANEL, 3); text_draw(s, F.s20b, X + 20, LIST_Y + 18, B.mode == BR_FOLDER ? "No folders here." : "Nothing here.", C_INK);
        text_draw(s, F.s16, X + 20, LIST_Y + 50, B.mode == BR_FOLDER ? "Press X to make one, or Start to save here." : "Press B to go back.", C_SUB);
    } else ui_list_frame(s, X, LIST_Y, W, rows * RH + 6);
    for (int r = 0; r < rows; r++) {
        int i = B.top + r, ry = LIST_Y + 3 + r * RH, sel = i == B.sel; row_bg(s, X + 3, ry, W - 6, RH, sel, r < rows - 1);
        char t[140], sub[100] = "", fit[140];
        if (B.up && i == 0) { icon_folder(s, X + 14, ry + 14); text_draw(s, F.s20b, X + 50, ry + 4, "Up one level", C_INK); text_draw(s, F.s16, X + 50, ry + 27, "back", sel ? C_INK : C_SUB); continue; }
        const Ent *e = &g_e[i - B.up];
        if (e->dir) { icon_folder(s, X + 14, ry + 14); snprintf(sub, sizeof sub, "%d item%s", e->n, e->n == 1 ? "" : "s"); }
        else { icon_file(s, X + 14, ry + 12); char z[24], w[40]; fmt_size(e->size, z, sizeof z); fmt_when(e->mtime, w, sizeof w); snprintf(sub, sizeof sub, "%s - %s", z, w); }
        snprintf(t, sizeof t, "%s", e->name); ui_fit(F.s20b, t, W - 70, fit, sizeof fit);
        if (sel) ui_marquee(s, F.s20b, X + 50, ry + 4, W - 70, e->name, C_INK); else text_draw(s, F.s20b, X + 50, ry + 4, fit, C_INK);          /* the selected row scrolls a long title */
        text_draw(s, F.s16, X + 50, ry + 27, sub, sel ? C_INK : C_SUB);
    }
    if (B.top > 0) text_draw(s, F.s16b, SCR_W - 34, LIST_Y - 2, "^", C_INK);
    if (B.top + vis < n) text_draw(s, F.s16b, SCR_W - 34, LIST_Y + rows * RH + 8, "v", C_INK);
    if (B.mode == BR_FOLDER) text_draw(s, F.s16, 16, SCR_H - HINTS_H - 22, "System folders (OnionOS, App, .tmp_update) are never offered.", C_SUB);
    ui_hints(s, B.mode == BR_FOLDER ? (B.up ? "A|Open;Start|Save here;X|New folder;B|Up" : "A|Open;Start|Save here;X|New folder;B|Cancel") : B.mode == BR_PLAY ? "A|Open or invite;B|Back" : "A|Send;B|Back");
}
const Screen scr_browse = { "browse", b_enter, b_draw, b_key, NULL };

/* ---------- where to put an incoming file ---------- */
static struct { int fresh; char xid[24]; } g_darg;
static char g_dxid[24]; static int g_dsel = 0, g_dfiles = 0; static int g_dchosen = 0;
void dest_start(const char *xid) { g_darg.fresh = 1; snprintf(g_darg.xid, sizeof g_darg.xid, "%s", xid); app_push(&scr_dest, &g_darg); }
static void d_recount(void) { g_dfiles = count_in(g_dir); }
static void d_enter(void *arg) {
    (void)arg;
    if (g_darg.fresh) {
        g_darg.fresh = 0; snprintf(g_dxid, sizeof g_dxid, "%s", g_darg.xid); g_dsel = 0; g_dchosen = 0; Xfer *x = model_xfer(g_dxid);
        smart_default(x ? x->name : "", g_dir, sizeof g_dir);
    }
    if (g_dir_set) { g_dir_set = 0; g_dchosen = 1; g_dsel = 0; }
    d_recount();
}
static void d_go(int mode) { Xfer *x = model_xfer(g_dxid); if (!x) { app_pop(); return; } model_file_accept(x, g_dir, mode); open_xfer(x->xid, 0); }
static void d_key(int b) {
    switch (b) {
    case B_UP: if (g_dsel > 0) g_dsel--; else g_dsel = 2; break;
    case B_DOWN: if (g_dsel < 2) g_dsel++; else g_dsel = 0; break;
    case B_A:
        if (g_dsel == 0) { Xfer *x = model_xfer(g_dxid); char p[PATH_MAX]; if (x) join(p, sizeof p, g_dir, x->name); if (x && exists(p)) app_push(&scr_clash, NULL); else d_go(0); }
        else if (g_dsel == 1) browse_start(BR_FOLDER, is_dir(g_dir) ? g_dir : sd_root(), sd_root(), "");
        else app_pop();
        break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void d_draw(SDL_Surface *s) {
    Xfer *x = model_xfer(g_dxid); ui_background(s);
    if (!x) { ui_title(s, "File", ""); centered(s, F.s20b, 180, "This offer is gone.", C_INK); ui_hints(s, "B|Back"); return; }
    char right[40], z[24], name[140], pr[200], sub[100]; snprintf(right, sizeof right, "from %s", x->peer); ui_title(s, "Save file received", right);
    fmt_size(x->size, z, sizeof z);
    int py = file_panel(s, LIST_Y, x->name, z, NULL, 0);
    text_draw(s, F.s16b, 16, py + 12, "Save to:", C_INK);
    int fy = py + 12 + font_height(F.s16b) + 6; gfx_box(s, 12, fy, SCR_W - 24, 56, 3, C_INK, C_GREEN, 3); pretty(g_dir, pr, sizeof pr); ui_fit(F.s20b, pr, SCR_W - 60, name, sizeof name);
    text_draw(s, F.s20b, 28, fy + 6, name, C_INK);
    if (is_dir(g_dir)) snprintf(sub, sizeof sub, "%d item%s already here", g_dfiles, g_dfiles == 1 ? "" : "s"); else snprintf(sub, sizeof sub, "new folder");
    if (!g_dchosen) { size_t n = strlen(sub); snprintf(sub + n, sizeof sub - n, " - by file type"); }
    { char sf[100]; ui_fit(F.s16, sub, SCR_W - 56, sf, sizeof sf); text_draw(s, F.s16, 28, fy + 6 + font_height(F.s20b) + 2, sf, C_INK); }
    static const char *const lab[3] = { "Save here", "Change folder", "Cancel" }; int by = fy + 74;
    for (int i = 0; i < 3; i++) button(s, 12, by + i * 50, SCR_W - 24, 42, lab[i], g_dsel == i, i == 2 && g_dsel != 2 ? C_RED : C_INK);
    ui_hints(s, "A|Choose;B|Cancel");
}
const Screen scr_dest = { "dest", d_enter, d_draw, d_key, NULL };

/* ---------- "File offer": pops up when a friend wants to send a file (mockups/file-offer.html) ---------- */
static char g_oxid[24]; static int g_oskip = 0, g_osel = 0;
void offer_maybe(void) {
    const Screen *t = app_top();
    if (!t || chat_quiet || g_oskip || !M.msgd_up || !strcmp(M.state, "not_logged_in") || !strncmp(t->name, "bank_", 5)) return;
    if (t == &scr_offer || t == &scr_kbd || t == &scr_login || t == &scr_signup || t == &scr_reset || t == &scr_nohelper || t == &scr_update ||
        t == &scr_dest || t == &scr_clash || t == &scr_xfer || t == &scr_browse) return;
    Xfer *x = model_xfer_first_offer(); if (!x) return;
    snprintf(g_oxid, sizeof g_oxid, "%s", x->xid); app_push(&scr_offer, g_oxid);
}
static void o_enter(void *arg) { (void)arg; g_osel = 0; }
static void o_close(void) { g_oskip = 1; app_pop(); g_oskip = 0; }
static void o_key(int b) {
    Xfer *x = model_xfer(g_oxid); int live = x && x->st == XS_OFFER;
    if (b == B_UP && g_osel > 0) { g_osel--; return; } if (b == B_DOWN && g_osel < 2) { g_osel++; return; }
    if (b == B_A) b = g_osel == 0 ? B_A : g_osel == 1 ? B_B : B_X;                  /* A presses the selected button */
    switch (b) {
    case B_A: if (live) { char id[24]; snprintf(id, sizeof id, "%s", g_oxid); o_close(); dest_start(id); } else app_pop(); break;
    case B_B: if (live) { model_file_simple("file_decline", x); x->st = XS_DECLINED; } app_pop(); break;
    case B_X: if (live) x->later = 1; app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void o_draw(SDL_Surface *s) {
    Xfer *x = model_xfer(g_oxid); ui_background(s);
    if (!x || x->st != XS_OFFER) {
        char t[80]; snprintf(t, sizeof t, x && x->st == XS_CANCELLED ? "%s cancelled" : "This offer is gone", x ? x->peer : "");
        ui_title(s, "File offer", x ? x->peer : ""); gfx_box(s, 12, LIST_Y + 60, SCR_W - 24, 130, 3, C_INK, C_WHITE, 3);
        centered(s, F.s20b, LIST_Y + 100, t, C_INK); if (x) { char n[140]; ui_fit(F.s16, x->name, SCR_W - 60, n, sizeof n); centered(s, F.s16, LIST_Y + 136, n, C_SUB); }
        ui_hints(s, "B|Close"); return;
    }
    char right[40], z[24], l2[80]; int n = 0; for (int i = 0; i < M.nx; i++) if (!M.x[i].out && M.x[i].st == XS_OFFER && !M.x[i].later) n++;
    snprintf(right, sizeof right, "from %s", x->peer); ui_title(s, "File offer", right); fmt_size(x->size, z, sizeof z);
    snprintf(l2, sizeof l2, "%s wants to send you a file", x->peer);
    int py = file_panel(s, LIST_Y, x->name, z, l2, 0x1f8a2c), hy = py + 10;
    text_draw(s, F.s16, 16, hy, "You choose where it is saved next.", C_INK);
    if (n > 1) { char c[24]; snprintf(c, sizeof c, "1 of %d", n); text_draw(s, F.s16b, SCR_W - 16 - text_width(F.s16b, c), hy + font_height(F.s16) + 2, c, C_INK); }
    int by = hy + font_height(F.s16) + 10; if (n > 1) by += 0;
    static const char *const lab[3] = { "Accept", "Decline", "Later" }; static const uint32_t bg[3] = { C_GREEN, C_RED, 0x9fd3f5 };
    for (int i = 0; i < 3; i++) { gfx_box(s, 12, by + i * 54, SCR_W - 24, 44, 3, C_INK, bg[i], 3);
        if (i == g_osel) gfx_rect(s, 22, by + i * 54 + 7, SCR_W - 44, 30, C_SELBAR);                 /* the selector: a blue bar in the middle of the button */
        text_draw(s, F.s20b, (SCR_W - text_width(F.s20b, lab[i])) / 2, by + i * 54 + (44 - font_height(F.s20b)) / 2, lab[i], i == g_osel ? C_WHITE : C_INK); }
    ui_hints(s, "A|Choose;Up/Down|Move;B|Decline;X|Later");
}
const Screen scr_offer = { "offer", o_enter, o_draw, o_key, NULL };

/* ---------- name already exists ---------- */
static int g_xsel = 0;
static void x_enter(void *arg) { (void)arg; g_xsel = 0; }
static void x_key(int b) {
    switch (b) {
    case B_UP: if (g_xsel > 0) g_xsel--; else g_xsel = 2; break;
    case B_DOWN: if (g_xsel < 2) g_xsel++; else g_xsel = 0; break;
    case B_A: if (g_xsel == 2) app_pop(); else d_go(g_xsel == 0 ? 1 : 2); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void x_draw(SDL_Surface *s) {
    Xfer *x = model_xfer(g_dxid); ui_background(s); if (!x) { ui_title(s, "File", ""); ui_hints(s, "B|Back"); return; }
    char pr[200], t[300], mine[100] = "", theirs[100], z[24], w[40], p[PATH_MAX], fit[300]; struct stat st;
    pretty(g_dir, pr, sizeof pr); snprintf(t, sizeof t, "%s already in %s", x->name, pr); ui_title(s, "Name already exists", "");
    wrapped(s, F.s20b, 16, LIST_Y, SCR_W - 32, t, C_INK, 0);
    join(p, sizeof p, g_dir, x->name); if (!stat(p, &st)) { fmt_size(st.st_size, z, sizeof z); fmt_when(st.st_mtime, w, sizeof w); snprintf(mine, sizeof mine, "%s - %s", z, w); }
    fmt_size(x->size, z, sizeof z); snprintf(theirs, sizeof theirs, "%s - just now", z);
    int y = LIST_Y + 72; char who[40]; snprintf(who, sizeof who, "%s's", x->peer);
    ui_list_frame(s, 12, y, SCR_W - 24, 126);
    text_draw(s, F.s16b, 28, y + 8, "Yours", C_SUB); text_draw(s, F.s20b, 28, y + 26, mine, C_INK); gfx_rect(s, 15, y + 60, SCR_W - 30, 3, C_ROWLINE);
    text_draw(s, F.s16b, 28, y + 70, who, C_SUB); text_draw(s, F.s20b, 28, y + 88, theirs, C_INK);
    static const char *const lab[3] = { "Keep both", "Replace mine", "Cancel" }; int by = y + 140;
    for (int i = 0; i < 3; i++) button(s, 12, by + i * 46, SCR_W - 24, 38, lab[i], g_xsel == i, i == 1 && g_xsel != 1 ? C_RED : C_INK);
    char nn[260]; next_free(g_dir, x->name, nn, sizeof nn); snprintf(t, sizeof t, "Keep both saves yours as \"%s\".", nn); ui_fit(F.s16, t, SCR_W - 32, fit, sizeof fit);
    text_draw(s, F.s16, 16, by + 3 * 46 + 2, fit, C_INK);
    ui_hints(s, "A|Choose;B|Cancel");
}
const Screen scr_clash = { "clash", x_enter, x_draw, x_key, NULL };

/* ---------- progress / result ---------- */
static int g_rsel = 0; static time_t g_pin;
static void p_enter(void *arg) { (void)arg; g_rsel = 0; g_pin = time(NULL); }
static void p_key(int b) {
    Xfer *x = xs_cur();
    if (b == B_MENU) { app_quit(); return; }
    if (!x || x->st == XS_HASH) { if (b == B_B || b == B_A) app_pop(); return; }
    if (x->st == XS_P2PFAIL && x->out) {
        if (b == B_UP && g_rsel > 0) g_rsel--; else if (b == B_DOWN && g_rsel < 1) g_rsel++;
        else if (b == B_A && g_rsel == 0 && x->relay_ok) { model_file_simple("file_use_relay", x); x->st = XS_ACTIVE; x->done = 0; x->mode[0] = 0; }
        else if (b == B_B || (b == B_A && (g_rsel == 1 || !x->relay_ok))) { model_file_simple("file_cancel", x); x->st = XS_CANCELLED; app_pop(); }
        return;
    }
    if (x->st >= XS_DONE) { if (b == B_A || b == B_B) app_pop(); return; }
    if (b == B_B || b == B_A) { if (x->xid[0]) model_file_simple("file_cancel", x); x->st = XS_CANCELLED; app_pop(); }
}
static void p_draw(SDL_Surface *s) {
    Xfer *x = xs_cur(); ui_background(s);
    if (!x) {
        ui_title(s, "File", "");
        if (time(NULL) - g_pin > 8) { centered(s, F.s20b, 150, "Nothing is happening.", C_RED); wrapped(s, F.s20, 40, 190, SCR_W - 80, "The Miychat helper may be out of date. Restart the Miyoo, then try again.", C_INK, 1); }
        else centered(s, F.s20b, 160, "Getting ready...", C_INK);
        ui_hints(s, "B|Back"); return;
    }
    char t[160], name[140], z1[24], z2[24], line[160];
    snprintf(t, sizeof t, x->out ? "Sending to %s" : "Receiving from %s", x->peer); ui_title(s, t, "");
    ui_fit(F.s20b, x->name, SCR_W - 60, name, sizeof name); fmt_size(x->size, z2, sizeof z2);
    if (x->st == XS_P2PFAIL && x->out) {
        snprintf(t, sizeof t, "Send failed to %s", x->peer); ui_title(s, t, "");
        centered(s, F.s24b, TITLE_H + 40, "Couldn't send it yet", C_RED);
        if (x->relay_ok) wrapped(s, F.s20, 40, TITLE_H + 90, SCR_W - 80, "Please try again in a moment.", C_INK, 1);
        else wrapped(s, F.s20, 40, TITLE_H + 90, SCR_W - 80, "That file is too big to send.", C_INK, 1);
        int by = TITLE_H + 210; if (x->relay_ok) button(s, 140, by, SCR_W - 280, 44, "Try again", g_rsel == 0, C_INK);
        button(s, 140, by + 56, SCR_W - 280, 44, "Cancel", g_rsel == 1 || !x->relay_ok, C_INK);
        ui_hints(s, x->relay_ok ? "A|Select;B|Cancel" : "A|OK;B|Cancel"); return;
    }
    uint32_t scol = 0x1f8a2c; char status[160] = "";
    if (x->st >= XS_DONE) {
        const char *head = x->st == XS_DONE ? (x->out ? "Sent!" : "Saved!") : x->st == XS_DECLINED ? "Declined" : x->st == XS_CANCELLED ? "Cancelled" : "Didn't work";
        scol = x->st == XS_DONE ? 0x1f8a2c : C_RED;
        if (x->st == XS_DONE) { if (x->out) snprintf(line, sizeof line, "%s arrived at %s's Miyoo", z2, x->peer); else { char pr[200]; pretty(x->path, pr, sizeof pr); snprintf(line, sizeof line, "%s - %s", z2, pr); } }
        else if (x->st == XS_DECLINED) snprintf(line, sizeof line, "%s didn't take the file", x->peer);
        else if (x->st == XS_CANCELLED) snprintf(line, sizeof line, "The transfer was cancelled");
        else why(x->reason, line, sizeof line);
        snprintf(status, sizeof status, "%s", head);
        int py = file_panel(s, LIST_Y, x->name, z2, status, scol);
        wrapped(s, F.s16, 16, py + 12, SCR_W - 32, line, C_INK, 0);
        if (x->st == XS_DONE && !x->out) text_draw(s, F.s16, 16, py + 12 + 3 * (font_height(F.s16) + 2) + 4, "Checked: it matches exactly what was sent.", C_SUB);
        button(s, 12, py + 12 + 4 * (font_height(F.s16) + 2) + 8, SCR_W - 24, 44, "OK", 1, C_INK);
        ui_hints(s, "A|OK"); return;
    }
    if (x->st == XS_HASH) snprintf(status, sizeof status, "Getting the file ready...");
    else if (x->st == XS_WAIT) snprintf(status, sizeof status, "Waiting for %s to accept...", x->peer);
    else { const char *how = x->out ? "Sending" : "Receiving";
        if (x->mode[0] && x->rate > 0) { char r[24]; fmt_size((long long)x->rate, r, sizeof r); snprintf(status, sizeof status, "%s - %s/s", how, r); } else snprintf(status, sizeof status, "%s", how); }
    int py = file_panel(s, LIST_Y, x->name, z2, status, x->st == XS_ACTIVE ? C_SUB : 0x1f8a2c);
    if (x->st == XS_ACTIVE) {
        int pc = x->size > 0 ? (int)(x->done * 100 / x->size) : 0; fmt_size(x->done, z1, sizeof z1);
        bar(s, 12, py + 16, SCR_W - 24, 30, x->done, x->size);
        snprintf(line, sizeof line, "%d%%  -  %s of %s", pc, z1, z2); centered(s, F.s20b, py + 56, line, C_INK);
    }
    { int cy = py + (x->st == XS_ACTIVE ? 104 : 24); gfx_box(s, 12, cy, SCR_W - 24, 44, 3, C_INK, C_RED, 3); gfx_rect(s, 22, cy + 7, SCR_W - 44, 30, C_SELBAR); centered(s, F.s20b, cy + (44 - font_height(F.s20b)) / 2, "Cancel", C_WHITE); }
    ui_hints(s, "A|Cancel");
}
static void p_event(const J *ev) { (void)ev; }
const Screen scr_xfer = { "xfer", p_enter, p_draw, p_key, p_event };

/* ---------- Miychat Play: pick a game, invite a friend, answer an invitation (mockups: Miychat Play - app mockups) ---------- */
/* The system folder under Roms decides the core: Onion's netplay_cores.conf ("SFC;snes9x2005_libretro.so;..."), "none" = no Netplay. */
static int play_core_for(const char *rom, char *core, int ccap, char *sys, int scap) {
    const char *p = strstr(rom, "/Roms/"); if (!p) return 0;
    p += 6; const char *e = strchr(p, '/'); if (!e || e == p || (size_t)(e - p) >= (size_t)scap) return 0;
    snprintf(sys, scap, "%.*s", (int)(e - p), p);
    char cf[PATH_MAX]; join(cf, sizeof cf, sd_root(), ".tmp_update/config/netplay_cores.conf");
    FILE *f = fopen(cf, "r"); if (!f) return 0;
    char line[300]; int ok = 0;
    while (!ok && fgets(line, sizeof line, f)) {
        char *a = strchr(line, ';'); if (!a) continue; *a++ = 0; if (strcasecmp(line, sys)) continue;
        char *b = strchr(a, ';'); if (b) *b = 0; a[strcspn(a, "\r\n")] = 0;
        if (!a[0] || !strcmp(a, "none") || strlen(a) >= (size_t)ccap) break;
        char cp[PATH_MAX], rel[160]; snprintf(rel, sizeof rel, "RetroArch/.retroarch/cores/%s", a); join(cp, sizeof cp, sd_root(), rel);
        if (!exists(cp)) break;
        snprintf(core, ccap, "%s", a); ok = 1;
    }
    fclose(f); return ok;
}
static void stem_of(const char *path, char *out, int cap) {
    const char *b = strrchr(path, '/'); b = b ? b + 1 : path; snprintf(out, cap, "%s", b);
    char *d = strrchr(out, '.'); if (d && d != out) *d = 0;
}

/* a plain notice: title, a few wrapped lines, B closes (or A) */
static char g_nt_title[40], g_nt_text[300], g_nt_hint[24]; static int g_nt_wait;
static void note_open(const char *title, const char *text, int waiting) {
    snprintf(g_nt_title, sizeof g_nt_title, "%s", title); snprintf(g_nt_text, sizeof g_nt_text, "%s", text); g_nt_wait = waiting;
    snprintf(g_nt_hint, sizeof g_nt_hint, "%s", waiting ? "" : "A|OK;B|Close");
    if (app_top() == &scr_note) app_dirty(); else app_push(&scr_note, NULL);
}
static void n_enter(void *arg) { (void)arg; }
static void n_key(int b) {
    if (b == B_MENU) { app_quit(); return; }
    if ((b == B_A || b == B_B) && !g_nt_wait) app_pop(); else if (b == B_B && g_nt_wait) { ipc_send("{\"t\":\"play_stop\"}"); app_pop(); }
}
static void n_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, g_nt_title, ""); gfx_box(s, 12, LIST_Y + 20, SCR_W - 24, 170, 3, C_INK, C_WHITE, 3);
    wrapped(s, F.s20b, 28, LIST_Y + 40, SCR_W - 56, g_nt_text, C_INK, 0);
    ui_hints(s, g_nt_wait ? "B|Cancel" : "A|OK;B|Close");
}
const Screen scr_note = { "note", n_enter, n_draw, n_key, NULL };

/* host: a game was picked in the browser */
/* the cores the host can pick for this game: installed, able to do Netplay (the core's .info says it can save states) and for the same system as OnionOS's own choice */
typedef struct { char so[100], name[80], full[100]; int dflt; } PCore;
#define MAXPCORE 16
static PCore g_pc[MAXPCORE]; static int g_npc, g_pcsel, g_pctop;
static int info_val(const char *path, const char *key, char *out, int cap) {                  /* key = "value" in a libretro .info file */
    FILE *f = fopen(path, "r"); if (!f) return 0; char l[600]; size_t kl = strlen(key); int ok = 0;
    while (!ok && fgets(l, sizeof l, f)) {
        if (strncmp(l, key, kl)) continue; const char *q = l + kl; while (*q == ' ') q++; if (*q != '=') continue;
        q = strchr(q, '"'); if (!q) continue; q++; const char *e = strchr(q, '"'); if (!e) continue;
        snprintf(out, cap, "%.*s", (int)(e - q), q); ok = 1;
    }
    fclose(f); return ok;
}
static int ext_listed(const char *list, const char *ext) {                                      /* "smc|sfc|zip" contains ext? */
    size_t n = strlen(ext); if (!n) return 0;
    for (const char *p = list; *p; ) { const char *e = strchr(p, '|'); size_t l = e ? (size_t)(e - p) : strlen(p); if (l == n && !strncasecmp(p, ext, n)) return 1; if (!e) break; p = e + 1; }
    return 0;
}
static int pc_less(const void *a, const void *b) { const PCore *x = a, *y = b; if (x->dflt != y->dflt) return y->dflt - x->dflt; return strcasecmp(x->name, y->name); }
static void play_cores_for(const char *rom, const char *dflt) {
    g_npc = 0; char cdir[PATH_MAX]; join(cdir, sizeof cdir, sd_root(), "RetroArch/.retroarch/cores");
    char ip[PATH_MAX], sid[60] = "", rel[140]; snprintf(rel, sizeof rel, "%.*s.info", (int)(strlen(dflt) - 3), dflt); join(ip, sizeof ip, cdir, rel);
    int have_sid = info_val(ip, "systemid", sid, sizeof sid);
    const char *dot = strrchr(rom, '.'), *sl = strrchr(rom, '/'); char ext[16] = ""; if (dot && (!sl || dot > sl) && strlen(dot + 1) < sizeof ext) snprintf(ext, sizeof ext, "%s", dot + 1);
    DIR *d = opendir(cdir); if (!d) { return; } struct dirent *e;
    while ((e = readdir(d)) && g_npc < MAXPCORE) {
        size_t n = strlen(e->d_name); if (n < 13 || strcmp(e->d_name + n - 12, "_libretro.so")) continue;
        int isd = !strcmp(e->d_name, dflt);
        char inf[PATH_MAX], v[300], full[120]; snprintf(rel, sizeof rel, "%.*s.info", (int)(n - 3), e->d_name); join(inf, sizeof inf, cdir, rel);
        if (!isd) {
            if (!info_val(inf, "savestate", v, sizeof v) || strcmp(v, "true")) continue;            /* Netplay needs save states */
            if (!have_sid || !info_val(inf, "systemid", v, sizeof v) || strcmp(v, sid)) continue;     /* same system as the default */
            if (strcasecmp(ext, "zip") && strcasecmp(ext, "7z") && (!info_val(inf, "supported_extensions", v, sizeof v) || !ext_listed(v, ext))) continue;
        }
        PCore *c = &g_pc[g_npc++]; memset(c, 0, sizeof *c); snprintf(c->so, sizeof c->so, "%s", e->d_name); c->dflt = isd;
        if (!info_val(inf, "display_name", full, sizeof full)) snprintf(full, sizeof full, "%.*s", (int)(n - 12), e->d_name);
        snprintf(c->full, sizeof c->full, "%s", full);
        const char *lp = strrchr(full, '('), *rp = strrchr(full, ')');
        if (lp && rp && rp > lp + 1) snprintf(c->name, sizeof c->name, "%.*s", (int)(rp - lp - 1), lp + 1); else snprintf(c->name, sizeof c->name, "%s", full);
    }
    closedir(d); qsort(g_pc, g_npc, sizeof g_pc[0], pc_less);
}
static int not_a_game(const char *name);
static char g_pm_core[100];
static void play_go(const char *peer, const char *rom, int lan) {
    char core[100], sys[40], game[128], eg[300], er[PATH_MAX * 2], line[PATH_MAX * 2 + 500];
    if (not_a_game(rom)) { note_open("Cannot play together", "That file is a save or other extra, not a game. Pick the game itself.", 0); return; }
    if (!play_core_for(rom, core, sizeof core, sys, sizeof sys)) { note_open("Cannot play together", "This system has no Netplay core on this device, so it cannot be played together over the internet.", 0); return; }
    if (g_pm_core[0]) snprintf(core, sizeof core, "%s", g_pm_core);                                   /* the host's choice (only ever one the list offered) */
    stem_of(rom, game, sizeof game); j_escape(eg, sizeof eg, game); j_escape(er, sizeof er, rom);
    char ec[140], es[80]; j_escape(ec, sizeof ec, core); j_escape(es, sizeof es, sys);
    snprintf(line, sizeof line, "{\"t\":\"play_host\",\"to\":\"%s\",\"rom\":\"%s\",\"core\":\"%s\",\"game\":\"%s\",\"system\":\"%s\",\"lan\":%d}", peer, er, ec, eg, es, lan);
    if (ipc_send(line)) { note_open("Play together", "Cannot reach the message helper.", 0); return; }
    note_open("Play together", "Starting the game...", 1);
}
/* after the game is picked: how should the friend connect? */
static char g_pm_peer[20], g_pm_rom[PATH_MAX]; static int g_pm_sel;
extern const Screen scr_playmode, scr_corepick;
static void pm_enter(void *arg) { (void)arg; g_pm_sel = 0; }
static void pm_key(int b) {
    switch (b) {
    case B_UP: case B_DOWN: g_pm_sel = !g_pm_sel; break;
    case B_A: play_go(g_pm_peer, g_pm_rom, g_pm_sel == 1); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void pm_draw(SDL_Surface *s) {
    static const char *const lab[2] = { "Internet", "LAN (on same network)" };
    static const char *const sub[2] = { "Direct if your router allows it, otherwise relay", "Fastest. Only works if you both use the same Wi-Fi" };
    char game[128]; stem_of(g_pm_rom, game, sizeof game);
    ui_background(s); ui_title(s, "Play together", game); text_draw(s, F.s16, 16, LIST_Y + 2, "How should your friend connect?", C_SUB);
    const int X = 12, W = SCR_W - 24, Y = LIST_Y + 28, LH = font_height(F.s16) + 2; char tl[4][256]; int nl = 1;
    for (int i = 0; i < 2; i++) { int k = text_wrap(F.s16, sub[i], W - 40, tl, 4); if (k > nl) nl = k; }
    const int RH = 66 + (nl - 1) * LH;                                                 /* the wide fonts need two lines */
    ui_list_frame(s, X, Y, W, 2 * RH + 6);
    for (int i = 0; i < 2; i++) {
        int ry = Y + 3 + i * RH; row_bg(s, X + 3, ry, W - 6, RH, i == g_pm_sel, i < 1);
        text_draw(s, F.s20b, X + 20, ry + 8, lab[i], C_INK); wrapped(s, F.s16, X + 20, ry + 36, W - 40, sub[i], i == g_pm_sel ? C_INK : C_SUB, 0);
    }
    wrapped(s, F.s16, 16, Y + 2 * RH + 16, SCR_W - 32, "Internet is the safe choice if your friend is elsewhere.", C_SUB, 0);
    ui_hints(s, "A|Start;B|Back");
}
const Screen scr_playmode = { "playmode", pm_enter, pm_draw, pm_key, NULL };
static void play_start(const char *peer, const char *rom) {
    char core[100], sys[40];
    if (!play_core_for(rom, core, sizeof core, sys, sizeof sys)) { note_open("Cannot play together", "This system has no Netplay core on this device, so it cannot be played together over the internet.", 0); return; }
    snprintf(g_pm_peer, sizeof g_pm_peer, "%s", peer); snprintf(g_pm_rom, sizeof g_pm_rom, "%s", rom); snprintf(g_pm_core, sizeof g_pm_core, "%s", core);
    play_cores_for(rom, core); g_pcsel = 0; g_pctop = 0;
    app_push(g_npc > 1 ? &scr_corepick : &scr_playmode, NULL);                                        /* only a real choice gets a screen */
}
static void cp_enter(void *arg) { (void)arg; }
static void cp_key(int b) {
    switch (b) {
    case B_UP: if (g_pcsel > 0) g_pcsel--; else g_pcsel = g_npc - 1; break;
    case B_DOWN: if (g_pcsel < g_npc - 1) g_pcsel++; else g_pcsel = 0; break;
    case B_A: snprintf(g_pm_core, sizeof g_pm_core, "%s", g_pc[g_pcsel].so); app_push(&scr_playmode, NULL); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
    if (g_pcsel < g_pctop) g_pctop = g_pcsel; if (g_pcsel >= g_pctop + 4) g_pctop = g_pcsel - 3;
}
static void cp_draw(SDL_Surface *s) {
    char game[128]; stem_of(g_pm_rom, game, sizeof game);
    ui_background(s); ui_title(s, "Play together", game); text_draw(s, F.s16, 16, LIST_Y + 2, "Which core? You both need the same one.", C_SUB);
    const int X = 12, W = SCR_W - 24, RH = 62, Y = LIST_Y + 26, VIS = 4; ui_list_frame(s, X, Y, W, VIS * RH + 6);
    for (int i = 0; i < VIS && g_pctop + i < g_npc; i++) {
        const PCore *c = &g_pc[g_pctop + i]; int ry = Y + 3 + i * RH, sel = g_pctop + i == g_pcsel; row_bg(s, X + 3, ry, W - 6, RH, sel, i < VIS - 1);
        text_draw(s, F.s20b, X + 20, ry + 6, c->name, C_INK); ui_text_fit(s, F.s16, X + 20, ry + 34, W - 40, c->full, sel ? C_INK : C_SUB);
        if (c->dflt) text_draw(s, F.s16b, X + W - 20 - text_width(F.s16b, "default"), ry + 8, "default", 0x1f8a2c);
    }
    wrapped(s, F.s16, 16, Y + VIS * RH + 12, SCR_W - 32, g_npc > VIS ? "Only cores that can do Netplay are listed. Up/Down for more." : "Only cores that can do Netplay are listed.", C_SUB, 0);
    ui_hints(s, "A|Pick;B|Back");
}
const Screen scr_corepick = { "corepick", cp_enter, cp_draw, cp_key, NULL };
void play_browse(const char *peer) { char r[PATH_MAX]; roms_dir(r, sizeof r); browse_start(BR_PLAY, r, r, peer); }

/* invitations that arrived (from the server through msgd) */
typedef struct { char iid[40], from[20], game[128], system[40], core[100], core_sha[70], mode[10], addr[96], session[48], nick[32], coreok[10], ra[20], ra_me[20]; long long port; int later; } Inv;
#define MAXINV 4
static Inv g_inv[MAXINV]; static int g_ninv; static int g_isel = 0; static char g_iiid[40];
static Inv *inv_find(const char *iid) { for (int i = 0; i < g_ninv; i++) if (!strcmp(g_inv[i].iid, iid)) return &g_inv[i]; return NULL; }
static void inv_drop(const char *iid) { for (int i = 0; i < g_ninv; i++) if (!strcmp(g_inv[i].iid, iid)) { g_inv[i] = g_inv[--g_ninv]; return; } }
static Inv *inv_first(void) { for (int i = 0; i < g_ninv; i++) if (!g_inv[i].later) return &g_inv[i]; return NULL; }
static int not_a_game(const char *name) {                                         /* saves, states, pictures... that sit next to a game and share its name */
    static const char *const x[] = { "srm", "sav", "rtc", "state", "png", "jpg", "jpeg", "bmp", "txt", "cfg", "xml", "db", "ips", "ups", "bps", "cht", "sub", "lrm", "bak", "tmp", "log", "json", NULL };
    const char *dot = strrchr(name, '.'); if (!dot) return 0; dot++;
    for (int i = 0; x[i]; i++) if (!strcasecmp(dot, x[i])) return 1;
    return !strncasecmp(dot, "state", 5) || (!strncasecmp(dot, "st", 2) && dot[2] >= '0' && dot[2] <= '9' && !dot[3]);
}
static int find_rom(const Inv *v, char *out, int cap) {                           /* Roms/<system>/<game>.<any extension> */
    char dir[PATH_MAX], rel[200]; snprintf(rel, sizeof rel, "Roms/%s", v->system); join(dir, sizeof dir, sd_root(), rel);
    DIR *d = opendir(dir); if (!d) return 0; struct dirent *e; int ok = 0;
    while (!ok && (e = readdir(d))) {
        if (e->d_name[0] == '.' || not_a_game(e->d_name)) continue; char st[160]; stem_of(e->d_name, st, sizeof st);
        if (!strcasecmp(st, v->game)) { char p[PATH_MAX]; join(p, sizeof p, dir, e->d_name); struct stat sb; if (!stat(p, &sb) && S_ISREG(sb.st_mode)) { snprintf(out, cap, "%s", p); ok = 1; } }
    }
    closedir(d); return ok;
}
static void inv_check(const Inv *v) {
    char ec[140], es[90], ei[60], line[400]; j_escape(ec, sizeof ec, v->core); j_escape(es, sizeof es, v->core_sha); j_escape(ei, sizeof ei, v->iid);
    snprintf(line, sizeof line, "{\"t\":\"play_check\",\"iid\":\"%s\",\"core\":\"%s\",\"core_sha\":\"%s\"}", ei, ec, es); ipc_send(line);
}
void invite_maybe(void) {
    const Screen *t = app_top();
    if (!t || chat_quiet || !M.msgd_up || !strcmp(M.state, "not_logged_in") || !strncmp(t->name, "bank_", 5)) return;
    if (t == &scr_invite || t == &scr_note || t == &scr_offer || t == &scr_kbd || t == &scr_login || t == &scr_signup || t == &scr_reset || t == &scr_nohelper || t == &scr_update ||
        t == &scr_dest || t == &scr_clash || t == &scr_xfer || t == &scr_browse) return;
    Inv *v = inv_first(); if (!v) return;
    snprintf(g_iiid, sizeof g_iiid, "%s", v->iid); app_push(&scr_invite, g_iiid);
}
void play_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "play_invite")) {
        const char *iid = j_str(ev, "iid", ""); if (!iid[0]) return;
        Inv *old = inv_find(iid);
        if (old) {                                                                  /* the same invitation again: the host is ready, the way in is here */
            snprintf(old->mode, sizeof old->mode, "%s", j_str(ev, "mode", old->mode)); snprintf(old->addr, sizeof old->addr, "%s", j_str(ev, "addr", ""));
            snprintf(old->session, sizeof old->session, "%s", j_str(ev, "session", "")); old->port = j_int(ev, "port", 0); M.seq++; return;
        }
        if (g_ninv >= MAXINV) return;
        Inv *v = &g_inv[g_ninv++]; memset(v, 0, sizeof *v);
        snprintf(v->iid, sizeof v->iid, "%s", iid); snprintf(v->from, sizeof v->from, "%s", j_str(ev, "from", "")); snprintf(v->game, sizeof v->game, "%s", j_str(ev, "game", ""));
        snprintf(v->system, sizeof v->system, "%s", j_str(ev, "system", "")); snprintf(v->core, sizeof v->core, "%s", j_str(ev, "core", "")); snprintf(v->core_sha, sizeof v->core_sha, "%s", j_str(ev, "core_sha", ""));
        snprintf(v->mode, sizeof v->mode, "%s", j_str(ev, "mode", "")); snprintf(v->addr, sizeof v->addr, "%s", j_str(ev, "addr", "")); snprintf(v->session, sizeof v->session, "%s", j_str(ev, "session", ""));
        snprintf(v->nick, sizeof v->nick, "%s", j_str(ev, "nick", "")); v->port = j_int(ev, "port", 0); snprintf(v->coreok, sizeof v->coreok, "?"); snprintf(v->ra, sizeof v->ra, "%s", j_str(ev, "ra", ""));
        inv_check(v);
    } else if (!strcmp(t, "play_cancelled")) inv_drop(j_str(ev, "iid", ""));
    else if (!strcmp(t, "play_checked")) { Inv *v = inv_find(j_str(ev, "iid", "")); if (v) { snprintf(v->coreok, sizeof v->coreok, "%s", j_str(ev, "core", "?")); snprintf(v->ra_me, sizeof v->ra_me, "%s", j_str(ev, "ra", "")); } }
    else if (!strcmp(t, "play_rom_ready")) { if (app_top() == &scr_note && g_nt_wait) app_pop(); Inv *v = inv_find(j_str(ev, "iid", "")); if (v) inv_check(v); }   /* the game arrived: back to the invitation, which now checks the core */
    else if (!strcmp(t, "play_launch")) app_quit();                                        /* RetroArch takes the screen: OnionOS runs the command after we exit */
    else if (!strcmp(t, "play_error")) note_open("Play together", j_str(ev, "msg", "Something went wrong."), 0);
    else if (!strcmp(t, "play_answer") && !strcmp(j_str(ev, "answer", ""), "decline")) { char m[100]; snprintf(m, sizeof m, "%s said no.", j_str(ev, "by", "Your friend")); note_open("Play together", m, 0); }
    else if (!strcmp(t, "error") && !strcmp(j_str(ev, "code", ""), "offline") && app_top() == &scr_note && g_nt_wait) note_open("Play together", "Your friend went offline.", 0);
    if (!strcmp(t, "play_invite") || !strcmp(t, "status") || !strcmp(t, "auth_ok") || !strcmp(t, "friends")) invite_maybe();
}

static void iv_enter(void *arg) { (void)arg; g_isel = 0; }
static int iv_can_join(const Inv *v, char *why, int wcap) {
    char rom[PATH_MAX]; why[0] = 0;
    if (!find_rom(v, rom, sizeof rom)) { snprintf(why, wcap, "You do not have this game. %s can send you a copy.", v->from); return 0; }
    if (!strcmp(v->coreok, "missing")) { snprintf(why, wcap, "You need the core for this game. %s can send you theirs; it is used for this game only.", v->from); return 0; }
    if (!strcmp(v->coreok, "differs")) { snprintf(why, wcap, "Your core differs from %s's. %s can send theirs; it is used for this game only.", v->from, v->from); return 0; }
    if (strcmp(v->coreok, "ok")) { snprintf(why, wcap, "Checking..."); return 0; }
    if (!strcmp(v->mode, "wait")) { snprintf(why, wcap, "%s is getting the game ready...", v->from); return 0; }      /* Join turns on by itself when the host's details arrive */
    return 1;
}
static int iv_core_offer(const Inv *v) {                                           /* the game is here but the core is not (or differs): the host's can be borrowed */
    char rom[PATH_MAX]; return find_rom(v, rom, sizeof rom) && (!strcmp(v->coreok, "missing") || !strcmp(v->coreok, "differs"));
}
static int iv_rom_offer(const Inv *v) { char rom[PATH_MAX]; return !find_rom(v, rom, sizeof rom); }   /* the game is not here: the host's copy can be sent */
static void iv_key(int b) {
    Inv *v = inv_find(g_iiid); char why[120];
    if (b == B_UP && g_isel > 0) { g_isel--; return; } if (b == B_DOWN && g_isel < 2) { g_isel++; return; }
    if (b == B_MENU) { app_quit(); return; }
    if (b == B_A) b = g_isel == 0 ? B_A : g_isel == 1 ? B_B : B_X;
    if (!v) { if (b == B_A || b == B_B || b == B_X) app_pop(); return; }
    if (b == B_A) {
        if (iv_rom_offer(v)) {                                                      /* the button press is the consent: the host sends the game into Roms/<system>/ */
            char ei[60], line[160], m[160]; j_escape(ei, sizeof ei, v->iid);
            snprintf(line, sizeof line, "{\"t\":\"play_getrom\",\"iid\":\"%s\"}", ei); snprintf(m, sizeof m, "Getting the game from %s...", v->from);
            if (ipc_send(line)) note_open("Play together", "Cannot reach the message helper.", 0); else note_open("Play together", m, 1);
            return;
        }
        if (iv_core_offer(v)) {                                                     /* the button press is the consent: msgd asks the host for the core, used for this game only */
            char rom[PATH_MAX], er[PATH_MAX * 2], ei[60], line[PATH_MAX * 2 + 200]; find_rom(v, rom, sizeof rom); j_escape(er, sizeof er, rom); j_escape(ei, sizeof ei, v->iid);
            snprintf(line, sizeof line, "{\"t\":\"play_getcore\",\"iid\":\"%s\",\"rom\":\"%s\"}", ei, er);
            char m[160]; snprintf(m, sizeof m, "Getting the core from %s...", v->from);
            if (ipc_send(line)) note_open("Play together", "Cannot reach the message helper.", 0); else note_open("Play together", m, 1);
            return;
        }
        if (!iv_can_join(v, why, sizeof why)) return;
        char rom[PATH_MAX], er[PATH_MAX * 2], ec[140], ea[200], es[100], ei[60], line[PATH_MAX * 2 + 600];
        find_rom(v, rom, sizeof rom); j_escape(er, sizeof er, rom); j_escape(ec, sizeof ec, v->core); j_escape(ea, sizeof ea, v->addr); j_escape(es, sizeof es, v->session); j_escape(ei, sizeof ei, v->iid);
        snprintf(line, sizeof line, "{\"t\":\"play_join\",\"iid\":\"%s\",\"rom\":\"%s\",\"core\":\"%s\",\"mode\":\"%s\",\"addr\":\"%s\",\"port\":%lld,\"session\":\"%s\"}", ei, er, ec, v->mode, ea, v->port, es);
        inv_drop(g_iiid); chat_quiet = 1; app_pop(); chat_quiet = 0;
        if (ipc_send(line)) note_open("Play together", "Cannot reach the message helper.", 0); else note_open("Play together", "Starting the game...", 1);
    } else if (b == B_B) {
        char ei[60], line[160]; j_escape(ei, sizeof ei, v->iid); snprintf(line, sizeof line, "{\"t\":\"play_decline\",\"iid\":\"%s\"}", ei); ipc_send(line); inv_drop(g_iiid); app_pop();
    } else if (b == B_X) { v->later = 1; app_pop(); }
}
static int ra_cmp(const char *a, const char *b) {                                   /* <0: a older than b, 0 same, >0 newer */
    for (int i = 0; i < 3; i++) { long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10); if (x != y) return x < y ? -1 : 1; if (*a == '.') a++; if (*b == '.') b++; }
    return 0;
}
static int iv_ra_note(const Inv *v, char *out, int cap) {                          /* a different RetroArch version than the host's: a note, never a block */
    if (!v->ra[0] || !v->ra_me[0] || !ra_cmp(v->ra_me, v->ra)) return 0;
    snprintf(out, cap, "Your RetroArch (%s) is %s than the host's (%s). It should work, but may glitch.", v->ra_me, ra_cmp(v->ra_me, v->ra) < 0 ? "older" : "newer", v->ra); return 1;
}
static void iv_draw(SDL_Surface *s) {
    Inv *v = inv_find(g_iiid); ui_background(s);
    if (!v) { ui_title(s, "Invitation", ""); gfx_box(s, 12, LIST_Y + 60, SCR_W - 24, 100, 3, C_INK, C_WHITE, 3); centered(s, F.s20b, LIST_Y + 96, "This invitation is gone", C_INK); ui_hints(s, "B|Close"); return; }
    char right[40], l2[100], why[120], rom[PATH_MAX]; snprintf(right, sizeof right, "from %s", v->from); ui_title(s, "Invitation", right);
    snprintf(l2, sizeof l2, "%s invites you to play", v->from);
    char sysl[100]; snprintf(sysl, sizeof sysl, "%s%s", v->system, !strcmp(v->mode, "lan") ? " - LAN (on same network)" : "");
    int py = file_panel(s, LIST_Y, v->game, sysl, l2, 0x1f8a2c), hy = py + 8;
    int can = iv_can_join(v, why, sizeof why), have = find_rom(v, rom, sizeof rom), offer = iv_core_offer(v) || iv_rom_offer(v);
    char st[160]; snprintf(st, sizeof st, "Game: %s   Core: %s", have ? "found" : "missing", !strcmp(v->coreok, "ok") ? "ready" : !strcmp(v->coreok, "?") ? "checking" : v->coreok);
    int waiting = !strcmp(v->mode, "wait") && !strcmp(v->coreok, "ok") && have;
    text_draw(s, F.s16b, 16, hy, st, can || waiting ? 0x1f8a2c : C_RED);
    char rnote[200]; int note = iv_ra_note(v, rnote, sizeof rnote); int ny = hy + font_height(F.s16b) + 2;
    int slot = 2 * (font_height(F.s16) + 2) + 4, extra = 0;
    if (note && (can || offer)) {                                                    /* the box grows with the text: the wide fonts need three lines */
        char tmpl[6][256]; int nl = text_wrap(F.s16, rnote, SCR_W - 40, tmpl, 6); int bh = nl * (font_height(F.s16) + 2) + 6; if (bh < slot) bh = slot; extra = bh - slot + 4;
        gfx_box(s, 12, ny - 1, SCR_W - 24, bh, 3, C_INK, 0xfff3c4, 3); wrapped(s, F.s16, 20, ny + 2, SCR_W - 40, rnote, C_INK, 0); }
    else if (!can && strcmp(why, "Checking...")) wrapped(s, F.s16, 16, hy + font_height(F.s16b) + 2, SCR_W - 32, why, C_INK, 0);
    else if (can) wrapped(s, F.s16, 16, hy + font_height(F.s16b) + 2, SCR_W - 32, "The game opens in RetroArch. Quit it to come back.", C_SUB, 0);
    int by = hy + font_height(F.s16b) + 2 + 2 * (font_height(F.s16) + 2) + 6 + extra;
    const char *const lab[3] = { iv_rom_offer(v) ? "Get the game and join" : offer ? "Get the core and join" : waiting ? "Join (waiting for host)" : note ? "Join anyway" : "Join", "Decline", "Later" }; static const uint32_t bg[3] = { C_GREEN, C_RED, 0x9fd3f5 };
    for (int i = 0; i < 3; i++) { gfx_box(s, 12, by + i * 50, SCR_W - 24, 42, 3, C_INK, i == 0 && !can && !offer ? 0xc9d6df : bg[i], 3);
        if (i == g_isel) gfx_rect(s, 22, by + i * 50 + 6, SCR_W - 44, 30, C_SELBAR);
        text_draw(s, F.s20b, (SCR_W - text_width(F.s20b, lab[i])) / 2, by + i * 50 + (42 - font_height(F.s20b)) / 2, lab[i], i == g_isel ? C_WHITE : (i == 0 && !can && !offer ? C_SUB : C_INK)); }
    ui_hints(s, "A|Choose;Up/Down|Move;B|Decline;X|Later");
}
const Screen scr_invite = { "invite", iv_enter, iv_draw, iv_key, NULL };
