/* Friends list. */
#include "app.h"
#include "ota.h"
#include <stdio.h>
#include <string.h>

#include <strings.h>
#define ROW_H 72
#define HEAD_H 32
#define LIST_Y (TITLE_H + 12)
static int g_top = 0, g_bar = -1;                       /* g_bar: -1 = the list has focus, 0.. = a button on the action bar */
static int g_sort = 0;                                  /* 0 online first, 1 playing first, 2 unread first, 3 A-Z */
static char g_seluser[20] = "";                         /* the selected friend (by name, so a re-sort keeps it) */
static const char *const SORTS[] = { "online first", "playing first", "unread first", "A-Z" };
#define NBAR 3

typedef struct { int f; const char *head; } Item;       /* f >= 0: friend M.f[f]; f < 0: a section header */
static Item g_item[MAX_FRIENDS * 2 + 8]; static int g_nitem;
static int is_playing(const Friend *f) { return f->online && f->playing[0]; }
static int az(const void *a, const void *b) { const Friend *x = &M.f[*(const int *)a], *y = &M.f[*(const int *)b]; return strcasecmp(x->display[0] ? x->display : x->user, y->display[0] ? y->display : y->user); }

static void build(void) {
    static const char *const H[4][3] = { { "ONLINE", "OFFLINE", NULL }, { "PLAYING NOW", "ONLINE", "OFFLINE" }, { "UNREAD", "ONLINE", "OFFLINE" }, { NULL, NULL, NULL } };
    g_nitem = 0;
    if (g_sort == 3) { int o[MAX_FRIENDS]; for (int i = 0; i < M.nf; i++) o[i] = i; qsort(o, M.nf, sizeof o[0], az); for (int i = 0; i < M.nf; i++) g_item[g_nitem++] = (Item){ o[i], NULL }; return; }
    int ng = g_sort == 0 ? 2 : 3;
    for (int g = 0; g < ng; g++) {
        int first = g_nitem, cnt = 0;
        g_item[g_nitem++] = (Item){ -1, H[g_sort][g] };
        for (int i = 0; i < M.nf; i++) {
            const Friend *f = &M.f[i]; int grp;
            if (g_sort == 0) grp = f->online ? 0 : 1;
            else if (g_sort == 1) grp = is_playing(f) ? 0 : f->online ? 1 : 2;
            else grp = f->unread ? 0 : f->online ? 1 : 2;
            if (grp == g) { g_item[g_nitem++] = (Item){ i, NULL }; cnt++; }
        }
        if (!cnt) g_nitem = first; else { static char hb[4][3][40]; snprintf(hb[g_sort][g], 40, "%s - %d", H[g_sort][g], cnt); g_item[first].head = hb[g_sort][g]; }
    }
}
static int item_h(int i) { return g_item[i].f < 0 ? HEAD_H : ROW_H; }
static int sel_item(void) {
    for (int i = 0; i < g_nitem; i++) if (g_item[i].f >= 0 && !strcmp(M.f[g_item[i].f].user, g_seluser)) return i;
    for (int i = 0; i < g_nitem; i++) if (g_item[i].f >= 0) { snprintf(g_seluser, sizeof g_seluser, "%s", M.f[g_item[i].f].user); return i; }
    return -1;
}
static int avail_h(void) { return BAR_Y - 8 - LIST_Y - 6; }
static void clamp(void) {
    build(); int si = sel_item(); if (si < 0) { g_top = 0; return; }
    if (g_top > si) g_top = si;
    for (;;) { int h = 0; for (int i = g_top; i <= si; i++) h += item_h(i); if (h <= avail_h() || g_top >= si) break; g_top++; }
    if (g_top == si + 0 && si > 0 && g_item[si - 1].f < 0 && g_top == si) g_top = si - 1;       /* keep the section header with its first row */
    if (g_top < 0) g_top = 0;
}
static void step(int dir) {                              /* move the selection to the next friend row in that direction */
    int si = sel_item(); for (int i = si + dir; i >= 0 && i < g_nitem; i += dir) if (g_item[i].f >= 0) { snprintf(g_seluser, sizeof g_seluser, "%s", M.f[g_item[i].f].user); return; }
    if (dir > 0) g_bar = 0;
}
static void bar_run(int i) { if (i == 2) app_push(&scr_profile, M.user); else app_push(i == 0 ? &scr_addfriend : &scr_settings, NULL); }
static void enter(void *arg) { (void)arg; clamp(); }

static void key(int b) {
    if (!M.nf && g_bar < 0) g_bar = 0;
    if (g_bar >= 0) {                                      /* the action bar has focus */
        switch (b) {
        case B_LEFT: if (g_bar > 0) g_bar--; break;
        case B_RIGHT: if (g_bar < NBAR - 1) g_bar++; break;
        case B_UP: if (M.nf) g_bar = -1; break;
        case B_A: bar_run(g_bar); break;
        case B_X: app_push(&scr_addfriend, NULL); break;
        case B_Y: app_push(&scr_settings, NULL); break;
        case B_B: if (M.nf) g_bar = -1; else app_quit(); break;      /* back to the list; no friends: leave */
        case B_MENU: app_quit(); break;
        }
        return;
    }
    build(); int si = sel_item();
    switch (b) {
    case B_UP: step(-1); break;
    case B_DOWN: step(1); break;
    case B_L: for (int n = 0; n < 4; n++) step(-1); break;
    case B_R: for (int n = 0; n < 4 && g_bar < 0; n++) step(1); break;
    case B_A: if (si >= 0) app_push(&scr_chat, M.f[g_item[si].f].user); break;
    case B_RIGHT: if (si >= 0) app_push(&scr_profile, M.f[g_item[si].f].user); break;
    case B_X: app_push(&scr_addfriend, NULL); break;
    case B_Y: g_sort = (g_sort + 1) % 4; g_top = 0; break;
    case B_B: case B_MENU: app_quit(); break;                   /* B leaves the app from the first screen */
    }
    clamp();
}

static void draw_bar(SDL_Surface *s) {
    static const char *const lab[NBAR] = { "+ Add friend|+ Add", "Settings", "My profile|Profile" }; const char *tag[NBAR] = { NULL, NULL, NULL }; char nb[8];
    if (M.ni) { snprintf(nb, sizeof nb, "%d", M.ni > 99 ? 99 : M.ni); tag[0] = nb; }
    if (O.state == OTA_AVAILABLE) tag[1] = "NEW";
    ui_actionbar(s, lab, tag, NBAR, g_bar);
}

void fmt_dur(long long secs, char out[16]) {            /* "24m", "1h 05m" */
    if (secs < 0) secs = 0; long long m = secs / 60;
    if (m < 1) snprintf(out, 16, "now"); else if (m < 60) snprintf(out, 16, "%lldm", m); else snprintf(out, 16, "%lldh %02lldm", m / 60, m % 60);
}
void fmt_ago_short(long long ts, char out[24]) {        /* "2h ago" */
    long long d = net_now() - ts; if (d < 0) d = 0;
    if (d < 90) snprintf(out, 24, "just now"); else if (d < 3600) snprintf(out, 24, "%lldm ago", d / 60); else if (d < 86400) snprintf(out, 24, "%lldh ago", d / 3600);
    else if (d < 172800) snprintf(out, 24, "yesterday"); else snprintf(out, 24, "%lldd ago", d / 86400);
}

static void draw_row(SDL_Surface *s, const Friend *f, int ry, int sel, int last) {
    const int X = 12, W = SCR_W - 24;
    if (sel && g_bar >= 0) { gfx_rect(s, X + 3, ry, W - 6, ROW_H, 0xd6ecfa); gfx_rect(s, X + 3, ry, W - 6, 3, 0x8fb4cc); gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, 0x8fb4cc); }
    else if (sel) { gfx_rect(s, X + 3, ry, W - 6, ROW_H, C_GREEN); gfx_rect(s, X + 3, ry, W - 6, 3, C_INK); gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, C_INK); }
    else if (!last) gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, C_ROWLINE);
    ui_dot(s, X + 12, ry + ROW_H / 2 - 10, friend_state(f));
    int bw = f->unread ? 60 : 0; char bt[8];
    if (f->unread) { snprintf(bt, sizeof bt, "%d", f->unread > 99 ? 99 : f->unread); ui_badge(s, X + W - 14, ry + ROW_H / 2 - 12, bt); }
    char name[40]; ui_fit(F.s20b, f->display[0] ? f->display : f->user, W - 60 - bw - 70, name, sizeof name);
    text_draw(s, F.s20b, X + 40, ry + 7, name, f->online ? C_INK : C_SUB);
    int sy = ry + 7 + 32, tx = X + 40, maxw = W - 60 - bw;
    char tmp[96], fit[96];
    if (f->online && f->playing[0]) {
        char dur[16] = ""; if (f->since) fmt_dur(net_now() - f->since, dur);
        int dw = dur[0] ? text_width(F.s16, dur) + 10 : 0, tgw = f->system[0] ? text_width(F.s16, f->system) + 14 + 8 : 0;
        text_draw(s, F.s16b, tx, sy, ">", 0x1f8a2c); tx += text_width(F.s16b, "> ");
        ui_fit(F.s16, f->playing, maxw - (tx - X - 40) - tgw - dw, fit, sizeof fit);
        text_draw(s, F.s16, tx, sy, fit, C_INK); tx += text_width(F.s16, fit) + 8;
        if (f->system[0]) { int w = text_width(F.s16, f->system) + 14; gfx_box(s, tx, sy - 1, w, 22, 2, C_INK, 0xbfe6ff, 0); text_draw(s, F.s16, tx + 7, sy, f->system, C_INK); }
        if (dur[0]) text_draw(s, F.s16, X + W - 14 - bw - text_width(F.s16, dur), sy, dur, sel ? C_INK : C_SUB);
        return;
    }
    if (f->online && f->idle) { char d[16] = ""; if (f->idle_since) fmt_dur(net_now() - f->idle_since, d); snprintf(tmp, sizeof tmp, "idle %s", d); }
    else if (f->online) snprintf(tmp, sizeof tmp, "online");
    else if (f->nrecent) { char ago[24]; fmt_ago_short(f->recent[0].ts, ago); snprintf(tmp, sizeof tmp, "last played %s - %s", f->recent[0].game, ago); }
    else fmt_ago(f->last_seen, tmp);
    ui_fit(F.s16, tmp, maxw, fit, sizeof fit);
    text_draw(s, F.s16, tx, sy, fit, sel ? C_INK : C_SUB);
}

static void draw(SDL_Surface *s) {
    clamp(); ui_background(s);
    char right[48];
    if (!strcmp(M.state, "connected")) {
        if (g_sort) snprintf(right, sizeof right, "sort: %s", SORTS[g_sort]); else { int on = model_online_count(), id = model_idle_count(); if (id) snprintf(right, sizeof right, "%d online  %d idle", on, id); else snprintf(right, sizeof right, "%d online", on); }
        if (M.ni && !g_sort) { size_t n = strlen(right); snprintf(right + n, sizeof right - n, "  %d request%s", M.ni, M.ni == 1 ? "" : "s"); }
    }
    else snprintf(right, sizeof right, "%s", !strcmp(M.state, "connecting") ? "connecting…" : !strcmp(M.state, "banned") ? "account disabled" : "offline - reconnecting");
    ui_title(s, "Friends", right);
    if (!M.nf) {
        gfx_box(s, 12, LIST_Y, SCR_W - 24, 120, 3, C_INK, C_PANEL, 3);
        text_draw(s, F.s20b, 36, LIST_Y + 22, "No friends yet.", C_INK);
        text_draw(s, F.s16, 36, LIST_Y + 60, "Choose Add friend below.", C_SUB);
        draw_bar(s); ui_hints(s, "A|Choose;Left/Right|Move;B|Exit"); return;
    }
    const int X = 12, W = SCR_W - 24; int si = sel_item();
    int h = 0, last = g_top; while (last < g_nitem && h + item_h(last) <= avail_h()) h += item_h(last++);
    ui_list_frame(s, X, LIST_Y, W, h + 6);
    int ry = LIST_Y + 3;
    for (int i = g_top; i < last; i++) {
        if (g_item[i].f < 0) {
            gfx_rect(s, X + 3, ry, W - 6, HEAD_H, C_ROWLINE); gfx_rect(s, X + 3, ry + HEAD_H - 3, W - 6, 3, C_INK);
            if (i > g_top) gfx_rect(s, X + 3, ry, W - 6, 3, C_INK);
            text_draw(s, F.s16b, X + 14, ry + 2, g_item[i].head, C_INK);
        } else draw_row(s, &M.f[g_item[i].f], ry, i == si, i == last - 1 || (i + 1 < g_nitem && g_item[i + 1].f < 0));
        ry += item_h(i);
    }
    if (g_top > 0) text_draw(s, F.s16b, SCR_W - 34, LIST_Y - 2, "^", C_INK);
    if (last < g_nitem) text_draw(s, F.s16b, SCR_W - 34, LIST_Y + h + 8, "v", C_INK);
    draw_bar(s);
    ui_hints(s, g_bar >= 0 ? "A|Choose;Left/Right|Move;B|Back" : "A|Chat;Right|Profile;Y|Sort;B|Exit");
}

static void event(const J *ev) { (void)ev; clamp(); }
const Screen scr_friends = { "friends", enter, draw, key, event };

/* ---------- a friend's profile: what they play now and lately ---------- */
static char g_pu[20] = ""; static int g_psel = 0, g_pra = 0;      /* g_pra: focus is on the RetroAchievements panel, not the buttons */
static int p_self(void) { return !strcmp(g_pu, M.user); }
static int p_has_ra(void) { if (p_self()) return 1; const Friend *f = model_friend(g_pu); return f && f->ra; }
static const Friend *pfriend(void) { return model_friend(g_pu); }
static void p_enter(void *arg) { snprintf(g_pu, sizeof g_pu, "%s", arg ? (const char *)arg : ""); g_psel = 0; g_pra = p_self(); }
static void p_run(int i) { if (i == 0) app_push(&scr_chat, g_pu); else if (i == 1) app_push(&scr_quick, g_pu); else app_push(&scr_sendmenu, g_pu); }
static void p_open_ra(void) { if (p_self() && !M.ra_user[0]) app_push(&scr_settings, NULL); else app_push(&scr_ra, g_pu); }
static int p_n(void) { return 3; }
static void p_next(int dir) { for (int i = 0; i < M.nf; i++) if (!strcmp(M.f[i].user, g_pu)) { int j = i + dir; if (j >= 0 && j < M.nf) snprintf(g_pu, sizeof g_pu, "%s", M.f[j].user); return; } }
static void p_key(int b) {
    if (b == B_B) { app_pop(); return; }
    if (b == B_MENU) { app_quit(); return; }
    if (p_self()) { if (b == B_A) p_open_ra(); return; }
    if (g_pra) {
        if (b == B_A) p_open_ra(); else if (b == B_DOWN) g_pra = 0; else if (b == B_L) p_next(-1); else if (b == B_R) p_next(1);
        return;
    }
    switch (b) {
    case B_LEFT: if (g_psel > 0) g_psel--; break;
    case B_RIGHT: if (g_psel < p_n() - 1) g_psel++; break;
    case B_UP: if (p_has_ra()) g_pra = 1; break;
    case B_A: p_run(g_psel); break;
    case B_L: p_next(-1); break;
    case B_R: p_next(1); break;
    }
}
static const char *sys_long(const char *s) {
    static const struct { const char *a, *b; } T[] = { { "GB", "Game Boy" }, { "GBC", "Game Boy Color" }, { "GBA", "Game Boy Advance" }, { "NES", "Nintendo (NES)" }, { "SNES", "Super Nintendo" },
        { "PS1", "PlayStation" }, { "N64", "Nintendo 64" }, { "SMS", "Master System" } };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(s, T[i].a)) return T[i].b;
    return s;
}
static void p_ra_panel(SDL_Surface *s, int y) {
    int x = 12, w = SCR_W - 24, on = g_pra || p_self();
    gfx_box(s, x - (on ? 4 : 0), y - (on ? 4 : 0), w + (on ? 8 : 0), 54 + (on ? 8 : 0), 3, on ? C_WHITE : C_INK, on ? C_WHITE : C_PANEL, 0);
    gfx_box(s, x, y, w, 54, 3, C_INK, on ? C_GREEN : C_PANEL, 3);
    text_draw(s, F.s20b, x + 16, y + 6, "RetroAchievements", C_INK);
    const char *sub = p_self() ? (M.ra_user[0] ? M.ra_user : "not linked - open Settings to link") : "recently played and earned";
    char fit[96]; ui_fit(F.s16, sub, w - 60, fit, sizeof fit); text_draw(s, F.s16, x + 16, y + 30, fit, on ? C_INK : C_SUB);
    text_draw(s, F.s20b, x + w - 28, y + 14, ">", C_INK);
}
static void p_draw(SDL_Surface *s) {
    ui_background(s); const Friend *f = pfriend();
    if (p_self()) {
        ui_title(s, M.user, "you");
        int x = 12, w = SCR_W - 24, y = TITLE_H + 10;
        gfx_box(s, x, y, w, 70, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, x + 16, y + 8, "YOUR PROFILE", C_SUB);
        text_draw(s, F.s20b, x + 16, y + 32, M.state[0] && !strcmp(M.state, "connected") ? "Online" : "Offline", C_INK);
        p_ra_panel(s, y + 82); ui_hints(s, "A|Open;B|Back"); return;
    }
    if (!f) { ui_title(s, "Friend", ""); ui_hints(s, "B|Back"); return; }
    char right[32]; if (f->online && f->idle) { char d[16] = ""; if (f->idle_since) fmt_dur(net_now() - f->idle_since, d); snprintf(right, sizeof right, "idle %s", d); } else if (f->online) snprintf(right, sizeof right, "online"); else fmt_ago(f->last_seen, right);
    ui_title(s, f->display[0] ? f->display : f->user, right);
    ui_dot(s, SCR_W - 12 - text_width(F.s16, right) - 28, 8, friend_state(f));                  /* status light next to the text, top right */
    int x = 12, w = SCR_W - 24, y = TITLE_H + 10;
    gfx_box(s, x, y, w, 92, 3, C_INK, C_PANEL, 3);
    text_draw(s, F.s16, x + 16, y + 8, "NOW PLAYING", C_SUB);
    char fit[96], t[64];
    if (f->online && f->playing[0]) {
        ui_fit(F.s24b, f->playing, w - 32, fit, sizeof fit); text_draw(s, F.s24b, x + 16, y + 30, fit, C_INK);
        text_draw(s, F.s16, x + 16, y + 64, sys_long(f->system), C_SUB);
        if (f->since) { char d[16]; fmt_dur(net_now() - f->since, d); snprintf(t, sizeof t, "for %s", d); text_draw(s, F.s16, x + w - 16 - text_width(F.s16, t), y + 64, t, C_SUB); }
    } else text_draw(s, F.s20b, x + 16, y + 38, f->online ? "Online - not sharing a game" : "Not playing", C_SUB);
    y += 102;
    int rh = 28, n = f->nrecent ? f->nrecent : 1;
    gfx_box(s, x, y, w, 36 + n * rh, 3, C_INK, C_PANEL, 3);
    text_draw(s, F.s16, x + 16, y + 8, "RECENTLY PLAYED", C_SUB);
    if (!f->nrecent) text_draw(s, F.s16, x + 16, y + 36, "Nothing shared yet.", C_SUB);
    for (int i = 0; i < f->nrecent; i++) {
        int ry = y + 34 + i * rh; char ago[24]; fmt_ago_short(f->recent[i].ts, ago);
        if (i) gfx_rect(s, x + 3, ry - 2, w - 6, 3, C_ROWLINE);
        ui_fit(F.s16, f->recent[i].game, w - 32 - text_width(F.s16, ago) - 16, fit, sizeof fit);
        text_draw(s, F.s16, x + 16, ry + 3, fit, C_INK); text_draw(s, F.s16, x + w - 16 - text_width(F.s16, ago), ry + 3, ago, C_SUB);
    }
    static const char *const lab[3] = { "Chat", "Quick reply|Quick", "Send file|File" };
    if (p_has_ra()) p_ra_panel(s, BAR_Y - 70);
    ui_actionbar(s, lab, NULL, p_n(), g_pra ? -1 : g_psel);
    ui_hints(s, g_pra ? "A|Open;Down|Buttons;B|Back;L/R|Next friend" : p_has_ra() ? "A|Choose;Left/Right|Move;Up|RetroAchievements;B|Back" : "A|Choose;Left/Right|Move;B|Back;L/R|Next friend");
}
const Screen scr_profile = { "profile", p_enter, p_draw, p_key, NULL };
