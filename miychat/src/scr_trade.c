/* Pokemon trade by swapping save data (Game Boy Gen 1). msgd reads and edits the .srm files (with a backup first); these screens only drive it.
 * Flow: profile -> game -> Pokemon -> review -> offer sent. The friend gets "Trade offer", picks one to give back, the offerer confirms, both devices
 * prepare (check, back up, build the new save) and write at the same moment. Layouts: mockups/trade.html. */
#include "app.h"
#include "ipc.h"
#include "g1names.h"
#include "g2names.h"
#include "mon.h"
#include "pkm.h"
#include "anim.h"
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
#define MAXG 6
static TGame g_g[MAXG]; static int g_ng, g_gsel, g_gloaded;
static int g_peer_gens;                                       /* bit 0 = Gen 1 games, bit 1 = Gen 2 games the friend can trade with (0 = not known yet) */
static TMon g_m[300]; static int g_nm, g_msel, g_mtop, g_mtotal, g_mloaded;
static char g_peer[24], g_v[10], g_tid[32];                  /* who we trade with, the game variant chosen, and the trade id when we are answering an offer ("" = offering) */
static int g_bank; static char g_bid[20], g_bhex[120], g_bgame[10];          /* 1 = the one we give comes from our bank, and which */
static char g_sent_name[48];                                  /* the Pokemon we just offered / gave back, for the "waiting" text */

enum { TS_SENT = 1, TS_OFFER_IN, TS_COUNTER_IN, TS_PREP, TS_READY, TS_BLOCKED, TS_WRITING, TS_DONE, TS_FAILED, TS_WAITOK };
typedef struct { char tid[32], peer[24]; int state, later, other_blocked, answering, peer_ok; char mine[120], theirs[120], game[10], reason[28], mine_name[48]; int rev, dest, full, astate, saved, bank, tbank, party, nosave; char v[10], put[10], lang[6]; } Tr;          /* saved: "save in the game first" was shown and answered for this trade since the app opened; v: our game when known.
                  bank: ours comes from our bank; tbank: theirs from their bank; put: where theirs goes, "bank" or a game; party 1 / box 0 / not chosen -1; dest: where it went, 0 box, 1 party, 2 bank */
               /* answering: we picked a Pokemon for their offer; peer_ok: they already confirmed */
#define MAXTR 6
static Tr g_t[MAXTR]; static int g_nt; static char g_cur[32];
static Tr *tr_find(const char *tid) { for (int i = 0; i < g_nt; i++) if (!strcmp(g_t[i].tid, tid)) return &g_t[i]; return NULL; }
static int mon_evo(const char *hex);
static int tr_evo(const Tr *t, const char *hex) { return t->rev ? 0 : mon_evo(hex); }          /* nothing evolves when a trade is reverted */
static Tr *tr_add(const char *tid) {
    Tr *t = tr_find(tid); if (t) return t;
    if (g_nt >= MAXTR) { memmove(g_t, g_t + 1, (MAXTR - 1) * sizeof g_t[0]); g_nt = MAXTR - 1; }
    t = &g_t[g_nt++]; memset(t, 0, sizeof *t); t->party = -1; snprintf(t->tid, sizeof t->tid, "%s", tid); return t;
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
static int sp_dex(int key) { return key >= GEN2KEY ? mon_dex(2, key - GEN2KEY) : mon_dex(1, key); }
static int hex_dex(const char *hex) { return sp_dex(mon_species(hex)); }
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

extern const Screen scr_tr_games, scr_tr_mons, scr_tr_review, scr_tr_in, scr_tr_agree, scr_tr_status, scr_tr_msg, scr_tr_bk, scr_tr_rs, scr_tr_anim, scr_tr_notice, scr_tr_where;
static const Screen scr_tr_undo;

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
        { "game_running", "The game is still open. Save inside the game, quit it, then try again." },
        { "changed", "That Pokemon is not the same in your save any more. Cancel and offer again." },
        { "old_save", "An older save of this game was loaded. Choose which save is right first, then try again." },
        { "bank_full", "Your bank is full. Withdraw one first, or choose a game." }, { "not_there", "That Pokemon is not in your bank any more." },
        { "moving", "That Pokemon is still moving to or from your bank. Try again in a moment." },
        { "moved_on", "That Pokemon has left your bank since, so this cannot be corrected. Put the save back instead." },
        { "gone", "This is already in order. Nothing had to be changed." },
        { "check_failed", "This could not be saved safely, so nothing was changed. Your save is as it was." },
        { "boxes_full", "Your PC boxes are full. Make room in a box, then try again." },
        { "backup_failed", "Could not back up your save, so nothing was changed." },
        { "no_save", "No save found for this game. Play it and save in the game first." },
        { "language", "These are in different languages, and those cannot trade." },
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
    gfx_box(s, 12, y, SCR_W - 24, h, 3, C_INK, C_PANEL, 3); mon_icon(s, 22, y + h / 2 - 28, 56, hex_dex(hex)); mon_type_tag(s, SCR_W - 24, y + 10, hex_dex(hex));
    int ty = y + 8; text_draw(s, F.s24b, 88, ty, d, C_INK); ty += font_height(F.s24b) + 4;
    if (evo) { snprintf(line, sizeof line, "trades up into %s", sp_name(evo)); text_draw(s, F.s16b, 88, ty, line, 0x1f8a2c); ty += font_height(F.s16b) + 2; }
    if (evo && use) { snprintf(line, sizeof line, "%s is used up", g2n_item(mon_item(hex))); text_draw(s, F.s16, 88, ty, line, C_SUB); ty += font_height(F.s16) + 2; }
    if (l2) { text_draw(s, F.s16, 88, ty, l2, C_SUB); ty += font_height(F.s16) + 2; }
    if (l3) text_draw(s, F.s16b, 88, ty, l3, c3);
    return y + h;
}

/* ---------- 1. pick the game ---------- */
static void games_req(void) { g_gloaded = 0; g_ng = 0; g_gsel = 0; ipc_send("{\"t\":\"trade_games\"}"); }
static int bank_row(void) { int m; return pk_bank_count(&m) != -2; }                      /* 1 = "My bank" is the first row (not with a server that has no bank) */
static void gm_enter(void *arg) { (void)arg; if (!g_gloaded) games_req(); pk_bank_req(); }
static void bank_picked(const char *id, const char *hex, const char *game, const char *lang) {
    (void)lang; Tr *t = g_tid[0] ? tr_find(g_tid) : NULL; const char *why = t && !t->tbank ? fit_reason(hex, variant_gen(t->game)) : "";
    if (why[0]) { char m[260]; snprintf(m, sizeof m, "%s gives from a Gen 1 game, and that cannot take this one (%s). Choose a Gen 1 Pokemon with no held item and only Gen 1 moves.", t->peer, why); msg_open("Cannot trade this one", m, 0); return; }
    g_bank = 1; snprintf(g_bid, sizeof g_bid, "%s", id); snprintf(g_bhex, sizeof g_bhex, "%s", hex); snprintf(g_bgame, sizeof g_bgame, "%s", game); app_push(&scr_tr_review, NULL);
}
static void gm_key(int b) {
    int bk = bank_row(), n = g_ng + bk; const TGame *g = g_gsel >= bk && g_gsel - bk < g_ng ? &g_g[g_gsel - bk] : NULL;
    switch (b) {
    case B_UP: g_gsel = g_gsel > 0 ? g_gsel - 1 : n ? n - 1 : 0; break;
    case B_DOWN: g_gsel = g_gsel < n - 1 ? g_gsel + 1 : 0; break;
    case B_A:
        if (bk && !g_gsel) { int m, c = pk_bank_count(&m); if (!c) msg_open("Your bank is empty", "Deposit a Pokemon first: your own profile, then Bank.", 0); else pk_bank_pick(g_peer, bank_picked); break; }
        if (g_gloaded && g) { if (!g->save) { msg_open("No save yet", "Play this game and save inside the game first. A save is needed to trade a Pokemon.", 0); break; }
              if (g_tid[0]) { Tr *t = tr_find(g_tid); const char *why = t ? fit_reason(t->theirs, g->gen) : ""; if (why[0]) { msg_open("Cannot receive it", "This Gen 2 Pokemon cannot go into a Gen 1 game: only a Gen 1 Pokemon with no held item and only Gen 1 moves can. Pick a Gen 2 game, or give one from your bank.", 0); break; } }
              g_bank = 0; snprintf(g_v, sizeof g_v, "%s", g->v); app_push(&scr_tr_notice, NULL); } break;
    case B_X: if (g_gloaded && g) { snprintf(g_v, sizeof g_v, "%s", g->v); app_push(&scr_tr_bk, NULL); } break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void gm_draw(SDL_Surface *s) {
    char right[40], t[80]; snprintf(right, sizeof right, "with %s", g_peer); ui_background(s); ui_title(s, "Trade Pokemon", right); int bk = bank_row(), n = g_ng + bk, max;
    if (!g_gloaded) { centered(s, F.s20b, LIST_Y + 60, "Looking for your games...", C_INK); ui_hints(s, "B|Back"); return; }
    if (g_gsel >= n) g_gsel = 0;
    const int X = 12, W = SCR_W - 24, RH = n > 5 ? 52 : 62, big = RH > 55; if (n) ui_list_frame(s, X, LIST_Y, W, n * RH + 6);
    if (bk) {
        int sel = !g_gsel, c = pk_bank_count(&max); row_bg(s, X + 3, LIST_Y + 3, W - 6, RH, sel, n > 1); pk_house(s, X + 10, LIST_Y + 3 + (RH - 36) / 2, 3); text_draw(s, F.s20b, X + 68, LIST_Y + (big ? 9 : 5), "My bank", C_INK);
        if (c < 0) snprintf(t, sizeof t, "Opening your bank..."); else if (!c) snprintf(t, sizeof t, "Empty"); else snprintf(t, sizeof t, "%d Pokemon - no game needed", c); text_draw(s, F.s16, X + 68, LIST_Y + (big ? 37 : 31), t, sel ? C_INK : C_SUB);
    }
    for (int i = 0; i < g_ng; i++) {
        int ry = LIST_Y + 3 + (i + bk) * RH, sel = i + bk == g_gsel; row_bg(s, X + 3, ry, W - 6, RH, sel, i < g_ng - 1); icon_cart(s, X + 18, ry + 14, 2, variant_col(g_g[i].v));
        snprintf(t, sizeof t, "Pokemon %s", variant_label(g_g[i].v)); text_draw(s, F.s20b, X + 68, ry + (big ? 6 : 2), t, C_INK);
        Tr *tr = g_tid[0] ? tr_find(g_tid) : NULL; const char *why = tr ? fit_reason(tr->theirs, g_g[i].gen) : "";
        if (why[0]) snprintf(t, sizeof t, "Gen %d - cannot take it (%s)", g_g[i].gen, why); else snprintf(t, sizeof t, "Gen %d - %s", g_g[i].gen, g_g[i].save ? "save found" : "no save yet");
        text_draw(s, F.s16, X + 68, ry + (big ? 34 : 28), t, why[0] || !g_g[i].save ? C_RED : sel ? C_INK : C_SUB);
    }
    int y = LIST_Y + n * RH + 14; const char *hint = bk && !g_gsel ? "Trade one from your bank. Your games are not touched unless you put the new one there." : "Save inside the game and close it first. Gen 1 and Gen 2 games can trade with each other. Your save is backed up before anything changes.";
    if (!g_ng) hint = "No Pokemon Red, Blue, Yellow, Gold, Silver or Crystal found in Roms/GB or Roms/GBC. These games can trade this way.";
    if (y + 3 * (font_height(F.s16) + 2) < SCR_H - 40) wrapped(s, F.s16, 16, y, SCR_W - 32, hint, C_SUB, 0);
    ui_hints(s, g_gsel >= bk && g_ng ? "A|Choose;X|Backups;B|Back" : n ? "A|Choose;B|Back" : "B|Back");
}
const Screen scr_tr_games = { "trade_games", gm_enter, gm_draw, gm_key, NULL };

/* ---------- save in the game first: shown before every trade, because most people play with automatic save states ---------- */
static int g_nsel;
static void nt_enter(void *arg) { (void)arg; g_nsel = 0; }
static void nt_key(int b) {
    switch (b) {
    case B_UP: case B_DOWN: g_nsel = !g_nsel; break;
    case B_A: if (g_nsel) app_replace(&scr_tr_mons, NULL); else app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
void pk_notice_draw(SDL_Surface *s, const char *g_v, int kind, int g_nsel) {                    /* kind 0 trade, 1 deposit, 2 withdraw */
    char t[120]; ui_background(s); ui_title(s, "Save in the game first", variant_label(g_v));
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 100, 3, C_INK, 0xfff4c8, 3); icon_cart(s, 28, LIST_Y + 24, 4, variant_col(g_v));
    char gm[24]; if (g_v[0]) snprintf(gm, sizeof gm, "Pokemon %.*s", (int)strcspn(variant_label(g_v), " "), variant_label(g_v)); else snprintf(gm, sizeof gm, "your game");
    snprintf(t, sizeof t, "Save inside %s before you %s.", gm, kind == 1 ? "deposit" : kind == 2 ? "withdraw" : kind == 3 ? "undo this" : "trade"); wrapped(s, F.s20b, 108, LIST_Y + 10, SCR_W - 136, t, C_INK, 0);
    text_draw(s, F.s16, 108, LIST_Y + 94 - font_height(F.s16) - 4, "Game menu > SAVE, then quit the game.", C_SUB);
    const char *why = kind == 1 ? "The bank takes the Pokemon out of your in-game save, not your auto save state. New catches and trades show up here only after you SAVE." : kind == 2 ? "The bank puts the Pokemon into your in-game save, not your auto save state." :
        kind == 3 ? "Undoing a move changes your in-game save, not your auto save state." :
        "A trade changes your in-game save, not your auto save state. New catches and trades show up here only after you SAVE.";
    char ln[6][256]; int lh = font_height(F.s16) + 2, n = text_wrap(F.s16, why, SCR_W - 56, ln, 6), y = LIST_Y + 112 + font_height(F.s20b);          /* the box grows with the text (fonts differ in width) */
    const char *lost = "The game then starts from that save. Anything you did after it is lost: catches, levels and items.";
    int n2 = text_wrap(F.s16b, lost, SCR_W - 56, ln, 6), h = 10 + font_height(F.s20b) + (n + n2) * lh + 10; if (h > 172) h = 172;
    gfx_box(s, 12, LIST_Y + 106, SCR_W - 24, h, 3, C_INK, C_WHITE, 3); text_draw(s, F.s20b, 28, LIST_Y + 110, "Why?", C_INK);
    wrapped(s, F.s16, 28, y, SCR_W - 56, why, C_INK, 0); wrapped(s, F.s16b, 28, y + n * lh + 3, SCR_W - 56, lost, C_RED, 0);
    tr_button(s, LIST_Y + 286, "Go back, I will save first", C_GREEN, g_nsel == 0, 1); tr_button(s, LIST_Y + 334, "I saved in the game", 0x9fd3f5, g_nsel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Back");
}
static void nt_draw(SDL_Surface *s) { pk_notice_draw(s, g_v, 0, g_nsel); }
const Screen scr_tr_notice = { "trade_notice", nt_enter, nt_draw, nt_key, NULL };

/* ---------- backups: pick one, then put it back ---------- */
typedef struct { char f[300], when[24], bank[200]; int party, boxes, ok; } TBk;                    /* bank = what the Pokemon Bank moved after this backup */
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
typedef struct { char mon[120], act[8], who[24], at[12]; } RPlan;                                          /* what is done again in the restored save (msgd: safe.h) */
static RPlan g_rp[12]; static int g_nrp, g_rpgot, g_rpok;                                                    /* got: the answer is here; ok: the server could be asked */
static void rs_send(const char *t) {
    char l[500], ef[320]; j_escape(ef, sizeof ef, g_bk[g_bsel].f); snprintf(l, sizeof l, "{\"t\":\"%s\",\"v\":\"%s\",\"f\":\"%s\"}", t, g_v, ef);
    if (ipc_send(l)) msg_open("Restore", "Cannot reach the message helper.", 0);
}
static void rs_plan(const J *ev) {
    g_nrp = 0; g_rpgot = 1; g_rpok = j_bool(ev, "checked", 0);
    for (const J *c = j_get(ev, "items") ? j_get(ev, "items")->child : NULL; c && g_nrp < 12; c = c->next) {
        RPlan *p = &g_rp[g_nrp++]; snprintf(p->mon, sizeof p->mon, "%s", j_str(c, "mon", "")); snprintf(p->act, sizeof p->act, "%s", j_str(c, "act", "")); snprintf(p->who, sizeof p->who, "%s", j_str(c, "who", "")); snprintf(p->at, sizeof p->at, "%s", j_str(c, "at", ""));
    }
}
static void rs_line(SDL_Surface *s, int y, const RPlan *p, int done) {
    char d[60], t[100], g[16]; int put = !strcmp(p->act, "put"), take = !strcmp(p->act, "take"), bk = !strcmp(p->act, "bank"); mon_desc(p->mon, d, sizeof d); snprintf(g, sizeof g, "%.*s", (int)strcspn(variant_label(p->at), " "), variant_label(p->at));
    gfx_box(s, 12, y, SCR_W - 24, 62, 3, C_INK, C_PANEL, 3); mon_icon(s, 22, y + 7, 48, hex_dex(p->mon)); text_draw(s, F.s20b, 82, y + 6, d, C_INK);
    if (done) snprintf(t, sizeof t, "%s", put ? "Put back in." : take ? "Taken out again." : bk ? "No room in this save, so it goes into your bank." : "Left in your save. You may have two.");
    else if (put && p->who[0]) snprintf(t, sizeof t, "You got it from %s. It is put back in.", p->who); else if (put) snprintf(t, sizeof t, "It came from your bank. It is put back in.");
    else if (bk) snprintf(t, sizeof t, "No room in this save. It goes into your bank."); else if (!take) snprintf(t, sizeof t, "Miychat cannot check it, so it stays in the save.");
    else if (p->who[0]) snprintf(t, sizeof t, "%s has it now. It is taken out.", p->who); else if (!strcmp(p->at, "bank")) snprintf(t, sizeof t, "It is in your bank. It is taken out."); else snprintf(t, sizeof t, "It is in Pokemon %s now. It is taken out.", g);
    text_draw(s, F.s16, 82, y + 34, t, put || bk ? 0x1f8a2c : C_SUB);
}
static int rs_lines(SDL_Surface *s, int y, int done) {                                                        /* at most two, then how many more */
    int n = g_nrp > 2 ? 2 : g_nrp; for (int i = 0; i < n; i++, y += 70) rs_line(s, y, &g_rp[i], done);
    return y;
}
static int rs_warn(void) { return g_nbk && (g_bk[g_bsel].bank[0] || (g_rpgot && g_nrp)); }
static int rs_cancel(void) { return rs_warn() ? 0 : 1; }                                                      /* which button is Cancel: the first (default) when Pokemon were moved after this backup */
static void rs_enter(void *arg) { (void)arg; g_qsel = 0; g_nrp = g_rpgot = g_rpok = 0; if (g_nbk) rs_send("trade_restore_look"); }
static void rs_key(int b) {
    if (b == B_UP || b == B_DOWN) g_qsel = !g_qsel; else if (b == B_MENU) app_quit();
    else if (b == B_B || (b == B_A && g_qsel == rs_cancel())) app_pop();
    else if (b == B_A && g_nbk && (g_rpgot || !rs_warn())) rs_send("trade_restore");
}
static void rs_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Restore this save?", variant_label(g_v));
    if (!g_nbk) { ui_hints(s, "B|Back"); return; }
    const TBk *k = &g_bk[g_bsel]; char t[120];
    if (rs_warn()) {
        gfx_box(s, 12, LIST_Y, SCR_W - 24, 62, 3, C_INK, 0xfff4c8, 3); icon_cart(s, 24, LIST_Y + 8, 3, variant_col(g_v)); text_draw(s, F.s20b, 88, LIST_Y + 6, k->when, C_INK); text_draw(s, F.s16, 88, LIST_Y + 34, "You moved Pokemon after this save.", C_SUB);
        int y = LIST_Y + 72;
        if (!g_rpgot) text_draw(s, F.s20b, 28, y + 20, "Checking your later moves...", C_INK);
        else if (!g_rpok) { gfx_box(s, 12, y, SCR_W - 24, 122, 3, C_INK, C_WHITE, 3); wrapped(s, F.s16, 28, y + 10, SCR_W - 56, "You are not online, so your later moves cannot be done again now. No Pokemon is taken out of the save. If one is missing after this, Miychat asks you about it when you are online.", C_INK, 0); }
        else if (!g_nrp) { gfx_box(s, 12, y, SCR_W - 24, 62, 3, C_INK, C_WHITE, 3); wrapped(s, F.s16, 28, y + 8, SCR_W - 56, "Your Pokemon are already right in this save.", C_INK, 0); }
        else rs_lines(s, y, 0);
        if (g_nrp > 2) snprintf(t, sizeof t, "And %d more. What you played after that time is lost. Your current save is backed up first.", g_nrp - 2); else snprintf(t, sizeof t, "Anything else you did after that time is lost. Your current save is backed up first.");
        wrapped(s, F.s16, 18, LIST_Y + 214, SCR_W - 36, t, C_INK, 0);
        tr_button(s, LIST_Y + 278, "Cancel", C_GREEN, g_qsel == 0, 1); tr_button(s, LIST_Y + 328, g_rpgot && g_nrp ? "Restore and redo the moves" : "Restore", 0x9fd3f5, g_qsel == 1, g_rpgot);
        ui_hints(s, "A|Choose;Up/Down|Move;B|Back"); return;
    }
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 100, 3, C_INK, C_PANEL, 3); icon_cart(s, 28, LIST_Y + 22, 2, variant_col(g_v));
    text_draw(s, F.s24b, 84, LIST_Y + 10, k->when, C_INK); snprintf(t, sizeof t, "Party %d - Boxes %d", k->party, k->boxes); text_draw(s, F.s16, 84, LIST_Y + 50, t, C_SUB);
    snprintf(t, sizeof t, "Pokemon %s", variant_label(g_v)); text_draw(s, F.s16, 84, LIST_Y + 72, t, C_SUB);
    wrapped(s, F.s16, 16, LIST_Y + 112, SCR_W - 32, "Your save goes back to how it was then. Anything you did after that time is lost, but your current save is backed up first.", C_SUB, 0);
    tr_button(s, LIST_Y + 214, "Restore this save", C_GREEN, g_qsel == 0, 1); tr_button(s, LIST_Y + 264, "Cancel", C_RED, g_qsel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Back");
}
const Screen scr_tr_rs = { "trade_restore", rs_enter, rs_draw, rs_key, NULL };
static void rd_key(int b) { if (b == B_MENU) app_quit(); else if (b == B_A || b == B_B) app_pop(); }
static void rd_draw(SDL_Surface *s) {                                                                          /* restored: what was done again */
    char t[160]; ui_background(s); ui_title(s, "Save restored", variant_label(g_v)); int y = rs_lines(s, LIST_Y, 1);
    gfx_box(s, 12, y + 6, SCR_W - 24, 110, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, y + 18, SCR_W - 56, "Start the game and choose CONTINUE. Do not load an older save state.", C_INK, 0);
    if (g_nrp > 2) { snprintf(t, sizeof t, "%d more Pokemon were put right too.", g_nrp - 2); text_draw(s, F.s16, 28, y + 88, t, C_SUB); }
    tr_button(s, LIST_Y + 278, "OK", C_GREEN, 1, 1); ui_hints(s, "A|OK");
}
static const Screen scr_tr_rsdone = { "trade_restore_done", NULL, rd_draw, rd_key, NULL };

/* ---------- 2. pick the Pokemon ---------- */
static int mons_fg(void) {                                         /* 1 = the friend can only take Gen 1 Pokemon: msgd says which of ours cannot go */
    if (g_tid[0]) { Tr *t = tr_find(g_tid); return t && !t->tbank && variant_gen(t->game) == 1 ? 1 : 0; }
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
        mon_icon(s, X + 7, ry + 7, 48, mon_dex(m->gen, m->sp)); char t[100]; snprintf(t, sizeof t, "%s  L%d", m->name, m->lv); text_draw(s, F.s20b, X + 60, ry + 6, t, m->no[0] ? C_SUB : C_INK);
        int renamed = strcasecmp(m->nick, m->name) != 0;
        if (m->w == 'p') snprintf(t, sizeof t, "Party%s%s", renamed ? " - " : "", renamed ? m->nick : ""); else snprintf(t, sizeof t, "Box %d%s%s", m->b + 1, renamed ? " - " : "", renamed ? m->nick : "");
        if (m->item[0] && strlen(t) + strlen(m->item) + 3 < 40) { strcat(t, " - "); strcat(t, m->item); }
        text_draw(s, F.s16, X + 60, ry + 34, t, sel ? C_INK : C_SUB);
        if (m->no[0]) { const char *nt = no_text(m->no); text_draw(s, F.s16b, X + W - 14 - text_width(F.s16b, nt), ry + 8, nt, C_RED); }
        else mon_type_tag(s, X + W - 12, ry + 8, mon_dex(m->gen, m->sp));
    }
    ui_arrow(s, SCR_W - 70, LIST_Y + VIS * RH + 22, 1, g_mtop > 0); ui_arrow(s, SCR_W - 30, LIST_Y + VIS * RH + 22, 0, g_mtop + VIS < g_nm);
    ui_hints(s, "A|Pick;B|Back");
}
static void mo_event(const J *ev) { (void)ev; }
const Screen scr_tr_mons = { "trade_mons", mo_enter, mo_draw, mo_key, mo_event };


/* where the Pokemon we receive goes: our bank, or the party (default) or a PC box of a game; party or box is remembered for the next trade */
static int g_dest = 1;
static const TGame *game_of(const char *v) { for (int i = 0; i < g_ng; i++) if (!strcmp(g_g[i].v, v)) return &g_g[i]; return NULL; }
static const char *tr_put(const Tr *t) { return t->put[0] ? t->put : t->bank ? "bank" : t->v; }
static int to_bank(const Tr *t) { return !strcmp(tr_put(t), "bank"); }
static int uses_save(const Tr *t) { return !t->bank || !to_bank(t); }
static const char *save_v(const Tr *t) { return t->bank ? tr_put(t) : t->v; }                                 /* the game whose save changes */
static int party_of(const Tr *t, const char *v) {                                                             /* 1 = party, 0 = PC box. A full party starts on the box, unless one of it may be leaving */
    if (t->party >= 0) return t->party; const TGame *g = game_of(v); return g && t->bank && g->party >= 6 ? 0 : g_dest;
}

/* ---------- 3. review, then send ---------- */
static int g_rsel;
static void rv_enter(void *arg) { (void)arg; g_rsel = 0; }
static void trade_pop_to_start(void) { chat_quiet = 1; while (app_top() == &scr_tr_review || app_top() == &scr_tr_mons || app_top() == &scr_tr_notice || app_top() == &scr_tr_games || app_top() == &scr_tr_in || !strcmp(app_top()->name, "bank_pick")) app_pop(); chat_quiet = 0; }
static void rv_send(void) {
    if (!g_bank && (g_msel < 0 || g_msel >= g_nm)) return; const TMon *m = &g_m[g_msel]; char l[300], ep[60], et[48];
    j_escape(ep, sizeof ep, g_peer); j_escape(et, sizeof et, g_tid);
    if (g_bank && g_tid[0]) snprintf(l, sizeof l, "{\"t\":\"trade_pick\",\"tid\":\"%s\",\"bank\":\"%s\"}", et, g_bid);
    else if (g_bank) snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"bank\":\"%s\"}", ep, g_bid);
    else if (g_tid[0]) snprintf(l, sizeof l, "{\"t\":\"trade_pick\",\"tid\":\"%s\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", et, g_v, m->w, m->b, m->i);
    else snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", ep, g_v, m->w, m->b, m->i);
    if (g_bank) mon_desc(g_bhex, g_sent_name, sizeof g_sent_name); else snprintf(g_sent_name, sizeof g_sent_name, "%s  L%d", m->name, m->lv);
    if (g_tid[0]) {
        Tr *t = tr_find(g_tid);
        if (t) { t->state = TS_SENT; t->answering = 1; t->bank = g_bank; t->saved = !g_bank; snprintf(t->v, sizeof t->v, "%s", g_bank ? g_bgame : g_v); snprintf(t->mine_name, sizeof t->mine_name, "%s", g_sent_name); }
    }
    if (ipc_send(l)) { msg_open("Trade Pokemon", "Cannot reach the message helper.", 0); return; }
    char answered[32]; snprintf(answered, sizeof answered, "%s", g_tid); g_tid[0] = 0; trade_pop_to_start();
    if (answered[0] && tr_find(answered)) { snprintf(g_cur, sizeof g_cur, "%s", answered); app_push(&scr_tr_status, NULL); return; }           /* answering an offer: wait for the final confirm screen */
    char t[200]; snprintf(t, sizeof t, "Sending your %s to %s...", g_sent_name, g_peer); msg_open("Trade Pokemon", t, 1);
}
static void rv_key(int b) {
    switch (b) {
    case B_UP: case B_DOWN: g_rsel = !g_rsel; break;
    case B_A: if (g_rsel == 0) rv_send(); else app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void rv_draw(SDL_Surface *s) {
    char title[40]; snprintf(title, sizeof title, "%s %s", g_tid[0] ? "Give back to" : "Offer to", g_peer); ui_background(s); ui_title(s, title, g_bank ? "My bank" : variant_label(g_v));
    if (g_bank) {
        int y = tr_mon_panel(s, LIST_Y, g_bhex, "from your bank", NULL, 0) + 14;
        wrapped(s, F.s16, 16, y, SCR_W - 32, g_tid[0] ? "It is reserved in your bank until the trade is done, and it is free again if the trade does not happen. You choose next where the new one goes." : "It is reserved in your bank while the offer is open: you cannot withdraw it, and it is free again if the trade does not happen. The offer stays open for 7 days.", C_SUB, 0);
        tr_button(s, LIST_Y + 212, g_tid[0] ? "Give this one back" : "Send offer", C_GREEN, g_rsel == 0, 1); tr_button(s, LIST_Y + 262, "Cancel", C_RED, g_rsel == 1, 1); ui_hints(s, "A|Choose;Up/Down|Move;B|Back"); return;
    }
    if (g_msel < 0 || g_msel >= g_nm) { ui_hints(s, "B|Back"); return; }
    const TMon *m = &g_m[g_msel];
    char d[60], line[160]; snprintf(d, sizeof d, "%s  L%d", m->name, m->lv);
    int use, evo = gen_evo(m->gen, m->sp, m->iid, &use);
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 108, 3, C_INK, C_PANEL, 3); mon_icon(s, 20, LIST_Y + 22, 64, mon_dex(m->gen, m->sp)); mon_type_tag(s, SCR_W - 24, LIST_Y + 12, mon_dex(m->gen, m->sp)); text_draw(s, F.s24b, 92, LIST_Y + 8, d, C_INK);
    int ty = LIST_Y + 8 + font_height(F.s24b) + 2;
    if (evo) { snprintf(line, sizeof line, "trades up into %s", sp_name(evo)); text_draw(s, F.s16b, 88, ty, line, 0x1f8a2c); ty += font_height(F.s16b) + 2; }
    if (evo && use) { snprintf(line, sizeof line, "%s is used up", m->item); text_draw(s, F.s16, 88, ty, line, C_SUB); ty += font_height(F.s16) + 2; }
    else if (m->item[0]) { snprintf(line, sizeof line, "holding %s", m->item); text_draw(s, F.s16, 88, ty, line, C_SUB); ty += font_height(F.s16) + 2; }
    snprintf(line, sizeof line, "%s", m->w == 'p' ? "from your party" : "from a PC box"); text_draw(s, F.s16, 88, LIST_Y + 80, line, C_SUB);
    wrapped(s, F.s16, 16, LIST_Y + 120, SCR_W - 32, g_tid[0] ? "Nothing changes until both of you confirm. The game will then start from your last in-game save." : "Nothing changes until you both confirm. The game then starts from your last in-game save. The offer stays open for 7 days.", C_SUB, 0);
    int by = LIST_Y + 212;
    tr_button(s, by, g_tid[0] ? "Give this one back" : "Send offer", C_GREEN, g_rsel == 0, 1); tr_button(s, by + 50, "Cancel", C_RED, g_rsel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Back");
}
const Screen scr_tr_review = { "trade_review", rv_enter, rv_draw, rv_key, NULL };

/* ---------- 4. an offer from a friend ---------- */
static int g_isel;
static Tr *cur(void) { return tr_find(g_cur); }
void pk_trade_cancel(const char *tid) { char e[48], l[100]; j_escape(e, sizeof e, tid); snprintf(l, sizeof l, "{\"t\":\"trade_cancel\",\"tid\":\"%s\"}", e); ipc_send(l); tr_drop(tid); }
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
    wrapped(s, F.s16, 16, by + 8, SCR_W - 32, g2only ? "Only a Gen 2 game (Gold, Silver, Crystal) or your bank can take this one. A Gen 1 game cannot." : "You pick one of yours to give back. Nothing changes until you both confirm.", g2only ? C_RED : C_SUB, 0); by += 8 + 2 * (font_height(F.s16) + 2) + 6;
    static const char *const lab[3] = { "Choose a Pokemon to give back", "Decline", "Later" }; static const uint32_t bg[3] = { C_GREEN, C_RED, 0x9fd3f5 };
    for (int i = 0; i < 3; i++) tr_button(s, by + i * 50, lab[i], bg[i], i == g_isel, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Decline;X|Later");
}
const Screen scr_tr_in = { "trade_in", in_enter, in_draw, in_key, NULL };

/* ---------- 5. the friend picked one: confirm the trade ---------- */
static int g_asel;
static const Screen scr_tr_save;
static int g_wsel, g_pl[MAXG];
static void ag_enter(void *arg) { (void)arg; g_asel = 0; if (!g_gloaded) { int k = g_gsel; games_req(); g_gsel = k; } pk_bank_req(); }
static void ag_key(int b) {
    Tr *t = cur(); if (b == B_UP || b == B_DOWN) { g_asel = !g_asel; return; } if (b == B_LEFT || b == B_RIGHT) { if (t && !to_bank(t)) t->party = g_dest = b == B_LEFT; return; } if (b == B_MENU) { app_quit(); return; }
    if (b == B_Y && t) { app_push(&scr_tr_where, NULL); return; }
    if (b == B_A) b = g_asel == 0 ? B_A : B_B;
    if (!t) { if (b == B_A || b == B_B) app_pop(); return; }
    char e[48], l[160]; j_escape(e, sizeof e, t->tid);
    if (b == B_A && !t->saved && uses_save(t)) { app_push(&scr_tr_save, NULL); return; }          /* offered in an earlier session, maybe days ago, or a game only now comes into it: ask whether it was saved */
    if (b == B_A) {
        const char *put = tr_put(t); int plain = !t->bank && (!put[0] || !strcmp(put, t->v));          /* the game it came from: as always */
        snprintf(l, sizeof l, "{\"t\":\"trade_confirm\",\"tid\":\"%s\",\"put\":\"%s\",\"dest\":\"%s\"}", e, plain ? "" : put, party_of(t, put) ? "party" : "box"); ipc_send(l); t->state = TS_WAITOK; app_replace(&scr_tr_status, NULL);
    } else if (b == B_B) { snprintf(l, sizeof l, "{\"t\":\"trade_cancel\",\"tid\":\"%s\"}", e); ipc_send(l); tr_drop(g_cur); app_pop(); }
}
static void ag_draw(SDL_Surface *s) {
    Tr *t = cur(); ui_background(s);
    if (!t) { ui_title(s, "Confirm trade", ""); gfx_box(s, 12, LIST_Y + 60, SCR_W - 24, 100, 3, C_INK, C_WHITE, 3); centered(s, F.s20b, LIST_Y + 96, "This trade is gone", C_INK); ui_hints(s, "B|Close"); return; }
    ui_title(s, "Confirm trade", t->peer); char d[60], line[200];
    const int pw = (SCR_W - 36) / 2, y2 = LIST_Y + 34 + font_height(F.s20b) + 4;
    gfx_box(s, 12, LIST_Y, pw, 104, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 24, LIST_Y + 6, "You give", C_SUB); mon_icon(s, 18, LIST_Y + 32, 48, hex_dex(t->mine));
    mon_desc(t->mine, d, sizeof d); ui_fit(F.s20b, d, pw - 66, line, sizeof line); text_draw(s, F.s20b, 70, LIST_Y + 34, line, C_INK); if (t->bank) text_draw(s, F.s16b, 70, y2, "from your bank", 0x1f8a2c);
    gfx_box(s, 24 + pw, LIST_Y, pw, 104, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 36 + pw, LIST_Y + 6, "You get", C_SUB); mon_icon(s, 30 + pw, LIST_Y + 32, 48, hex_dex(t->theirs));
    mon_desc(t->theirs, d, sizeof d); ui_fit(F.s20b, d, pw - 66, line, sizeof line); text_draw(s, F.s20b, 82 + pw, LIST_Y + 34, line, C_INK);
    int use, evo = mon_evo_use(t->theirs, &use); if (evo) { snprintf(line, sizeof line, "-> %s%s", sp_name(evo), use ? " (item used up)" : ""); text_draw(s, F.s16b, 82 + pw, y2, line, 0x1f8a2c); }
    else if (mon_item(t->theirs)) { snprintf(line, sizeof line, "holding %s", g2n_item(mon_item(t->theirs))); text_draw(s, F.s16, 82 + pw, y2, line, C_SUB); }
    char who[60]; if (t->peer_ok) snprintf(who, sizeof who, "%s has confirmed.", t->peer); else snprintf(who, sizeof who, "Both of you have to confirm.");
    snprintf(line, sizeof line, "%s %s", who, uses_save(t) ? "The game starts from your last in-game save (backed up first)." : "Your games are not touched."); wrapped(s, F.s16, 16, LIST_Y + 116, SCR_W - 32, line, t->peer_ok ? 0x1f8a2c : C_SUB, 0);
    int bk = to_bank(t), y = LIST_Y + 178; const char *put = tr_put(t); text_draw(s, F.s16, 16, y + 11, "Put it in:", C_SUB); gfx_box(s, 142, y, SCR_W - 154, 44, 3, C_INK, C_PANEL, 0);
    if (bk) { pk_house(s, 150, y + 7, 2); snprintf(line, sizeof line, "My bank"); }
    else { char g[16]; const char *lb = variant_label(put); snprintf(g, sizeof g, "%.*s", (int)strcspn(lb, " "), lb); icon_cart(s, 152, y + 9, 2, variant_col(put)); snprintf(line, sizeof line, put[0] ? "%s, Pokemon %s" : "%s", party_of(t, put) ? "Party" : "PC box", g); }
    text_draw(s, F.s20b, 196, y + (44 - font_height(F.s20b)) / 2, line, C_INK); text_draw(s, F.s16b, SCR_W - 28 - text_width(F.s16b, "Y"), y + (44 - font_height(F.s16b)) / 2, "Y", C_SUB);
    wrapped(s, F.s16, 142, y + 50, SCR_W - 154, bk ? "Withdraw or trade it any time." : "Y: another game or your bank.", C_INK, 0);
    tr_button(s, LIST_Y + 278, "Trade", C_GREEN, g_asel == 0, 1); tr_button(s, LIST_Y + 330, "Cancel", C_RED, g_asel == 1, 1);
    ui_hints(s, bk ? "A|Choose;Y|Where;B|Cancel" : "A|Choose;Y|Where;Left/Right|Party or box|Place;B|Cancel");
}
const Screen scr_tr_agree = { "trade_agree", ag_enter, ag_draw, ag_key, NULL };

/* "Put it in": my bank, then every game */
static const char *no_place(const Tr *t, int row, char *out, int cap) {          /* row 0 = the bank; why it cannot go there, "" = it can */
    out[0] = 0;
    if (!row) { int max, c = pk_bank_count(&max); if (c == -2) snprintf(out, cap, "not open yet"); else if (c < 0) snprintf(out, cap, "Opening your bank..."); else if (c >= max && !t->bank && !to_bank(t)) snprintf(out, cap, "Bank full: withdraw one to make room"); return out; }
    const TGame *g = &g_g[row - 1]; const char *f = fit_reason(t->theirs, g->gen);
    if (!t->bank && strcmp(g->v, t->v)) snprintf(out, cap, "not the game you give from"); else if (!g->save) snprintf(out, cap, "no save yet"); else if (t->lang[0] && strcmp(g->lang, t->lang)) snprintf(out, cap, "other language");
    else if (f[0]) snprintf(out, cap, "cannot take it: %s", f); else if (t->bank && g->party >= 6 && g->boxes >= (g->gen == 2 ? 280 : 240)) snprintf(out, cap, "no room left");
    return out;
}
static void wh_init(const Tr *t) { for (int i = 0; i < g_ng; i++) g_pl[i] = !strcmp(g_g[i].v, tr_put(t)) ? party_of(t, g_g[i].v) : t->bank && g_g[i].party >= 6 ? 0 : g_dest; }
static void wh_enter(void *arg) { (void)arg; Tr *t = cur(); g_wsel = 0; if (!t) return; wh_init(t); for (int i = 0; i < g_ng; i++) if (!strcmp(g_g[i].v, tr_put(t))) g_wsel = i + 1; }
static void wh_key(int b) {
    Tr *t = cur(); char w[60]; int n = g_ng + 1; if (b == B_MENU) { app_quit(); return; } if (b == B_B || !t) { app_pop(); return; }
    if (g_wsel >= n) g_wsel = 0;
    if (b == B_UP) g_wsel = (g_wsel + n - 1) % n; else if (b == B_DOWN) g_wsel = (g_wsel + 1) % n;
    else if ((b == B_LEFT || b == B_RIGHT) && g_wsel) g_pl[g_wsel - 1] = b == B_LEFT;
    else if (b == B_A && !no_place(t, g_wsel, w, sizeof w)[0]) {
        const char *v = g_wsel ? g_g[g_wsel - 1].v : "bank"; if (t->bank && strcmp(v, tr_put(t))) t->saved = 0;          /* another save: its notice comes again */
        snprintf(t->put, sizeof t->put, "%s", v); if (g_wsel) t->party = g_pl[g_wsel - 1]; app_pop();
    }
}
static void wh_draw(SDL_Surface *s) {
    Tr *t = cur(); char x[60], w[60]; ui_background(s); if (!t) { ui_title(s, "Put it in", ""); ui_hints(s, "B|Back"); return; }
    mon_desc(t->theirs, x, sizeof x); ui_title(s, "Put it in", x); const int n = g_ng + 1, RH = 62, VIS = 5; if (g_wsel >= n) g_wsel = 0;
    int top = g_wsel - 3; if (top > n - VIS) top = n - VIS; if (top < 0) top = 0; int sh = n < VIS ? n : VIS; ui_list_frame(s, 12, LIST_Y, SCR_W - 24, sh * RH + 6);
    for (int i = 0; i < sh; i++) {
        int k = top + i, y = LIST_Y + 3 + i * RH, on = k == g_wsel; const TGame *g = k ? &g_g[k - 1] : NULL; int bad = no_place(t, k, w, sizeof w)[0] != 0; row_bg(s, 15, y, SCR_W - 30, RH, on, i < sh - 1);
        if (!g) { int max, c = pk_bank_count(&max); pk_house(s, 22, y + 13, 3); snprintf(x, sizeof x, "%d of %d used", c < 0 ? 0 : c, max); }
        else { char p[24]; pk_cart(s, 30, y + 14, 2, g->v, bad); if (g->party >= 6) snprintf(p, sizeof p, "Party full"); else snprintf(p, sizeof p, "Party %d of 6", g->party); snprintf(x, sizeof x, "%s - %d in boxes", p, g->boxes); if (text_width(F.s16, x) > 304) { if (g->party >= 6) snprintf(x, sizeof x, "Party full - box %d", g->boxes); else snprintf(x, sizeof x, "Party %d/6 - box %d", g->party, g->boxes); } }
        char nm[40]; snprintf(nm, sizeof nm, "My bank"); if (g) snprintf(nm, sizeof nm, "Pokemon %.*s", (int)strcspn(variant_label(g->v), " "), variant_label(g->v));
        text_draw(s, F.s20b, 80, y + 6, nm, on ? (bad ? 0xc4d2de : C_WHITE) : bad ? 0x7a8a98 : C_INK); text_draw(s, F.s16, 80, y + 34, bad ? w : x, bad ? C_RED : on ? 0xcfe6fb : C_SUB);
        gfx_selband(0, 0);                                                                                    /* the two buttons keep their own text colours */
        if (g && !bad) for (int q = 0; q < 2; q++) { const char *l = q ? "PC box" : "Party"; int sel = g_pl[k - 1] == !q; gfx_box(s, 392 + q * 112, y + 12, 112, 36, 3, C_INK, sel ? (on ? 0xffdf4d : C_SELBAR) : C_PANEL, 0); text_draw(s, F.s16b, 448 + q * 112 - text_width(F.s16b, l) / 2, y + 12 + (36 - font_height(F.s16b)) / 2, l, sel && !on ? C_WHITE : C_INK); }
    }
    if (n > VIS) { ui_arrow(s, SCR_W - 70, LIST_Y + VIS * RH + 40, 1, top > 0); ui_arrow(s, SCR_W - 30, LIST_Y + VIS * RH + 40, 0, top + VIS < n); }
    if (t->bank) snprintf(x, sizeof x, "A game gets a save notice and a backup first."); else { const char *lb = variant_label(t->v); snprintf(x, sizeof x, "You give from Pokemon %.*s: there or your bank.", (int)strcspn(lb, " "), lb); }
    text_draw(s, F.s16, 18, LIST_Y + sh * RH + 16, x, C_INK); ui_hints(s, "A|Choose;Left/Right|Party or box;B|Back");
}
const Screen scr_tr_where = { "trade_where", wh_enter, wh_draw, wh_key, NULL };
static void sv_key(int b) {
    if (b == B_UP || b == B_DOWN) g_nsel = !g_nsel; else if (b == B_MENU) app_quit();
    else if (b == B_B || (b == B_A && !g_nsel)) app_pop();
    else if (b == B_A) { Tr *t = cur(); if (t) t->saved = 1; app_pop(); if (t && app_top() == &scr_tr_agree) { g_asel = 0; ag_key(B_A); } }
}
static void sv_draw(SDL_Surface *s) { Tr *t = cur(); pk_notice_draw(s, t ? save_v(t) : "", 0, g_nsel); }
static const Screen scr_tr_save = { "trade_save", nt_enter, sv_draw, sv_key, NULL };          /* the same notice again, before the final confirm */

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
    char title[60], head[100], body[300], theirs[60]; const char *what = sp_name(tr_evo(t, t->theirs) ? tr_evo(t, t->theirs) : mon_species(t->theirs)); (void)theirs;
    snprintf(title, sizeof title, "Trade with %s", t->peer); ui_title(s, title, "");
    uint32_t hc = C_INK;
    switch (t->state) {
    case TS_SENT:
        if (t->answering) { snprintf(head, sizeof head, "Waiting for %s...", t->peer); snprintf(body, sizeof body, "%s has to confirm the trade next. You will see the final confirm screen here too. Nothing changes in your save until both of you confirm.", t->peer); }
        else { snprintf(head, sizeof head, "Offer sent"); snprintf(body, sizeof body, "%s can answer when they are online. You will be told, and nothing changes in your save until you both confirm.", t->peer); }
        break;
    case TS_WAITOK: snprintf(head, sizeof head, "Waiting for %s to confirm...", t->peer); snprintf(body, sizeof body, "%s has to press Trade too. Nothing changes in your save until both of you confirm. You can cancel until then.", t->peer); break;
    case TS_PREP: snprintf(head, sizeof head, "Getting your save ready..."); snprintf(body, sizeof body, "Checking your save and making a backup. Nothing is written yet."); break;
    case TS_READY: snprintf(head, sizeof head, "Ready. Waiting for %s...", t->peer); if (t->nosave) snprintf(body, sizeof body, "There is nothing more to do on your side. The trade finishes by itself, also when Miychat is closed."); else snprintf(body, sizeof body, "Both of you need to be online with the game closed. The trade finishes by itself."); break;
    case TS_BLOCKED: snprintf(head, sizeof head, t->other_blocked ? "%s cannot go on yet" : "Cannot go on yet", t->peer); hc = C_RED;
        snprintf(body, sizeof body, "%s", t->other_blocked ? "They have to fix something on their Miyoo (the game may still be open). Cancel, or wait and they will try again." : reason_text(t->reason)); break;
    case TS_WRITING: snprintf(head, sizeof head, "Writing your save..."); snprintf(body, sizeof body, "Almost done."); break;
    case TS_DONE: hc = 0x1f8a2c;
        if (t->dest == 2) { snprintf(head, sizeof head, "%s is in your bank", what); snprintf(body, sizeof body, "%s", t->nosave ? "Your games were not changed. Withdraw it into a game or trade it whenever you like." : "Start the game and choose CONTINUE: it opens your last in-game save. Do not load an older save state: it would undo the trade. Backup kept in Saves/Trade backups."); }
        else if (t->dest) { snprintf(head, sizeof head, "%s joined your party", what); snprintf(body, sizeof body, "Start the game and choose CONTINUE: it opens your last in-game save, with %s in your party. Do not load an older save state: it would undo the trade. Backup kept in Saves/Trade backups.", what); }
        else { snprintf(head, sizeof head, "%s is in your PC box", what); snprintf(body, sizeof body, "%sStart the game and choose CONTINUE: it opens your last in-game save. Then withdraw it from the PC. Do not load an older save state: it would undo the trade. Backup kept in Saves/Trade backups.", t->full ? "Your party was full. " : ""); }
        break;
    default: snprintf(head, sizeof head, "The trade did not finish"); hc = C_RED; snprintf(body, sizeof body, "%s", reason_text(t->reason)); break;
    }
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 190, 3, C_INK, C_WHITE, 3); { const char *who = t->state == TS_DONE ? t->theirs : t->mine[0] ? t->mine : t->theirs; int dx = t->state == TS_DONE && tr_evo(t, t->theirs) ? sp_dex(tr_evo(t, t->theirs)) : who[0] ? hex_dex(who) : 0;
      if (dx) mon_icon(s, 20, LIST_Y + 8, 48, dx); else icon_ball(s, 28, LIST_Y + 16, 2); }
    text_draw(s, F.s20b, 76, LIST_Y + 14, head, hc); wrapped(s, F.s16, 28, LIST_Y + 62, SCR_W - 56, body, C_SUB, 0);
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
/* the traded Pokemon itself: its icon standing on by, centred on cx; flat >= 0 paints the shape in one colour */
static void an_creature(SDL_Surface *s, int cx, int by, int dex, int64_t flat, F32 sc, int dx) {
    int sz = (int)(96 * sc); if (sz < 4) return;
    if (flat >= 0) mon_flat(s, cx - sz / 2 + dx, by - sz, sz, dex, (uint32_t)flat); else mon_icon(s, cx - sz / 2 + dx, by - sz, sz, dex);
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
    g_an_evoL = t ? tr_evo(t, t->theirs) : 0; g_an_evoR = t ? tr_evo(t, t->mine) : 0; (void)mine; (void)theirs;
    if (t) sfx(t->dest == 1 ? (g_an_evoL || g_an_evoR ? "trade_party_evo" : "trade_party") : (g_an_evoL || g_an_evoR ? "trade_box_evo" : "trade_box"));     /* one sound for the whole scene, in step with it */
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
    snprintf(nm, sizeof nm, "%s  L%d", sp_name(spL), afterWrite ? lvT : lvM); text_draw(s, F.s16b, 24, 82, nm, C_INK); mon_icon(s, 218, 57, 48, sp_dex(spL));
    gfx_box(s, 366, 50, 262, 62, 3, C_INK, C_PANEL, 3); text_draw(s, F.s16, 378, 56, afterWrite ? "THEY GOT" : "THEY GIVE", C_SUB);
    snprintf(nm, sizeof nm, "%s  L%d", sp_name(spR), afterWrite ? lvM : lvT); text_draw(s, F.s16b, 378, 82, nm, C_INK); mon_icon(s, 572, 57, 48, sp_dex(spR));
    an_platform(s, AN_LX, AN_PY); an_platform(s, AN_RX, AN_PY);

    F32 sp = now;
    if (ph == 0) {
        F32 charge = an_cl(lt / .9f), p = an_cl((lt - .9f) / 3.f), y = AN_BY - 50;
        if (lt < .9f) {
            if (t->bank) pk_house(s, AN_LX - 112, AN_PY - 66, 4);
            int sh = (int)(an_sin(lt * 50) * 2 * charge), yy = AN_BY - 10 - (int)(10 * an_ease(charge));
            F32 in = an_cl((lt - .15f) / .4f);                                      /* both Pokemon go into their balls first */
            if (in < 1) { int64_t beam = in > 0 ? 0xff8a80 : -1; F32 z = 1 - an_ease(in); int up = (int)(30 * in); an_creature(s, AN_LX, AN_PY - 4 - up, sp_dex(spL), beam, z, 0); an_creature(s, AN_RX, AN_PY - 4 - up, sp_dex(spR), beam, z, 0); }
            if (in > 0) { int rr = (int)(AN_BR * an_cl(in * 2)); an_ball(s, AN_LX + sh, yy, rr, AN_RED, in < 1 ? 1 - in : 0, charge); an_ball(s, AN_RX - sh, yy, rr, AN_BLUE, in < 1 ? 1 - in : 0, charge); }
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
            int cx = side ? AN_RX : AN_LX; uint32_t ballTop = side ? AN_RED : AN_BLUE; int evoSide = side ? g_an_evoR : g_an_evoL;
            int base = hex_dex(side ? t->mine : t->theirs), grown = evoSide ? sp_dex(evoSide) : base, shape = base, dx = 0; int64_t white = -1; F32 sc = 1;
            if (ph == 1) {
                F32 open = an_cl((lt - .4f) / .5f), cs = an_cl((lt - .6f) / .5f);
                if (lt < .6f) an_ball(s, cx, AN_BY + 4, AN_BR, ballTop, open, .5f + .5f * open);
                else { gfx_rect_alpha(s, cx - 30, 120, 60, 170, 0xfff7a8, (int)(150 * (1 - cs))); an_creature(s, cx, AN_PY - 4, shape, cs < .35f ? 0xffffff : -1, .4f + .6f * an_ease(cs), 0); }
                for (int k = 0; k < 8; k++) { F32 u = lt * 1.2f + an_rnd(k + side * 40); u -= (int)u; an_sparkle(s, cx + (int)((an_rnd(k + 5) - .5f) * 100), 280 - (int)(u * 140), 3, 0xfff7a8); }
            } else if (ph == 2) {
                if (evoSide) {
                    if (lt < 1.f) dx = (int)(an_sin(lt * 40) * lt * 2);
                    else if (lt < 3.f) { F32 u = (lt - 1) / 2; int k = (int)(2 + 26 * u * u); shape = k % 2 ? grown : base; white = 0xffffff; sc = (k % 2 ? 1.1f : 1.f) + .06f * an_sin(lt * 30); }
                    else shape = grown, sc = 1.1f, white = lt < 3.15f ? 0xffffff : -1;
                }
                an_creature(s, cx, AN_PY - 4, shape, white, sc, dx);
                if (evoSide && lt >= 3.f && lt < 3.6f) { F32 u = (lt - 3.f) / .6f; for (int k = 0; k < 14; k++) { int r0 = (int)(20 + u * 40), r1 = (int)(40 + u * 130); F32 c = an_sin(k * .4488f + 1.5708f), sn = an_sin(k * .4488f);
                        for (int q = r0; q < r1; q += 6) gfx_rect_alpha(s, cx + (int)(c * q) - 3, 250 + (int)(sn * q) - 3, 6, 6, 0xfff7a8, (int)(255 * (1 - u))); } }
            } else {
                if (evoSide) { shape = grown; sc = 1.1f; }
                if (side == 0 && t->dest == 1) { an_creature(s, cx, AN_PY - 4, shape, -1, sc, 0); for (int k = 0; k < 6; k++) an_sparkle(s, cx + (int)((an_rnd(k + 60) - .5f) * 100), AN_PY - 60 - (int)(((int)(lt * 40) + k * 17) % 50), 3, 0xfff7a8); continue; }          /* joins the party: it just stays and shines */
                F32 u = an_cl(lt / .8f);
                if (u < 1) { if (u < .01f) an_creature(s, cx, AN_PY - 4, shape, -1, sc, 0); else { F32 bb = an_ease(u); an_ball(s, cx, (int)an_lerp(AN_PY - 40, AN_BY, bb), (int)(AN_BR * bb), ballTop, 0, 1 - bb * .5f); an_creature(s, cx, AN_PY - 4, shape, 0xff8a80, sc * (1 - bb), 0); } }
                if (lt >= .6f) {
                    F32 lid = lt < .8f ? 0 : lt < 1.3f ? an_ease((lt - .8f) / .3f) : lt < 1.7f ? 1 - an_ease((lt - 1.3f) / .4f) : 0, drop = an_cl((lt - .8f) / .5f);
                    if (lt >= .8f && drop < 1) an_ball(s, cx, (int)an_lerp(AN_BY, AN_PY - 8, an_ease(drop)), (int)(AN_BR * (1 - .6f * an_ease(drop))), ballTop, 0, 0);
                    if (!side && t->dest == 2) pk_house(s, cx - 40, AN_PY - 58 - (int)(lid * 6), 5); else an_pcbox(s, cx, AN_PY - 16, lid);
                    if (lt >= 1.7f) for (int k = 0; k < 5; k++) an_sparkle(s, cx + (int)((an_rnd(k + side * 20) - .5f) * 90), AN_PY - 50 - (int)(((int)(lt * 40) + k * 17) % 40), 3, 0xfff7a8);
                }
            }
        }
        if (ph == 2 && (g_an_evoL || g_an_evoR) && lt >= 3.f && lt < 3.25f) gfx_rect_alpha(s, 0, 40, 640, 370, 0xffffff, (int)((1 - (lt - 3.f) / .25f) * 230));
    }
    (void)sp;
    /* message */
    char msg[160]; const char *mine = sp_name(spL);
    if (ph == 0 && t->bank && lt < .9f) snprintf(msg, sizeof msg, "%s comes out of your bank...", mine); else if (ph == 0) snprintf(msg, sizeof msg, t->nosave ? "Trading..." : "Trading... do not turn off your Miyoo.");
    else if (ph == 1) snprintf(msg, sizeof msg, "You got %s from %s!", sp_name(mon_species(t->theirs)), t->peer);
    else if (ph == 2) { if (lt < 3.f) snprintf(msg, sizeof msg, "What? %s is evolving!", sp_name(mon_species(t->theirs))); else snprintf(msg, sizeof msg, "%s trades up into %s!", sp_name(mon_species(t->theirs)), sp_name(g_an_evoL ? g_an_evoL : mon_species(t->theirs))); }
    else if (now >= total && t->state != TS_DONE && t->state != TS_FAILED) snprintf(msg, sizeof msg, "Finishing up...");
    else if (t->dest == 2) snprintf(msg, sizeof msg, t->nosave ? "%s is in your bank!" : "%s is in your bank! Start the game with CONTINUE, not an older save state.", mine);
    else if (t->dest) snprintf(msg, sizeof msg, "%s joined your party!", mine);
    else snprintf(msg, sizeof msg, "%s is in your PC box. Withdraw it from the PC in the game.", mine);
    gfx_box(s, 12, 340, SCR_W - 24, 64, 3, C_INK, C_WHITE, 3); wrapped(s, F.s16, 28, 350, SCR_W - 56, msg, C_INK, 0);
    ui_hints(s, ph == 3 && (t->state == TS_DONE || t->state == TS_FAILED) ? "A|OK" : "");
    app_animate();
}
const Screen scr_tr_anim = { "trade_anim", an_enter, an_draw, an_key, NULL };

/* ---------- an older save was loaded after a trade or a bank move: which one is right? ---------- */
typedef struct { char id[12], v[12], kind[8], gone[20], got[20], who[24]; int moves, keep, later; } Old;
static Old g_old[4]; static int g_nold, g_osel; static char g_oid[12];
static Old *old_find(const char *id) { for (int i = 0; i < g_nold; i++) if (!strcmp(g_old[i].id, id)) return &g_old[i]; return NULL; }
static void old_drop(const char *id) { Old *o = old_find(id); if (o) *o = g_old[--g_nold]; }
static void od_enter(void *arg) { (void)arg; g_osel = 0; }
static void od_key(int b) {
    Old *o = old_find(g_oid); if (b == B_MENU) { app_quit(); return; } if (!o) { if (b == B_A || b == B_B) app_pop(); return; }
    if (b == B_UP || b == B_DOWN) g_osel = !g_osel;
    else if (b == B_B || (b == B_A && g_osel && !o->keep)) { o->later = 1; app_pop(); }
    else if (b == B_A) { char l[80]; snprintf(l, sizeof l, "{\"t\":\"%s\",\"id\":\"%s\"}", g_osel ? "trade_old_keep" : "trade_old_put", o->id); if (ipc_send(l)) msg_open("Older save loaded", "Cannot reach the message helper.", 0); }
}
static void od_draw(SDL_Surface *s) {
    const Old *o = old_find(g_oid); char t[200], g[16]; ui_background(s); if (!o) { ui_title(s, "Older save loaded", ""); centered(s, F.s20b, LIST_Y + 96, "This is in order again", C_INK); ui_hints(s, "B|Close"); return; }
    ui_title(s, "Older save loaded", variant_label(o->v)); snprintf(g, sizeof g, "%.*s", (int)strcspn(variant_label(o->v), " "), variant_label(o->v)); int tr = !strcmp(o->kind, "trade"), in = !strcmp(o->kind, "in");
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 104, 3, C_INK, 0xfff4c8, 3); icon_cart(s, 24, LIST_Y + 26, 3, variant_col(o->v));
    if (tr) snprintf(t, sizeof t, "Pokemon %s went back to before your trade with %s.", g, o->who[0] ? o->who : "a friend"); else snprintf(t, sizeof t, "Pokemon %s went back to before your %s.", g, in ? "deposit" : "withdrawal");
    wrapped(s, F.s20b, 88, LIST_Y + 8, SCR_W - 116, t, C_INK, 0); text_draw(s, F.s16, 88, LIST_Y + 72, "A save state from before it was loaded.", C_SUB);
    char more[40] = ""; if (o->moves > 1) snprintf(more, sizeof more, " (and %d more)", o->moves - 1);
    if (tr && !o->got[0]) snprintf(t, sizeof t, "%s is in your game again, and your friend has it too%s.", o->gone, more);
    else if (tr && !o->gone[0]) snprintf(t, sizeof t, "%s is missing from your game%s.", o->got, more);
    else if (tr) snprintf(t, sizeof t, "%s is in your game again, and your friend has it too. %s is missing%s.", o->gone, o->got, more);
    else if (in) snprintf(t, sizeof t, "%s is in your game again, and in your bank too%s.%s", o->gone, more, o->keep ? " Keeping this save takes it out of your bank." : "");
    else snprintf(t, sizeof t, "%s is missing from your game%s.%s", o->got, more, o->keep ? " Keeping this save returns it to your bank." : "");
    const char *put = "Putting the save back undoes what you played since. A backup of this save is kept."; char ln[6][256]; int lh = font_height(F.s16) + 2, n = text_wrap(F.s16, t, SCR_W - 56, ln, 6), n2 = text_wrap(F.s16b, put, SCR_W - 56, ln, 6);
    gfx_box(s, 12, LIST_Y + 116, SCR_W - 24, 14 + (n + n2) * lh + 8, 3, C_INK, C_WHITE, 3); wrapped(s, F.s16, 28, LIST_Y + 122, SCR_W - 56, t, C_INK, 0); wrapped(s, F.s16b, 28, LIST_Y + 122 + n * lh + 4, SCR_W - 56, put, C_RED, 0);
    tr_button(s, LIST_Y + 278, tr ? "Put the traded save back" : "Put the save back", C_GREEN, g_osel == 0, 1); tr_button(s, LIST_Y + 328, o->keep ? "Keep this save" : "Decide later", o->keep ? C_RED : 0x9fd3f5, g_osel == 1, 1);
    ui_hints(s, "A|Choose;Up/Down|Move;B|Later");
}
static const Screen scr_tr_old = { "trade_old", od_enter, od_draw, od_key, NULL };
int pk_old_show(void) {                                          /* a trade or bank move was refused because of this: go straight to the question. 1 = shown */
    for (int i = 0; i < g_nold; i++) if (!g_old[i].later) { snprintf(g_oid, sizeof g_oid, "%s", g_old[i].id); if (app_top() == &scr_tr_msg) app_replace(&scr_tr_old, NULL); else app_push(&scr_tr_old, NULL); return 1; }
    return 0;
}

/* ---------- the owner of the server reverts a trade or a bank move: say what happens, then the save notice, then do it ---------- */
typedef struct { char tid[32], kind[12], with[24], v[12], gone[120], got[120]; int later; } Undo;
static Undo g_un[4]; static int g_nun, g_upage, g_usel; static char g_uid[32], g_ures[300], g_utitle[40];          /* page 0 what, 1 the save notice, 2 busy, 3 the result */
static Undo *un_find(const char *tid) { for (int i = 0; i < g_nun; i++) if (!strcmp(g_un[i].tid, tid)) return &g_un[i]; return NULL; }
static void un_drop(const char *tid) { Undo *u = un_find(tid); if (u) *u = g_un[--g_nun]; }
static void un_enter(void *a) { (void)a; g_upage = g_usel = 0; }
static void un_result(const char *title, const char *text) { snprintf(g_utitle, sizeof g_utitle, "%s", title); snprintf(g_ures, sizeof g_ures, "%s", text); g_upage = 3; app_dirty(); }
static void un_later(void) { Undo *u = un_find(g_uid); if (u) u->later = 1; app_pop(); }
static void un_key(int b) {
    Undo *u = un_find(g_uid); if (b == B_MENU) { app_quit(); return; }
    if (g_upage == 3 || !u) { if (b == B_A || b == B_B) un_later(); return; }
    if (g_upage == 2) { if (b == B_B || b == B_A) un_later(); return; }
    if (b == B_UP || b == B_DOWN) g_usel = !g_usel;
    else if (b == B_B) { if (g_upage) { g_upage = 0; g_usel = 0; } else un_later(); }
    else if (b == B_A && !g_upage) { if (g_usel) un_later(); else g_upage = 1; }
    else if (b == B_A && !g_usel) un_later();
    else if (b == B_A) { char l[90], e[48]; j_escape(e, sizeof e, u->tid); snprintf(l, sizeof l, "{\"t\":\"trade_revert_ok\",\"tid\":\"%s\"}", e); g_upage = 2; if (ipc_send(l)) un_result("Move not undone", "Cannot reach the message helper."); }
}
static void un_draw(SDL_Surface *s) {
    const Undo *u = un_find(g_uid); char t[300], d[60], g[16];
    if (g_upage == 3 || !u) {
        ui_background(s); ui_title(s, u || g_ures[0] ? g_utitle : "Move undone", ""); gfx_box(s, 12, LIST_Y + 20, SCR_W - 24, 190, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, LIST_Y + 40, SCR_W - 56, g_ures[0] ? g_ures : "This is over. There is nothing to do here.", C_INK, 0); ui_hints(s, "A|OK"); return;
    }
    if (g_upage == 1) { pk_notice_draw(s, u->v, 3, g_usel); return; }
    ui_background(s); int tr = !strcmp(u->kind, "trade"), dep = !strcmp(u->kind, "deposit"); ui_title(s, tr ? "Undo a trade" : dep ? "Undo a deposit" : "Undo a withdrawal", variant_label(u->v)); snprintf(g, sizeof g, "%.*s", (int)strcspn(variant_label(u->v), " "), variant_label(u->v));
    if (g_upage == 2) {
        gfx_box(s, 12, LIST_Y + 20, SCR_W - 24, 190, 3, C_INK, C_WHITE, 3); if (tr) snprintf(t, sizeof t, "Thank you. It starts when %s has said yes too. Keep the game closed until then.", u->with); else snprintf(t, sizeof t, "Undoing... do not turn off your Miyoo.");
        wrapped(s, F.s20b, 28, LIST_Y + 40, SCR_W - 56, t, C_INK, 0); ui_hints(s, "A|OK"); return;
    }
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 78, 3, C_INK, 0xfff4c8, 3); icon_cart(s, 24, LIST_Y + 15, 3, variant_col(u->v));
    if (tr) snprintf(t, sizeof t, "Miychat's owner is undoing your trade with %s.", u->with); else snprintf(t, sizeof t, "Miychat's owner is undoing your %s.", dep ? "deposit" : "withdrawal");
    wrapped(s, F.s20b, 88, LIST_Y + 8, SCR_W - 116, t, C_INK, 0); int y = LIST_Y + 92;
    for (int k = 0; k < 2; k++) {
        const char *h = k ? u->got : u->gone; if (!h[0]) continue; mon_desc(h, d, sizeof d); gfx_box(s, 12, y, SCR_W - 24, 62, 3, C_INK, C_PANEL, 3); mon_icon(s, 22, y + 7, 48, hex_dex(h));
        text_draw(s, F.s20b, 82, y + 6, d, C_INK); if (k) snprintf(t, sizeof t, "comes back into Pokemon %s", g); else if (tr) snprintf(t, sizeof t, "leaves Pokemon %s", g); else snprintf(t, sizeof t, "goes back from Pokemon %s into your bank", g); text_draw(s, F.s16, 82, y + 34, t, k ? 0x1f8a2c : C_SUB); y += 72;
    }
    if (tr && (!u->got[0] || !u->gone[0])) { text_draw(s, F.s16, 18, y, u->got[0] ? "What you received leaves your bank." : "Your own one comes back into your bank.", C_INK); }
    tr_button(s, LIST_Y + 278, "Next", C_GREEN, g_usel == 0, 1); tr_button(s, LIST_Y + 328, "Later", 0x9fd3f5, g_usel == 1, 1); ui_hints(s, "A|Choose;Up/Down|Move;B|Later");
}
static const Screen scr_tr_undo = { "trade_undo", un_enter, un_draw, un_key, NULL };
static void un_event(const char *t, const J *ev) {
    const Undo *u = un_find(g_uid); int mine = app_top() == &scr_tr_undo && g_upage == 2;
    if (!strcmp(t, "trade_revert")) {
        const char *tid = j_str(ev, "tid", ""); Undo *n = un_find(tid); int later = n ? n->later : 0; if (!n) { if (g_nun >= 4) return; n = &g_un[g_nun++]; } memset(n, 0, sizeof *n); n->later = later;
#define UF(f, k) snprintf(n->f, sizeof n->f, "%s", j_str(ev, k, ""))
        UF(tid, "tid"); UF(kind, "kind"); UF(with, "with"); UF(v, "game"); UF(gone, "gone"); UF(got, "got");
#undef UF
        trade_maybe(); return;
    }
    if (!strcmp(t, "trade_revert_end")) { const char *tid = j_str(ev, "tid", ""); int cur = !strcmp(tid, g_uid); un_drop(tid); if (cur && mine) { g_ures[0] = 0; app_pop(); } else app_dirty(); return; }
    if (!mine || !u) return;
    int dep = !strcmp(u->kind, "deposit"); const char *r = j_str(ev, "reason", ""), *st = j_str(ev, "state", "");
    if (!strcmp(t, "bank_status") && !strcmp(st, "written")) { char x[200]; snprintf(x, sizeof x, dep ? "%s is back in Pokemon %.*s. Start the game and choose CONTINUE. Do not load an older save state." : "%s is back in your bank. Start Pokemon %.*s with CONTINUE. Do not load an older save state.", sp_name(mon_species(dep ? u->got : u->gone)), (int)strcspn(variant_label(u->v), " "), variant_label(u->v)); un_result("Move undone", x); }
    else if (!strcmp(t, "bank_error") || !strcmp(t, "trade_error") || (!strcmp(t, "bank_status") && !strcmp(st, "failed"))) un_result("Move not undone", !strcmp(r, "changed") ? "That Pokemon is not in your save any more, so this cannot be undone in the game. Nothing was changed." : reason_text(r));
}
static int un_show(void) { for (int i = 0; i < g_nun; i++) if (!g_un[i].later) { snprintf(g_uid, sizeof g_uid, "%s", g_un[i].tid); g_ures[0] = 0; app_push(&scr_tr_undo, NULL); return 1; } return 0; }

/* ---------- a question or a message about one Pokemon (server/monsafe.py): lost = missing from the save, cut = a bank move that was cut off ---------- */
typedef struct { char tid[24], kind[12], mon[120], game[12], head[120], text[260]; int later; } Note;
static Note g_no[6]; static int g_nno, g_npage; static char g_nid[24], g_nres[200];          /* page 0 the question, 1 waiting for the answer, 2 the result */
static Note *no_find(const char *tid) { for (int i = 0; i < g_nno; i++) if (!strcmp(g_no[i].tid, tid)) return &g_no[i]; return NULL; }
static void no_drop(const char *tid) { Note *n = no_find(tid); if (n) *n = g_no[--g_nno]; }
static void no_enter(void *a) { (void)a; g_npage = g_qsel = 0; }
static void no_answer(const Note *n, int yes) {
    char l[90], e[48]; j_escape(e, sizeof e, n->tid); snprintf(l, sizeof l, "{\"t\":\"trade_note_ok\",\"tid\":\"%s\",\"yes\":%s}", e, yes ? "true" : "false");
    if (ipc_send(l)) { g_npage = 2; snprintf(g_nres, sizeof g_nres, "Cannot reach the message helper."); }
}
static void no_key(int b) {
    Note *n = no_find(g_nid); if (b == B_MENU) { app_quit(); return; }
    if (!n || g_npage) { if (b == B_A || b == B_B) { if (n) n->later = 1; app_pop(); } return; }
    if (!strcmp(n->kind, "lost")) {
        if (b == B_UP || b == B_DOWN) g_qsel = !g_qsel; else if (b == B_B) { n->later = 1; app_pop(); }
        else if (b == B_A && !g_qsel) { g_npage = 1; no_answer(n, 1); }
        else if (b == B_A) { no_answer(n, 0); if (g_npage != 2) { n->later = 1; app_pop(); } }
    } else if (b == B_A || b == B_B) { no_answer(n, 1); n->later = 1; app_pop(); }
}
static void no_draw(SDL_Surface *s) {
    const Note *n = no_find(g_nid); char d[60], t[260], g[16]; ui_background(s);
    if (g_npage || !n) { ui_title(s, g_npage == 1 ? "Get it back" : "Pokemon", ""); gfx_box(s, 12, LIST_Y + 20, SCR_W - 24, 150, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, LIST_Y + 40, SCR_W - 56, g_npage == 1 ? "One moment..." : g_npage == 2 ? g_nres : "This is in order again.", C_INK, 0); ui_hints(s, "A|OK"); return; }
    int lost = !strcmp(n->kind, "lost"); snprintf(g, sizeof g, "%.*s", (int)strcspn(variant_label(n->game), " "), variant_label(n->game));
    ui_title(s, lost ? "Is this one missing?" : "Pokemon Bank", variant_label(n->game)); mon_desc(n->mon, d, sizeof d);
    gfx_box(s, 12, LIST_Y, SCR_W - 24, 96, 3, C_INK, C_PANEL, 3); mon_icon(s, 24, LIST_Y + 16, 64, hex_dex(n->mon)); text_draw(s, F.s24b, 100, LIST_Y + 12, d, C_INK);
    text_draw(s, F.s16, 100, LIST_Y + 52, lost ? n->head : "In your bank, ready to use.", lost ? C_SUB : 0x1f8a2c);
    if (lost) snprintf(t, sizeof t, "It is not in your Pokemon %s save any more. Did you load an older save?", g); else snprintf(t, sizeof t, "%s", n->head);
    const char *b = lost ? "Getting it back puts it into your bank. Your save is not changed, so nothing you played is lost." : n->text; char ln[6][256]; int lh = font_height(F.s20b) + 4, c = text_wrap(F.s20b, t, SCR_W - 56, ln, 6);
    gfx_box(s, 12, LIST_Y + 108, SCR_W - 24, 158, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, LIST_Y + 116, SCR_W - 56, t, C_INK, 0); wrapped(s, F.s16, 28, LIST_Y + 122 + c * lh, SCR_W - 56, b, C_INK, 0);
    tr_button(s, LIST_Y + 278, lost ? "Get it back" : "OK", C_GREEN, g_qsel == 0, 1); if (lost) tr_button(s, LIST_Y + 328, "I released or traded it", 0x9fd3f5, g_qsel == 1, 1);
    ui_hints(s, lost ? "A|Choose;Up/Down|Move;B|Later" : "A|OK");
}
static const Screen scr_tr_note = { "trade_note", no_enter, no_draw, no_key, NULL };
static int no_show(void) {
    for (int i = g_nno - 1; i >= 0; i--) if (!g_no[i].later) { snprintf(g_nid, sizeof g_nid, "%s", g_no[i].tid); app_push(&scr_tr_note, NULL); return 1; }
    return 0;
}
static void no_event(const char *t, const J *ev) {
    const char *tid = j_str(ev, "tid", "");
    if (!strcmp(t, "trade_note_end")) { int mine = app_top() == &scr_tr_note && !strcmp(tid, g_nid); Note *n = no_find(tid); if (mine && g_npage == 1 && n) { snprintf(g_nres, sizeof g_nres, "%s is in your bank now. You can withdraw it or trade it.", sp_name(mon_species(n->mon))); g_npage = 2; } no_drop(tid); app_dirty(); return; }
    Note *n = no_find(tid); if (n) return; if (g_nno >= 6) return; n = &g_no[g_nno++]; memset(n, 0, sizeof *n);
#define NF(f) snprintf(n->f, sizeof n->f, "%s", j_str(ev, #f, ""))
    NF(tid); NF(kind); NF(mon); NF(game); NF(head); NF(text);
#undef NF
    trade_maybe();
}

/* ---------- shared with the Pokemon Bank (scr_bank.c), see pkm.h ---------- */
void pk_button(SDL_Surface *s, int y, const char *label, uint32_t bg, int sel) { tr_button(s, y, label, bg, sel, 1); }
void pk_cart(SDL_Surface *s, int x, int y, int px, const char *v, int off) { icon_cart(s, x, y, px, off ? 0xc9d6df : variant_col(v)); }
const char *pk_label(const char *v) { return variant_label(v); }
int pk_vgen(const char *v) { return variant_gen(v); }
const char *pk_fit(const char *hex, int gen) { return fit_reason(hex, gen); }
int pk_dex(const char *hex) { return hex_dex(hex); }
int pk_level(const char *hex) { return mon_level(hex); }
int pk_gen(const char *hex) { return mon_gen(hex); }
const char *pk_name(const char *hex) { return sp_name(mon_species(hex)); }
const char *pk_item(const char *hex) { return mon_item(hex) ? g2n_item(mon_item(hex)) : ""; }
const char *pk_reason(const char *r) { return reason_text(r); }
void pk_games_req(void) { g_tid[0] = 0; g_peer[0] = 0; g_peer_gens = 0; games_req(); }
int pk_games(const TGame **g) { *g = g_g; return g_gloaded ? g_ng : -1; }
void pk_mons_req(const char *v) { g_tid[0] = 0; g_peer_gens = 0; snprintf(g_v, sizeof g_v, "%s", v); mo_enter(NULL); }
int pk_mons(const TMon **m) { *m = g_m; return g_mloaded ? g_nm : -1; }
void pk_backups(const char *v) { snprintf(g_v, sizeof g_v, "%s", v); app_push(&scr_tr_bk, NULL); }

/* ---------- entry points ---------- */
void trade_open(const char *peer) {
    snprintf(g_peer, sizeof g_peer, "%s", peer); g_tid[0] = 0; g_gloaded = 0; g_peer_gens = 0;
    char l[120], e[60]; j_escape(e, sizeof e, peer); snprintf(l, sizeof l, "{\"t\":\"trade_peer\",\"who\":\"%s\"}", e); ipc_send(l);          /* which generations can the friend take? */
    app_push(&scr_tr_games, NULL);
}

static int interruptible(void) {
    const Screen *t = app_top();
    if (!t || chat_quiet || !M.msgd_up || !strcmp(M.state, "not_logged_in") || !strncmp(t->name, "bank_", 5)) return 0;
    return !(t == &scr_kbd || t == &scr_login || t == &scr_signup || t == &scr_reset || t == &scr_nohelper || t == &scr_update || t == &scr_offer || t == &scr_invite || t == &scr_note ||
             t == &scr_dest || t == &scr_clash || t == &scr_xfer || t == &scr_browse || t == &scr_tr_in || t == &scr_tr_agree || t == &scr_tr_status || t == &scr_tr_msg ||
             t == &scr_tr_games || t == &scr_tr_mons || t == &scr_tr_review || t == &scr_tr_bk || t == &scr_tr_rs || t == &scr_tr_anim || t == &scr_tr_notice || t == &scr_tr_save || t == &scr_tr_old || t == &scr_tr_undo || t == &scr_tr_note || t == &scr_tr_rsdone || t == &scr_tr_where);
}
void trade_maybe(void) {
    if (!interruptible() || pk_old_show() || un_show() || no_show()) return;
    for (int i = 0; i < g_nt; i++) {
        Tr *t = &g_t[i]; if (t->later) continue;
        if (t->state == TS_OFFER_IN) { snprintf(g_cur, sizeof g_cur, "%s", t->tid); app_push(&scr_tr_in, NULL); return; }
        if (t->state == TS_COUNTER_IN) { snprintf(g_cur, sizeof g_cur, "%s", t->tid); app_push(&scr_tr_agree, NULL); return; }
    }
}
static void show_status(Tr *t) {                                                       /* progress screens take over from the question screens, but never from the keyboard etc. */
    snprintf(g_cur, sizeof g_cur, "%s", t->tid); if (app_top() == &scr_tr_save || app_top() == &scr_tr_where) app_pop();
    const Screen *top = app_top();
    if (top == &scr_tr_anim) { if (t->state == TS_FAILED) app_replace(&scr_tr_status, NULL); else app_dirty(); }
    else if (top == &scr_tr_status) app_dirty(); else if (top == &scr_tr_in || top == &scr_tr_agree || top == &scr_tr_msg) app_replace(&scr_tr_status, NULL); else if (interruptible()) app_push(&scr_tr_status, NULL);
}
void trade_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "trade_note") || !strcmp(t, "trade_note_end")) { no_event(t, ev); return; }
    if (!strcmp(t, "trade_error") && app_top() == &scr_tr_note && g_npage == 1) { snprintf(g_nres, sizeof g_nres, "%s", reason_text(j_str(ev, "reason", ""))); g_npage = 2; app_dirty(); return; }
    if (!strcmp(t, "trade_revert") || !strcmp(t, "trade_revert_end") || (app_top() == &scr_tr_undo && (!strncmp(t, "bank_", 5) || !strcmp(t, "trade_error")))) { un_event(t, ev); return; }
    if (strncmp(t, "trade_", 6)) { if (!strcmp(t, "status") || !strcmp(t, "auth_ok") || !strcmp(t, "friends")) trade_maybe(); return; }
    const char *tid = j_str(ev, "tid", "");
    if (!strcmp(t, "trade_old")) {
        Old *o = old_find(j_str(ev, "id", "")); if (!o) { if (g_nold >= 4) return; o = &g_old[g_nold++]; } memset(o, 0, sizeof *o);
#define OF(f, k) snprintf(o->f, sizeof o->f, "%s", j_str(ev, k, ""))
        OF(id, "id"); OF(v, "v"); OF(kind, "kind"); OF(gone, "gone"); OF(got, "got"); OF(who, "who");
#undef OF
        o->moves = (int)j_int(ev, "moves", 1); o->keep = j_bool(ev, "keep", 0); trade_maybe(); return;
    }
    if (!strcmp(t, "trade_old_done")) {
        const char *r = j_str(ev, "reason", ""); int put = !strcmp(j_str(ev, "how", ""), "put"), mine = app_top() == &scr_tr_old; if (!r[0] || !strcmp(r, "gone")) old_drop(j_str(ev, "id", "")); if (!mine) return;
        if (!r[0] || !strcmp(r, "gone")) app_pop();
        msg_open(!r[0] ? "In order again" : "Older save loaded", r[0] ? !strcmp(r, "full") ? "Your bank is full, so it cannot go back there. Put the save back instead, or make room first." : !strcmp(r, "offline") ? "You are not connected. The bank can only be corrected when you are online." : reason_text(r) : put ? "The right save is back. Start the game and choose CONTINUE. Do not load an older save state." : "You keep this save, and your bank is corrected.", 0); return;
    }
    if (!strcmp(t, "trade_games")) {
        g_ng = 0; for (const J *c = j_get(ev, "games") ? j_get(ev, "games")->child : NULL; c && g_ng < MAXG; c = c->next) {
            TGame *g = &g_g[g_ng++]; snprintf(g->v, sizeof g->v, "%s", j_str(c, "v", "")); snprintf(g->game, sizeof g->game, "%s", j_str(c, "game", "")); snprintf(g->lang, sizeof g->lang, "%s", j_str(c, "lang", "en")); g->save = j_bool(c, "save", 0);
            g->gen = (int)j_int(c, "gen", variant_gen(g->v)); g->party = (int)j_int(c, "party", 0); g->boxes = (int)j_int(c, "boxes", 0);
        }
        if (g_gsel > g_ng) g_gsel = 0;
        g_gloaded = 1; if (app_top() == &scr_tr_where && cur()) wh_init(cur()); app_dirty();
    } else if (!strcmp(t, "trade_backups")) {
        g_nbk = 0; for (const J *c = j_get(ev, "items") ? j_get(ev, "items")->child : NULL; c && g_nbk < 10; c = c->next) {
            TBk *k = &g_bk[g_nbk++]; snprintf(k->f, sizeof k->f, "%s", j_str(c, "f", "")); snprintf(k->when, sizeof k->when, "%s", j_str(c, "when", "")); k->party = (int)j_int(c, "party", 0); k->boxes = (int)j_int(c, "boxes", 0); k->ok = j_bool(c, "ok", 0); snprintf(k->bank, sizeof k->bank, "%s", j_str(c, "bank", ""));
        }
        g_bloaded = 1; if (g_bsel >= g_nbk) g_bsel = 0; app_dirty();
    } else if (!strcmp(t, "trade_restored")) {
        if (app_top() == &scr_tr_rs) app_pop();
        rs_plan(ev); bk_req(); if (g_nrp) app_push(&scr_tr_rsdone, NULL);
        else msg_open("Save restored", g_rpok ? "Start the game and choose CONTINUE. The save you replaced is kept in Saves/Trade backups." : "Start the game and choose CONTINUE. If a Pokemon is missing, Miychat asks you about it when you are online. The save you replaced is kept in Saves/Trade backups.", 0);
    } else if (!strcmp(t, "trade_restore_plan")) {
        if (app_top() == &scr_tr_rs && g_nbk && !strcmp(j_str(ev, "f", ""), g_bk[g_bsel].f)) { int w = rs_warn(); rs_plan(ev); if (!w && rs_warn()) g_qsel = 0; app_dirty(); }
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
        if (!strcmp(r, "friend_old")) { if (app_top() == &scr_tr_status || app_top() == &scr_tr_msg || app_top() == &scr_tr_review || app_top() == &scr_tr_mons || !strcmp(app_top()->name, "bank_pick")) { trade_pop_to_start(); msg_open("Cannot trade yet", who, 0); } return; }
        Tr *x = tid[0] ? tr_find(tid) : NULL; int back = x && x->state == TS_WAITOK;                                   /* the confirm was refused: back to the confirm screen, to choose another place */
        if (back) { x->state = TS_COUNTER_IN; if (!strcmp(r, "bank_full")) x->put[0] = 0; if (app_top() == &scr_tr_status && !strcmp(g_cur, tid)) app_replace(&scr_tr_agree, NULL); }
        if (app_top() == &scr_tr_msg || app_top() == &scr_tr_bk || app_top() == &scr_tr_rs || app_top() == &scr_tr_notice || app_top() == &scr_tr_games || app_top() == &scr_tr_mons || app_top() == &scr_tr_review || app_top() == &scr_tr_status || app_top() == &scr_tr_in || app_top() == &scr_tr_agree)
            { if (!strcmp(r, "old_save") && pk_old_show()) return; msg_open("Trade Pokemon", reason_text(r), 0); }
    } else if (!strcmp(t, "trade_offered")) {
        Tr *x = tr_add(tid); x->state = TS_SENT; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "to", "")); snprintf(x->mine_name, sizeof x->mine_name, "%s", g_sent_name);
        if (g_msg_wait) { x->bank = g_bank; x->saved = !g_bank; snprintf(x->v, sizeof x->v, "%s", g_bank ? g_bgame : g_v); }
        if (app_top() == &scr_tr_msg && g_msg_wait) { snprintf(g_cur, sizeof g_cur, "%s", tid); app_replace(&scr_tr_status, NULL); }
    } else if (!strcmp(t, "trade_offer")) {
        Tr *x = tr_add(tid); x->state = TS_OFFER_IN; x->later = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "from", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "mon", "")); snprintf(x->game, sizeof x->game, "%s", j_str(ev, "game", "red")); x->tbank = !strcmp(j_str(ev, "src", ""), "bank"); snprintf(x->lang, sizeof x->lang, "%s", j_str(ev, "lang", ""));
        trade_maybe();
    } else if (!strcmp(t, "trade_counter")) {
        Tr *x = tr_add(tid); x->state = TS_COUNTER_IN; x->later = 0; x->peer_ok = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "by", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "mon", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "own", ""));
        x->bank = !strcmp(j_str(ev, "from", ""), "bank"); if (j_str(ev, "own_game", "")[0]) snprintf(x->v, sizeof x->v, "%s", j_str(ev, "own_game", "")); snprintf(x->lang, sizeof x->lang, "%s", j_str(ev, "lang", "")); g_gloaded = 0;
        if (app_top() == &scr_tr_status && !strcmp(g_cur, tid)) { app_replace(&scr_tr_agree, NULL); } else trade_maybe();
    } else if (!strcmp(t, "trade_review")) {                                           /* the answering side's final confirm screen */
        Tr *x = tr_add(tid); x->state = TS_COUNTER_IN; x->later = 0; x->answering = 1; x->peer_ok = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "with", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "mine", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "theirs", ""));
        x->bank = !strcmp(j_str(ev, "from", ""), "bank"); snprintf(x->v, sizeof x->v, "%s", j_str(ev, "game", "")); snprintf(x->lang, sizeof x->lang, "%s", j_str(ev, "lang", "")); g_gloaded = 0;
        if (app_top() == &scr_tr_status && !strcmp(g_cur, tid)) { app_replace(&scr_tr_agree, NULL); } else trade_maybe();
    } else if (!strcmp(t, "trade_reverted")) {                                          /* the game put the old save back; msgd wrote the traded one again */
        int bk = !strcmp(j_str(ev, "kind", ""), "bank"); msg_open(bk ? "Save put right" : "Trade restored", bk ? "The game put your old save back after a bank move, so Miychat put the right one back. Do not load an older save state." : "The game put your old save back after the trade, so Miychat put the traded Pokemon back. Do not load an older save state.", 0);
    } else if (!strcmp(t, "trade_await")) {                                             /* our confirm is in; the other one still has to */
        Tr *x = tr_find(tid); if (!x) return; if (x->state == TS_COUNTER_IN || x->state == TS_SENT || x->state == TS_WAITOK) { x->state = TS_WAITOK; show_status(x); }
    } else if (!strcmp(t, "trade_confirmed")) {                                         /* the other one confirmed first */
        Tr *x = tr_find(tid); if (!x) return; x->peer_ok = 1; app_dirty();
    } else if (!strcmp(t, "trade_prepare")) {
        Tr *x = tr_add(tid); x->state = TS_PREP; x->other_blocked = 0; snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "with", "")); snprintf(x->mine, sizeof x->mine, "%s", j_str(ev, "mine", "")); snprintf(x->theirs, sizeof x->theirs, "%s", j_str(ev, "theirs", ""));
        x->bank = !strcmp(j_str(ev, "from", ""), "bank"); x->nosave = x->bank && !strcmp(j_str(ev, "put", ""), "bank"); x->rev = j_bool(ev, "revert", 0); show_status(x);
    } else if (!strcmp(t, "trade_status")) {
        Tr *x = tr_find(tid); if (!x) return; const char *st = j_str(ev, "state", "");
        if (!strcmp(st, "ready")) { x->state = TS_READY; x->dest = !strcmp(j_str(ev, "dest", "box"), "party") ? 1 : !strcmp(j_str(ev, "dest", ""), "bank") ? 2 : 0; x->full = (int)j_int(ev, "full", 0); }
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
