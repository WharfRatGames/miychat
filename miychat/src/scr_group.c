/* Group chats: "People" (who is in the group, add a friend, leave) and the picker that makes a new group or adds friends to one. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---------- People ---------- */
static char g_key[20];                                      /* "#<gid>" */
static int g_sel = 0, g_sure = 0;                            /* g_sure: "Leave group" was pressed once and waits for a second A */
static const Friend *grp(void) { const Friend *f = model_friend(g_key); return f && f->group ? f : NULL; }
static int nrows(const Friend *g) { return g->ngm + (g->ngm < MAX_GM ? 1 : 0) + 2; }       /* members, "Add a friend" (while there is room), mute, "Leave group" */
static int row_add(const Friend *g) { return g->ngm < MAX_GM ? g->ngm : -1; }
static int row_leave(const Friend *g) { return nrows(g) - 1; }
static int row_mute(const Friend *g) { return nrows(g) - 2; }

static void p_enter(void *arg) { if (arg) snprintf(g_key, sizeof g_key, "%s", (const char *)arg); g_sel = 0; g_sure = 0; }
static void pick_add(void);
static void p_key(int b) {
    const Friend *g = grp(); if (!g) { app_pop(); return; }
    int n = nrows(g);
    switch (b) {
    case B_UP: if (g_sel > 0) g_sel--; else g_sel = n - 1; g_sure = 0; break;
    case B_DOWN: if (g_sel < n - 1) g_sel++; else g_sel = 0; g_sure = 0; break;
    case B_A:
        if (g_sel == row_add(g)) pick_add();
        else if (g_sel == row_mute(g)) model_mute(g_key, !g->muted);
        else if (g_sel == row_leave(g)) {
            if (!g_sure) g_sure = 1;
            else { model_group_leave(g->gid); while (app_top() != &scr_friends && app_depth() > 1) app_pop(); }
        }
        break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void p_draw(SDL_Surface *s) {
    const Friend *g = grp(); ui_background(s);
    if (!g) { ui_title(s, "People", ""); return; }
    char right[48]; snprintf(right, sizeof right, "%d of %d", g->ngm, MAX_GM); ui_title(s, g->display, right);
    const int rowh = 52, top = TITLE_H + 12, vis = (SCR_H - HINTS_H - top - 8) / rowh; int n = nrows(g), first = g_sel >= vis ? g_sel - vis + 1 : 0;
    for (int i = first, y = top; i < n && i < first + vis; i++, y += rowh) {
        int sel = i == g_sel; gfx_box(s, 12, y, SCR_W - 24, rowh - 6, 3, C_INK, sel ? C_SELBAR : C_WHITE, 3);
        uint32_t fg = sel ? C_WHITE : C_INK; char fit[60], line[80];
        if (i < g->ngm) {
            ui_dot(s, 26, y + (rowh - 6 - 20) / 2, g->gm[i].online ? 1 : 0);
            const char *nm = g->gm[i].display[0] ? g->gm[i].display : g->gm[i].user;
            snprintf(line, sizeof line, "%s%s%s", nm, !strcasecmp(g->gm[i].user, g->owner) ? "  (owner)" : "", !strcasecmp(g->gm[i].user, M.user) ? "  (you)" : "");
            ui_fit(F.s20b, line, SCR_W - 120, fit, sizeof fit); text_draw(s, F.s20b, 58, y + (rowh - 6 - font_height(F.s20b)) / 2, fit, fg);
        } else if (i == row_add(g)) text_draw(s, F.s20b, 30, y + (rowh - 6 - font_height(F.s20b)) / 2, "+ Add a friend", fg);
        else if (i == row_mute(g)) text_draw(s, F.s20b, 30, y + (rowh - 6 - font_height(F.s20b)) / 2, g->muted ? "Unmute notifications" : "Mute notifications", fg);
        else text_draw(s, F.s20b, 30, y + (rowh - 6 - font_height(F.s20b)) / 2, g_sure && sel ? "Press A again to leave" : "Leave group", sel ? C_WHITE : 0xc02020);
    }
    ui_hints(s, "A|Choose;B|Back");
}
const Screen scr_group = { "group", p_enter, p_draw, p_key, NULL };

/* ---------- picker: name + friends (new group) or just friends (add to a group) ---------- */
static int g_add_gid = 0;                                    /* 0: make a new group */
static char g_name[24];
static int g_cand[MAX_FRIENDS], g_ncand = 0; static char g_pick[MAX_FRIENDS];
static int g_psel = 0;

static int in_group(const Friend *g, const char *u) { for (int i = 0; i < g->ngm; i++) if (!strcasecmp(g->gm[i].user, u)) return 1; return 0; }
static int npicked(void) { int n = 0; for (int i = 0; i < g_ncand; i++) n += g_pick[i]; return n; }
static int row_name(void) { return g_add_gid ? -1 : 0; }
static int row_go(void) { return (g_add_gid ? 0 : 1) + g_ncand; }
static int prows(void) { return row_go() + 1; }

static void pick_enter(void *arg) {
    const Friend *g = arg ? model_friend((const char *)arg) : NULL; g_add_gid = g && g->group ? g->gid : 0; g_psel = 0; g_name[0] = 0; g_ncand = 0; memset(g_pick, 0, sizeof g_pick);
    for (int i = 0; i < M.nf; i++) if (!M.f[i].group && (!g || !in_group(g, M.f[i].user))) g_cand[g_ncand++] = i;
}
static void pick_add(void) { app_push(&scr_gpick, (void *)g_key); }
static void name_cb(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(g_name, sizeof g_name, "%.23s", t); app_dirty(); } }
static void go(void) {
    int room = g_add_gid ? MAX_GM - 1 : MAX_GM - 1;
    if (!g_add_gid) {
        char u[MAX_GM][20]; int n = 0; if (!g_name[0] || !npicked()) return;
        for (int i = 0; i < g_ncand && n < room; i++) if (g_pick[i]) snprintf(u[n++], 20, "%s", M.f[g_cand[i]].user);
        model_group_make(g_name, (const char (*)[20])u, n);
    } else for (int i = 0; i < g_ncand; i++) if (g_pick[i]) model_group_add(g_add_gid, M.f[g_cand[i]].user);
    app_pop();
}
static void pick_key(int b) {
    int n = prows();
    switch (b) {
    case B_UP: if (g_psel > 0) g_psel--; else g_psel = n - 1; break;
    case B_DOWN: if (g_psel < n - 1) g_psel++; else g_psel = 0; break;
    case B_A:
        if (g_psel == row_name()) { KbdArg a = { "Group name", "OK", "", 23, 0, name_cb, NULL }; snprintf(a.text, sizeof a.text, "%s", g_name); kbd_open(&a); }
        else if (g_psel == row_go()) go();
        else { int k = g_psel - (g_add_gid ? 0 : 1); if (k >= 0 && k < g_ncand) { if (g_pick[k]) g_pick[k] = 0; else if (npicked() < MAX_GM - 1 - (g_add_gid ? 0 : 0)) g_pick[k] = 1; } }
        break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void pick_draw(SDL_Surface *s) {
    ui_background(s); char right[40]; snprintf(right, sizeof right, "%d picked", npicked());
    ui_title(s, g_add_gid ? "Add friends" : "New group", right);
    const int rowh = 50, top = TITLE_H + 12, vis = (SCR_H - HINTS_H - top - 8) / rowh; int n = prows(), first = g_psel >= vis ? g_psel - vis + 1 : 0;
    for (int i = first, y = top; i < n && i < first + vis; i++, y += rowh) {
        int sel = i == g_psel; gfx_box(s, 12, y, SCR_W - 24, rowh - 6, 3, C_INK, sel ? C_SELBAR : C_WHITE, 3);
        uint32_t fg = sel ? C_WHITE : C_INK; int ty = y + (rowh - 6 - font_height(F.s20b)) / 2; char line[80], fit[80];
        if (i == row_name()) { snprintf(line, sizeof line, "Name: %s", g_name[0] ? g_name : "(press A to type)"); ui_fit(F.s20b, line, SCR_W - 60, fit, sizeof fit); text_draw(s, F.s20b, 30, ty, fit, fg); }
        else if (i == row_go()) {
            int ok = g_add_gid ? npicked() > 0 : (g_name[0] && npicked() > 0);
            text_draw(s, F.s20b, 30, ty, g_add_gid ? "Add them" : "Make the group", ok ? (sel ? C_WHITE : 0x1f8a2c) : (sel ? 0xd8ecff : C_SUB));
        } else {
            int k = i - (g_add_gid ? 0 : 1); const Friend *f = &M.f[g_cand[k]];
            gfx_box(s, 28, y + (rowh - 6 - 24) / 2, 24, 24, 2, C_INK, C_WHITE, 0); if (g_pick[k]) ui_tick(s, 31, y + (rowh - 6 - 24) / 2 + 4, 0, 0x1f8a2c);
            ui_fit(F.s20b, f->display[0] ? f->display : f->user, SCR_W - 120, fit, sizeof fit); text_draw(s, F.s20b, 66, ty, fit, fg);
        }
    }
    if (!g_ncand) text_draw(s, F.s16, 30, top + (g_add_gid ? 0 : rowh) + 16, "No friends to pick.", C_SUB);
    ui_hints(s, "A|Choose;B|Back");
}
const Screen scr_gpick = { "gpick", pick_enter, pick_draw, pick_key, NULL };
