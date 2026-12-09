/* Friends list. */
#include "app.h"
#include "ota.h"
#include <stdio.h>
#include <string.h>

#define ROW_H 60
#define LIST_Y (TITLE_H + 12)
static int g_sel = 0, g_top = 0, g_bar = -1;            /* g_bar: -1 = the list has focus, 0.. = a button on the action bar */
static int visible_rows(void) { return (BAR_Y - 8 - LIST_Y - 6) / ROW_H; }
#define NBAR 2
static void bar_run(int i) { app_push(i == 0 ? &scr_addfriend : &scr_settings, NULL); }

static void clamp(void) {
    if (g_sel >= M.nf) g_sel = M.nf - 1;
    if (g_sel < 0) g_sel = 0;
    int v = visible_rows();
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + v) g_top = g_sel - v + 1;
    if (g_top < 0) g_top = 0;
}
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
        case B_MENU: app_quit(); break;
        }
        return;
    }
    switch (b) {
    case B_UP: if (g_sel > 0) g_sel--; break;
    case B_DOWN: if (g_sel < M.nf - 1) g_sel++; else g_bar = 0; break;
    case B_L: g_sel -= visible_rows(); if (g_sel < 0) g_sel = 0; break;
    case B_R: g_sel += visible_rows(); if (g_sel > M.nf - 1) g_sel = M.nf - 1; break;
    case B_A: if (M.nf) app_push(&scr_chat, M.f[g_sel].user); break;
    case B_X: app_push(&scr_addfriend, NULL); break;
    case B_Y: app_push(&scr_settings, NULL); break;
    case B_MENU: app_quit(); break;
    }
    clamp();
}

static void draw_bar(SDL_Surface *s) {
    static const char *const lab[NBAR] = { "+ Add friend|+ Add", "Settings" }; const char *tag[NBAR] = { NULL, NULL }; char nb[8];
    if (M.ni) { snprintf(nb, sizeof nb, "%d", M.ni > 99 ? 99 : M.ni); tag[0] = nb; }
    if (O.state == OTA_AVAILABLE) tag[1] = "NEW";
    ui_actionbar(s, lab, tag, NBAR, g_bar);
}

static void draw(SDL_Surface *s) {
    clamp(); ui_background(s);
    char right[48];
    if (!strcmp(M.state, "connected")) { snprintf(right, sizeof right, "%d online", model_online_count()); if (M.ni) { size_t n = strlen(right); snprintf(right + n, sizeof right - n, "  %d request%s", M.ni, M.ni == 1 ? "" : "s"); } }
    else snprintf(right, sizeof right, "%s", !strcmp(M.state, "connecting") ? "connecting…" : !strcmp(M.state, "banned") ? "account disabled" : "offline - reconnecting");
    ui_title(s, "Friends", right);
    if (!M.nf) {
        gfx_box(s, 12, LIST_Y, SCR_W - 24, 120, 3, C_INK, C_PANEL, 3);
        text_draw(s, F.s20b, 36, LIST_Y + 22, "No friends yet.", C_INK);
        text_draw(s, F.s16, 36, LIST_Y + 60, "Choose Add friend below.", C_SUB);
        draw_bar(s); ui_hints(s, "A|Choose;Left/Right|Move;Menu|Exit"); return;
    }
    int vis = visible_rows(); int rows = M.nf - g_top < vis ? M.nf - g_top : vis;
    const int X = 12, W = SCR_W - 24;
    ui_list_frame(s, X, LIST_Y, W, rows * ROW_H + 6);
    for (int r = 0; r < rows; r++) {
        int i = g_top + r, ry = LIST_Y + 3 + r * ROW_H, sel = i == g_sel; const Friend *f = &M.f[i];
        if (sel && g_bar >= 0) { gfx_rect(s, X + 3, ry, W - 6, ROW_H, 0xd6ecfa); gfx_rect(s, X + 3, ry, W - 6, 3, 0x8fb4cc); gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, 0x8fb4cc); }
        else if (sel) { gfx_rect(s, X + 3, ry, W - 6, ROW_H, C_GREEN); gfx_rect(s, X + 3, ry, W - 6, 3, C_INK); gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, C_INK); }
        else if (r < rows - 1) gfx_rect(s, X + 3, ry + ROW_H - 3, W - 6, 3, C_ROWLINE);
        ui_dot(s, X + 15, ry + ROW_H / 2 - 7, f->online);
        int right_pad = f->unread ? 60 : 0;
        char name[40]; ui_fit(F.s20b, f->display[0] ? f->display : f->user, W - 60 - right_pad, name, sizeof name);
        text_draw(s, F.s20b, X + 40, ry + 6, name, C_INK);
        char sub[96], fit[96];
        if (f->unread && f->preview[0]) snprintf(sub, sizeof sub, "%s", f->preview);
        else if (f->online && f->playing[0]) snprintf(sub, sizeof sub, "playing %s", f->playing);
        else if (f->preview[0]) snprintf(sub, sizeof sub, "%s", f->preview);
        else if (f->online) snprintf(sub, sizeof sub, "online");
        else fmt_ago(f->last_seen, sub);
        ui_fit(F.s16, sub, W - 60 - right_pad, fit, sizeof fit);
        text_draw(s, F.s16, X + 40, ry + 6 + 26, fit, sel ? C_INK : C_SUB);
        if (f->unread) { char bt[8]; snprintf(bt, sizeof bt, "%d", f->unread > 99 ? 99 : f->unread); ui_badge(s, X + W - 14, ry + ROW_H / 2 - 12, bt); }
    }
    if (g_top > 0) text_draw(s, F.s16b, SCR_W - 34, LIST_Y - 2, "^", C_INK);
    if (g_top + vis < M.nf) text_draw(s, F.s16b, SCR_W - 34, LIST_Y + rows * ROW_H + 8, "v", C_INK);
    draw_bar(s);
    ui_hints(s, g_bar >= 0 ? "A|Choose;Left/Right|Move;Up|List;Menu|Exit" : "A|Open;Down|Buttons;X|Add;Y|Settings;Menu|Exit");
}

static void event(const J *ev) { (void)ev; clamp(); }
const Screen scr_friends = { "friends", enter, draw, key, event };
