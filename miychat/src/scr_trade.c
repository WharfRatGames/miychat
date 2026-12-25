/* Pokemon trade by swapping save data (Game Boy Gen 1). msgd reads and edits the .srm files (with a backup first); these screens only drive it.
 * Flow: profile -> game -> Pokemon -> review -> offer sent. The friend gets "Trade offer", picks one to give back, the offerer confirms, both devices
 * prepare (check, back up, build the new save) and write at the same moment. Layouts: mockups/trade.html. */
#include "app.h"
#include "ipc.h"
#include "g1names.h"
#include "g2names.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LIST_Y (TITLE_H + 12)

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
typedef struct { char v[10], game[200], lang[6]; int save, gen; } TGame;
typedef struct { char w; int b, i, sp, lv, gen, iid; char name[24], nick[24], item[32], no[12]; } TMon;        /* no = why it cannot go to the friend's game ("" = it can) */
#define MAXG 6
static TGame g_g[MAXG]; static int g_ng, g_gsel, g_gloaded;
static int g_peer_gens;                                       /* bit 0 = Gen 1 games, bit 1 = Gen 2 games the friend can trade with (0 = not known yet) */
static TMon g_m[300]; static int g_nm, g_msel, g_mtop, g_mtotal, g_mloaded;
static char g_peer[24], g_v[10], g_tid[32];                  /* who we trade with, the game variant chosen, and the trade id when we are answering an offer ("" = offering) */
static char g_sent_name[48];                                  /* the Pokemon we just offered / gave back, for the "waiting" text */

enum { TS_SENT = 1, TS_OFFER_IN, TS_COUNTER_IN, TS_PREP, TS_READY, TS_BLOCKED, TS_WRITING, TS_DONE, TS_FAILED, TS_WAITOK };
typedef struct { char tid[32], peer[24]; int state, later, other_blocked, answering, peer_ok; char mine[120], theirs[120], game[10], reason[28], mine_name[48]; int dest, full, astate; } Tr;        /* answering: we picked a Pokemon for their offer; peer_ok: they already confirmed */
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
/* A Pokemon is 110 hex chars (Gen 1) or 108 (Gen 2). Species are kept as one number: Gen 1 internal id, or 1000 + Pokedex number for Gen 2. */
#define GEN2KEY 1000
static int mon_gen(const char *hex) { return strlen(hex) == 108 ? 2 : 1; }
static int mon_species(const char *hex) { return mon_gen(hex) == 2 ? GEN2KEY + mon_byte(hex, 0) : mon_byte(hex, 0); }
static int mon_level(const char *hex) { return mon_byte(hex, mon_gen(hex) == 2 ? 31 : 3); }
static int mon_item(const char *hex) { return mon_gen(hex) == 2 ? mon_byte(hex, 1) : 0; }
static const char *sp_name(int key) { return key >= GEN2KEY ? g2n_name(key - GEN2KEY) : g1n_name(key); }
static void mon_desc(const char *hex, char *out, int cap) { snprintf(out, cap, "%s  L%d", sp_name(mon_species(hex)), mon_level(hex)); }
static int gen_evo(int gen, int sp, int item, int *use) {            /* the species it trades up into (a species key), 0 = none; *use = its held item is used up */
    *use = 0; if (gen == 2) { int e = g2n_trade_evo(sp, item, use); return e ? GEN2KEY + e : 0; } return g1n_trade_evo(sp);
}
static int mon_evo_use(const char *hex, int *use) { return gen_evo(mon_gen(hex), mon_byte(hex, 0), mon_item(hex), use); }
static int mon_evo(const char *hex) { int u; return mon_evo_use(hex, &u); }
static int variant_gen(const char *v) { return !strcmp(v, "crystal") || !strcmp(v, "gold") || !strcmp(v, "silver") ? 2 : 1; }
static const char *variant_label(const char *v) { return !strcmp(v, "red") ? "Red Version" : !strcmp(v, "blue") ? "Blue Version" : !strcmp(v, "yellow") ? "Yellow Version" : !strcmp(v, "crystal") ? "Crystal Version" : !strcmp(v, "gold") ? "Gold Version" : !strcmp(v, "silver") ? "Silver Version" : v; }
static uint32_t variant_col(const char *v) { return !strcmp(v, "red") ? 0xe2483d : !strcmp(v, "blue") ? 0x38a8f0 : !strcmp(v, "crystal") ? 0x5fd0e8 : !strcmp(v, "gold") ? 0xe0b030 : !strcmp(v, "silver") ? 0xb8c4cc : 0xf6d43a; }
/* why a Gen 2 Pokemon (hex) cannot go into a game of generation gen ("" = it can): the Time Capsule rules */
static const char *fit_reason(const char *hex, int gen) {
    if (mon_gen(hex) != 2 || gen != 1) return "";
    if (mon_byte(hex, 0) > 151) return "Gen 2 only";
    if (mon_byte(hex, 1)) return "holds an item";
    for (int i = 2; i < 6; i++) if (mon_byte(hex, i) > 165) return "knows a Gen 2 move";
    return "";
}

extern const Screen scr_tr_games, scr_tr_mons, scr_tr_review, scr_tr_in, scr_tr_agree, scr_tr_status, scr_tr_msg, scr_tr_bk, scr_tr_rs, scr_tr_anim;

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
        { "gen_mismatch", "A Gen 1 game cannot take that Pokemon (it needs to be a Gen 1 Pokemon with no held item and only Gen 1 moves). Nothing was changed." },
        { "mail", "That Pokemon holds mail. Take the mail off first." },
        { "bad_backup", "That backup cannot be used. Nothing was changed." }, { "busy", "A trade is half done. Finish or cancel it first." },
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
    char d[60], line[120]; mon_desc(hex, d, sizeof d); int use, evo = mon_evo_use(hex, &use);
    int h = 12 + font_height(F.s24b) + 4 + (evo ? font_height(F.s16b) + 2 : 0) + (evo && use ? font_height(F.s16) + 2 : 0) + (l2 ? font_height(F.s16) + 2 : 0) + (l3 ? font_height(F.s16b) + 2 : 0) + 6; if (h < 90) h = 90;
    gfx_box(s, 12, y, SCR_W - 24, h, 3, C_INK, C_PANEL, 3); icon_ball(s, 28, y + h / 2 - 21, 3);
    int ty = y + 8; text_draw(s, F.s24b, 88, ty, d, C_INK); ty += font_height(F.s24b) + 4;
    if (evo) { snprintf(line, sizeof line, "trades up into %s", sp_name(evo)); text_draw(s, F.s16b, 88, ty, line, 0x1f8a2c); ty += font_height(F.s16b) + 2; }
    if (evo && use) { snprintf(line, sizeof line, "%s is used up", g2n_item(mon_item(hex))); text_draw(s, F.s16, 88, ty, line, C_SUB); ty += font_height(F.s16) + 2; }
    if (l2) { text_draw(s, F.s16, 88, ty, l2, C_SUB); ty += font_height(F.s16) + 2; }
    if (l3) text_draw(s, F.s16b, 88, ty, l3, c3);
    return y + h;
}

/* ---------- 1. pick the game ---------- */
static void games_req(void) { g_gloaded = 0; g_ng = 0; g_gsel = 0; ipc_send("{\"t\":\"trade_games\"}"); }
static void gm_enter(void *arg) { (void)arg; if (!g_gloaded) games_req(); }
static void gm_key(int b) {
    switch (b) {
    case B_UP: if (g_gsel > 0) g_gsel--; else g_gsel = g_ng - 1; break;
    case B_DOWN: if (g_gsel < g_ng - 1) g_gsel++; else g_gsel = 0; break;
    case B_A: if (g_gloaded && g_ng) { if (!g_g[g_gsel].save) { msg_open("No save yet", "Play this game and save inside the game first. A save is needed to trade a Pokemon.", 0); break; }
              if (g_tid[0]) { Tr *t = tr_find(g_tid); const char *why = t ? fit_reason(t->theirs, g_g[g_gsel].gen) : ""; if (why[0]) { msg_open("Cannot receive it", "This Gen 2 Pokemon cannot go into a Gen 1 game: only a Gen 1 Pokemon with no held item and only Gen 1 moves can. Pick a Gen 2 game, or decline.", 0); break; } }
              snprintf(g_v, sizeof g_v, "%s", g_g[g_gsel].v); app_push(&scr_tr_mons, NULL); } break;
    case B_X: if (g_gloaded && g_ng) { snprintf(g_v, sizeof g_v, "%s", g_g[g_gsel].v); app_push(&scr_tr_bk, NULL); } break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void gm_draw(SDL_Surface *s) {
    char right[40]; snprintf(right, sizeof right, "with %s", g_peer); ui_background(s); ui_title(s, "Trade Pokemon", right);
    if (!g_gloaded) { centered(s, F.s20b, LIST_Y + 60, "Looking for your games...", C_INK); ui_hints(s, "B|Back"); return; }
    if (!g_ng) { gfx_box(s, 12, LIST_Y + 10, SCR_W - 24, 170, 3, C_INK, C_WHITE, 3);
        wrapped(s, F.s20b, 28, LIST_Y + 28, SCR_W - 56, "No Pokemon Red, Blue, Yellow, Gold, Silver or Crystal found in Roms/GB or Roms/GBC. These games can trade this way.", C_INK, 0); ui_hints(s, "B|Back"); return; }
    const int X = 12, W = SCR_W - 24, RH = g_ng > 4 ? 52 : 62; ui_list_frame(s, X, LIST_Y, W, g_ng * RH + 6);
    for (int i = 0; i < g_ng; i++) {
        int ry = LIST_Y + 3 + i * RH, sel = i == g_gsel; row_bg(s, X + 3, ry, W - 6, RH, sel, i < g_ng - 1); icon_cart(s, X + 16, ry + 14, 2, variant_col(g_g[i].v));
        char t[60]; snprintf(t, sizeof t, "Pokemon %s", variant_label(g_g[i].v)); text_draw(s, F.s20b, X + 60, ry + (RH > 55 ? 6 : 2), t, C_INK);
        Tr *tr = g_tid[0] ? tr_find(g_tid) : NULL; const char *why = tr ? fit_reason(tr->theirs, g_g[i].gen) : "";
        if (why[0]) snprintf(t, sizeof t, "Gen %d - cannot take it (%s)", g_g[i].gen, why); else snprintf(t, sizeof t, "Gen %d - %s", g_g[i].gen, g_g[i].save ? "save found" : "no save yet");
        text_draw(s, F.s16, X + 60, ry + (RH > 55 ? 34 : 28), t, why[0] || !g_g[i].save ? C_RED : sel ? C_INK : C_SUB);
    }
    if (g_ng * RH + 70 < 400) wrapped(s, F.s16, 16, LIST_Y + g_ng * RH + 14, SCR_W - 32, "Gen 1 and Gen 2 games can trade with each other. Your save is backed up before anything changes.", C_SUB, 0);
    ui_hints(s, "A|Choose;X|Backups;B|Back");
}
const Screen scr_tr_games = { "trade_games", gm_enter, gm_draw, gm_key, NULL };

/* ---------- backups: pick one, then put it back ---------- */
typedef struct { char f[300], when[24]; int party, boxes, ok; } TBk;
static TBk g_bk[10]; static int g_nbk, g_bsel, g_bloaded;
static void bk_req(void) { char l[100]; g_nbk = 0; g_bsel = 0; g_bloaded = 0; snprintf(l, sizeof l, "{\"t\":\"trade_backups\",\"v\":\"%s\"}", g_v); ipc_send(l); }
static void bk_enter(void *arg) { (void)arg; bk_req(); }
static void bk_key(int b) {
    switch (b) {
    case B_UP: if (g_bsel > 0) g_bsel--; else g_bsel = g_nbk - 1; break;
    case B_DOWN: if (g_bsel < g_nbk - 1) g_bsel++; else g_bsel = 0; break;
    case B_A: if (g_nbk && g_bk[g_bsel].ok) app_push(&scr_tr_rs, NULL); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void bk_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Backups", variant_label(g_v));
    if (!g_nbk) { gfx_box(s, 12, LIST_Y + 10, SCR_W - 24, 120, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, LIST_Y + 28, SCR_W - 56, g_bloaded ? "No backups yet. One is made before every offer and every change." : "Looking...", C_INK, 0); ui_hints(s, "B|Back"); return; }
    const int X = 12, W = SCR_W - 24, RH = 62, VIS = 5, top = g_bsel < VIS ? 0 : g_bsel - VIS + 1; ui_list_frame(s, X, LIST_Y, W, VIS * RH + 6);
    for (int i = 0; i < VIS && top + i < g_nbk; i++) {
        const TBk *k = &g_bk[top + i]; int ry = LIST_Y + 3 + i * RH, sel = top + i == g_bsel; char t[80]; row_bg(s, X + 3, ry, W - 6, RH, sel, i < VIS - 1);
        text_draw(s, F.s20b, X + 14, ry + 6, k->when, C_INK); if (top + i == 0) text_draw(s, F.s16, X + W - 14 - text_width(F.s16, "newest"), ry + 8, "newest", sel ? C_INK : C_SUB);
        if (k->ok) snprintf(t, sizeof t, "Party %d - Boxes %d", k->party, k->boxes); else snprintf(t, sizeof t, "damaged, cannot be used");
        text_draw(s, F.s16, X + 14, ry + 34, t, sel ? C_INK : k->ok ? C_SUB : C_RED);
    }
    ui_arrow(s, SCR_W - 70, LIST_Y + VIS * RH + 22, 1, top > 0); ui_arrow(s, SCR_W - 30, LIST_Y + VIS * RH + 22, 0, top + VIS < g_nbk);
    ui_hints(s, "A|Restore;B|Back");
}
const Screen scr_tr_bk = { "trade_backups", bk_enter, bk_draw, bk_key, NULL };

static int g_qsel;
static void rs_enter(void *arg) { (void)arg; g_qsel = 0; }
static void rs_key(int b) {
    if (b == B_UP || b == B_DOWN) g_qsel = !g_qsel; else if (b == B_MENU) app_quit();
    else if (b == B_B || (b == B_A && g_qsel == 1)) app_pop();
    else if (b == B_A && g_nbk) {
        char l[500], ef[320]; j_escape(ef, sizeof ef, g_bk[g_bsel].f); snprintf(l, sizeof l, "{\"t\":\"trade_restore\",\"v\":\"%s\",\"f\":\"%s\"}", g_v, ef);
        if (ipc_send(l)) msg_open("Restore", "Cannot reach the message helper.", 0);
    }
}
static void rs_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Restore this save?", variant_label(g_v));
    if (!g_nbk) { ui_hints(s, "B|Back"); return; }
    const TBk *k = &g_bk[g_bsel]; char t[80];
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 100, 3, C_INK, C_PANEL, 3); icon_cart(s, 28, LIST_Y + 22, 2, variant_col(g_v));
    text_draw(s, F.s24b, 84, LIST_Y + 10, k->when, C_INK); snprintf(t, sizeof t, "Party %d - Boxes %d", k->party, k->boxes); text_draw(s, F.s16, 84, LIST_Y + 50, t, C_SUB);
    snprintf(t, sizeof t, "Pokemon %s", variant_label(g_v)); text_draw(s, F.s16, 84, LIST_Y + 72, t, C_SUB);
    wrapped(s, F.s16, 16, LIST_Y + 112, SCR_W - 32, "Your save goes back to how it was then. Anything you did after that time is lost, but your current save is backed up first.", C_SUB, 0);
    tr_button(s, LIST_Y + 214, "Restore this save", C_GREEN, g_qsel == 0, 1); tr_button(s, LIST_Y + 264, "Cancel", C_RED, g_qsel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Back");
}
const Screen scr_tr_rs = { "trade_restore", rs_enter, rs_draw, rs_key, NULL };

/* ---------- 2. pick the Pokemon ---------- */
static int mons_fg(void) {                                         /* 1 = the friend can only take Gen 1 Pokemon: msgd says which of ours cannot go */
    if (g_tid[0]) { Tr *t = tr_find(g_tid); return t && mon_gen(t->theirs) == 1 && variant_gen(t->game) == 1 ? 1 : 0; }
    return g_peer_gens == 1;
}
static void mons_req(int from) { char l[120]; snprintf(l, sizeof l, "{\"t\":\"trade_mons\",\"v\":\"%s\",\"from\":%d,\"fg\":%d}", g_v, from, mons_fg()); ipc_send(l); }
static const char *no_text(const char *no) { return !strcmp(no, "gen2_only") ? "Gen 2 only" : !strcmp(no, "item") ? "holds item" : !strcmp(no, "move") ? "Gen 2 move" : !strcmp(no, "mail") ? "holds mail" : ""; }
static void mo_enter(void *arg) { (void)arg; g_nm = 0; g_msel = g_mtop = 0; g_mtotal = 0; g_mloaded = 0; mons_req(0); }
static void mo_key(int b) {
    switch (b) {
    case B_UP: if (g_msel > 0) g_msel--; else g_msel = g_nm - 1; break;
    case B_DOWN: if (g_msel < g_nm - 1) g_msel++; else g_msel = 0; break;
    case B_A: if (g_nm) {
            const TMon *m = &g_m[g_msel];
            if (m->no[0]) { msg_open("Cannot trade this one", !strcmp(m->no, "mail") ? "It holds mail. Take the mail off in the game first." : !strcmp(m->no, "item") ? "It holds an item. A Gen 1 game cannot take it: take the item away in the game first." : !strcmp(m->no, "move") ? "It knows a Gen 2 move, which a Gen 1 game cannot take." : "It did not exist in Gen 1, so a Gen 1 game cannot take it.", 0); break; }
            app_push(&scr_tr_review, NULL); } break;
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
        icon_ball(s, X + 14, ry + 15, 2); char t[100]; snprintf(t, sizeof t, "%s  L%d", m->name, m->lv); text_draw(s, F.s20b, X + 60, ry + 6, t, m->no[0] ? C_SUB : C_INK);
        int renamed = strcasecmp(m->nick, m->name) != 0;
        if (m->w == 'p') snprintf(t, sizeof t, "Party%s%s", renamed ? " - " : "", renamed ? m->nick : ""); else snprintf(t, sizeof t, "Box %d%s%s", m->b + 1, renamed ? " - " : "", renamed ? m->nick : "");
        if (m->item[0] && strlen(t) + strlen(m->item) + 3 < 40) { strcat(t, " - "); strcat(t, m->item); }
        text_draw(s, F.s16, X + 60, ry + 34, t, sel ? C_INK : C_SUB);
        if (m->no[0]) { const char *nt = no_text(m->no); text_draw(s, F.s16b, X + W - 14 - text_width(F.s16b, nt), ry + 8, nt, C_RED); }
    }
    ui_arrow(s, SCR_W - 70, LIST_Y + VIS * RH + 22, 1, g_mtop > 0); ui_arrow(s, SCR_W - 30, LIST_Y + VIS * RH + 22, 0, g_mtop + VIS < g_nm);
    ui_hints(s, "A|Pick;B|Back");
}
static void mo_event(const J *ev) { (void)ev; }
const Screen scr_tr_mons = { "trade_mons", mo_enter, mo_draw, mo_key, mo_event };


/* where the Pokemon we receive goes: party (default) or a PC box; remembered for the next trade */
static int g_dest = 1;
static void dest_draw_gen(SDL_Surface *s, int y, int gen) {
    (void)gen;
    text_draw(s, F.s16, 16, y + 8, "Put it in:", C_SUB);
    const int x0 = 200, w = (SCR_W - 12 - x0) / 2; static const char *const lab[2] = { "Party", "PC box" };
    for (int i = 0; i < 2; i++) { int on = (i == 0) == (g_dest == 1); gfx_box(s, x0 + i * w, y, w, 34, 3, C_INK, on ? C_SELBAR : C_PANEL, 0); text_draw(s, F.s16b, x0 + i * w + (w - text_width(F.s16b, lab[i])) / 2, y + (34 - font_height(F.s16b)) / 2, lab[i], on ? C_WHITE : C_INK); }
}
static void dest_draw(SDL_Surface *s, int y) { dest_draw_gen(s, y, variant_gen(g_v)); }
static void dest_key(int b) { if (b == B_LEFT) g_dest = 1; else if (b == B_RIGHT) g_dest = 0; }

/* ---------- 3. review, then send ---------- */
static int g_rsel;
static void rv_enter(void *arg) { (void)arg; g_rsel = 0; }
static void trade_pop_to_start(void) { chat_quiet = 1; while (app_top() == &scr_tr_review || app_top() == &scr_tr_mons || app_top() == &scr_tr_games || app_top() == &scr_tr_in) app_pop(); chat_quiet = 0; }
static void rv_send(void) {
    if (g_msel < 0 || g_msel >= g_nm) return; const TMon *m = &g_m[g_msel]; char l[300], ep[60], et[48];
    j_escape(ep, sizeof ep, g_peer); j_escape(et, sizeof et, g_tid);
    if (g_tid[0]) snprintf(l, sizeof l, "{\"t\":\"trade_pick\",\"tid\":\"%s\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d,\"dest\":\"%s\"}", et, g_v, m->w, m->b, m->i, g_dest ? "party" : "box");
    else snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", ep, g_v, m->w, m->b, m->i);
    snprintf(g_sent_name, sizeof g_sent_name, "%s  L%d", m->name, m->lv);
    if (g_tid[0]) {
        Tr *t = tr_find(g_tid);
        if (t) { t->state = TS_SENT; t->answering = 1; snprintf(t->mine_name, sizeof t->mine_name, "%s", g_sent_name); }
    }
    if (ipc_send(l)) { msg_open("Trade Pokemon", "Cannot reach the message helper.", 0); return; }
    char answered[32]; snprintf(answered, sizeof answered, "%s", g_tid); g_tid[0] = 0; trade_pop_to_start();
    if (answered[0] && tr_find(answered)) { snprintf(g_cur, sizeof g_cur, "%s", answered); app_push(&scr_tr_status, NULL); return; }           /* answering an offer: wait for the final confirm screen */
    char t[200]; snprintf(t, sizeof t, "Sending your %s to %s...", g_sent_name, g_peer); msg_open("Trade Pokemon", t, 1);
}
static void rv_key(int b) {
    if (g_tid[0] && variant_gen(g_v) == 1 && (b == B_LEFT || b == B_RIGHT)) { dest_key(b); return; }
    switch (b) {
    case B_UP: case B_DOWN: g_rsel = !g_rsel; break;
    case B_A: if (g_rsel == 0) rv_send(); else app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void rv_draw(SDL_Surface *s) {
    char title[40]; snprintf(title, sizeof title, "%s %s", g_tid[0] ? "Give back to" : "Offer to", g_peer); ui_background(s); ui_title(s, title, variant_label(g_v));
    if (g_msel < 0 || g_msel >= g_nm) { ui_hints(s, "B|Back"); return; }
    const TMon *m = &g_m[g_msel];
    char d[60], line[160]; snprintf(d, sizeof d, "%s  L%d", m->name, m->lv);
    int use, evo = gen_evo(m->gen, m->sp, m->iid, &use);
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 108, 3, C_INK, C_PANEL, 3); icon_ball(s, 28, LIST_Y + 30, 3); text_draw(s, F.s24b, 88, LIST_Y + 8, d, C_INK);
    int ty = LIST_Y + 8 + font_height(F.s24b) + 2;
    if (evo) { snprintf(line, sizeof line, "trades up into %s", sp_name(evo)); text_draw(s, F.s16b, 88, ty, line, 0x1f8a2c); ty += font_height(F.s16b) + 2; }
    if (evo && use) { snprintf(line, sizeof line, "%s is used up", m->item); text_draw(s, F.s16, 88, ty, line, C_SUB); ty += font_height(F.s16) + 2; }
    else if (m->item[0]) { snprintf(line, sizeof line, "holding %s", m->item); text_draw(s, F.s16, 88, ty, line, C_SUB); ty += font_height(F.s16) + 2; }
    snprintf(line, sizeof line, "%s", m->w == 'p' ? "from your party" : "from a PC box"); text_draw(s, F.s16, 88, LIST_Y + 80, line, C_SUB);
    wrapped(s, F.s16, 16, LIST_Y + 120, SCR_W - 32, g_tid[0] ? "Nothing changes in your save until both of you confirm. Your save is backed up first." : "Nothing changes in your save yet. Your friend picks one to give back, then you both confirm. The offer stays open for 7 days.", C_SUB, 0);
    int by = LIST_Y + 212; if (g_tid[0]) { dest_draw(s, LIST_Y + 176); by += 20; }
    tr_button(s, by, g_tid[0] ? "Give this one back" : "Send offer", C_GREEN, g_rsel == 0, 1); tr_button(s, by + 50, "Cancel", C_RED, g_rsel == 1, 1);
    ui_hints(s, g_tid[0] && variant_gen(g_v) == 1 ? "A|Choose;Left/Right|Party or box;B|Back" : "A|Choose;Up/Down|Move;B|Back");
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
    int g2only = fit_reason(t->theirs, 1)[0];
    wrapped(s, F.s16, 16, by + 8, SCR_W - 32, g2only ? "Only a Gen 2 game (Gold, Silver, Crystal) can take this one. A Gen 1 game cannot." : "You pick one of yours to give back. Nothing changes until you both confirm.", g2only ? C_RED : C_SUB, 0); by += 8 + 2 * (font_height(F.s16) + 2) + 6;
    static const char *const lab[3] = { "Choose a Pokemon to give back", "Decline", "Later" }; static const uint32_t bg[3] = { C_GREEN, C_RED, 0x9fd3f5 };
    for (int i = 0; i < 3; i++) tr_button(s, by + i * 50, lab[i], bg[i], i == g_isel, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Decline;X|Later");
}
const Screen scr_tr_in = { "trade_in", in_enter, in_draw, in_key, NULL };

/* ---------- 5. the friend picked one: confirm the trade ---------- */
static int g_asel;
static void ag_enter(void *arg) { (void)arg; g_asel = 0; }
static void ag_key(int b) {
    Tr *t = cur(); if (b == B_UP || b == B_DOWN) { g_asel = !g_asel; return; } if (b == B_LEFT || b == B_RIGHT) { if (t && mon_gen(t->mine) == 1) dest_key(b); return; } if (b == B_MENU) { app_quit(); return; }
    if (b == B_A) b = g_asel == 0 ? B_A : B_B;
    if (!t) { if (b == B_A || b == B_B) app_pop(); return; }
    char e[48], l[100]; j_escape(e, sizeof e, t->tid);
    if (b == B_A) { snprintf(l, sizeof l, "{\"t\":\"trade_confirm\",\"tid\":\"%s\",\"dest\":\"%s\"}", e, g_dest ? "party" : "box"); ipc_send(l); t->state = TS_WAITOK; app_replace(&scr_tr_status, NULL); }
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
    int use, evo = mon_evo_use(t->theirs, &use); if (evo) { snprintf(line, sizeof line, "-> %s%s", sp_name(evo), use ? " (item used up)" : ""); text_draw(s, F.s16b, 74 + pw, LIST_Y + 34 + font_height(F.s20b) + 4, line, 0x1f8a2c); }
    else if (mon_item(t->theirs)) { snprintf(line, sizeof line, "holding %s", g2n_item(mon_item(t->theirs))); text_draw(s, F.s16, 74 + pw, LIST_Y + 34 + font_height(F.s20b) + 4, line, C_SUB); }
    if (t->peer_ok) { snprintf(line, sizeof line, "%s has confirmed. Your save is backed up first. If either side fails, both undo.", t->peer); wrapped(s, F.s16, 16, LIST_Y + 116, SCR_W - 32, line, 0x1f8a2c, 0); }
    else wrapped(s, F.s16, 16, LIST_Y + 116, SCR_W - 32, "Both of you have to confirm. Your save is backed up first. If either side fails, both undo.", C_SUB, 0);
    dest_draw_gen(s, LIST_Y + 166, mon_gen(t->mine));
    tr_button(s, LIST_Y + 220, "Trade", C_GREEN, g_asel == 0, 1); tr_button(s, LIST_Y + 270, "Cancel", C_RED, g_asel == 1, 1);
    ui_hints(s, mon_gen(t->mine) == 1 ? "A|Choose;Left/Right|Party or box;B|Cancel" : "A|Choose;Up/Down|Move;B|Cancel");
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
    char title[60], head[100], body[300], theirs[60]; const char *what = sp_name(mon_evo(t->theirs) ? mon_evo(t->theirs) : mon_species(t->theirs)); (void)theirs;
    snprintf(title, sizeof title, "Trade with %s", t->peer); ui_title(s, title, "");
    uint32_t hc = C_INK;
    switch (t->state) {
    case TS_SENT:
        if (t->answering) { snprintf(head, sizeof head, "Waiting for %s...", t->peer); snprintf(body, sizeof body, "%s has to confirm the trade next. You will see the final confirm screen here too. Nothing changes in your save until both of you confirm.", t->peer); }
        else { snprintf(head, sizeof head, "Offer sent"); snprintf(body, sizeof body, "%s can answer when they are online. You will be told, and nothing changes in your save until you both confirm.", t->peer); }
        break;
    case TS_WAITOK: snprintf(head, sizeof head, "Waiting for %s to confirm...", t->peer); snprintf(body, sizeof body, "%s has to press Trade too. Nothing changes in your save until both of you confirm. You can cancel until then.", t->peer); break;
    case TS_PREP: snprintf(head, sizeof head, "Getting your save ready..."); snprintf(body, sizeof body, "Checking your save and making a backup. Nothing is written yet."); break;
    case TS_READY: snprintf(head, sizeof head, "Ready. Waiting for %s...", t->peer); snprintf(body, sizeof body, "Both of you need to be online with the game closed. The trade finishes by itself."); break;
    case TS_BLOCKED: snprintf(head, sizeof head, t->other_blocked ? "%s cannot go on yet" : "Cannot go on yet", t->peer); hc = C_RED;
        snprintf(body, sizeof body, "%s", t->other_blocked ? "They have to fix something on their Miyoo (the game may still be open). Cancel, or wait and they will try again." : reason_text(t->reason)); break;
    case TS_WRITING: snprintf(head, sizeof head, "Writing your save..."); snprintf(body, sizeof body, "Almost done."); break;
    case TS_DONE: hc = 0x1f8a2c;
        if (t->dest) { snprintf(head, sizeof head, "%s joined your party", what); snprintf(body, sizeof body, "Open the game: it is already in your party.%s Backup kept in Saves/Trade backups.", t->astate ? " The game starts from your last in-game save (its automatic save state was set aside). Do not load an older save state." : ""); }
        else { snprintf(head, sizeof head, "%s is in your PC box", what); snprintf(body, sizeof body, "%sStart the game and withdraw it from the PC.%s Backup kept in Saves/Trade backups.", t->full ? "Your party was full. " : "", t->astate ? " The game starts from your last in-game save (its automatic save state was set aside). Do not load an older save state." : ""); }
        break;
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

/* ---------- 7. the trade scene (link beam): plays while the trade is written ----------
 * Layout and timing: mockups/trade_anim.html style B. Only a show: the save is already written (or the trade failed, which ends the scene). */
static void sfx(const char *name) { char l[80]; snprintf(l, sizeof l, "{\"t\":\"trade_sfx\",\"name\":\"%s\"}", name); ipc_send(l); }     /* the helper plays it (Message sound setting) */
typedef float F32;
static F32 an_cl(F32 v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static F32 an_lerp(F32 a, F32 b, F32 t) { return a + (b - a) * t; }
static F32 an_ease(F32 t) { return t < .5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t); }
static F32 an_sin(F32 x) {                                              /* no libm: a parabola good enough for wobbles */
    const F32 pi = 3.14159265f; while (x > pi) x -= 2 * pi; while (x < -pi) x += 2 * pi;
    F32 y = 1.27323954f * x - 0.405284735f * x * (x < 0 ? -x : x); return .225f * (y * (y < 0 ? -y : y) - y) + y;
}
static F32 an_rnd(int n) { unsigned v = (unsigned)n * 2654435761u + 40503u; v ^= v >> 15; v *= 2246822519u; v ^= v >> 13; return (v & 0xffff) / 65536.f; }
static void an_sparkle(SDL_Surface *s, int x, int y, int r, uint32_t c) { gfx_rect(s, x - r, y - 1, 2 * r + 2, 2, c); gfx_rect(s, x - 1, y - r, 2, 2 * r + 2, c); }
static int an_isqrt(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
static void an_disc(SDL_Surface *s, int cx, int cy, int r, uint32_t c, int alpha) {
    for (int dy = -r; dy <= r; dy += 4) { int hw = an_isqrt(r * r - dy * dy) / 4 * 4; if (hw > 0) gfx_rect_alpha(s, cx - hw, cy + dy, hw * 2, 4, c, alpha); }
}
static void an_platform(SDL_Surface *s, int cx, int cy) {
    for (int dy = -12; dy <= 12; dy += 4) { int hw = an_isqrt((int)(66 * 66 * (1.f - (dy / 14.f) * (dy / 14.f)))) / 4 * 4; gfx_rect(s, cx - hw - 3, cy + dy - 1, hw * 2 + 6, 6, C_INK); }
    for (int dy = -12; dy <= 12; dy += 4) { int hw = an_isqrt((int)(62 * 62 * (1.f - (dy / 14.f) * (dy / 14.f)))) / 4 * 4; gfx_rect(s, cx - hw, cy + dy, hw * 2, 4, dy < 0 ? 0xe9f6ff : 0x9fc3dc); }
}
static void an_ball(SDL_Surface *s, int cx, int cy, int r, uint32_t top, F32 open, F32 glow) {
    if (r < 3) return;
    if (glow > .05f) for (int k = 3; k >= 1; k--) an_disc(s, cx, cy, r + k * 6, 0xfff7a8, (int)(56 * glow));
    int lid = (int)(open * 14);
    for (int dy = -r; dy <= r; dy += 2) for (int dx = -r; dx <= r; dx += 2) {
        int d2 = (dx + 1) * (dx + 1) + (dy + 1) * (dy + 1); if (d2 > r * r) continue;
        int dd = an_isqrt(d2); uint32_t col;
        if (dd > r - 3) col = C_INK; else if (dd < r * 14 / 100) col = 0xffffff; else if (dd < r * 26 / 100) col = C_INK;
        else if (dy + 1 > -(r * 14 / 100) && dy + 1 < r * 14 / 100) col = C_INK; else if (dy + 1 < 0) col = (dx < -r * 35 / 100 && dy < -r * 35 / 100 && dd < r - 4) ? 0xff9d94 : top; else col = 0xf4f4f4;
        gfx_rect(s, cx + dx, cy + dy - (dy + 1 < 0 ? lid : 0) + (dy + 1 >= 0 ? lid * 15 / 100 : 0), 2, 2, col);
    }
}
static const char *const AN_SMALL[16] = { "................", "..##........##..", "..###......###..", "..############..", "..##e######e##..", "..############..", "...##########...", "....########....",
    "...##########...", "..############..", "..############..", "...##......##...", "...##......##...", "..###......###..", "................", "................" };
static const char *const AN_BIG[16] = { "................", ".#.#........#.#.", ".###........###.", "..############..", "..##e######e##..", "..############..", ".##############.", "################",
    "################", "################", ".##############.", "..############..", "..###......###..", "..###......###..", ".####......####.", "................" };
static void an_creature(SDL_Surface *s, int cx, int by, const char *const *shape, uint32_t col, int white, F32 sc, int dx) {
    int cell = 4, x0 = cx - 8 * cell, y0 = by - 14 * cell; int c2 = (int)(cell * sc + .5f); if (c2 < 1) c2 = 1;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        char ch = shape[y][x]; if (ch == '.') continue;
        int px = cx + (int)((x0 + x * cell - cx) * sc) + dx, py = by + (int)((y0 + y * cell - by) * sc);
        gfx_rect(s, px, py, c2, c2, white ? 0xffffff : ch == 'e' ? 0xfff3b0 : col);
    }
}
static void an_pcbox(SDL_Surface *s, int cx, int cy, F32 lid) {
    gfx_rect(s, cx - 34, cy - 4, 68, 40, C_INK); gfx_rect(s, cx - 31, cy - 1, 62, 34, 0x6b89a6); gfx_rect(s, cx - 31, cy + 18, 62, 3, 0x4d6a85); gfx_rect(s, cx - 8, cy + 8, 16, 6, 0xcfe3f3);
    int ly = cy - 14 - (int)(lid * 16); gfx_rect(s, cx - 38, ly, 76, 14, C_INK); gfx_rect(s, cx - 35, ly + 3, 70, 8, 0x8fb0cc);
}

#define AN_LX 137
#define AN_RX 503
#define AN_PY 300
#define AN_BY 262
#define AN_BR 17
#define AN_RED 0xe0453a
#define AN_BLUE 0x3a78e0
static Uint32 g_an_t0; static int g_an_evoL, g_an_evoR;       /* which side evolves; the species each side ends up with */
static F32 an_len(void) { return 4.4f + 1.6f + (g_an_evoL || g_an_evoR ? 3.8f : 0) + 2.4f; }
static void an_enter(void *arg) {
    (void)arg; g_an_t0 = SDL_GetTicks(); Tr *t = cur();
    int mine = t ? mon_species(t->mine) : 0, theirs = t ? mon_species(t->theirs) : 0;
    g_an_evoL = t ? mon_evo(t->theirs) : 0; g_an_evoR = t ? mon_evo(t->mine) : 0; (void)mine; (void)theirs;
    if (t) sfx(t->dest ? (g_an_evoL || g_an_evoR ? "trade_party_evo" : "trade_party") : (g_an_evoL || g_an_evoR ? "trade_box_evo" : "trade_box"));     /* one sound for the whole scene, in step with it */
}
static void an_leave(void) { app_replace(&scr_tr_status, NULL); }
static void an_key(int b) {
    Tr *t = cur(); if (b == B_MENU) { app_quit(); return; }
    if ((b == B_A || b == B_B) && (!t || t->state == TS_DONE || t->state == TS_FAILED)) an_leave();               /* skip once the trade is over */
}
static void an_draw(SDL_Surface *s) {
    Tr *t = cur(); F32 now = (SDL_GetTicks() - g_an_t0) / 1000.f, total = an_len();
    int haveEvo = g_an_evoL || g_an_evoR; F32 tr_end = 4.4f, land_end = 6.0f, evo_end = haveEvo ? 9.8f : 6.0f;
    int ph = now < tr_end ? 0 : now < land_end ? 1 : now < evo_end ? 2 : 3; F32 lt = ph == 0 ? now : ph == 1 ? now - tr_end : ph == 2 ? now - land_end : now - evo_end;
    if (now > total) { ph = 3; lt = 2.4f; }
    if (!t) { an_leave(); return; }
    if (now >= total && (t->state == TS_DONE || t->state == TS_FAILED)) { an_leave(); return; }
    char peer[40], nm[60]; snprintf(peer, sizeof peer, "Trade with %s", t->peer); ui_background(s); ui_title(s, peer, "");
    int afterWrite = ph > 0 || lt >= 2.4f, evolvedL = g_an_evoL && (ph == 3 || (ph == 2 && lt >= 3.0f)), evolvedR = g_an_evoR && (ph == 3 || (ph == 2 && lt >= 3.0f));
    int lvM = mon_level(t->mine), lvT = mon_level(t->theirs);
    int spL = !afterWrite ? mon_species(t->mine) : evolvedL ? g_an_evoL : mon_species(t->theirs), spR = !afterWrite ? mon_species(t->theirs) : evolvedR ? g_an_evoR : mon_species(t->mine);
    gfx_box(s, 12, 50, 262, 62, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 24, 56, afterWrite ? "YOU GOT" : "YOU GIVE", C_SUB);
    snprintf(nm, sizeof nm, "%s  L%d", sp_name(spL), afterWrite ? lvT : lvM); text_draw(s, F.s16b, 24, 82, nm, C_INK);
    gfx_box(s, 366, 50, 262, 62, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 378, 56, afterWrite ? "THEY GOT" : "THEY GIVE", C_SUB);
    snprintf(nm, sizeof nm, "%s  L%d", sp_name(spR), afterWrite ? lvM : lvT); text_draw(s, F.s16b, 378, 82, nm, C_INK);
    an_platform(s, AN_LX, AN_PY); an_platform(s, AN_RX, AN_PY);

    F32 sp = now;
    if (ph == 0) {
        F32 charge = an_cl(lt / .9f), p = an_cl((lt - .9f) / 3.f), y = AN_BY - 50;
        if (lt < .9f) {
            int sh = (int)(an_sin(lt * 50) * 2 * charge), yy = AN_BY - 10 - (int)(10 * an_ease(charge));
            an_ball(s, AN_LX + sh, yy, AN_BR, AN_RED, 0, charge); an_ball(s, AN_RX - sh, yy, AN_BR, AN_BLUE, 0, charge);
            for (int k = 0; k < 10; k++) { F32 u = lt * 1.6f + an_rnd(k); u -= (int)u; an_sparkle(s, AN_LX + (int)((an_rnd(k + 9) - .5f) * 70), AN_BY - 10 - (int)(u * 70), 3, 0xfff7a8); an_sparkle(s, AN_RX + (int)((an_rnd(k + 19) - .5f) * 70), AN_BY - 10 - (int)(u * 70), 3, 0xfff7a8); }
        } else if (lt < 3.9f) {
            F32 grow = an_ease(an_cl(p / .22f)), cross = an_cl((p - .22f) / .56f), regrow = an_cl((p - .78f) / .22f), shrink = an_ease(an_cl((p - .22f) / .12f));
            int by = (int)an_lerp(AN_BY - 10, y, grow), r = (int)(AN_BR * (1 - shrink));
            if (regrow <= 0) { an_ball(s, AN_LX, by, r, AN_RED, 0, 1); an_ball(s, AN_RX, by, r, AN_BLUE, 0, 1); }
            if (p > .1f && p < .9f) {
                int len = (int)((AN_RX - AN_LX) / 2 * an_cl((p - .1f) / .15f)), al = p > .78f ? (int)(255 * (1 - (p - .78f) / .12f)) : 255; if (al > 255) al = 255; if (al < 0) al = 0;
                for (int q = 0; q < len; q += 8) {
                    int wob = (int)(an_sin(q * .12f + lt * 18) * 3);
                    gfx_rect_alpha(s, AN_LX + 18 + q, (int)y + wob - 2, 6, 4, 0xffffff, al); gfx_rect_alpha(s, AN_RX - 24 - q, (int)y - wob - 2, 6, 4, 0xffffff, al);
                    gfx_rect_alpha(s, AN_LX + 18 + q, (int)y + wob + 3, 6, 2, 0x8fd0ff, al); gfx_rect_alpha(s, AN_RX - 24 - q, (int)y - wob + 3, 6, 2, 0x8fd0ff, al);
                }
            }
            if (cross > 0 && cross < 1) {
                for (int side = 0; side < 2; side++) {
                    int from = side ? AN_RX : AN_LX, to = side ? AN_LX : AN_RX; uint32_t col = side ? AN_BLUE : AN_RED;
                    for (int k = 5; k >= 1; k--) { F32 q = an_cl(cross - k * .03f); gfx_rect_alpha(s, (int)an_lerp(from, to, an_ease(q)) - 6, (int)y - 6, 12, 12, 0xffffff, 130 - k * 18); }
                    int x = (int)an_lerp(from, to, an_ease(cross)); gfx_rect(s, x - 8, (int)y - 8, 16, 16, 0xffffff); gfx_rect(s, x - 5, (int)y - 5, 10, 10, col);
                }
            }
            if (regrow > 0) { F32 e = an_ease(regrow); int yy = (int)an_lerp(y, AN_BY, e), rr = (int)(AN_BR * e); an_ball(s, AN_RX, yy, rr, AN_RED, 0, 1 - e); an_ball(s, AN_LX, yy, rr, AN_BLUE, 0, 1 - e); }
        } else {
            F32 e = an_ease(an_cl((lt - 3.9f) / .5f)); int yy = AN_BY - 10 + (int)(10 * e); an_ball(s, AN_RX, yy, AN_BR, AN_RED, 0, 0); an_ball(s, AN_LX, yy, AN_BR, AN_BLUE, 0, 0);
        }
        { F32 a = 1 - (lt > 2.4f ? lt - 2.4f : 2.4f - lt) / .3f; if (a > 0) gfx_rect_alpha(s, 0, 40, 640, 370, 0xffffff, (int)(a * 240)); }      /* the flash */
    } else {
        for (int side = 0; side < 2; side++) {
            int cx = side ? AN_RX : AN_LX; uint32_t col = side ? 0xa98ad6 : 0xd9a35a, ballTop = side ? AN_RED : AN_BLUE; int evoSide = side ? g_an_evoR : g_an_evoL;
            const char *const *shape = AN_SMALL; int white = 0, dx = 0; F32 sc = 1;
            if (ph == 1) {
                F32 open = an_cl((lt - .4f) / .5f), cs = an_cl((lt - .6f) / .5f);
                if (lt < .6f) an_ball(s, cx, AN_BY + 4, AN_BR, ballTop, open, .5f + .5f * open);
                else { gfx_rect_alpha(s, cx - 30, 120, 60, 170, 0xfff7a8, (int)(150 * (1 - cs))); an_creature(s, cx, AN_PY - 8, shape, col, 0, .4f + .6f * an_ease(cs), 0); }
                for (int k = 0; k < 8; k++) { F32 u = lt * 1.2f + an_rnd(k + side * 40); u -= (int)u; an_sparkle(s, cx + (int)((an_rnd(k + 5) - .5f) * 100), 280 - (int)(u * 140), 3, 0xfff7a8); }
            } else if (ph == 2) {
                if (evoSide) {
                    if (lt < 1.f) dx = (int)(an_sin(lt * 40) * lt * 2);
                    else if (lt < 3.f) { F32 u = (lt - 1) / 2; int k = (int)(2 + 26 * u * u); shape = k % 2 ? AN_BIG : AN_SMALL; white = 1; sc = 1 + .06f * an_sin(lt * 30); }
                    else shape = AN_BIG, white = lt < 3.15f;
                }
                an_creature(s, cx, AN_PY - 8, shape, col, white, sc, dx);
                if (evoSide && lt >= 3.f && lt < 3.6f) { F32 u = (lt - 3.f) / .6f; for (int k = 0; k < 14; k++) { int r0 = (int)(20 + u * 40), r1 = (int)(40 + u * 130); F32 c = an_sin(k * .4488f + 1.5708f), sn = an_sin(k * .4488f);
                        for (int q = r0; q < r1; q += 6) gfx_rect_alpha(s, cx + (int)(c * q) - 3, 250 + (int)(sn * q) - 3, 6, 6, 0xfff7a8, (int)(255 * (1 - u))); } }
            } else {
                if (evoSide) shape = AN_BIG;
                if (side == 0 && t->dest) { an_creature(s, cx, AN_PY - 8, shape, col, 0, 1, 0); for (int k = 0; k < 6; k++) an_sparkle(s, cx + (int)((an_rnd(k + 60) - .5f) * 100), AN_PY - 60 - (int)(((int)(lt * 40) + k * 17) % 50), 3, 0xfff7a8); continue; }          /* joins the party: it just stays and shines */
                F32 u = an_cl(lt / .8f);
                if (u < 1) { if (u < .01f) an_creature(s, cx, AN_PY - 8, shape, col, 0, 1, 0); else { F32 bb = an_ease(u); an_ball(s, cx, (int)an_lerp(AN_PY - 40, AN_BY, bb), (int)(AN_BR * bb), ballTop, 0, 1 - bb * .5f); an_creature(s, cx, AN_PY - 8, shape, col, 0, 1 - bb, 0); } }
                if (lt >= .6f) {
                    F32 lid = lt < .8f ? 0 : lt < 1.3f ? an_ease((lt - .8f) / .3f) : lt < 1.7f ? 1 - an_ease((lt - 1.3f) / .4f) : 0, drop = an_cl((lt - .8f) / .5f);
                    if (lt >= .8f && drop < 1) an_ball(s, cx, (int)an_lerp(AN_BY, AN_PY - 8, an_ease(drop)), (int)(AN_BR * (1 - .6f * an_ease(drop))), ballTop, 0, 0);
                    an_pcbox(s, cx, AN_PY - 16, lid);
                    if (lt >= 1.7f) for (int k = 0; k < 5; k++) an_sparkle(s, cx + (int)((an_rnd(k + side * 20) - .5f) * 90), AN_PY - 50 - (int)(((int)(lt * 40) + k * 17) % 40), 3, 0xfff7a8);
                }
            }
        }
        if (ph == 2 && (g_an_evoL || g_an_evoR) && lt >= 3.f && lt < 3.25f) gfx_rect_alpha(s, 0, 40, 640, 370, 0xffffff, (int)((1 - (lt - 3.f) / .25f) * 230));
    }
    (void)sp;
    /* message */
    char msg[160]; const char *mine = sp_name(spL);
    if (ph == 0) snprintf(msg, sizeof msg, "Trading... do not turn off your Miyoo.");
    else if (ph == 1) snprintf(msg, sizeof msg, "You got %s from %s!", sp_name(mon_species(t->theirs)), t->peer);
    else if (ph == 2) { if (lt < 3.f) snprintf(msg, sizeof msg, "What? %s is evolving!", sp_name(mon_species(t->theirs))); else snprintf(msg, sizeof msg, "%s trades up into %s!", sp_name(mon_species(t->theirs)), sp_name(g_an_evoL ? g_an_evoL : mon_species(t->theirs))); }
    else if (now >= total && t->state != TS_DONE && t->state != TS_FAILED) snprintf(msg, sizeof msg, "Finishing up...");
    else if (t->dest) snprintf(msg, sizeof msg, "%s joined your party!", mine);
    else snprintf(msg, sizeof msg, "%s is in your PC box. Withdraw it from the PC in the game.", mine);
    gfx_box(s, 12, 340, SCR_W - 24, 64, 3, C_INK, C_WHITE, 3); wrapped(s, F.s16, 28, 350, SCR_W - 56, msg, C_INK, 0);
    ui_hints(s, ph == 3 && (t->state == TS_DONE || t->state == TS_FAILED) ? "A|OK" : "");
    app_animate();
}
const Screen scr_tr_anim = { "trade_anim", an_enter, an_draw, an_key, NULL };

/* ---------- entry points ---------- */
void trade_open(const char *peer) {
    snprintf(g_peer, sizeof g_peer, "%s", peer); g_tid[0] = 0; g_gloaded = 0; g_peer_gens = 0;
    char l[120], e[60]; j_escape(e, sizeof e, peer); snprintf(l, sizeof l, "{\"t\":\"trade_peer\",\"who\":\"%s\"}", e); ipc_send(l);          /* which generations can the friend take? */
    app_push(&scr_tr_games, NULL);
}

static int interruptible(void) {
    const Screen *t = app_top();
    if (!t || chat_quiet || !M.msgd_up || !strcmp(M.state, "not_logged_in")) return 0;
    return !(t == &scr_kbd || t == &scr_login || t == &scr_signup || t == &scr_reset || t == &scr_nohelper || t == &scr_update || t == &scr_offer || t == &scr_invite || t == &scr_note ||
             t == &scr_dest || t == &scr_clash || t == &scr_xfer || t == &scr_browse || t == &scr_tr_in || t == &scr_tr_agree || t == &scr_tr_status || t == &scr_tr_msg ||
             t == &scr_tr_games || t == &scr_tr_mons || t == &scr_tr_review || t == &scr_tr_bk || t == &scr_tr_rs || t == &scr_tr_anim);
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
    if (top == &scr_tr_anim) { if (t->state == TS_FAILED) app_replace(&scr_tr_status, NULL); else app_dirty(); }
    else if (top == &scr_tr_status) app_dirty(); else if (top == &scr_tr_in || top == &scr_tr_agree || top == &scr_tr_msg) app_replace(&scr_tr_status, NULL); else if (interruptible()) app_push(&scr_tr_status, NULL);
}
void trade_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (strncmp(t, "trade_", 6)) { if (!strcmp(t, "status") || !strcmp(t, "auth_ok") || !strcmp(t, "friends")) trade_maybe(); return; }
    const char *tid = j_str(ev, "tid", "");
    if (!strcmp(t, "trade_games")) {
        g_ng = 0; for (const J *c = j_get(ev, "games") ? j_get(ev, "games")->child : NULL; c && g_ng < MAXG; c = c->next) {
            TGame *g = &g_g[g_ng++]; snprintf(g->v, sizeof g->v, "%s", j_str(c, "v", "")); snprintf(g->game, sizeof g->game, "%s", j_str(c, "game", "")); snprintf(g->lang, sizeof g->lang, "%s", j_str(c, "lang", "en")); g->save = j_bool(c, "save", 0);
            g->gen = (int)j_int(c, "gen", variant_gen(g->v));
        }
        if (g_gsel >= g_ng) g_gsel = 0;
        g_gloaded = 1; app_dirty();
    } else if (!strcmp(t, "trade_backups")) {
        g_nbk = 0; for (const J *c = j_get(ev, "items") ? j_get(ev, "items")->child : NULL; c && g_nbk < 10; c = c->next) {
            TBk *k = &g_bk[g_nbk++]; snprintf(k->f, sizeof k->f, "%s", j_str(c, "f", "")); snprintf(k->when, sizeof k->when, "%s", j_str(c, "when", "")); k->party = (int)j_int(c, "party", 0); k->boxes = (int)j_int(c, "boxes", 0); k->ok = j_bool(c, "ok", 0);
        }
        g_bloaded = 1; if (g_bsel >= g_nbk) g_bsel = 0; app_dirty();
    } else if (!strcmp(t, "trade_restored")) {
        if (app_top() == &scr_tr_rs) app_pop();
        bk_req(); msg_open("Save restored", "Start the game to see it. The save you replaced is kept in Saves/Trade backups.", 0);
    } else if (!strcmp(t, "trade_mons")) {
        int from = (int)j_int(ev, "from", 0); if (from == 0) g_nm = 0; if (from != g_nm) return;
        g_mtotal = (int)j_int(ev, "total", 0);
        for (const J *c = j_get(ev, "mons") ? j_get(ev, "mons")->child : NULL; c && g_nm < 300; c = c->next) {
            TMon *m = &g_m[g_nm++]; const char *w = j_str(c, "w", "b"); m->w = w[0]; m->b = (int)j_int(c, "b", 0); m->i = (int)j_int(c, "i", 0); m->sp = (int)j_int(c, "sp", 0); m->lv = (int)j_int(c, "lv", 0);
            m->gen = (int)j_int(ev, "gen", 1); m->iid = (int)j_int(c, "iid", 0);
            snprintf(m->name, sizeof m->name, "%s", j_str(c, "name", "?")); snprintf(m->nick, sizeof m->nick, "%s", j_str(c, "nick", ""));
            snprintf(m->item, sizeof m->item, "%s", j_str(c, "it", "")); snprintf(m->no, sizeof m->no, "%s", j_str(c, "no", ""));
        }
        if (g_nm < g_mtotal && g_nm > from) mons_req(g_nm); else g_mloaded = 1;
        app_dirty();
    } else if (!strcmp(t, "trade_peer")) {
        if (!strcmp(j_str(ev, "who", ""), g_peer)) { int m = 0; for (const J *c = j_get(ev, "gens") ? j_get(ev, "gens")->child : NULL; c; c = c->next) if (c->n >= 1 && c->n <= 2) m |= 1 << ((int)c->n - 1); g_peer_gens = m; app_dirty(); }
    } else if (!strcmp(t, "trade_error")) {
        const char *r = j_str(ev, "reason", ""); char who[160]; snprintf(who, sizeof who, "%s needs to update Miychat first (Settings, then check for updates). Then you can trade.", j_str(ev, "who", "Your friend"));
        if (!strcmp(r, "friend_old")) { if (app_top() == &scr_tr_status || app_top() == &scr_tr_msg || app_top() == &scr_tr_review || app_top() == &scr_tr_mons) { trade_pop_to_start(); msg_open("Cannot trade yet", who, 0); } return; }
        if (app_top() == &scr_tr_msg || app_top() == &scr_tr_bk || app_top() == &scr_tr_rs || app_top() == &scr_tr_games || app_top() == &scr_tr_mons || app_top() == &scr_tr_review || app_top() == &scr_tr_status || app_top() == &scr_tr_in || app_top() == &scr_tr_agree)
            msg_open("Trade Pokemon", reason_text(r), 0);
    } else if (!strcmp(t, "trade_offered")) {
        Tr *x = tr_add(tid); x->state = TS_SENT; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "to", "")); snprintf(x->mine_name, sizeof x->mine_name, "%s", g_sent_name);
        if (app_top() == &scr_tr_msg && g_msg_wait) { snprintf(g_cur, sizeof g_cur, "%s", tid); app_replace(&scr_tr_status, NULL); }
    } else if (!strcmp(t, "trade_offer")) {
        Tr *x = tr_add(tid); x->state = TS_OFFER_IN; x->later = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "from", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "mon", "")); snprintf(x->game, sizeof x->game, "%s", j_str(ev, "game", "red"));
        trade_maybe();
    } else if (!strcmp(t, "trade_counter")) {
        Tr *x = tr_add(tid); x->state = TS_COUNTER_IN; x->later = 0; x->peer_ok = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "by", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "mon", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "own", ""));
        if (app_top() == &scr_tr_status && !strcmp(g_cur, tid)) { app_replace(&scr_tr_agree, NULL); } else trade_maybe();
    } else if (!strcmp(t, "trade_review")) {                                           /* the answering side's final confirm screen */
        Tr *x = tr_add(tid); x->state = TS_COUNTER_IN; x->later = 0; x->answering = 1; x->peer_ok = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "with", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "mine", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "theirs", ""));
        if (app_top() == &scr_tr_status && !strcmp(g_cur, tid)) { app_replace(&scr_tr_agree, NULL); } else trade_maybe();
    } else if (!strcmp(t, "trade_reverted")) {                                          /* the game put the old save back; msgd wrote the traded one again */
        msg_open("Trade restored", "The game put your old save back after the trade, so Miychat put the traded Pokemon back. Do not load an older save state.", 0);
    } else if (!strcmp(t, "trade_await")) {                                             /* our confirm is in; the other one still has to */
        Tr *x = tr_find(tid); if (!x) return; if (x->state == TS_COUNTER_IN || x->state == TS_SENT || x->state == TS_WAITOK) { x->state = TS_WAITOK; show_status(x); }
    } else if (!strcmp(t, "trade_confirmed")) {                                         /* the other one confirmed first */
        Tr *x = tr_find(tid); if (!x) return; x->peer_ok = 1; app_dirty();
    } else if (!strcmp(t, "trade_prepare")) {
        Tr *x = tr_add(tid); x->state = TS_PREP; x->other_blocked = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "with", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "mine", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "theirs", ""));
        show_status(x);
    } else if (!strcmp(t, "trade_status")) {
        Tr *x = tr_find(tid); if (!x) return; const char *st = j_str(ev, "state", "");
        if (!strcmp(st, "ready")) { x->state = TS_READY; x->dest = !strcmp(j_str(ev, "dest", "box"), "party"); x->full = (int)j_int(ev, "full", 0); }
        else if (!strcmp(st, "blocked")) { x->state = TS_BLOCKED; x->other_blocked = 0; snprintf(x->reason, sizeof x->reason, "%s", j_str(ev, "reason", "")); }
        else if (!strcmp(st, "go")) { x->state = TS_WRITING; snprintf(g_cur, sizeof g_cur, "%s", tid); if (app_top() == &scr_tr_status || app_top() == &scr_tr_in || app_top() == &scr_tr_agree || app_top() == &scr_tr_msg) app_replace(&scr_tr_anim, NULL); else if (interruptible()) app_push(&scr_tr_anim, NULL); return; }
        else if (!strcmp(st, "written")) { x->state = TS_WRITING; x->astate = (int)j_int(ev, "auto_state", 0); }
        else { if (x->state == TS_WRITING) sfx("trade_fail"); x->state = TS_FAILED; snprintf(x->reason, sizeof x->reason, "%s", !strcmp(st, "failed") ? j_str(ev, "reason", "") : st); }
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
