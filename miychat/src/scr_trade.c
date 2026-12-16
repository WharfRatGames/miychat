/* Pokemon trade by swapping save data (Game Boy Gen 1). msgd reads and edits the .srm files (with a backup first); these screens only drive it.
 * Flow: profile -> game -> Pokemon -> review -> offer sent. The friend gets "Trade offer", picks one to give back, the offerer confirms, both devices
 * prepare (check, back up, build the new save) and write at the same moment. Layouts: mockups/trade.html. */
#include "app.h"
#include "ipc.h"
#include "g1names.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LIST_Y (TITLE_H + 12)
#define C_SELBAR 0x1f6fd0

/* ---------- small icons (original pixel art) ---------- */
static void px_icon(SDL_Surface *s, int x, int y, int px, const char *const *rows, int n, const uint32_t *pal, const char *keys) {
    for (int r = 0; r < n; r++) for (int c = 0; rows[r][c]; c++) { const char *k = strchr(keys, rows[r][c]); if (k && rows[r][c] != '.') gfx_rect(s, x + c * px, y + r * px, px, px, pal[k - keys]); }
}
static void icon_ball(SDL_Surface *s, int x, int y, int px) {
    static const char *const g[] = { "....kkkkkkkk....", "..kkrrrrrrrrkk..", ".krrrhhrrrrrrrk.", "krrrhrrrrrrrrrrk", "krrrrrrrrrrrrrrk", "krrrrrrrrrrrrrrk", "kkkkkkkkkkkkkkkk",
        "kwwwwwkkkkwwwwwk", "kwwwwkwwwwkwwwwk", "kwwwwkwwwwkwwwwk", "kwwwwwkkkkwwwwwk", ".kwwwwwwwwwwwwk.", "..kkwwwwwwwwkk..", "....kkkkkkkk...." };
    static const uint32_t pal[] = { C_INK, 0xe2483d, 0xffffff, 0xffb3a8 };
    px_icon(s, x, y, px, g, 14, pal, "krwh");
}
static void icon_cart(SDL_Surface *s, int x, int y, int px, uint32_t col) {
    static const char *const g[] = { "..kkkkkkkkkkkk..", ".kssssssssssssk.", ".ksllllllllllsk.", ".kslkkkkkkkklsk.", ".kslkddddddklsk.", ".kslkddddddklsk.", ".kslkkkkkkkklsk.", ".ksllllllllllsk.",
        ".kccccccccccccsk", ".kccccccccccccsk", ".kcccwwwwwcccsk.", ".kssssssssssssk.", ".kkkkkkkkkkkkkk." };
    uint32_t pal[] = { C_INK, 0x9aa7b4, 0xcfd8e0, 0x4a6a52, col, 0xffffff };
    px_icon(s, x, y, px, g, 13, pal, "kSldcw");
}

/* ---------- what msgd told us ---------- */
typedef struct { char v[10], game[200], lang[6]; int save; } TGame;
typedef struct { char w; int b, i, sp, lv; char name[24], nick[24]; } TMon;
static TGame g_g[3]; static int g_ng, g_gsel, g_gloaded;
static TMon g_m[300]; static int g_nm, g_msel, g_mtop, g_mtotal, g_mloaded;
static char g_peer[24], g_v[10], g_tid[32];                  /* who we trade with, the game variant chosen, and the trade id when we are answering an offer ("" = offering) */
static char g_sent_name[48];                                  /* the Pokemon we just offered / gave back, for the "waiting" text */

enum { TS_SENT = 1, TS_OFFER_IN, TS_COUNTER_IN, TS_PREP, TS_READY, TS_BLOCKED, TS_WRITING, TS_DONE, TS_FAILED };
typedef struct { char tid[32], peer[24]; int state, later, other_blocked; char mine[120], theirs[120], game[10], reason[28], mine_name[48]; } Tr;
#define MAXTR 6
static Tr g_t[MAXTR]; static int g_nt; static char g_cur[32];
static Tr *tr_find(const char *tid) { for (int i = 0; i < g_nt; i++) if (!strcmp(g_t[i].tid, tid)) return &g_t[i]; return NULL; }
static Tr *tr_add(const char *tid) {
    Tr *t = tr_find(tid); if (t) return t;
    if (g_nt >= MAXTR) { memmove(g_t, g_t + 1, (MAXTR - 1) * sizeof g_t[0]); g_nt = MAXTR - 1; }
    t = &g_t[g_nt++]; memset(t, 0, sizeof *t); snprintf(t->tid, sizeof t->tid, "%s", tid); return t;
}
static void tr_drop(const char *tid) { for (int i = 0; i < g_nt; i++) if (!strcmp(g_t[i].tid, tid)) { g_t[i] = g_t[--g_nt]; return; } }

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int mon_byte(const char *hex, int i) { if ((int)strlen(hex) < 2 * i + 2) return 0; int a = hexv(hex[2 * i]), b = hexv(hex[2 * i + 1]); return a < 0 || b < 0 ? 0 : a * 16 + b; }
static int mon_species(const char *hex) { return mon_byte(hex, 0); }
static void mon_desc(const char *hex, char *out, int cap) { snprintf(out, cap, "%s  L%d", g1n_name(mon_species(hex)), mon_byte(hex, 3)); }
static int mon_evo(const char *hex) { return g1n_trade_evo(mon_species(hex)); }
static const char *variant_label(const char *v) { return !strcmp(v, "red") ? "Red Version" : !strcmp(v, "blue") ? "Blue Version" : !strcmp(v, "yellow") ? "Yellow Version" : v; }
static uint32_t variant_col(const char *v) { return !strcmp(v, "red") ? 0xe2483d : !strcmp(v, "blue") ? 0x38a8f0 : 0xf6d43a; }

extern const Screen scr_tr_games, scr_tr_mons, scr_tr_review, scr_tr_in, scr_tr_agree, scr_tr_status, scr_tr_msg;

/* ---------- a plain message ---------- */
static char g_msg_title[40], g_msg_text[300]; static int g_msg_wait;
static void msg_open(const char *title, const char *text, int waiting) {
    snprintf(g_msg_title, sizeof g_msg_title, "%s", title); snprintf(g_msg_text, sizeof g_msg_text, "%s", text); g_msg_wait = waiting;
    if (app_top() == &scr_tr_msg) app_dirty(); else app_push(&scr_tr_msg, NULL);
}
static void msg_enter(void *arg) { (void)arg; }
static void msg_key(int b) { if (b == B_MENU) app_quit(); else if (b == B_A || b == B_B) app_pop(); }
static void msg_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, g_msg_title, ""); gfx_box(s, 12, LIST_Y + 20, SCR_W - 24, 190, 3, C_INK, C_WHITE, 3);
    wrapped(s, F.s20b, 28, LIST_Y + 40, SCR_W - 56, g_msg_text, C_INK, 0); ui_hints(s, "A|OK;B|Close");
}
const Screen scr_tr_msg = { "trade_msg", msg_enter, msg_draw, msg_key, NULL };

static const char *reason_text(const char *r) {
    static const struct { const char *k, *t; } T[] = {
        { "game_running", "Close the game first (quit RetroArch), then try again." },
        { "changed", "That Pokemon is not the same in your save any more. Cancel and offer again." },
        { "boxes_full", "Your PC boxes are full. Make room in a box, then try again." },
        { "backup_failed", "Could not back up your save, so nothing was changed." },
        { "no_save", "No save found for this game. Play it and save in the game first." },
        { "language", "Games in different languages cannot trade." },
        { "save_changed", "Your save changed during the trade. Nothing was written." },
        { "write_failed", "Could not write the save. The trade was undone." },
        { "bad_pokemon", "The other Pokemon looks damaged. Nothing was changed." },
        { "cannot_offer", "That Pokemon cannot be offered (your last party Pokemon stays)." },
        { "offline", "Not connected to the server." }, { "not_friends", "You can only trade with friends." },
        { "too_many", "Too many open trades. Finish or cancel one first." }, { "no_trade", "That trade is gone." },
        { "undone", "The other side could not finish. Your save was put back as it was." },
        { "undo_failed", "The other side could not finish and your save could not be put back. Your backup is in Saves/Trade backups." } };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(T[i].k, r)) return T[i].t;
    return "Something went wrong. Nothing was changed.";
}

/* ---------- buttons ---------- */
static void tr_button(SDL_Surface *s, int y, const char *label, uint32_t bg, int sel, int on) {
    gfx_box(s, 12, y, SCR_W - 24, 42, 3, C_INK, on ? bg : 0xc9d6df, 3);
    if (sel) gfx_rect(s, 22, y + 6, SCR_W - 44, 30, C_SELBAR);
    text_draw(s, F.s20b, (SCR_W - text_width(F.s20b, label)) / 2, y + (42 - font_height(F.s20b)) / 2, label, sel ? C_WHITE : on ? C_INK : C_SUB);
}
static int tr_mon_panel(SDL_Surface *s, int y, const char *hex, const char *l2, const char *l3, uint32_t c3) {      /* returns the y below the panel */
    char d[60], line[120]; mon_desc(hex, d, sizeof d); int evo = mon_evo(hex);
    int h = 12 + font_height(F.s24b) + 4 + (evo ? font_height(F.s16b) + 2 : 0) + (l2 ? font_height(F.s16) + 2 : 0) + (l3 ? font_height(F.s16b) + 2 : 0) + 6; if (h < 90) h = 90;
    gfx_box(s, 12, y, SCR_W - 24, h, 3, C_INK, C_PANEL, 3); icon_ball(s, 28, y + h / 2 - 21, 3);
    int ty = y + 8; text_draw(s, F.s24b, 88, ty, d, C_INK); ty += font_height(F.s24b) + 4;
    if (evo) { snprintf(line, sizeof line, "trades up into %s", g1n_name(evo)); text_draw(s, F.s16b, 88, ty, line, 0x1f8a2c); ty += font_height(F.s16b) + 2; }
    if (l2) { text_draw(s, F.s16, 88, ty, l2, C_SUB); ty += font_height(F.s16) + 2; }
    if (l3) text_draw(s, F.s16b, 88, ty, l3, c3);
    return y + h;
}

/* ---------- 1. pick the game ---------- */
static void games_req(void) { g_gloaded = 0; g_ng = 0; g_gsel = 0; ipc_send("{\"t\":\"trade_games\"}"); }
static void gm_enter(void *arg) { (void)arg; if (!g_gloaded) games_req(); }
static void gm_key(int b) {
    switch (b) {
    case B_UP: if (g_gsel > 0) g_gsel--; break;
    case B_DOWN: if (g_gsel < g_ng - 1) g_gsel++; break;
    case B_A: if (g_gloaded && g_ng) { if (!g_g[g_gsel].save) { msg_open("No save yet", "Play this game and save inside the game first. A save is needed to trade a Pokemon.", 0); break; }
              snprintf(g_v, sizeof g_v, "%s", g_g[g_gsel].v); app_push(&scr_tr_mons, NULL); } break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void gm_draw(SDL_Surface *s) {
    char right[40]; snprintf(right, sizeof right, "with %s", g_peer); ui_background(s); ui_title(s, "Trade Pokemon", right);
    if (!g_gloaded) { centered(s, F.s20b, LIST_Y + 60, "Looking for your games...", C_INK); ui_hints(s, "B|Back"); return; }
    if (!g_ng) { gfx_box(s, 12, LIST_Y + 10, SCR_W - 24, 170, 3, C_INK, C_WHITE, 3);
        wrapped(s, F.s20b, 28, LIST_Y + 28, SCR_W - 56, "No Pokemon Red, Blue or Yellow found in Roms/GB. Gen 1 games can trade this way.", C_INK, 0); ui_hints(s, "B|Back"); return; }
    const int X = 12, W = SCR_W - 24, RH = 62; ui_list_frame(s, X, LIST_Y, W, g_ng * RH + 6);
    for (int i = 0; i < g_ng; i++) {
        int ry = LIST_Y + 3 + i * RH, sel = i == g_gsel; row_bg(s, X + 3, ry, W - 6, RH, sel, i < g_ng - 1); icon_cart(s, X + 16, ry + 14, 2, variant_col(g_g[i].v));
        char t[60]; snprintf(t, sizeof t, "Pokemon %s", variant_label(g_g[i].v)); text_draw(s, F.s20b, X + 60, ry + 6, t, C_INK);
        snprintf(t, sizeof t, "%s", g_g[i].save ? "save found" : "no save yet"); text_draw(s, F.s16, X + 60, ry + 34, t, sel ? C_INK : g_g[i].save ? C_SUB : C_RED);
    }
    wrapped(s, F.s16, 16, LIST_Y + g_ng * RH + 14, SCR_W - 32, "Gen 1 only for now. Your save is backed up before anything changes.", C_SUB, 0);
    ui_hints(s, "A|Choose;B|Back");
}
const Screen scr_tr_games = { "trade_games", gm_enter, gm_draw, gm_key, NULL };

/* ---------- 2. pick the Pokemon ---------- */
static void mons_req(int from) { char l[100]; snprintf(l, sizeof l, "{\"t\":\"trade_mons\",\"v\":\"%s\",\"from\":%d}", g_v, from); ipc_send(l); }
static void mo_enter(void *arg) { (void)arg; g_nm = 0; g_msel = g_mtop = 0; g_mtotal = 0; g_mloaded = 0; mons_req(0); }
static void mo_key(int b) {
    switch (b) {
    case B_UP: if (g_msel > 0) g_msel--; break;
    case B_DOWN: if (g_msel < g_nm - 1) g_msel++; break;
    case B_A: if (g_nm) app_push(&scr_tr_review, NULL); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
    if (g_msel < g_mtop) g_mtop = g_msel;
    if (g_msel >= g_mtop + 5) g_mtop = g_msel - 4;
}
static void mo_draw(SDL_Surface *s) {
    char right[60]; snprintf(right, sizeof right, "%s", variant_label(g_v)); ui_background(s); ui_title(s, g_tid[0] ? "Give back" : "Your Pokemon", right);
    if (!g_nm) { centered(s, F.s20b, LIST_Y + 60, g_mloaded ? "No Pokemon found in this save." : "Reading your save...", C_INK); ui_hints(s, "B|Back"); return; }
    const int X = 12, W = SCR_W - 24, RH = 62, VIS = 5; ui_list_frame(s, X, LIST_Y, W, VIS * RH + 6);
    for (int i = 0; i < VIS && g_mtop + i < g_nm; i++) {
        const TMon *m = &g_m[g_mtop + i]; int ry = LIST_Y + 3 + i * RH, sel = g_mtop + i == g_msel; row_bg(s, X + 3, ry, W - 6, RH, sel, i < VIS - 1);
        icon_ball(s, X + 14, ry + 15, 2); char t[60]; snprintf(t, sizeof t, "%s  L%d", m->name, m->lv); text_draw(s, F.s20b, X + 60, ry + 6, t, C_INK);
        if (m->w == 'p') snprintf(t, sizeof t, "Party%s%s", m->nick[0] && strcasecmp(m->nick, m->name) ? " - " : "", strcasecmp(m->nick, m->name) ? m->nick : "");
        else snprintf(t, sizeof t, "Box %d%s%s", m->b + 1, strcasecmp(m->nick, m->name) ? " - " : "", strcasecmp(m->nick, m->name) ? m->nick : "");
        text_draw(s, F.s16, X + 60, ry + 34, t, sel ? C_INK : C_SUB);
    }
    ui_arrow(s, SCR_W - 70, LIST_Y + VIS * RH + 22, 1, g_mtop > 0); ui_arrow(s, SCR_W - 30, LIST_Y + VIS * RH + 22, 0, g_mtop + VIS < g_nm);
    ui_hints(s, "A|Pick;B|Back");
}
static void mo_event(const J *ev) { (void)ev; }
const Screen scr_tr_mons = { "trade_mons", mo_enter, mo_draw, mo_key, mo_event };

/* ---------- 3. review, then send ---------- */
static int g_rsel;
static void rv_enter(void *arg) { (void)arg; g_rsel = 0; }
static void trade_pop_to_start(void) { chat_quiet = 1; while (app_top() == &scr_tr_review || app_top() == &scr_tr_mons || app_top() == &scr_tr_games || app_top() == &scr_tr_in) app_pop(); chat_quiet = 0; }
static void rv_send(void) {
    if (g_msel < 0 || g_msel >= g_nm) return; const TMon *m = &g_m[g_msel]; char l[300], ep[60], et[48];
    j_escape(ep, sizeof ep, g_peer); j_escape(et, sizeof et, g_tid);
    if (g_tid[0]) snprintf(l, sizeof l, "{\"t\":\"trade_pick\",\"tid\":\"%s\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", et, g_v, m->w, m->b, m->i);
    else snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", ep, g_v, m->w, m->b, m->i);
    snprintf(g_sent_name, sizeof g_sent_name, "%s  L%d", m->name, m->lv);
    if (g_tid[0]) {
        Tr *t = tr_find(g_tid);
        if (t) { t->state = TS_SENT; snprintf(t->mine_name, sizeof t->mine_name, "%s", g_sent_name); }
    }
    if (ipc_send(l)) { msg_open("Trade Pokemon", "Cannot reach the message helper.", 0); return; }
    g_tid[0] = 0; trade_pop_to_start();
    char t[200]; snprintf(t, sizeof t, "Sending your %s to %s...", g_sent_name, g_peer); msg_open("Trade Pokemon", t, 1);
}
static void rv_key(int b) {
    switch (b) {
    case B_UP: g_rsel = 0; break;
    case B_DOWN: g_rsel = 1; break;
    case B_A: if (g_rsel == 0) rv_send(); else app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void rv_draw(SDL_Surface *s) {
    char title[40]; snprintf(title, sizeof title, "%s %s", g_tid[0] ? "Give back to" : "Offer to", g_peer); ui_background(s); ui_title(s, title, variant_label(g_v));
    if (g_msel < 0 || g_msel >= g_nm) { ui_hints(s, "B|Back"); return; }
    const TMon *m = &g_m[g_msel]; char hex[120]; snprintf(hex, sizeof hex, "%02x00%02x%02x", m->sp, 0, m->lv);        /* only name, level and evolution are read from it */
    char d[60], line[160]; snprintf(d, sizeof d, "%s  L%d", m->name, m->lv);
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 108, 3, C_INK, C_PANEL, 3); icon_ball(s, 28, LIST_Y + 30, 3); text_draw(s, F.s24b, 88, LIST_Y + 8, d, C_INK);
    int evo = g1n_trade_evo(m->sp);
    if (evo) { snprintf(line, sizeof line, "trades up into %s", g1n_name(evo)); text_draw(s, F.s16b, 88, LIST_Y + 8 + font_height(F.s24b) + 2, line, 0x1f8a2c); }
    snprintf(line, sizeof line, "%s", m->w == 'p' ? "from your party" : "from a PC box"); text_draw(s, F.s16, 88, LIST_Y + 80, line, C_SUB); (void)hex;
    wrapped(s, F.s16, 16, LIST_Y + 120, SCR_W - 32, g_tid[0] ? "Nothing changes in your save until both of you confirm. Your save is backed up first." : "Nothing changes in your save yet. Your friend picks one to give back, then you both confirm. The offer stays open for 7 days.", C_SUB, 0);
    tr_button(s, LIST_Y + 212, g_tid[0] ? "Give this one back" : "Send offer", C_GREEN, g_rsel == 0, 1); tr_button(s, LIST_Y + 262, "Cancel", C_RED, g_rsel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Back");
}
const Screen scr_tr_review = { "trade_review", rv_enter, rv_draw, rv_key, NULL };

/* ---------- 4. an offer from a friend ---------- */
static int g_isel;
static Tr *cur(void) { return tr_find(g_cur); }
static void in_enter(void *arg) { (void)arg; g_isel = 0; }
static void in_key(int b) {
    Tr *t = cur(); if (b == B_UP && g_isel > 0) { g_isel--; return; } if (b == B_DOWN && g_isel < 2) { g_isel++; return; } if (b == B_MENU) { app_quit(); return; }
    if (b == B_A) b = g_isel == 0 ? B_A : g_isel == 1 ? B_B : B_X;
    if (!t) { if (b == B_A || b == B_B || b == B_X) app_pop(); return; }
    if (b == B_A) { snprintf(g_peer, sizeof g_peer, "%s", t->peer); snprintf(g_tid, sizeof g_tid, "%s", t->tid); g_gloaded = 0; app_push(&scr_tr_games, NULL); }
    else if (b == B_B) { char e[48], l[100]; j_escape(e, sizeof e, t->tid); snprintf(l, sizeof l, "{\"t\":\"trade_cancel\",\"tid\":\"%s\"}", e); ipc_send(l); tr_drop(g_cur); app_pop(); }
    else if (b == B_X) { t->later = 1; app_pop(); }
}
static void in_draw(SDL_Surface *s) {
    Tr *t = cur(); ui_background(s);
    if (!t) { ui_title(s, "Trade offer", ""); gfx_box(s, 12, LIST_Y + 60, SCR_W - 24, 100, 3, C_INK, C_WHITE, 3); centered(s, F.s20b, LIST_Y + 96, "This offer is gone", C_INK); ui_hints(s, "B|Close"); return; }
    char right[40], l2[100]; snprintf(right, sizeof right, "from %s", t->peer); ui_title(s, "Trade offer", right);
    snprintf(l2, sizeof l2, "%s offers you a trade", t->peer); char l1[100]; snprintf(l1, sizeof l1, "Pokemon %s", variant_label(t->game));
    int by = tr_mon_panel(s, LIST_Y, t->theirs, l1, l2, 0x1f8a2c);
    wrapped(s, F.s16, 16, by + 8, SCR_W - 32, "You pick one of yours to give back. Nothing changes until you both confirm.", C_SUB, 0); by += 8 + 2 * (font_height(F.s16) + 2) + 6;
    static const char *const lab[3] = { "Choose a Pokemon to give back", "Decline", "Later" }; static const uint32_t bg[3] = { C_GREEN, C_RED, 0x9fd3f5 };
    for (int i = 0; i < 3; i++) tr_button(s, by + i * 50, lab[i], bg[i], i == g_isel, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Decline;X|Later");
}
const Screen scr_tr_in = { "trade_in", in_enter, in_draw, in_key, NULL };

/* ---------- 5. the friend picked one: confirm the trade ---------- */
static int g_asel;
static void ag_enter(void *arg) { (void)arg; g_asel = 0; }
static void ag_key(int b) {
    Tr *t = cur(); if (b == B_UP) { g_asel = 0; return; } if (b == B_DOWN) { g_asel = 1; return; } if (b == B_MENU) { app_quit(); return; }
    if (b == B_A) b = g_asel == 0 ? B_A : B_B;
    if (!t) { if (b == B_A || b == B_B) app_pop(); return; }
    char e[48], l[100]; j_escape(e, sizeof e, t->tid);
    if (b == B_A) { snprintf(l, sizeof l, "{\"t\":\"trade_confirm\",\"tid\":\"%s\"}", e); ipc_send(l); t->state = TS_PREP; app_replace(&scr_tr_status, NULL); }
    else if (b == B_B) { snprintf(l, sizeof l, "{\"t\":\"trade_cancel\",\"tid\":\"%s\"}", e); ipc_send(l); tr_drop(g_cur); app_pop(); }
}
static void ag_draw(SDL_Surface *s) {
    Tr *t = cur(); ui_background(s);
    if (!t) { ui_title(s, "Confirm trade", ""); gfx_box(s, 12, LIST_Y + 60, SCR_W - 24, 100, 3, C_INK, C_WHITE, 3); centered(s, F.s20b, LIST_Y + 96, "This trade is gone", C_INK); ui_hints(s, "B|Close"); return; }
    ui_title(s, "Confirm trade", t->peer); char d[60], line[100];
    const int pw = (SCR_W - 36) / 2;
    gfx_box(s, 12, LIST_Y, pw, 104, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 24, LIST_Y + 6, "You give", C_SUB); icon_ball(s, 24, LIST_Y + 42, 2);
    mon_desc(t->mine, d, sizeof d); text_draw(s, F.s20b, 62, LIST_Y + 34, d, C_INK);
    gfx_box(s, 24 + pw, LIST_Y, pw, 104, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 36 + pw, LIST_Y + 6, "You get", C_SUB); icon_ball(s, 36 + pw, LIST_Y + 42, 2);
    mon_desc(t->theirs, d, sizeof d); text_draw(s, F.s20b, 74 + pw, LIST_Y + 34, d, C_INK);
    int evo = mon_evo(t->theirs); if (evo) { snprintf(line, sizeof line, "-> %s", g1n_name(evo)); text_draw(s, F.s16b, 74 + pw, LIST_Y + 34 + font_height(F.s20b) + 4, line, 0x1f8a2c); }
    wrapped(s, F.s16, 16, LIST_Y + 118, SCR_W - 32, "Your save is backed up first. Both of you must be online with the game closed; if either side fails, both undo.", C_SUB, 0);
    tr_button(s, LIST_Y + 214, "Trade", C_GREEN, g_asel == 0, 1); tr_button(s, LIST_Y + 264, "Cancel", C_RED, g_asel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Cancel");
}
const Screen scr_tr_agree = { "trade_agree", ag_enter, ag_draw, ag_key, NULL };

/* ---------- 6. getting it done ---------- */
static int g_ssel;
static void st_enter(void *arg) { (void)arg; g_ssel = 0; }
static int st_buttons(const Tr *t) { return t->state == TS_BLOCKED ? 2 : (t->state == TS_PREP || t->state == TS_READY) ? 1 : 1; }
static void st_key(int b) {
    Tr *t = cur(); if (b == B_MENU) { app_quit(); return; }
    if (!t) { if (b == B_A || b == B_B) app_pop(); return; }
    int n = st_buttons(t); if (b == B_UP && g_ssel > 0) { g_ssel--; return; } if (b == B_DOWN && g_ssel < n - 1) { g_ssel++; return; }
    char e[48], l[100]; j_escape(e, sizeof e, t->tid);
    if (t->state == TS_SENT) { if (b == B_A || b == B_B) app_pop(); return; }                              /* "OK" only closes the screen: the offer stays open */
    if (t->state == TS_DONE || t->state == TS_FAILED || t->state == TS_WRITING) { if (b == B_A || b == B_B) { if (t->state != TS_WRITING) tr_drop(g_cur); app_pop(); } return; }
    if (b == B_A && t->state == TS_BLOCKED && g_ssel == 0 && !t->other_blocked) { snprintf(l, sizeof l, "{\"t\":\"trade_retry\",\"tid\":\"%s\"}", e); ipc_send(l); t->state = TS_PREP; return; }
    if ((b == B_A && (t->state == TS_BLOCKED ? g_ssel == 1 || t->other_blocked : 1)) || b == B_B) { snprintf(l, sizeof l, "{\"t\":\"trade_cancel\",\"tid\":\"%s\"}", e); ipc_send(l); tr_drop(g_cur); app_pop(); }
}
static void st_draw(SDL_Surface *s) {
    Tr *t = cur(); ui_background(s);
    if (!t) { ui_title(s, "Trade", ""); gfx_box(s, 12, LIST_Y + 60, SCR_W - 24, 100, 3, C_INK, C_WHITE, 3); centered(s, F.s20b, LIST_Y + 96, "This trade is over", C_INK); ui_hints(s, "B|Close"); return; }
    char title[60], head[100], body[300], theirs[60]; const char *what = g1n_name(mon_evo(t->theirs) ? mon_evo(t->theirs) : mon_species(t->theirs)); (void)theirs;
    snprintf(title, sizeof title, "Trade with %s", t->peer); ui_title(s, title, "");
    uint32_t hc = C_INK;
    switch (t->state) {
    case TS_SENT: snprintf(head, sizeof head, "Offer sent"); snprintf(body, sizeof body, "%s can answer when they are online. You will be told, and nothing changes in your save until you both confirm.", t->peer); break;
    case TS_PREP: snprintf(head, sizeof head, "Getting your save ready..."); snprintf(body, sizeof body, "Checking your save and making a backup. Nothing is written yet."); break;
    case TS_READY: snprintf(head, sizeof head, "Ready. Waiting for %s...", t->peer); snprintf(body, sizeof body, "Both of you need to be online with the game closed. The trade finishes by itself."); break;
    case TS_BLOCKED: snprintf(head, sizeof head, t->other_blocked ? "%s cannot go on yet" : "Cannot go on yet", t->peer); hc = C_RED;
        snprintf(body, sizeof body, "%s", t->other_blocked ? "They have to fix something on their Miyoo (the game may still be open). Cancel, or wait and they will try again." : reason_text(t->reason)); break;
    case TS_WRITING: snprintf(head, sizeof head, "Writing your save..."); snprintf(body, sizeof body, "Almost done."); break;
    case TS_DONE: snprintf(head, sizeof head, "%s is in your PC box", what); hc = 0x1f8a2c; snprintf(body, sizeof body, "Start the game and withdraw it from the PC. Backup kept in Saves/Trade backups."); break;
    default: snprintf(head, sizeof head, "The trade did not finish"); hc = C_RED; snprintf(body, sizeof body, "%s", reason_text(t->reason)); break;
    }
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 190, 3, C_INK, C_WHITE, 3); icon_ball(s, 28, LIST_Y + 16, 2);
    text_draw(s, F.s20b, 70, LIST_Y + 14, head, hc); wrapped(s, F.s16, 28, LIST_Y + 62, SCR_W - 56, body, C_SUB, 0);
    int y = LIST_Y + 206;
    if (t->state == TS_BLOCKED) { if (!t->other_blocked) tr_button(s, y, "Try again", C_GREEN, g_ssel == 0, 1); tr_button(s, y + (t->other_blocked ? 0 : 50), "Cancel trade", C_RED, g_ssel == (t->other_blocked ? 0 : 1), 1); }
    else if (t->state == TS_DONE || t->state == TS_FAILED || t->state == TS_SENT) tr_button(s, y, "OK", C_GREEN, 1, 1);
    else if (t->state != TS_WRITING) tr_button(s, y, "Cancel trade", C_RED, 1, 1);
    ui_hints(s, t->state == TS_DONE || t->state == TS_FAILED || t->state == TS_SENT ? "A|OK" : t->state == TS_BLOCKED ? "A|Choose;Up/Down|Move;B|Cancel trade" : t->state == TS_WRITING ? "" : "B|Cancel trade");
}
const Screen scr_tr_status = { "trade_status", st_enter, st_draw, st_key, NULL };

/* ---------- entry points ---------- */
void trade_open(const char *peer) { snprintf(g_peer, sizeof g_peer, "%s", peer); g_tid[0] = 0; g_gloaded = 0; app_push(&scr_tr_games, NULL); }

static int interruptible(void) {
    const Screen *t = app_top();
    if (!t || chat_quiet || !M.msgd_up || !strcmp(M.state, "not_logged_in")) return 0;
    return !(t == &scr_kbd || t == &scr_login || t == &scr_signup || t == &scr_reset || t == &scr_nohelper || t == &scr_update || t == &scr_offer || t == &scr_invite || t == &scr_note ||
             t == &scr_dest || t == &scr_clash || t == &scr_xfer || t == &scr_browse || t == &scr_tr_in || t == &scr_tr_agree || t == &scr_tr_status || t == &scr_tr_msg ||
             t == &scr_tr_games || t == &scr_tr_mons || t == &scr_tr_review);
}
void trade_maybe(void) {
    if (!interruptible()) return;
    for (int i = 0; i < g_nt; i++) {
        Tr *t = &g_t[i]; if (t->later) continue;
        if (t->state == TS_OFFER_IN) { snprintf(g_cur, sizeof g_cur, "%s", t->tid); app_push(&scr_tr_in, NULL); return; }
        if (t->state == TS_COUNTER_IN) { snprintf(g_cur, sizeof g_cur, "%s", t->tid); app_push(&scr_tr_agree, NULL); return; }
    }
}
static void show_status(Tr *t) {                                                       /* progress screens take over from the question screens, but never from the keyboard etc. */
    snprintf(g_cur, sizeof g_cur, "%s", t->tid); const Screen *top = app_top();
    if (top == &scr_tr_status) app_dirty(); else if (top == &scr_tr_in || top == &scr_tr_agree || top == &scr_tr_msg) app_replace(&scr_tr_status, NULL); else if (interruptible()) app_push(&scr_tr_status, NULL);
}
void trade_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (strncmp(t, "trade_", 6)) { if (!strcmp(t, "status") || !strcmp(t, "auth_ok") || !strcmp(t, "friends")) trade_maybe(); return; }
    const char *tid = j_str(ev, "tid", "");
    if (!strcmp(t, "trade_games")) {
        g_ng = 0; for (const J *c = j_get(ev, "games") ? j_get(ev, "games")->child : NULL; c && g_ng < 3; c = c->next) {
            TGame *g = &g_g[g_ng++]; snprintf(g->v, sizeof g->v, "%s", j_str(c, "v", "")); snprintf(g->game, sizeof g->game, "%s", j_str(c, "game", "")); snprintf(g->lang, sizeof g->lang, "%s", j_str(c, "lang", "en")); g->save = j_bool(c, "save", 0);
        }
        g_gloaded = 1; app_dirty();
    } else if (!strcmp(t, "trade_mons")) {
        int from = (int)j_int(ev, "from", 0); if (from == 0) g_nm = 0; if (from != g_nm) return;
        g_mtotal = (int)j_int(ev, "total", 0);
        for (const J *c = j_get(ev, "mons") ? j_get(ev, "mons")->child : NULL; c && g_nm < 300; c = c->next) {
            TMon *m = &g_m[g_nm++]; const char *w = j_str(c, "w", "b"); m->w = w[0]; m->b = (int)j_int(c, "b", 0); m->i = (int)j_int(c, "i", 0); m->sp = (int)j_int(c, "sp", 0); m->lv = (int)j_int(c, "lv", 0);
            snprintf(m->name, sizeof m->name, "%s", j_str(c, "name", "?")); snprintf(m->nick, sizeof m->nick, "%s", j_str(c, "nick", ""));
        }
        if (g_nm < g_mtotal && g_nm > from) mons_req(g_nm); else g_mloaded = 1;
        app_dirty();
    } else if (!strcmp(t, "trade_error")) {
        const char *r = j_str(ev, "reason", ""); if (app_top() == &scr_tr_msg || app_top() == &scr_tr_games || app_top() == &scr_tr_mons || app_top() == &scr_tr_review || app_top() == &scr_tr_status || app_top() == &scr_tr_in || app_top() == &scr_tr_agree)
            msg_open("Trade Pokemon", reason_text(r), 0);
    } else if (!strcmp(t, "trade_offered")) {
        Tr *x = tr_add(tid); x->state = TS_SENT; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "to", "")); snprintf(x->mine_name, sizeof x->mine_name, "%s", g_sent_name);
        if (app_top() == &scr_tr_msg && g_msg_wait) { snprintf(g_cur, sizeof g_cur, "%s", tid); app_replace(&scr_tr_status, NULL); }
    } else if (!strcmp(t, "trade_offer")) {
        Tr *x = tr_add(tid); x->state = TS_OFFER_IN; x->later = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "from", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "mon", "")); snprintf(x->game, sizeof x->game, "%s", j_str(ev, "game", "red"));
        trade_maybe();
    } else if (!strcmp(t, "trade_counter")) {
        Tr *x = tr_add(tid); x->state = TS_COUNTER_IN; x->later = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "by", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "mon", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "own", ""));
        if (app_top() == &scr_tr_status && !strcmp(g_cur, tid)) { app_replace(&scr_tr_agree, NULL); } else trade_maybe();
    } else if (!strcmp(t, "trade_prepare")) {
        Tr *x = tr_add(tid); x->state = TS_PREP; x->other_blocked = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "with", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "mine", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "theirs", ""));
        show_status(x);
    } else if (!strcmp(t, "trade_status")) {
        Tr *x = tr_find(tid); if (!x) return; const char *st = j_str(ev, "state", "");
        if (!strcmp(st, "ready")) x->state = TS_READY;
        else if (!strcmp(st, "blocked")) { x->state = TS_BLOCKED; x->other_blocked = 0; snprintf(x->reason, sizeof x->reason, "%s", j_str(ev, "reason", "")); }
        else if (!strcmp(st, "written")) x->state = TS_WRITING;
        else { x->state = TS_FAILED; snprintf(x->reason, sizeof x->reason, "%s", !strcmp(st, "failed") ? j_str(ev, "reason", "") : st); }
        show_status(x);
    } else if (!strcmp(t, "trade_blocked")) {
        Tr *x = tr_find(tid); if (!x) return; if (x->state == TS_BLOCKED && !x->other_blocked) return;          /* our own problem comes first: it is the one we can fix */
        x->state = TS_BLOCKED; x->other_blocked = 1; snprintf(x->reason, sizeof x->reason, "%s", j_str(ev, "reason", "")); show_status(x);
    } else if (!strcmp(t, "trade_complete")) {
        Tr *x = tr_find(tid); if (!x) return; x->state = TS_DONE; show_status(x);
    } else if (!strcmp(t, "trade_undo")) {
        Tr *x = tr_find(tid); if (x && x->state != TS_FAILED) { x->state = TS_FAILED; snprintf(x->reason, sizeof x->reason, "%s", "undone"); show_status(x); }
    } else if (!strcmp(t, "trade_cancelled")) {
        Tr *x = tr_find(tid); char m[120], who[24]; snprintf(who, sizeof who, "%s", x && x->peer[0] ? x->peer : j_str(ev, "by", "Your friend"));
        int showing = !strcmp(g_cur, tid) && (app_top() == &scr_tr_in || app_top() == &scr_tr_agree || app_top() == &scr_tr_status);
        if (x) tr_drop(tid);
        if (showing) { app_pop(); snprintf(m, sizeof m, "%s cancelled the trade. Nothing was changed.", who); msg_open("Trade cancelled", m, 0); }
    }
}
