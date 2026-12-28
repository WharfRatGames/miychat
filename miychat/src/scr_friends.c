/* Friends list. */
#include "app.h"
#include "ota.h"
#include "ipc.h"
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
#define NBAR 4

typedef struct { int f; const char *head; } Item;       /* f >= 0: friend M.f[f]; f < 0: a section header */
static Item g_item[MAX_FRIENDS * 2 + 8]; static int g_nitem;
static int is_playing(const Friend *f) { return f->online && f->playing[0]; }
static int az(const void *a, const void *b) { const Friend *x = &M.f[*(const int *)a], *y = &M.f[*(const int *)b]; return strcasecmp(x->display[0] ? x->display : x->user, y->display[0] ? y->display : y->user); }

static void build(void) {
    static const char *const H[4][3] = { { "ONLINE", "OFFLINE", NULL }, { "PLAYING NOW", "ONLINE", "OFFLINE" }, { "UNREAD", "ONLINE", "OFFLINE" }, { NULL, NULL, NULL } };
    g_nitem = 0;
    { int first = g_nitem, cnt = 0; static char gh[40];                                  /* group chats come first, whatever the sort */
      g_item[g_nitem++] = (Item){ -1, gh };
      for (int i = 0; i < M.nf; i++) if (M.f[i].group) { g_item[g_nitem++] = (Item){ i, NULL }; cnt++; }
      if (!cnt) g_nitem = first; else snprintf(gh, sizeof gh, "GROUPS - %d", cnt); }
    if (g_sort == 3) { int o[MAX_FRIENDS], n = 0; for (int i = 0; i < M.nf; i++) if (!M.f[i].group) o[n++] = i; qsort(o, n, sizeof o[0], az); for (int i = 0; i < n; i++) g_item[g_nitem++] = (Item){ o[i], NULL }; return; }
    int ng = g_sort == 0 ? 2 : 3;
    for (int g = 0; g < ng; g++) {
        int first = g_nitem, cnt = 0;
        g_item[g_nitem++] = (Item){ -1, H[g_sort][g] };
        for (int i = 0; i < M.nf; i++) {
            const Friend *f = &M.f[i]; int grp; if (f->group) continue;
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
    else for (int i = g_nitem - 1; i > si; i--) if (g_item[i].f >= 0) { snprintf(g_seluser, sizeof g_seluser, "%s", M.f[g_item[i].f].user); return; }       /* up from the first row: the last one */
}
static void fm_open(const char *user, int from_profile);
static void bar_run(int i) { if (i == 2) app_push(&scr_profile, M.user); else if (i == 3) app_push(&scr_gpick, NULL); else app_push(i == 0 ? &scr_addfriend : &scr_settings, NULL); }
static void enter(void *arg) { (void)arg; clamp(); }

static void key(int b) {
    if (!M.nf && g_bar < 0) g_bar = 0;
    if (g_bar >= 0) {                                      /* the action bar has focus */
        switch (b) {
        case B_LEFT: if (g_bar > 0) g_bar--; else g_bar = NBAR - 1; break;
        case B_RIGHT: if (g_bar < NBAR - 1) g_bar++; else g_bar = 0; break;
        case B_UP: if (M.nf) g_bar = -1; break;
        case B_A: bar_run(g_bar); break;
        case B_X: app_push(&scr_addfriend, NULL); break;
        case B_Y: app_push(&scr_settings, NULL); break;
        case B_B: if (M.nf) g_bar = -1; else app_push(&scr_exit, NULL); break;      /* back to the list; no friends: ask to leave */
        case B_MENU: app_push(&scr_exit, NULL); break;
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
    case B_RIGHT: if (si >= 0) app_push(M.f[g_item[si].f].group ? &scr_group : &scr_profile, M.f[g_item[si].f].user); break;
    case B_X: if (si >= 0 && M.f[g_item[si].f].group) app_push(&scr_group, M.f[g_item[si].f].user); else if (si >= 0) fm_open(M.f[g_item[si].f].user, 0); else app_push(&scr_addfriend, NULL); break;
    case B_Y: g_sort = (g_sort + 1) % 4; g_top = 0; break;
    case B_B: case B_MENU: app_push(&scr_exit, NULL); break;    /* B leaves the app from the first screen, after asking */
    }
    clamp();
}

static void draw_bar(SDL_Surface *s) {
    static const char *const lab[NBAR] = { "+ Add friend|+ Add", "Settings", "My profile|Profile", "New group|Group" }; const char *tag[NBAR] = { NULL, NULL, NULL, NULL }; char nb[8];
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
    else if (sel) { gfx_rect(s, X + 3, ry, W - 6, ROW_H, C_SELBAR); gfx_rect(s, X + 3, ry, W - 6, 3, C_INK); gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, C_INK); gfx_selband(ry, ry + ROW_H); }
    else if (!last) gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, C_ROWLINE);
    ui_avatar(s, X + 10, ry + (ROW_H - 54) / 2, 54, f->group ? 0 : f->icon, f->bg, f->display[0] ? f->display : f->user);
    if (!f->group) ui_dot(s, X + 10 + 38, ry + (ROW_H - 54) / 2 + 38, friend_state(f));          /* the status light sits on the picture's corner */
    int bw = f->unread ? 60 : 0; char bt[8];
    if (f->muted) { int mw = text_width(F.s16, "muted") + 14, mx = X + W - 14 - bw - mw - (f->unread ? 4 : 0); gfx_box(s, mx, ry + 6, mw, 22, 2, C_INK, sel ? 0xd6ecfa : C_PANEL, 0); text_draw(s, F.s16, mx + 7, ry + 7, "muted", C_INK); }
    if (f->unread) { snprintf(bt, sizeof bt, "%d", f->unread > 99 ? 99 : f->unread); ui_badge(s, X + W - 14, ry + ROW_H / 2 - 12, bt); }
    char name[40]; ui_fit(F.s20b, f->display[0] ? f->display : f->user, W - 98 - bw - 70, name, sizeof name);
    text_draw(s, F.s20b, X + 78, ry + 7, name, f->online ? C_INK : C_SUB);
    int sy = ry + 7 + 32, tx = X + 78, maxw = W - 98 - bw;
    char tmp[96], fit[96];
    if (f->group) {                                                                  /* a group chat: who is in it */
        tmp[0] = 0; for (int i = 0; i < f->ngm; i++) { if (!strcasecmp(f->gm[i].user, M.user)) continue; size_t l = strlen(tmp); snprintf(tmp + l, sizeof tmp - l, "%s%s", l ? ", " : "", f->gm[i].display[0] ? f->gm[i].display : f->gm[i].user); }
        size_t l = strlen(tmp); snprintf(tmp + l, sizeof tmp - l, "%sand you", l ? " " : "");
        ui_fit(F.s16, tmp, maxw, fit, sizeof fit); text_draw(s, F.s16, tx, sy, fit, sel ? C_INK : C_SUB); return;
    }
    if (f->online && f->playing[0]) {
        char dur[16] = ""; if (f->since) fmt_dur(net_now() - f->since, dur);
        int dw = dur[0] ? text_width(F.s16, dur) + 10 : 0, tgw = f->system[0] ? text_width(F.s16, f->system) + 14 + 8 : 0;
        text_draw(s, F.s16b, tx, sy, ">", 0x1f8a2c); tx += text_width(F.s16b, "> ");
        ui_fit(F.s16, f->playing, maxw - (tx - X - 78) - tgw - dw, fit, sizeof fit);
        text_draw(s, F.s16, tx, sy, fit, C_INK); tx += text_width(F.s16, fit) + 8;
        if (f->system[0]) { int w = text_width(F.s16, f->system) + 14; gfx_box(s, tx, sy - 1, w, 22, 2, C_INK, 0xbfe6ff, 0); text_draw(s, F.s16, tx + 7, sy, f->system, C_INK); }
        if (dur[0]) text_draw(s, F.s16, X + W - 14 - bw - text_width(F.s16, dur), sy, dur, sel ? C_INK : C_SUB);
        return;
    }
    if (f->online && f->idle) { char d[16] = ""; if (f->idle_since) fmt_dur(net_now() - f->idle_since, d); snprintf(tmp, sizeof tmp, f->status[0] ? "idle %s - %s" : "idle %s", d, f->status); }
    else if (f->online) snprintf(tmp, sizeof tmp, f->status[0] ? "online - %s" : "online", f->status);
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
    else snprintf(right, sizeof right, "%s", !strcmp(M.state, "connecting") ? "connecting..." : !strcmp(M.state, "banned") ? "account disabled" : "offline - reconnecting");
    ui_title_bat(s, "Friends", right);
    if (!M.nf) {
        gfx_box(s, 12, LIST_Y, SCR_W - 24, 120, 3, C_INK, C_PANEL, 3);
        int on = !strcmp(M.state, "connected");                                  /* offline: the list is just not here yet */
        text_draw(s, F.s20b, 36, LIST_Y + 22, on ? "No friends yet." : "Not connected yet.", C_INK);
        text_draw(s, F.s16, 36, LIST_Y + 60, on ? "Choose Add friend below." : "Reconnecting - your friends will show here.", C_SUB);
        draw_bar(s); ui_hints(s, "A|Choose;Left/Right|Move;B|Exit"); return;
    }
    const int X = 12, W = SCR_W - 24; int si = sel_item();
    int h = 0, last = g_top; while (last < g_nitem && h + item_h(last) <= avail_h()) h += item_h(last++);
    if (last - 1 > g_top && g_item[last - 1].f < 0) { last--; h -= HEAD_H; }                  /* no section header at the bottom without its first row */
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
    ui_arrow(s, SCR_W - 70, LIST_Y + h + 22, 1, g_top > 0); ui_arrow(s, SCR_W - 30, LIST_Y + h + 22, 0, last < g_nitem);
    draw_bar(s);
    ui_hints(s, g_bar >= 0 ? "A|Choose;Left/Right|Move;B|Back" : "A|Chat;X|Menu;Right|Profile;Y|Sort;B|Exit");
}

static void event(const J *ev) { (void)ev; clamp(); }
const Screen scr_friends = { "friends", enter, draw, key, event };

/* ---------- leaving the app: a box over the friends list ---------- */
static int g_xsel = 0;                                                                            /* 0 Stay, 1 Exit */
static void x_enter(void *arg) { (void)arg; g_xsel = 0; }
static void x_draw(SDL_Surface *s) {
    draw(s); gfx_selband(0, 0);                                                                   /* the list left its selected-row band set: it would turn the dialog's dark button text white */
    gfx_rect_alpha(s, 0, 0, SCR_W, 480, 0x001428, 140);
    const int x = 70, y = 120, w = 500, h = 230;
    gfx_box(s, x, y, w, h, 4, C_INK, C_PANEL, 3); gfx_rect(s, x + 4, y + 4, w - 8, 36, C_TITLE);
    const char *t = "Leave Miychat?", *q = "Close the app?";
    text_draw(s, F.s24b, x + (w - text_width(F.s24b, t)) / 2, y + 4 + (36 - font_height(F.s24b)) / 2, t, C_WHITE);
    text_draw(s, F.s24b, x + (w - text_width(F.s24b, q)) / 2, y + 80, q, C_INK);
    const char *lab[2] = { "Stay", "Exit" };
    for (int i = 0; i < 2; i++) {
        int bx = 100 + i * 230, by = 262, sel = i == g_xsel;
        gfx_box(s, bx, by, 210, 56, 3, C_INK, C_WHITE, 0); if (sel) gfx_rect(s, bx + 8, by + 7, 194, 42, C_SELBAR);
        text_draw(s, F.s24b, bx + (210 - text_width(F.s24b, lab[i])) / 2, by + (56 - font_height(F.s24b)) / 2, lab[i], sel ? C_WHITE : C_INK);
    }
    ui_hints(s, "A|Choose;Left/Right|Move;B|Stay");
}
static void x_key(int b) {
    if (b == B_LEFT) g_xsel = 0; else if (b == B_RIGHT) g_xsel = 1;
    else if (b == B_A) { if (g_xsel) app_quit(); else app_pop(); }
    else if (b == B_B) app_pop();
    else if (b == B_MENU) app_quit();                                                             /* Menu twice is a quick way out */
}
const Screen scr_exit = { "exit", x_enter, x_draw, x_key, NULL };

/* played time: "<1m", "35m", "14h 20m" */
static void fmt_play(long long secs, char out[16]) {
    if (secs < 60) { snprintf(out, 16, "<1m"); return; }
    long long m = secs / 60; if (m < 60) snprintf(out, 16, "%lldm", m); else snprintf(out, 16, "%lldh %02lldm", m / 60, m % 60);
}
/* ---------- remove a friend: confirmation (No is the default) ---------- */
static char g_rmu[20]; static int g_rmsel = 0;                                               /* 0 = No, keep; 1 = Yes, remove */
static void rm_enter(void *arg) { snprintf(g_rmu, sizeof g_rmu, "%s", arg ? (const char *)arg : ""); g_rmsel = 0; }
static void rm_key(int b) {
    switch (b) {
    case B_LEFT: g_rmsel = 0; break;
    case B_RIGHT: g_rmsel = 1; break;
    case B_A: if (g_rmsel) { char e[48], line[100]; j_escape(e, sizeof e, g_rmu); snprintf(line, sizeof line, "{\"t\":\"friend_rm\",\"user\":\"%s\"}", e); ipc_send(line); app_pop(); app_pop(); } else app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void rm_draw(SDL_Surface *s) {
    const Friend *f = model_friend(g_rmu); const char *nm = f && f->display[0] ? f->display : g_rmu;
    ui_background(s); ui_title(s, "Remove friend?", nm);
    const int x = 30, w = SCR_W - 60, y = TITLE_H + 40; char l1[80], fit[80]; snprintf(l1, sizeof l1, "Remove %s", nm); ui_fit(F.s20b, l1, w - 24, fit, sizeof fit);
    gfx_box(s, x, y, w, 150, 3, C_INK, C_WHITE, 3);
    text_draw(s, F.s20b, x + (w - text_width(F.s20b, fit)) / 2, y + 16, fit, C_INK);
    const char *l2 = "from your friends?", *l3 = "You can't message each other", *l4 = "until you add each other again.";
    int lh = font_height(F.s20b) + 4; text_draw(s, F.s20b, x + (w - text_width(F.s20b, l2)) / 2, y + 16 + lh, l2, C_INK);
    text_draw(s, F.s16, x + (w - text_width(F.s16, l3)) / 2, y + 16 + 2 * lh + 8, l3, C_SUB);
    text_draw(s, F.s16, x + (w - text_width(F.s16, l4)) / 2, y + 16 + 2 * lh + 8 + font_height(F.s16) + 2, l4, C_SUB);
    const char *lab[2] = { "No, keep", "Yes, remove" }; const int bw = 260, bh = 48, by = y + 180;
    for (int i = 0; i < 2; i++) {
        int bx = 50 + i * 280, sel = i == g_rmsel;
        gfx_box(s, bx, by, bw, bh, 3, C_INK, i ? C_RED : C_GREEN, 3);
        if (sel) gfx_rect(s, bx + 8, by + 7, bw - 16, bh - 14, C_SELBAR);                     /* the selector: a blue bar in the middle of the button */
        text_draw(s, F.s20b, bx + (bw - text_width(F.s20b, lab[i])) / 2, by + (bh - font_height(F.s20b)) / 2, lab[i], sel ? C_WHITE : C_INK);
    }
    ui_hints(s, "A|Choose;Left/Right|Move;B|Cancel");
}
const Screen scr_rmfriend = { "rmfriend", rm_enter, rm_draw, rm_key, NULL };

/* ---------- a friend's profile: status, about, what they play now and lately, buttons ---------- */
static char g_pu[20] = ""; static int g_psel = 0;
static int p_self(void) { return !strcasecmp(g_pu, M.user); }
static const Friend *pfriend(void) { return model_friend(g_pu); }
static int g_pscroll, g_pcontent;                         /* the profile scrolls with Up/Down when what is on it is taller than the screen */
/* RetroAchievements on the profile: the newest cheevos, as on the RA page (which has them all) */
#define PR_MAX 8
static struct { char who[20]; int n; struct { char title[64], game[64], badge[12]; int points, hc; long long ts; } c[PR_MAX]; } PR;
static int p_self(void);
static void p_enter(void *arg) {
    snprintf(g_pu, sizeof g_pu, "%s", arg ? (const char *)arg : ""); g_psel = 0; g_pscroll = 0;
    if (strcasecmp(PR.who, g_pu)) { memset(&PR, 0, sizeof PR); snprintf(PR.who, sizeof PR.who, "%s", g_pu); }
    const Friend *f = strcasecmp(g_pu, M.user) ? model_friend(g_pu) : NULL;
    if (f ? f->ra : M.ra_user[0]) { char line[100]; snprintf(line, sizeof line, "{\"t\":\"ra_get\",\"user\":\"%s\"}", g_pu); ipc_send(line); }
}
static void p_event(const J *ev) {
    if (strcmp(j_str(ev, "t", ""), "ra_data") || strcasecmp(j_str(ev, "who", ""), g_pu)) return;
    const J *a = j_get(ev, "cheevos"); PR.n = 0;
    for (const J *x = a ? a->child : NULL; x && PR.n < PR_MAX; x = x->next) {
        __typeof__(PR.c[0]) *c = &PR.c[PR.n++]; snprintf(c->title, sizeof c->title, "%s", j_str(x, "title", "")); snprintf(c->game, sizeof c->game, "%s", j_str(x, "game", ""));
        snprintf(c->badge, sizeof c->badge, "%s", j_str(x, "badge", "")); c->points = (int)j_int(x, "points", 0); c->hc = j_bool(x, "hc", 0); c->ts = j_int(x, "ts", 0);
        ra_badge_img(c->badge);
    }
    app_dirty();
}
static int p_n(void) { return p_self() ? 5 : 6; }
static void p_save_status(const char *t, int ok, void *ud) { (void)ud; if (!ok) return; char e[100], line[200]; j_escape(e, sizeof e, t); snprintf(line, sizeof line, "{\"t\":\"set_profile\",\"status\":\"%s\"}", e); ipc_send(line); snprintf(M.my_status, sizeof M.my_status, "%.40s", t); }
static void p_save_bio(const char *t, int ok, void *ud) { (void)ud; if (!ok) return; char e[400], line[460]; j_escape(e, sizeof e, t); snprintf(line, sizeof line, "{\"t\":\"set_profile\",\"bio\":\"%s\"}", e); ipc_send(line); snprintf(M.my_bio, sizeof M.my_bio, "%.160s", t); }
static void mf_open(int which);
static void p_open_ra(void) { if (p_self() && !M.ra_user[0]) app_push(&scr_settings, NULL); else app_push(&scr_ra, g_pu); }
static void p_run(int i) {
    if (p_self()) {
        if (i == 0 || i == 1) mf_open(i);                                                        /* shows the current text first; Edit opens the keyboard */
        else if (i == 3) app_push(&scr_avatar, NULL);
        else if (i == 4) app_push(&scr_bank, NULL);
        else p_open_ra();
        return;
    }
    if (i == 0) app_push(&scr_chat, g_pu); else if (i == 1) app_push(&scr_quick, g_pu); else if (i == 2) app_push(&scr_sendmenu, g_pu);
    else if (i == 3) { const Friend *f = pfriend(); if (f && f->online) play_browse(g_pu); }
    else if (i == 4) trade_open(g_pu);
    else { const Friend *f = pfriend(); if (f && f->ra) p_open_ra(); }
}
static void p_next(int dir) { for (int i = 0; i < M.nf; i++) if (!strcmp(M.f[i].user, g_pu)) { int j = i + dir; if (j >= 0 && j < M.nf) snprintf(g_pu, sizeof g_pu, "%s", M.f[j].user); return; } }
static void p_key(int b) {
    if (b == B_B) { app_pop(); return; }
    if (b == B_MENU) { app_quit(); return; }
    switch (b) {
    case B_LEFT: if (g_psel > 0) g_psel--; else g_psel = p_n() - 1; break;
    case B_RIGHT: if (g_psel < p_n() - 1) g_psel++; else g_psel = 0; break;
    case B_UP: if (g_pscroll > 0) g_pscroll = g_pscroll > 40 ? g_pscroll - 40 : 0; break;
    case B_DOWN: { int max = g_pcontent - (BAR_Y - 6 - TITLE_H); if (g_pscroll < max) g_pscroll = g_pscroll + 40 < max ? g_pscroll + 40 : max; break; }
    case B_A: p_run(g_psel); break;
    case B_L: if (!p_self()) p_next(-1); break;
    case B_R: if (!p_self()) p_next(1); break;
    case B_X: if (!p_self() && pfriend()) fm_open(g_pu, 1); break;
    }
}
static const char *sys_long(const char *s) {
    static const struct { const char *a, *b; } T[] = { { "GB", "Game Boy" }, { "GBC", "Game Boy Color" }, { "GBA", "Game Boy Advance" }, { "NES", "Nintendo (NES)" }, { "SNES", "Super Nintendo" },
        { "PS1", "PlayStation" }, { "N64", "Nintendo 64" }, { "SMS", "Master System" }, { "APP", "App" } };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(s, T[i].a)) return T[i].b;
    return s;
}
/* word-wrap text into at most max lines of width w (the last line is cut with ".." if the text is longer); returns the number of lines */
static int p_wrap(const Font *f, const char *text, int w, char lines[][100], int max) {
    int n = 0; const char *p = text;
    while (*p && n < max) {
        while (*p == ' ') p++;
        char line[100] = ""; int len = 0;
        while (*p) {
            const char *e = p; while (*e && *e != ' ') e++;
            char word[100]; int wl = (int)(e - p); if (wl > 90) wl = 90; memcpy(word, p, wl); word[wl] = 0;
            char t[200]; snprintf(t, sizeof t, "%s%s%s", line, len ? " " : "", word);
            if (len && text_width(f, t) > w) break;
            snprintf(line, sizeof line, "%s", t); len = (int)strlen(line); p = e; while (*p == ' ') p++;
            if (text_width(f, line) > w) break;
        }
        if (!len) break;
        if (n == max - 1 && *p) { char t[110]; snprintf(t, sizeof t, "%s..", line); ui_fit(f, t, w, line, sizeof line); }
        snprintf(lines[n++], 100, "%s", line);
    }
    return n;
}

/* ---------- your own status / About: the current text, then Edit ---------- */
static int g_mf = 0;                                                                              /* 0 status, 1 about */
static void mf_open(int which) { g_mf = which; app_push(&scr_myfield, NULL); }
static void mf_edit(void) {
    if (g_mf == 0) { KbdArg a = { "Your status (empty clears it)", "Save", "", 40, 0, p_save_status, NULL }; snprintf(a.text, sizeof a.text, "%s", M.my_status); kbd_open(&a); }
    else { KbdArg a = { "About you (empty clears it)", "Save", "", 160, 0, p_save_bio, NULL }; snprintf(a.text, sizeof a.text, "%s", M.my_bio); kbd_open(&a); }
}
static void mf_enter(void *arg) { (void)arg; }
static void mf_draw(SDL_Surface *s) {
    ui_background(s);
    const char *cur = g_mf ? M.my_bio : M.my_status; int max = g_mf ? 160 : 40; char cnt[24];
    snprintf(cnt, sizeof cnt, "%d / %d", (int)strlen(cur), max); ui_title(s, g_mf ? "My about" : "My status", cnt);
    const int x = 12, w = SCR_W - 24; int y = TITLE_H + 14;
    const Font *f = g_mf ? F.s20 : F.s24b; int lh = font_height(f) + 4;
    char ln[6][100]; const char *none = g_mf ? "Nothing set yet - friends see no About text" : "Nothing set yet - friends see no note";
    int nl = cur[0] ? p_wrap(f, cur, w - 28, ln, g_mf ? 6 : 2) : p_wrap(F.s20, none, w - 28, ln, 2);
    int h = 34 + nl * lh + 10;
    gfx_box(s, x, y, w, h, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, x + 14, y + 6, "CURRENT", C_SUB);
    if (!cur[0]) wrapped(s, F.s20, x + 14, y + 34, w - 28, none, C_SUB, 0);
    else for (int i = 0; i < nl; i++) text_draw(s, f, x + 14, y + 34 + i * lh, ln[i], C_INK);
    static const char *const lab[1] = { "Edit" };
    ui_actionbar(s, lab, NULL, 1, 0);
    ui_hints(s, "A|Edit;B|Back");
}
static void mf_key(int b) { if (b == B_B) app_pop(); else if (b == B_MENU) app_quit(); else if (b == B_A) mf_edit(); }
const Screen scr_myfield = { "myfield", mf_enter, mf_draw, mf_key, NULL };
static void p_draw(SDL_Surface *s) {
    ui_background(s); const Friend *f = pfriend(); int self = p_self();
    if (!self && !f) { ui_title(s, "Friend", ""); ui_hints(s, "B|Back"); return; }
    char right[32]; int state;
    if (self) { state = !strcmp(M.state, "connected") ? 1 : 0; snprintf(right, sizeof right, "%s", state ? "online" : "offline"); }
    else { state = friend_state(f); if (f->online && f->idle) { char d[16] = ""; if (f->idle_since) fmt_dur(net_now() - f->idle_since, d); snprintf(right, sizeof right, "idle %s", d); } else if (f->online) snprintf(right, sizeof right, "online"); else fmt_ago(f->last_seen, right); }
    ui_title_dot(s, self ? M.user : f->display[0] ? f->display : f->user, right);
    ui_dot(s, SCR_W - 12 - text_width(F.s16, right) - 28, 8, state);                              /* status light next to the text, top right */
    const char *status = self ? M.my_status : f->status, *bio = self ? M.my_bio : f->bio;
    const Played *rec = self ? M.my_recent : f->recent; int nrec = self ? M.my_nrecent : f->nrecent;
    const int x = 12, w = SCR_W - 24, bottom = BAR_Y - 10; int y0 = TITLE_H + 8 - g_pscroll, y = y0; char fit[120];
    SDL_Rect clip = { 0, TITLE_H, SCR_W, BAR_Y - 6 - TITLE_H }; SDL_SetClipRect(s, &clip);                    /* the cards slide under the title and the button bar */
    { const char *nm = self ? M.user : f->display[0] ? f->display : f->user; int pic = self ? M.my_icon : f->icon, bgc = self ? M.my_bg : f->bg;     /* picture and name at the top */
      ui_avatar(s, x + 6, y, 78, pic, bgc, nm); char fn[60]; ui_fit(F.s24b, nm, w - 116, fn, sizeof fn);
      text_draw(s, F.s24b, x + 100, y + 10, fn, C_INK); char at[40]; snprintf(at, sizeof at, "@%s", self ? M.user : f->user); text_draw(s, F.s16, x + 100, y + 46, at, C_SUB); y += 88; }
    if (status[0]) {                                                                              /* custom status: a note at the top */
        char q[100], sl[2][100]; snprintf(q, sizeof q, "\"%s\"", status); int nsl = p_wrap(F.s20b, q, w - 28, sl, 2), slh = font_height(F.s20b) + 2;     /* the whole note: wraps onto a second line instead of being cut */
        int bh = 14 + nsl * slh; gfx_box(s, x, y, w, bh, 3, C_INK, 0xfff4c8, 3);
        for (int i = 0; i < nsl; i++) text_draw(s, F.s20b, x + 14, y + 7 + i * slh, sl[i], C_INK); y += bh + 8;
    }
    if (!self && f->online && f->playing[0]) {                                                    /* now playing (compact) */
        gfx_box(s, x, y, w, 62, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, x + 14, y + 5, "NOW PLAYING", C_SUB);
        char t[32] = ""; if (f->since) { char d[16]; fmt_dur(net_now() - f->since, d); snprintf(t, sizeof t, "for %s", d); }
        text_draw(s, F.s16, x + w - 14 - text_width(F.s16, t), y + 5, t, C_SUB);
        char gl[100]; snprintf(gl, sizeof gl, "%s", f->playing); ui_fit(F.s20b, gl, w - 28 - (f->system[0] ? text_width(F.s16, sys_long(f->system)) + 16 : 0), fit, sizeof fit);
        text_draw(s, F.s20b, x + 14, y + 28, fit, C_INK);
        if (f->system[0]) text_draw(s, F.s16, x + w - 14 - text_width(F.s16, sys_long(f->system)), y + 33, sys_long(f->system), C_SUB);
        y += 70;
    }
    int rh = font_height(F.s20) + font_height(F.s16) + 17, nr = nrec > 5 ? 5 : nrec;   /* recent activity keeps room for 2 rows */
    if (bio[0]) {                                                                                 /* about: as many lines (1-3) as fit */
        int lh = font_height(F.s16) + 2, maxl = 4;                                                 /* the whole About text (160 characters is 3-4 lines); recent activity gives way instead */
        char ln[4][100]; int nl = p_wrap(F.s16, bio, w - 28, ln, maxl), h = 26 + nl * lh + 6;
        gfx_box(s, x, y, w, h, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, x + 14, y + 4, "ABOUT", C_SUB);
        for (int i = 0; i < nl; i++) text_draw(s, F.s16, x + 14, y + 26 + i * lh, ln[i], C_INK);
        y += h + 8;
    }
    (void)bottom; int n = nr; if (n > nrec) n = nrec;                                             /* every recent game is drawn; Up/Down scrolls when they do not all fit */
    if (self || nrec) {                                                            /* a friend who shares no recent activity gets no box at all */
        gfx_box(s, x, y, w, 34 + (n ? n : 1) * rh, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, x + 14, y + 6, "RECENT ACTIVITY", C_SUB);
        if (!nrec) text_draw(s, F.s20, x + 14, y + 32, "Nothing shared yet.", C_SUB);
        for (int i = 0; i < n; i++) {                                                                 /* game name: its own full-width line; tag, when, play time underneath */
            int ry = y + 30 + i * rh; char ago[40];
            if (rec[i].now) snprintf(ago, sizeof ago, "playing now"); else fmt_ago_short(rec[i].ts, ago);
            int tx0 = x + 17 + GICON + 14;                                                           /* the game icon sits at the left, the text after it */
            gicon_draw(s, x + 17, ry + 2, rec[i].icon);
            ui_fit(F.s20, rec[i].game, x + w - 14 - tx0, fit, sizeof fit);
            text_draw(s, F.s20, tx0, ry, fit, C_INK);
            int ly = ry + font_height(F.s20) + 7, lx = tx0;
            if (rec[i].system[0]) { int tg = text_width(F.s16, rec[i].system) + 14; gfx_box(s, lx, ly, tg, font_height(F.s16) + 2, 2, C_INK, 0xbfe6ff, 0); text_draw(s, F.s16, lx + 7, ly + 1, rec[i].system, C_INK); lx += tg + 10; }
            char t1[16], t2[16], l[100];
            if (rec[i].total >= 0) { fmt_play(rec[i].total, t1); fmt_play(rec[i].d14 < 0 ? 0 : rec[i].d14, t2); snprintf(l, sizeof l, "%s  Total %s  2wk %s", ago, t1, t2); }
            else snprintf(l, sizeof l, "%s  no play time yet", ago);                               /* played before play time was kept */
            ui_fit(F.s16, l, x + w - 14 - lx, fit, sizeof fit);
            text_draw(s, F.s16, lx, ly + 1, fit, rec[i].now ? 0x1e8c32 : C_SUB);
        }
        y += 34 + (n ? n : 1) * rh + 8;
    }
    if (PR.n && !strcasecmp(PR.who, g_pu)) {                                                      /* RetroAchievements: the newest cheevos, a badge picture each */
        int ch = 52; gfx_box(s, x, y, w, 30 + PR.n * ch + 4, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, x + 14, y + 6, "RECENT CHEEVOS", C_SUB);
        for (int i = 0; i < PR.n; i++) {
            int ry = y + 30 + i * ch; char ago[24], sub[160], pts[24]; SDL_Surface *im = ra_badge_img(PR.c[i].badge);
            gfx_rect(s, x + 14, ry, 50, 50, C_INK);
            if (im) { SDL_Rect r = { x + 17, ry + 3, 44, 44 }; SDL_BlitSurface(im, NULL, s, &r); } else gfx_rect(s, x + 17, ry + 3, 44, 44, C_ROWLINE);
            int tx0 = x + 76; snprintf(pts, sizeof pts, "%d pts%s", PR.c[i].points, PR.c[i].hc ? " HC" : ""); int pw = text_width(F.s16b, pts);
            ui_fit(F.s20, PR.c[i].title, x + w - 14 - tx0 - pw - 12, fit, sizeof fit); text_draw(s, F.s20, tx0, ry + 2, fit, C_INK);
            text_draw(s, F.s16b, x + w - 14 - pw, ry + 6, pts, PR.c[i].hc ? 0x1f8a2c : C_SUB);
            fmt_ago_short(PR.c[i].ts, ago); snprintf(sub, sizeof sub, "%s - %s", PR.c[i].game, ago); ui_fit(F.s16, sub, x + w - 14 - tx0, fit, sizeof fit); text_draw(s, F.s16, tx0, ry + 28, fit, C_SUB);
        }
        y += 30 + PR.n * ch + 4 + 8;
    }
    static const char *const mine[5] = { "Status", "About", "RA", "Icon", "Bank" };
    if (!self && y == y0 && !nrec) { gfx_box(s, x, y, w, 78, 3, C_INK, C_PANEL, 3); text_draw(s, F.s20b, x + 14, y + 10, "Nothing shared yet.", C_INK); text_draw(s, F.s16, x + 14, y + 44, "The buttons below, or X, open the actions.", C_SUB); }
    const char *lab[6] = { "Chat", "Quick", "File", f && f->online ? "Play" : "~Play", "Trade", f && f->ra ? "RA" : "~RA" };
    SDL_SetClipRect(s, NULL);
    g_pcontent = 8 + (y - y0); { int view = BAR_Y - 6 - TITLE_H, max = g_pcontent - view; if (max < 0) max = 0; if (g_pscroll > max) g_pscroll = max;
        if (g_pscroll > 0) text_draw(s, F.s16b, SCR_W - 34, TITLE_H - 2, "^", C_INK);
        if (g_pscroll < max) text_draw(s, F.s16b, SCR_W - 34, BAR_Y - 26, "v", C_INK); }
    ui_actionbar(s, self ? mine : lab, NULL, p_n(), g_psel);
    ui_hints(s, self ? "A|Choose;Up/Down|Scroll;B|Back" : "A|Choose;Up/Down|Scroll;X|Menu;L/R|Next friend|Next;B|Back");
}
/* ---------- the friend menu (X on the friends list or a profile) ---------- */
static char g_mu[20]; static int g_msel = 0, g_mfrom = 0;
enum { FM_CHAT, FM_QUICK, FM_FILE, FM_PLAY, FM_TRADE, FM_RA, FM_PROFILE, FM_MUTE, FM_REMOVE, FM_N };
static void fm_open(const char *user, int from_profile) { snprintf(g_mu, sizeof g_mu, "%s", user); g_mfrom = from_profile; app_push(&scr_fmenu, g_mu); }
static void fm_enter(void *arg) { (void)arg; if (g_msel < 0 || g_msel >= FM_N) g_msel = 0; }
static int fm_off(int i) { const Friend *f = model_friend(g_mu); return (i == FM_PLAY && (!f || !f->online)) || (i == FM_RA && (!f || !f->ra)); }
static void fm_key(int b) {
    switch (b) {
    case B_UP: if (g_msel > 0) g_msel--; else g_msel = FM_N - 1; break;
    case B_DOWN: if (g_msel < FM_N - 1) g_msel++; else g_msel = 0; break;
    case B_B: case B_X: app_pop(); break;
    case B_MENU: app_quit(); break;
    case B_A: {
        if (fm_off(g_msel)) break;
        int i = g_msel; static char who[20]; snprintf(who, sizeof who, "%s", g_mu); app_pop();                 /* the menu goes away first: B in the next screen returns to where you were */
        switch (i) {
        case FM_CHAT: app_push(&scr_chat, who); break;
        case FM_QUICK: app_push(&scr_quick, who); break;
        case FM_FILE: app_push(&scr_sendmenu, who); break;
        case FM_PLAY: play_browse(who); break;
        case FM_TRADE: trade_open(who); break;
        case FM_RA: app_push(&scr_ra, who); break;
        case FM_PROFILE: if (!g_mfrom) app_push(&scr_profile, who); break;
        case FM_MUTE: { const Friend *mf = model_friend(who); model_mute(who, !(mf && mf->muted)); break; }
        case FM_REMOVE: app_push(&scr_rmfriend, who); break;
        }
        break; }
    }
}
static void p_draw(SDL_Surface *s);
static void fm_draw(SDL_Surface *s) {
    if (g_mfrom) p_draw(s); else draw(s);
    gfx_selband(0, 0);
    gfx_rect_alpha(s, 0, 0, SCR_W, SCR_H - HINTS_H, 0x001428, 140);
    static const char *const lab[FM_N] = { "Chat", "Quick reply", "Send file", "Play together", "Trade Pokemon", "RetroAchievements", "View profile", "Mute", "Remove friend" };
    const Friend *f = model_friend(g_mu); const int x = 105, w = 430, rh = 36, hh = 34, y = 46, h = hh + FM_N * rh + 8;
    gfx_rect(s, x + 5, y + 5, w, h, 0x0a1a2a); gfx_box(s, x, y, w, h, 4, C_INK, C_PANEL, 0); gfx_rect(s, x + 4, y + 4, w - 8, hh - 4, C_TITLE);
    char nm[40]; ui_fit(F.s20b, f && f->display[0] ? f->display : g_mu, w - 24, nm, sizeof nm); text_draw(s, F.s20b, x + 12, y + 4 + (hh - 4 - font_height(F.s20b)) / 2, nm, C_WHITE);
    for (int i = 0; i < FM_N; i++) {
        if (g_mfrom && i == FM_PROFILE) { }
        int ry = y + hh + 4 + i * rh, sel = i == g_msel, off = fm_off(i);
        if (sel) { gfx_rect(s, x + 4, ry, w - 8, rh, C_SELBAR); gfx_selband(ry, ry + rh); }
        uint32_t c = sel ? C_WHITE : off ? 0x8aa0b2 : i == FM_REMOVE ? 0xc3352b : C_INK;
        text_draw(s, F.s20b, x + 18, ry + (rh - font_height(F.s20b)) / 2, i == FM_MUTE && f && f->muted ? "Unmute notifications" : i == FM_MUTE ? "Mute notifications" : lab[i], c);
        if (off) { const char *w2 = i == FM_PLAY ? "offline" : "none"; text_draw(s, F.s16, x + w - 16 - text_width(F.s16, w2), ry + (rh - font_height(F.s16)) / 2, w2, sel ? 0xcfe6fb : 0x8aa0b2); }
        gfx_selband(0, 0);
    }
    ui_hints(s, "A|Choose;Up/Down|Move;B|Close");
}
const Screen scr_fmenu = { "fmenu", fm_enter, fm_draw, fm_key, NULL };
const Screen scr_profile = { "profile", p_enter, p_draw, p_key, p_event };
