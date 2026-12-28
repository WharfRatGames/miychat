/* Pokemon Bank: up to 100 Pokemon per user, kept on the server. Opened from your own profile. msgd moves them in and out of the save files
 * (msgd/src/bank.h); these screens only drive it. Layouts, texts and both scenes: mockups/bank.html. */
#include "app.h"
#include "ipc.h"
#include "mon.h"
#include "pkm.h"
#include "anim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LY (TITLE_H + 12)
#define BMAX 128
#define PER 20
typedef struct { char id[20], mon[112], game[10], lang[6], state[6], to[10], tid[32], with[24]; int settle, open; long long ts, ends; } BItem;
static BItem g_b[BMAX], g_nb[BMAX]; static int g_nn;                    /* g_nb: a refresh fills this one and replaces g_b when it is complete */
static int g_n, g_total, g_max = 100, g_load, g_sel, g_list, g_last;          /* g_load 0 = asking, 1 = here, -1 = the server has no bank; g_last: show the newest one after a deposit */

/* the move the screens are about */
enum { MV_ASK, MV_RUN, MV_FAIL };
static struct { int in, dex, lv, dest, st, ack, full; char name[24], nick[16], v[10], op[20], id[20]; Uint32 last; F32 t; } g_mv;
static int g_gs, g_ns, g_ms, g_mt, g_cs, g_ss, g_dest = 1;
static TMon g_pick; static char g_mtitle[40], g_mtext[300];

static const Screen scr_games, scr_notice, scr_mons, scr_confirm, scr_move, scr_done, scr_lock, scr_settle, scr_msg, scr_trlock;
static int online(void) { return M.msgd_up && !strcmp(M.state, "connected"); }
static void ask_list(int from) { char l[60]; if (!online()) return; snprintf(l, sizeof l, "{\"t\":\"bank_list\",\"from\":%d}", from); ipc_send(l); }
static void msg(const char *title, const char *text, int replace) { snprintf(g_mtitle, sizeof g_mtitle, "%s", title); snprintf(g_mtext, sizeof g_mtext, "%s", text); if (replace) app_replace(&scr_msg, NULL); else app_push(&scr_msg, NULL); }

static const char *reason(const char *r) {
    static const struct { const char *k, *t; } T[] = {
        { "full", "Your bank holds 100 Pokemon, and all 100 places are in use. Withdraw one first, then deposit this one." },
        { "cannot_offer", "This one has to stay. A game needs at least one Pokemon in the party, so put another one in your party first." },
        { "game_running", "The game is still open. Save inside the game, quit it, then try again. Nothing was changed." },
        { "changed", "Your save changed since you picked it. Pick it again. Nothing was changed." },
        { "language", "It comes from a game in another language and cannot go into this one. Nothing was changed." },
        { "offline", "The connection dropped before anything was moved. Your Pokemon is where it was. Try again when you are online." },
        { "busy", "Another move or trade is still finishing. Try again in a moment." }, { "moving", "This one is still moving. Its move has to finish first." },
        { "not_there", "That Pokemon is not in your bank any more." }, { "cancelled", "That move was cancelled. Nothing was changed." }, { "slow_down", "That was a lot of moves at once. Wait a minute, then try again." },
        { "write_failed", "Could not write to the SD card. Nothing was moved. Check that the card is not full." },
        { "bad_pokemon", "That Pokemon looks damaged and was left where it is." },
        { "unsure", "The save could not be read back, so Miychat cannot tell where this Pokemon is. The one in your bank can be used right away. If it is in your game too, one is a copy." } };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(T[i].k, r)) return T[i].t;
    return pk_reason(r);
}

/* ---------- drawing bits ---------- */
static void nick_of(const char *hex, char *out, int cap) {          /* the nickname inside the data, "" when it is just the species name */
    int o = pk_gen(hex) == 2 ? 86 : 88, n = 0; out[0] = 0;
    for (int i = 0; i < 11 && n < cap - 1; i++) {
        unsigned c = 0; if ((int)strlen(hex) < o + 2 * i + 2 || sscanf(hex + o + 2 * i, "%2x", &c) != 1 || c == 0x50) break;
        out[n++] = c >= 0x80 && c <= 0x99 ? 'A' + c - 0x80 : c >= 0xA0 && c <= 0xB9 ? 'a' + c - 0xA0 : c >= 0xF6 ? '0' + c - 0xF6 : c == 0xE3 ? '-' : c == 0xE8 ? '.' : c == 0xE0 ? '\'' : ' ';
    }
    out[n] = 0; if (!strcmp(out, pk_name(hex))) out[0] = 0;
}
static void title_of(const char *hex, char *out, int cap) { snprintf(out, cap, "%s  L%d", pk_name(hex), pk_level(hex)); }
static const char *short_label(const char *v, char out[16]) { const char *l = pk_label(v); snprintf(out, 16, "%.*s", (int)strcspn(l, " "), l); return out; }
static void desc(const BItem *b, char *out, int cap) {
    char nk[16]; nick_of(b->mon, nk, sizeof nk); int o = snprintf(out, cap, "Gen %d", pk_gen(b->mon));
    if (nk[0] && o < cap) o += snprintf(out + o, cap - o, " - \"%s\"", nk);
    if (pk_item(b->mon)[0] && o < cap) snprintf(out + o, cap - o, " - holding %s", pk_item(b->mon));
}
static void icon(SDL_Surface *s, int x, int y, int sz, const BItem *b) { int d = pk_dex(b->mon); if (strcmp(b->state, "held")) mon_flat(s, x, y, sz, d, 0x9aa7b4); else mon_icon(s, x, y, sz, d); }
static void card(SDL_Surface *s, int dex, int off, const char *t, const char *l2, const char *l3) {
    char f[100]; gfx_box(s, 12, LY, SCR_W - 24, 100, 3, C_INK, C_PANEL, 3); if (off) mon_flat(s, 22, LY + 16, 64, dex, 0x9aa7b4); else mon_icon(s, 22, LY + 16, 64, dex); mon_type_tag(s, SCR_W - 24, LY + 10, dex);
    text_draw(s, F.s24b, 100, LY + 8, t, C_INK); ui_fit(F.s16, l2, 510, f, sizeof f); text_draw(s, F.s16, 100, LY + 44, f, C_SUB); ui_fit(F.s16, l3, 510, f, sizeof f); text_draw(s, F.s16, 100, LY + 68, f, C_SUB);
}
static void house(SDL_Surface *s, int x, int y, int p) {
    static const char *const g[] = { ".......kk.......", ".....kkrrkk.....", "...kkrrrrrrkk...", ".kkrrrrrrrrrrkk.", "krrrrrrrrrrrrrrk", "kkkkkkkkkkkkkkkk", ".kwwwwwwwwwwwwk.", ".kwbbwwkkwwbbwk.", ".kwbbwkyykwbbwk.", ".kwwwwkyykwwwwk.", ".kwwwwkyykwwwwk.", "kkkkkkkkkkkkkkkk" };
    for (int r = 0; r < 12; r++) for (int c = 0; c < 16; c++) { char k = g[r][c]; if (k != '.') gfx_rect(s, x + c * p, y + r * p, p, p, k == 'k' ? C_INK : k == 'r' ? C_RED : k == 'w' ? 0xffffff : k == 'b' ? C_BLUE : 0xffdf4d); }
}

/* ---------- 1. the bank ---------- */
static int g_picking; static char g_pk_peer[24]; static void (*g_pk_cb)(const char *, const char *, const char *, const char *);          /* the same screen, used to choose one for a trade */
static int in_trade(const BItem *b) { return !strcmp(b->to, "trade") && strcmp(b->state, "held"); }
static const struct { const char *n; uint32_t a, b; } WALL[5] = { { "Forest", 0xe4f6dc, 0xd3eec8 }, { "Sea", 0xdceffc, 0xc8e4f8 }, { "Volcano", 0xfde6d8, 0xfad6c2 }, { "Cave", 0xebe4f4, 0xddd2ec }, { "Desert", 0xfff6d2, 0xfdedb4 } };
static void bk_enter(void *arg) { (void)arg; g_picking = 0; if (g_load < 1) g_load = 0; ask_list(0); }
static void start(int in) { g_mv.in = in; g_gs = 0; pk_games_req(); app_push(&scr_games, NULL); }
static void bk_key(int b) {
    if (b == B_B) { app_pop(); return; } if (b == B_MENU) { app_quit(); return; }
    if (g_load != 1 || !online()) return;
    if (g_picking && (b == B_X || !g_n)) return;
    if (b == B_X || (b == B_A && !g_n)) { if (g_total >= g_max) msg("Bank full", reason("full"), 0); else start(1); return; }
    if (b == B_Y && g_n) { g_list = !g_list; if (g_list && g_sel >= g_n) g_sel = g_n - 1; return; }
    if (!g_n) return;
    if (g_list) {
        if (b == B_UP) g_sel = g_sel > 0 ? g_sel - 1 : g_n - 1; else if (b == B_DOWN) g_sel = g_sel < g_n - 1 ? g_sel + 1 : 0;
        else if (b == B_L) g_sel = g_sel > 5 ? g_sel - 5 : 0; else if (b == B_R) g_sel = g_sel + 5 < g_n ? g_sel + 5 : g_n - 1;
    } else {
        int d = b == B_LEFT ? -1 : b == B_RIGHT ? 1 : b == B_UP ? -4 : b == B_DOWN ? 4 : 0;
        if (d) g_sel = (g_sel + d + 100) % 100; else if (b == B_L) g_sel = (g_sel / PER + 4) % 5 * PER; else if (b == B_R) g_sel = (g_sel / PER + 1) % 5 * PER;
    }
    if (b == B_A && g_sel < g_n) { const BItem *i = &g_b[g_sel]; if (in_trade(i)) app_push(&scr_trlock, NULL); else if (!strcmp(i->state, "held")) { if (g_picking) g_pk_cb(i->id, i->mon, i->game, i->lang); else start(0); } else app_push(i->settle ? &scr_settle : &scr_lock, NULL); }
}
static void bk_draw(SDL_Surface *s) {
    char t[100], f[100]; ui_background(s); snprintf(t, sizeof t, "%d / %d", g_total, g_max); if (g_picking) snprintf(t, sizeof t, "for %s", g_pk_peer); ui_title(s, g_picking ? "From my bank" : "Pokemon Bank", g_picking || (g_load == 1 && online()) ? t : "");
    if (g_load != 1 || !online()) {
        gfx_box(s, 12, LY + 20, SCR_W - 24, 130, 3, C_INK, C_WHITE, 3);
        wrapped(s, F.s20b, 28, LY + 38, SCR_W - 56, g_load < 0 ? "The bank is not open yet: the server needs an update first. Try again later." : online() ? "Opening your bank..." : "Not connected. Your Pokemon are safe in the bank. It opens when you are online.", C_INK, 0); ui_hints(s, "B|Back"); return;
    }
    if (!g_n) {
        gfx_box(s, 12, LY + 6, SCR_W - 24, 250, 3, C_INK, C_PANEL, 3); house(s, 272, LY + 30, 6); centered(s, F.s24b, LY + 124, "Your bank is empty", C_INK);
        centered(s, F.s16, LY + 170, "Move a Pokemon out of a game and keep it here,", C_SUB); centered(s, F.s16, LY + 194, "then put it into another game later.", C_SUB); if (g_picking) { ui_hints(s, "B|Back"); return; } pk_button(s, LY + 280, "Deposit a Pokemon", C_GREEN, 1); ui_hints(s, "A|Deposit;B|Back"); return;
    }
    const BItem *m = g_sel < g_n ? &g_b[g_sel] : NULL; int held = m && !strcmp(m->state, "held");
    if (!g_list) {
        int bx = g_sel / PER;
        for (int i = 0; i < 5; i++) { int on = i == bx; gfx_box(s, 12 + i * 124, 50, 120, 30, 3, C_INK, on ? C_SELBAR : C_PANEL, 0); text_draw(s, on ? F.s16b : F.s16, 72 + i * 124 - text_width(on ? F.s16b : F.s16, WALL[i].n) / 2, 50 + (30 - font_height(F.s16)) / 2, WALL[i].n, on ? C_WHITE : C_INK); }
        gfx_box(s, 12, 86, SCR_W - 24, 266, 3, C_INK, C_PANEL, 3);
        for (int i = 0; i < PER; i++) {
            int x = 15 + (i % 4) * 305 / 2, x1 = 15 + (i % 4 + 1) * 305 / 2, y = 89 + i / 4 * 52, k = bx * PER + i, on = k == g_sel; gfx_rect(s, x, y, x1 - x, 52, on ? C_SELBAR : (i + i / 4) % 2 ? WALL[bx].b : WALL[bx].a);
            if (k >= g_n) continue;
            const BItem *e = &g_b[k]; int ok = !strcmp(e->state, "held"); icon(s, x + 4, y + 6, 40, e);
            ui_text_fit(s, F.s16b, x + 47, y + 5, x1 - x - 49, pk_name(e->mon), on ? C_WHITE : ok ? C_INK : 0x7a8a98);
            if (ok) snprintf(t, sizeof t, "L%d", pk_level(e->mon)); else snprintf(t, sizeof t, in_trade(e) ? "trading" : "moving"); text_draw(s, F.s16, x + 48, y + 27, t, on ? 0xcfe6fb : ok ? C_SUB : C_RED);
        }
        gfx_box(s, 12, 362, SCR_W - 24, 66, 3, C_INK, C_WHITE, 3);
        if (m) { title_of(m->mon, t, sizeof t); text_draw(s, F.s20b, 26, 367, t, C_INK); mon_type_tag(s, SCR_W - 26, 369, pk_dex(m->mon)); char d[90], g[16]; desc(m, d, sizeof d); snprintf(t, sizeof t, "%.70s - from %s", d, short_label(m->game, g)); ui_fit(F.s16, t, 584, f, sizeof f); text_draw(s, F.s16, 26, 397, f, C_SUB); }
        else text_draw(s, F.s20, 26, 380, "Empty space", C_SUB);
    } else {
        const int RH = 62, VIS = 5; int top = g_sel - 2; if (top > g_n - VIS) top = g_n - VIS; if (top < 0) top = 0; ui_list_frame(s, 12, LY, SCR_W - 24, VIS * RH + 6);
        for (int i = 0; i < VIS && top + i < g_n; i++) {
            const BItem *e = &g_b[top + i]; int y = LY + 3 + i * RH, on = top + i == g_sel, ok = !strcmp(e->state, "held"); char g[16]; row_bg(s, 15, y, SCR_W - 30, RH, on, i < VIS - 1); icon(s, 20, y + 7, 48, e);
            title_of(e->mon, t, sizeof t); text_draw(s, F.s20b, 82, y + 6, t, on ? C_WHITE : ok ? C_INK : 0x7a8a98); desc(e, t, sizeof t); ui_fit(F.s16, t, 530, f, sizeof f); text_draw(s, F.s16, 82, y + 35, f, on ? 0xcfe6fb : C_SUB);
            if (ok) snprintf(t, sizeof t, "from %s", short_label(e->game, g)); else snprintf(t, sizeof t, in_trade(e) ? "in a trade" : "still moving"); text_draw(s, F.s16, SCR_W - 26 - text_width(F.s16, t), y + 9, t, on ? C_WHITE : ok ? C_SUB : C_RED);
        }
        snprintf(t, sizeof t, "%d of %d", g_sel + 1, g_n); centered(s, F.s20b, 386, t, C_INK);
    }
    if (g_picking) snprintf(t, sizeof t, "%sY|%s;L/R|%s;B|Back", held ? "A|Pick;" : m ? "A|Details;" : "", g_list ? "Boxes" : "List", g_list ? "Page" : "Box");
    else snprintf(t, sizeof t, "%sX|Deposit;Y|%s;L/R|%s;B|Back", held ? "A|Withdraw;" : m ? "A|Details;" : "", g_list ? "Boxes" : "List", g_list ? "Page" : "Box"); ui_hints(s, online() ? t : "B|Back");
}
const Screen scr_bank = { "bank", bk_enter, bk_draw, bk_key, NULL };
static void pi_enter(void *arg) { bk_enter(arg); g_picking = 1; }
static const Screen scr_pick = { "bank_pick", pi_enter, bk_draw, bk_key, NULL };
void pk_bank_req(void) { if (g_load < 1) g_load = 0; ask_list(0); }
int pk_bank_count(int *max) { *max = g_max; return g_load < 0 ? -2 : g_load == 1 && online() ? g_total : -1; }
void pk_bank_pick(const char *peer, void (*cb)(const char *, const char *, const char *, const char *)) { snprintf(g_pk_peer, sizeof g_pk_peer, "%s", peer); g_pk_cb = cb; app_push(&scr_pick, NULL); }
void pk_house(SDL_Surface *s, int x, int y, int px) { house(s, x, y, px); }

static void mg_enter(void *a) { (void)a; }
static void mg_key(int b) { if (b == B_MENU) app_quit(); else if (b == B_A || b == B_B) app_pop(); }
static void mg_draw(SDL_Surface *s) { ui_background(s); ui_title(s, g_mtitle, ""); gfx_box(s, 12, LY + 20, SCR_W - 24, 200, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 30, LY + 40, SCR_W - 60, g_mtext, C_INK, 0); ui_hints(s, "A|OK;B|Back"); }
static const Screen scr_msg = { "bank_msg", mg_enter, mg_draw, mg_key, NULL };

/* ---------- 2. the game ---------- */
static const BItem *item(void) { return g_sel < g_n ? &g_b[g_sel] : NULL; }
static const char *why_not(const TGame *g) {                         /* "" = this game can be used */
    if (!g->save) return "no save yet";
    if (g_mv.in) return "";
    const BItem *m = item(); if (!m) return "gone"; if (strcmp(m->lang, g->lang)) return "other language"; return pk_fit(m->mon, g->gen);
}
static void gm_enter(void *a) { (void)a; }
static void gm_key(int b) {
    const TGame *g; int n = pk_games(&g); if (b == B_B) { app_pop(); return; } if (b == B_MENU) { app_quit(); return; } if (n < 1) return;
    if (g_gs >= n) g_gs = 0;
    if (b == B_UP) g_gs = (g_gs + n - 1) % n; else if (b == B_DOWN) g_gs = (g_gs + 1) % n; else if (b == B_X) pk_backups(g[g_gs].v);
    else if (b == B_A) {
        const char *w = why_not(&g[g_gs]); char t[300]; const BItem *m = item();
        if (!g[g_gs].save) msg("No save yet", "There is no save for this game yet. Play it and save inside the game first.", 0);
        else if (w[0] && m) { char sl[16]; if (strcmp(m->lang, g[g_gs].lang)) { msg("Cannot go there", reason("language"), 0); return; }
            snprintf(t, sizeof t, "%s cannot go into Pokemon %s (%s). A Gen 1 game only takes Gen 1 Pokemon with no held item and only Gen 1 moves.", pk_name(m->mon), short_label(g[g_gs].v, sl), w); msg("Cannot go there", t, 0); }
        else { snprintf(g_mv.v, sizeof g_mv.v, "%s", g[g_gs].v); app_push(&scr_notice, NULL); }
    }
}
static void gm_draw(SDL_Surface *s) {
    const TGame *g; int n = pk_games(&g); char t[80]; const BItem *m = item(); ui_background(s);
    if (g_mv.in) snprintf(t, sizeof t, "%d / %d", g_total, g_max); else if (m) title_of(m->mon, t, sizeof t); else t[0] = 0;
    ui_title(s, g_mv.in ? "Deposit from" : "Withdraw to", t);
    if (n < 0) { centered(s, F.s20b, LY + 60, "Looking for your games...", C_INK); ui_hints(s, "B|Back"); return; }
    if (!n) { gfx_box(s, 12, LY + 10, SCR_W - 24, 150, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, LY + 28, SCR_W - 56, "No Pokemon Red, Blue, Yellow, Gold, Silver or Crystal found in Roms/GB or Roms/GBC.", C_INK, 0); ui_hints(s, "B|Back"); return; }
    if (g_gs >= n) g_gs = 0;
    const int RH = n > 4 ? 52 : 62; ui_list_frame(s, 12, LY, SCR_W - 24, n * RH + 6);
    for (int i = 0; i < n; i++) {
        int y = LY + 3 + i * RH, on = i == g_gs; const char *w = why_not(&g[i]); row_bg(s, 15, y, SCR_W - 30, RH, on, i < n - 1); pk_cart(s, 28, y + 14, 2, g[i].v, w[0] != 0);
        snprintf(t, sizeof t, "Pokemon %s", pk_label(g[i].v)); text_draw(s, F.s20b, 72, y + (RH > 55 ? 6 : 2), t, on ? C_WHITE : w[0] ? 0x7a8a98 : C_INK);
        if (!w[0]) snprintf(t, sizeof t, "Gen %d - save found", g[i].gen); else if (!g[i].save) snprintf(t, sizeof t, "Gen %d - %s", g[i].gen, w); else snprintf(t, sizeof t, "Gen %d - cannot take it: %s", g[i].gen, w);
        text_draw(s, F.s16, 72, y + (RH > 55 ? 34 : 28), t, on ? 0xcfe6fb : w[0] ? C_RED : C_SUB);
    }
    if (n < 6) wrapped(s, F.s16, 16, LY + n * RH + 14, SCR_W - 32, g_mv.in ? "Pick the game it is in now. Save inside the game and close it first." : "Close the game first. Your save is backed up before anything changes.", C_SUB, 0);
    ui_hints(s, "A|Choose;X|Backups;B|Back");
}
static const Screen scr_games = { "bank_games", gm_enter, gm_draw, gm_key, NULL };

/* ---------- 3. save in the game first ---------- */
static void nt_enter(void *a) { (void)a; g_ns = 0; }
static void nt_key(int b) {
    if (b == B_UP || b == B_DOWN) g_ns = !g_ns; else if (b == B_MENU) app_quit(); else if (b == B_B || (b == B_A && !g_ns)) app_pop();
    else if (b == B_A) { if (g_mv.in) { g_ms = g_mt = 0; pk_mons_req(g_mv.v); app_replace(&scr_mons, NULL); } else app_replace(&scr_confirm, NULL); }
}
static void nt_draw(SDL_Surface *s) { pk_notice_draw(s, g_mv.v, g_mv.in ? 1 : 2, g_ns); }
static const Screen scr_notice = { "bank_notice", nt_enter, nt_draw, nt_key, NULL };

/* ---------- 4. the Pokemon to deposit ---------- */
static void mo_enter(void *a) { (void)a; }
static void mo_key(int b) {
    const TMon *m; int n = pk_mons(&m); if (b == B_B) { app_pop(); return; } if (b == B_MENU) { app_quit(); return; } if (n < 1) return;
    if (b == B_UP) g_ms = (g_ms + n - 1) % n; else if (b == B_DOWN) g_ms = (g_ms + 1) % n; else if (b == B_L) g_ms = g_ms > 5 ? g_ms - 5 : 0; else if (b == B_R) g_ms = g_ms + 5 < n ? g_ms + 5 : n - 1;
    else if (b == B_A) {
        int party = 0; for (int i = 0; i < n; i++) party += m[i].w == 'p';
        if (m[g_ms].w == 'p' && party < 2) msg("This one has to stay", "It is the last Pokemon in your party, and the game needs at least one. Put another one in your party first.", 0);
        else if (!strcmp(m[g_ms].no, "mail")) msg("It holds Mail", pk_reason("mail"), 0);
        else { g_pick = m[g_ms]; app_push(&scr_confirm, NULL); }
    }
}
static void place(const TMon *m, char *out, int cap) { if (m->w == 'p') snprintf(out, cap, "Party"); else snprintf(out, cap, "Box %d", m->b + 1); }
static void mo_draw(SDL_Surface *s) {
    const TMon *m; int n = pk_mons(&m); char t[100], p[24]; ui_background(s); ui_title(s, "Deposit", pk_label(g_mv.v));
    if (n < 1) { centered(s, F.s20b, LY + 60, n < 0 ? "Reading your save..." : "No Pokemon in this save yet", C_INK); ui_hints(s, "B|Back"); return; }
    const int RH = 62, VIS = 5; if (g_ms >= n) g_ms = n - 1; if (g_ms < g_mt) g_mt = g_ms; if (g_ms >= g_mt + VIS) g_mt = g_ms - VIS + 1; ui_list_frame(s, 12, LY, SCR_W - 24, VIS * RH + 6);
    for (int i = 0; i < VIS && g_mt + i < n; i++) {
        const TMon *e = &m[g_mt + i]; int y = LY + 3 + i * RH, on = g_mt + i == g_ms, d = mon_dex(e->gen, e->sp); row_bg(s, 15, y, SCR_W - 30, RH, on, i < VIS - 1); mon_icon(s, 20, y + 7, 48, d); mon_type_tag(s, SCR_W - 24, y + 8, d);
        snprintf(t, sizeof t, "%s  L%d", e->name, e->lv); text_draw(s, F.s20b, 82, y + 6, t, on ? C_WHITE : C_INK); place(e, p, sizeof p);
        snprintf(t, sizeof t, "%s%s%s%s%s", p, e->nick[0] && strcmp(e->nick, e->name) ? " - " : "", strcmp(e->nick, e->name) ? e->nick : "", e->item[0] ? " - " : "", e->item); text_draw(s, F.s16, 82, y + 35, t, on ? 0xcfe6fb : C_SUB);
    }
    snprintf(t, sizeof t, "%d of %d", g_ms + 1, n); centered(s, F.s20b, 386, t, C_INK); ui_hints(s, "A|Pick;L/R|Page;B|Back");
}
static const Screen scr_mons = { "bank_mons", mo_enter, mo_draw, mo_key, NULL };

/* ---------- 5. confirm ---------- */
static void cf_enter(void *a) { (void)a; g_cs = 0; ipc_send("{\"t\":\"bank_sfx\",\"name\":\"warm\"}"); }          /* the scene's sound must start with the scene */
static void go(void) {
    char l[160]; const BItem *m = item(); g_mv.st = MV_ASK; g_mv.ack = 0; g_mv.t = 0; g_mv.op[0] = 0; g_mv.full = 0;
    if (g_mv.in) {
        g_mv.dex = mon_dex(g_pick.gen, g_pick.sp); g_mv.lv = g_pick.lv; snprintf(g_mv.name, sizeof g_mv.name, "%s", g_pick.name); g_mv.nick[0] = 0;
        snprintf(l, sizeof l, "{\"t\":\"bank_deposit\",\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", g_mv.v, g_pick.w, g_pick.b, g_pick.i);
    } else {
        if (!m) { app_pop_to(&scr_bank); return; }
        g_mv.dex = pk_dex(m->mon); g_mv.lv = pk_level(m->mon); snprintf(g_mv.name, sizeof g_mv.name, "%s", pk_name(m->mon)); nick_of(m->mon, g_mv.nick, sizeof g_mv.nick); g_mv.dest = g_dest;
        snprintf(l, sizeof l, "{\"t\":\"bank_withdraw\",\"id\":\"%s\",\"v\":\"%s\",\"dest\":\"%s\"}", m->id, g_mv.v, g_dest ? "party" : "box");
    }
    if (!online()) { msg("Not connected", reason("offline"), 0); return; }
    if (ipc_send(l)) { msg("Pokemon Bank", "Cannot reach the message helper.", 0); return; }
    app_replace(&scr_move, NULL);
}
static void cf_key(int b) {
    if (b == B_UP || b == B_DOWN) g_cs = !g_cs; else if (b == B_MENU) app_quit(); else if (b == B_B || (b == B_A && g_cs)) app_pop(); else if (b == B_A) go();
    else if (!g_mv.in && (b == B_LEFT || b == B_RIGHT)) g_dest = b == B_LEFT;
}
static void cf_draw(SDL_Surface *s) {
    char t[80], a[100], b[80], p[24], v[16]; short_label(g_mv.v, v); ui_background(s); ui_title(s, g_mv.in ? "Deposit this one?" : "Withdraw this one?", pk_label(g_mv.v));
    if (g_mv.in) {
        place(&g_pick, p, sizeof p); snprintf(t, sizeof t, "%s  L%d", g_pick.name, g_pick.lv); snprintf(a, sizeof a, "Gen %d%s%s%s%s", g_pick.gen, g_pick.nick[0] && strcmp(g_pick.nick, g_pick.name) ? " - " : "", strcmp(g_pick.nick, g_pick.name) ? g_pick.nick : "", g_pick.item[0] ? " - holding " : "", g_pick.item);
        snprintf(b, sizeof b, "from %s in Pokemon %s", p, v); card(s, mon_dex(g_pick.gen, g_pick.sp), 0, t, a, b);
        wrapped(s, F.s16, 16, LY + 116, SCR_W - 32, "It leaves this game and waits in your bank. Your save is backed up first.", C_SUB, 0);
    } else {
        const BItem *m = item(); if (!m) { ui_hints(s, "B|Back"); return; }
        title_of(m->mon, t, sizeof t); desc(m, a, sizeof a); snprintf(b, sizeof b, "to Pokemon %s", v); card(s, pk_dex(m->mon), 0, t, a, b);
        snprintf(a, sizeof a, "It is converted for a Gen %d game. Its level, moves and name stay the same.", pk_vgen(g_mv.v)); wrapped(s, F.s16, 16, LY + 112, SCR_W - 32, pk_gen(m->mon) != pk_vgen(g_mv.v) ? a : "It leaves your bank and goes into this game.", C_SUB, 0);
        text_draw(s, F.s16, 16, 274, "Put it in:", C_SUB);
        for (int i = 0; i < 2; i++) { int on = (i == 0) == g_dest; const char *l = i ? "PC box" : "Party"; gfx_box(s, 200 + i * 214, 266, 214, 36, 3, C_INK, on ? C_SELBAR : C_PANEL, 0); text_draw(s, F.s16b, 307 + i * 214 - text_width(F.s16b, l) / 2, 266 + (36 - font_height(F.s16b)) / 2, l, on ? C_WHITE : C_INK); }
    }
    wrapped(s, F.s16b, 16, 226, SCR_W - 32, "The game starts from your last in-game save.", C_INK, 0);
    pk_button(s, 322, g_mv.in ? "Deposit" : "Withdraw", C_GREEN, g_cs == 0); pk_button(s, 374, "Cancel", C_RED, g_cs == 1);
    ui_hints(s, g_mv.in ? "A|Choose;Up/Down|Move;B|Back" : "A|Choose;Left/Right|Party or box;B|Back");
}
static const Screen scr_confirm = { "bank_confirm", cf_enter, cf_draw, cf_key, NULL };

/* ---------- 6. the scenes: a ball is thrown and flies into the bank's PC, or comes out of it and goes into the cartridge ----------
 * They start once the save is written (msgd: bank_status written) and only end when the server has confirmed the move. */
#define DUR 6.4f
#define SX 190
#define PX 500
#define GY 278
static F32 seg(F32 t, F32 a, F32 b) { return an_cl((t - a) / (b - a)); }
static void scenery(SDL_Surface *s) {                                 /* hills, trees and a path: drawn once, then copied */
    static SDL_Surface *bgs;
    if (!bgs) {
        bgs = SDL_CreateRGBSurface(SDL_SWSURFACE, SCR_W, SCR_H, s->format->BitsPerPixel, s->format->Rmask, s->format->Gmask, s->format->Bmask, s->format->Amask); SDL_Surface *b = bgs ? bgs : s;
        ui_background(b); for (int x = 0; x < 640; x += 8) gfx_rect(b, x, 238 - (int)((an_sin(x / 70.f) * 18 + an_sin(x / 31.f) * 7) / 4) * 4, 8, 90, 0x8fd07c);
        static const int tx[4] = { 18, 70, 560, 606 };
        for (int i = 0; i < 4; i++) { int x = tx[i]; gfx_rect(b, x + 8, 250, 8, 20, 0x7a5230); an_disc(b, x + 12, 234, 24, C_INK, 255); an_disc(b, x + 12, 234, 20, 0x2f9a48, 255); an_disc(b, x + 7, 228, 9, 0x58c060, 255); }
        gfx_rect(b, 0, 266, 640, 174, 0x6cc85c); for (int i = 0; i < 46; i++) { int x = i * 97 % 640, y = 274 + i * 41 % 64; gfx_rect(b, x, y, 4, 8, 0x4aae44); gfx_rect(b, x + 6, y + 3, 4, 5, 0x4aae44); }
        gfx_rect(b, 0, 310, 640, 16, 0xe6cf94); gfx_rect(b, 0, 326, 640, 4, 0xc9ae6c);
    }
    if (bgs) SDL_BlitSurface(bgs, NULL, s, NULL);
}
static void platform(SDL_Surface *s, int x) {
    for (int pass = 0; pass < 2; pass++) for (int q = -14; q < 14; q += 4) { int w = pass ? 80 : 84, h = an_isqrt((int)(w * w * (1 - (q / 15.f) * (q / 15.f)))) / 4 * 4; if (pass) gfx_rect(s, x - h, 288 + q, h * 2, 4, q < 0 ? 0xd8f4b8 : 0xa8d880); else gfx_rect(s, x - h - 3, 287 + q, h * 2 + 6, 6, C_INK); }
}
static void machine(SDL_Surface *s, int x, int on, int dex, int flash) {
    gfx_rect(s, x - 62, 130, 124, 160, C_INK); gfx_rect(s, x - 58, 134, 116, 152, 0xdfe6ee); gfx_rect(s, x - 58, 270, 116, 16, 0xa9b6c4); gfx_rect(s, x - 58, 134, 116, 10, C_RED); gfx_rect(s, x - 46, 152, 92, 72, C_INK); gfx_rect(s, x - 42, 156, 84, 64, flash ? 0xffffff : on ? 0xbfe8ff : 0x28405c);
    if (on && !flash) { for (int y = 158; y < 220; y += 6) gfx_rect(s, x - 42, y, 84, 2, 0xa4d8f4); if (dex) mon_icon(s, x - 28, 160, 56, dex); }
    gfx_rect(s, x - 46, 234, 56, 8, C_INK); gfx_rect(s, x + 20, 232, 12, 12, on ? 0x58e03a : 0x9aa7b4); gfx_rect(s, x + 38, 232, 8, 12, 0xffdf4d); for (int k = 0; k < 5; k++) gfx_rect(s, x - 40 + k * 18, 252, 12, 8, 0x8fa0b2);
}
static const char *const BALL[14] = { "....kkkkkkkk....", "..kkrrrrrrrrkk..", ".krrrhhrrrrrrrk.", "krrrhrrrrrrrrrrk", "krrrrrrrrrrrrrrk", "krrrrrrrrrrrrrrk", "kkkkkkkkkkkkkkkk", "kwwwwwkkkkwwwwwk", "kwwwwkwwwwkwwwwk", "kwwwwkwwwwkwwwwk", "kwwwwwkkkkwwwwwk", ".kwwwwwwwwwwwwk.", "..kkwwwwwwwwkk..", "....kkkkkkkk...." };
static uint32_t ballcol(char k) { return k == 'k' ? C_INK : k == 'r' ? 0xe2483d : k == 'h' ? 0xffb3a8 : 0xffffff; }
static void orb(SDL_Surface *s, int cx, int cy, F32 p, F32 ang, int open) {          /* the ball, turned by ang; open = the lid is up */
    if (open) { int q = (int)(p * 16); for (int r = 0; r < 14; r++) for (int c = 0; c < 16; c++) { char k = BALL[r][c]; if (k == '.') continue; int x0 = c * q / 16, x1 = (c + 1) * q / 16, y0 = r * q / 16, y1 = (r + 1) * q / 16; gfx_rect(s, cx - q / 2 + x0, cy - q * 7 / 16 + y0 - (r < 7 ? 14 : 0), x1 - x0, y1 - y0, ballcol(k)); } return; }
    F32 sn = an_sin(ang), cs = an_sin(ang + 1.5707963f); int R = (int)(p * 8.5f);
    for (int y = -R; y < R; y += 2) for (int x = -R; x < R; x += 2) {
        F32 u = ((x + 1) * cs + (y + 1) * sn) / p + 8, v = (-(x + 1) * sn + (y + 1) * cs) / p + 7; if (u < 0 || v < 0 || u >= 16 || v >= 14) continue;
        char k = BALL[(int)v][(int)u]; if (k != '.') gfx_rect(s, cx + x, cy + y, 2, 2, ballcol(k));
    }
}
static void spark(SDL_Surface *s, int x, int y, int r, uint32_t c) { gfx_rect(s, x - r, y - 2, 2 * r, 4, c); gfx_rect(s, x - 2, y - r, 4, 2 * r, c); }
static void burst(SDL_Surface *s, int x, int y, F32 u, int n, uint32_t c) { if (u <= 0 || u >= 1) return; for (int k = 0; k < n; k++) { F32 a = k * 6.2832f / n, q = 20 + u * 90; spark(s, x + (int)(an_sin(a + 1.5708f) * q), y + (int)(an_sin(a) * q * .8f), (int)(8 * (1 - u)) + 2, c); } }
static void veil(SDL_Surface *s, F32 u) { if (u > 0 && u < 1) gfx_rect_alpha(s, 0, 40, 640, 304, 0xffffff, (int)((1 - u) * 204)); }
static void big(SDL_Surface *s, F32 x, F32 sc, F32 dy, int64_t flat) { int z = (int)(112 * sc); if (z < 5) return; int X = (int)x - z / 2, Y = 290 - z + (int)dy; if (flat >= 0) mon_flat(s, X, Y, z, g_mv.dex, (uint32_t)flat); else mon_icon(s, X, Y, z, g_mv.dex); }
static void dialog(SDL_Surface *s, const char *a, F32 since, const char *b, uint32_t col) {          /* the text box; since >= 0: typed out letter by letter. Wide fonts need more lines: the box grows upwards, nothing is cut */
    char la[3][256], lb[3][256]; int ha = font_height(F.s20b), hb = font_height(F.s16) + 1, na = text_wrap(F.s20b, a, 572, la, 3), nb = b && b[0] ? text_wrap(F.s16, b, 572, lb, 3) : 0;
    int h = 14 + na * ha + (nb ? 6 + nb * hb : 0) + 14, y = 428 - (h < 84 ? 84 : h), n = since < 0 ? 999 : (int)(since * 34); if (h < 84) h = 84;
    gfx_box(s, 12, y, 616, h, 3, C_INK, C_WHITE, 3); gfx_rect(s, 18, y + 6, 604, 3, 0x5fa8e0); gfx_rect(s, 18, y + h - 9, 604, 3, 0x5fa8e0); gfx_rect(s, 18, y + 6, 3, h - 12, 0x5fa8e0); gfx_rect(s, 619, y + 6, 3, h - 12, 0x5fa8e0);
    for (int i = 0; i < na && n > 0; i++) { char t[256]; int len = (int)strlen(la[i]); snprintf(t, sizeof t, "%.*s", n < len ? n : len, la[i]); text_draw(s, F.s20b, 34, y + 14 + i * ha, t, col); n -= len; }
    for (int i = 0; i < nb; i++) text_draw(s, F.s16, 34, y + 20 + na * ha + i * hb, lb[i], C_SUB);
}
static void scene(SDL_Surface *s, F32 t, int quiet) {
    int d = g_mv.dex; char a[80], b[60], v[16]; scenery(s); platform(s, SX);
    if (g_mv.in) {
        machine(s, PX, t > 4, t > 4.95f ? d : 0, t > 4.8f && t < 4.95f);
        if (t < 1.15f) { F32 h = an_sin(t * 9); big(s, SX, 1, t < .5f ? -10 * (h < 0 ? -h : h) : 0, -1); }
        else if (t < 1.75f) { F32 u = seg(t, 1.15f, 1.75f); for (int q = 0; q < 8; q++) gfx_rect_alpha(s, SX - 4 - (int)(q * (1 - u) * 8), 176 + 108 * q / 8, 8 + (int)(q * (1 - u) * 16), 16, 0xff8a80, 190); big(s, SX, 1 - an_ease(u), -110 * u, u < .3f ? 0xffffff : 0xff8a80); }
        if (t > .6f && t < 1.15f) { F32 u = seg(t, .6f, 1.15f); orb(s, (int)an_lerp(-20, SX, u), (int)(an_lerp(260, 168, u) - an_sin(u * 3.14f) * 70), 2.4f, u * 12, 0); }
        else if (t >= 1.15f && t < 1.75f) orb(s, SX, 168, 2.4f, 0, 1);
        else if (t >= 1.75f && t < 4.1f) {
            F32 u = seg(t, 1.75f, 2.1f), w = seg(t, 2.1f, 2.3f), r = 0; static const F32 wo[3] = { 2.45f, 2.9f, 3.35f }; for (int k = 0; k < 3; k++) if (t > wo[k] && t < wo[k] + .3f) r = an_sin((t - wo[k]) / .3f * 6.283f) * .42f;
            orb(s, SX + (int)(r * 18), (int)(an_lerp(168, GY, u * u) - an_sin(w * 3.14f) * 16), 2.4f, r, 0);
        } else if (t >= 4.1f && t < 4.8f) {
            F32 u = an_ease(seg(t, 4.1f, 4.8f)); for (int k = 1; k < 6; k++) { F32 q = an_cl(u - k * .05f); gfx_rect_alpha(s, (int)an_lerp(SX, PX, q) - 7, (int)(an_lerp(GY, 188, q) - an_sin(q * 3.14f) * 90) - 7, 14, 14, 0xffffff, 153 - k * 25); }
            orb(s, (int)an_lerp(SX, PX, u), (int)(an_lerp(GY, 188, u) - an_sin(u * 3.14f) * 90), an_lerp(2.4f, 1.2f, u), u * 14, 0);
        }
        burst(s, SX, GY - 14, seg(t, 3.75f, 4.15f), 8, 0xffdf4d); burst(s, PX, 188, seg(t, 4.85f, 5.6f), 12, 0xfff7a8); veil(s, seg(t, 1.15f, 1.4f));
        if (quiet) return;
        if (t < 1.15f) { snprintf(a, sizeof a, "%s, come back!", g_mv.name); dialog(s, a, t - .1f > 0 ? t - .1f : 0, "", C_INK); }
        else if (t < 3.75f) dialog(s, "Hold still...", an_cl(t - 1.2f), "", C_INK); else if (t < 4.8f) dialog(s, "Gotcha! Off to the bank.", t - 3.75f, "", C_INK);
        else { snprintf(a, sizeof a, "%s arrived safely!", g_mv.name); dialog(s, a, t > 4.85f ? t - 4.85f : 0, t > 5.5f ? "Level, moves and name are all kept." : "", C_INK); }
        return;
    }
    F32 sl = an_ease(seg(t, 3.6f, 4.2f)); int on = t < 1.1f; machine(s, PX + (int)(sl * 220), on, t > .45f && t < .95f ? d : 0, t > .95f && t < 1.1f);
    if (sl > 0) { int y = (int)(an_lerp(-120, 170, sl) - an_sin(seg(t, 5.1f, 5.4f) * 3.14f) * 14); if (t > 5.1f) an_disc(s, PX, y + 46, 76, 0xfff7a8, 115); pk_cart(s, PX - 56, y, 7, g_mv.v, 0); }
    if (t > 1 && t < 2.6f) { F32 u = seg(t, 1, 1.7f), w = seg(t, 1.7f, 1.95f), r = t > 2.1f ? an_sin((t - 2.1f) * 38) * .25f : 0; orb(s, (int)an_lerp(PX, SX, u), (int)(an_lerp(188, GY, u * u) - an_sin(u * 3.14f) * 80 - an_sin(w * 3.14f) * 20), an_lerp(1.2f, 2.4f, u), r - (1 - u) * 12, 0); }
    else if (t >= 2.6f && t < 3.1f) orb(s, SX, GY, 2.4f, 0, 1);
    if (t >= 2.6f && t < 4.4f) { F32 u = an_ease(seg(t, 2.6f, 3.15f)), h = an_sin((t - 3.3f) * 8); big(s, SX, .1f + .9f * u, t > 3.3f && t < 4.05f ? -20 * (h < 0 ? -h : h) : 0, t < 3.05f ? 0xffffff : -1); }
    if (t >= 4.4f && t < 5.1f) { F32 u = seg(t, 4.4f, 5.1f); big(s, SX, 1 - an_cl(u * 2.4f), -60 * an_cl(u * 2.4f), 0xffffff); for (int k = 0; k < 14; k++) { F32 q = an_cl(u * 1.6f - k * .045f); if (q > 0 && q < 1) spark(s, (int)an_lerp(SX, PX, an_ease(q)), (int)(an_lerp(230, 216, q) - an_sin(q * 3.14f) * (50 + k * 4)), 8 - k * 3 / 10, k % 2 ? 0xffffff : 0xfff7a8); } }
    burst(s, SX, 220, seg(t, 2.6f, 3.3f), 12, 0xfff7a8); burst(s, PX, 216, seg(t, 5.1f, 5.9f), 12, 0xfff7a8); veil(s, seg(t, 2.6f, 2.85f));
    if (quiet) return;
    if (t < 1) { snprintf(a, sizeof a, "Calling %s from the bank...", g_mv.name); dialog(s, a, t > .05f ? t - .05f : 0, "", C_INK); } else if (t < 2.6f) dialog(s, "Here it comes!", t > 1.1f ? t - 1.1f : 0, "", C_INK);
    else if (t < 4.3f) { snprintf(a, sizeof a, "Go, %s!", g_mv.nick[0] ? g_mv.nick : g_mv.name); dialog(s, a, t > 2.7f ? t - 2.7f : 0, "", C_INK); } else if (t < 5.1f) dialog(s, "Back into the game...", t - 4.3f, "", C_INK);
    else { snprintf(a, sizeof a, "%s %s", g_mv.name, g_mv.dest ? "joined your party!" : "is in a PC box!"); snprintf(b, sizeof b, "Pokemon %s is saved.", short_label(g_mv.v, v)); dialog(s, a, t - 5.1f, t > 5.7f ? b : "", C_INK); }
}
static void mv_enter(void *a) { (void)a; }
static int cut(void) { return !g_mv.ack && !online(); }
static void mv_key(int b) {
    if (b == B_MENU) { app_quit(); return; }
    if (g_mv.st == MV_RUN && g_mv.ack && (b == B_A || b == B_B)) { app_replace(&scr_done, NULL); return; }              /* skip */
    if (b == B_B && (cut() || (g_mv.st == MV_RUN && g_mv.t >= DUR))) app_pop_to(&scr_bank);                             /* msgd finishes it by itself */
}
static void mv_draw(SDL_Surface *s) {
    Uint32 now = SDL_GetTicks(); char t[100]; int c = cut();
    if (g_mv.st == MV_RUN && !c) { g_mv.t += (now - g_mv.last) / 1000.f; if (g_mv.t >= DUR) { if (g_mv.ack) { app_replace(&scr_done, NULL); scr_done.draw(s); return; } g_mv.t = DUR; } }
    g_mv.last = now; ui_background(s); scene(s, g_mv.t, c || g_mv.st == MV_ASK || (g_mv.t >= DUR && !g_mv.ack)); char v[16]; short_label(g_mv.v, v);
    if (c) { dialog(s, "Connection lost", -1, "It is safe. This finishes when you are back online.", C_RED); }
    else if (g_mv.st == MV_ASK) dialog(s, "Getting your save ready...", -1, "Do not turn off your Miyoo.", C_INK);
    else if (g_mv.t >= DUR) dialog(s, "Finishing up...", -1, "Waiting for the bank to confirm.", C_INK);
    snprintf(t, sizeof t, "%s %s", g_mv.in ? "from" : "to", v); ui_title(s, g_mv.in ? "Deposit" : "Withdraw", c ? "offline" : t);
    ui_hints(s, c || (g_mv.st == MV_RUN && g_mv.t >= DUR) ? "B|Leave" : g_mv.st == MV_RUN && g_mv.ack ? "A|Skip" : ""); app_animate();
}
static const Screen scr_move = { "bank_move", mv_enter, mv_draw, mv_key, NULL };

/* ---------- 7. done, still moving ---------- */
static void dn_key(int b) { if (b == B_MENU) app_quit(); else if (b == B_A || b == B_B) app_pop_to(&scr_bank); }
static void dn_draw(SDL_Surface *s) {
    static const int st[5][2] = { { 210, 150 }, { 430, 140 }, { 196, 220 }, { 446, 226 }, { 320, 120 } }; char t[100], v[16]; short_label(g_mv.v, v);
    ui_background(s); scenery(s); platform(s, 320); mon_icon(s, 256, 158, 128, g_mv.dex); for (int i = 0; i < 5; i++) spark(s, st[i][0], st[i][1], 8, 0xffdf4d);
    if (g_mv.in) snprintf(t, sizeof t, "%s is safe in your bank!", g_mv.name); else if (g_mv.full) snprintf(t, sizeof t, "Your party is full: %s is in a PC box.", g_mv.name); else snprintf(t, sizeof t, "%s is in Pokemon %s!", g_mv.name, v);
    dialog(s, t, -1, "Start with CONTINUE, not with an older save state.", C_INK); ui_title(s, g_mv.in ? "Deposited" : "Withdrawn", ""); ui_hints(s, "A|Done");
}
static const Screen scr_done = { "bank_done", mv_enter, dn_draw, dn_key, NULL };

static void lock_card(SDL_Surface *s, const BItem *m) {
    char t[60], a[60], v[16], ago[24]; int in = !strcmp(m->state, "in"); title_of(m->mon, t, sizeof t); snprintf(a, sizeof a, "on its way %s Pokemon %s", in ? "from" : "to", short_label(in ? m->game : m->to, v));
    fmt_ago_short(m->ts, ago); ui_title(s, "Still moving", ago); card(s, pk_dex(m->mon), 1, t, a, in ? "to your bank" : "from your bank");
}
static void lk_draw(SDL_Surface *s) {
    const BItem *m = item(); ui_background(s); if (!m) { ui_title(s, "Still moving", ""); ui_hints(s, "B|Back"); return; }
    lock_card(s, m); gfx_box(s, 12, LY + 112, SCR_W - 24, 190, 3, C_INK, C_WHITE, 3); wrapped(s, F.s20b, 28, LY + 122, SCR_W - 56, "It is safe. The Miyoo that started this has not reported back yet.", C_INK, 0);
    wrapped(s, F.s16, 28, LY + 196, SCR_W - 56, "Turn that Miyoo on and connect it to Wi-Fi. The move then finishes or cancels by itself.", C_SUB, 0); pk_button(s, LY + 322, "OK", C_GREEN, 1); ui_hints(s, "A|OK;B|Back");
}
static const Screen scr_lock = { "bank_lock", mg_enter, lk_draw, mg_key, NULL };

/* one that is reserved by a trade */
static int g_ls;
static void tl_enter(void *a) { (void)a; g_ls = 0; }
static void tl_key(int b) {
    const BItem *m = item(); int two = m && in_trade(m) && m->open;
    if (b == B_MENU) app_quit(); else if (b == B_B || (b == B_A && (!two || !g_ls))) app_pop();
    else if ((b == B_UP || b == B_DOWN) && two) g_ls = !g_ls;
    else if (b == B_A) { pk_trade_cancel(m->tid); app_pop(); ask_list(0); }
}
static void tl_draw(SDL_Surface *s) {
    const BItem *m = item(); char t[80], l2[80], l3[60] = "", w[200]; ui_background(s); if (!m || !in_trade(m)) { ui_title(s, "In a trade", ""); centered(s, F.s20b, LY + 96, "This trade is over", C_INK); ui_hints(s, "B|Back"); return; }
    int out = !strcmp(m->state, "out"); snprintf(t, sizeof t, "with %s", m->with); ui_title(s, "In a trade", t); title_of(m->mon, t, sizeof t); snprintf(l2, sizeof l2, out ? "offered to %s" : "comes from %s", m->with);
    long long left = m->ends - (long long)time(NULL), d = (left + 43200) / 86400; if (m->open && left > 0 && d < 8) { if (d) snprintf(l3, sizeof l3, "%d day%s left", (int)d, d == 1 ? "" : "s"); else snprintf(l3, sizeof l3, "less than a day left"); }
    card(s, pk_dex(m->mon), 1, t, l2, l3);
    if (!m->open) snprintf(w, sizeof w, "The trade is being finished right now. It stays reserved until both sides are done.");
    else if (out) snprintf(w, sizeof w, "It is reserved until the trade with %s is done. You cannot withdraw it or offer it to someone else.", m->with);
    else snprintf(w, sizeof w, "A place is kept for it until the trade with %s is done.", m->with);
    wrapped(s, F.s20b, 18, LY + 118, SCR_W - 36, w, C_INK, 0);
    if (!m->open) { pk_button(s, LY + 322, "OK", C_GREEN, 1); ui_hints(s, "A|OK;B|Back"); return; }
    pk_button(s, LY + 278, "Keep waiting", C_GREEN, g_ls == 0); pk_button(s, LY + 330, out ? "Cancel the offer" : "Cancel the trade", C_RED, g_ls == 1); ui_hints(s, "A|Choose;Up/Down|Move;B|Back");
}
static const Screen scr_trlock = { "bank_trade", tl_enter, tl_draw, tl_key, NULL };

static void se_enter(void *a) { (void)a; g_ss = 0; }
static void se_key(int b) {
    const BItem *m = item(); if (b == B_MENU) { app_quit(); return; } if (b == B_B || !m) { app_pop(); return; }
    if (b == B_UP || b == B_DOWN) g_ss = !g_ss; else if (b == B_A) { char l[100]; snprintf(l, sizeof l, "{\"t\":\"bank_settle\",\"id\":\"%s\",\"keep\":%s}", m->id, g_ss ? "false" : "true"); ipc_send(l); app_pop(); }
}
static void se_draw(SDL_Surface *s) {
    const BItem *m = item(); char t[240], v[16]; ui_background(s); if (!m) { ui_title(s, "Still moving", ""); ui_hints(s, "B|Back"); return; }
    int in = !strcmp(m->state, "in"); lock_card(s, m); short_label(in ? m->game : m->to, v); gfx_box(s, 12, LY + 110, SCR_W - 24, 150, 3, C_INK, C_WHITE, 3);
    text_draw(s, F.s20b, 28, LY + 116, in ? "Is it still in the game?" : "Did it arrive in the game?", C_INK);
    snprintf(t, sizeof t, "Look in Pokemon %s first. Only answer this if that Miyoo or its SD card is lost or broken. You cannot change it later.", v); wrapped(s, F.s16, 28, LY + 150, SCR_W - 56, t, C_SUB, 0);
    pk_button(s, LY + 274, in ? "No, keep it in my bank" : "No, put it back in my bank", C_GREEN, g_ss == 0); pk_button(s, LY + 324, "Yes, remove it from my bank", C_RED, g_ss == 1); ui_hints(s, "A|Choose;Up/Down|Move;B|Decide later");
}
static const Screen scr_settle = { "bank_settle", se_enter, se_draw, se_key, NULL };

/* ---------- frames ---------- */
void bank_event(const J *ev) {
    const char *t = j_str(ev, "t", ""); const Screen *top = app_top(); int here = top && !strncmp(top->name, "bank", 4);
    if (!strcmp(t, "status")) { static int was; int on = online(); if (on && !was && top == &scr_bank) ask_list(0); was = on; return; }
    if (!strcmp(t, "error")) { if (top == &scr_bank && !g_load && !strcmp(j_str(ev, "code", ""), "unknown_type")) { g_load = -1; app_dirty(); } return; }
    if ((!strcmp(t, "trade_complete") || !strcmp(t, "trade_cancelled") || !strcmp(t, "trade_undo") || !strcmp(t, "trade_offered")) && g_load == 1) { ask_list(0); return; }
    if (!strcmp(t, "trade_error")) { if (top == &scr_mons) msg("Pokemon Bank", reason(j_str(ev, "reason", "")), 1); return; }
    if (strncmp(t, "bank_", 5)) return;
    if (!strcmp(t, "bank_list")) {
        int from = (int)j_int(ev, "from", 0); if (from == 0) g_nn = 0;
        if (from != g_nn) return;
        int total = (int)j_int(ev, "total", 0); g_max = (int)j_int(ev, "max", 100);
        for (const J *c = j_get(ev, "items") ? j_get(ev, "items")->child : NULL; c && g_nn < BMAX; c = c->next) {
            BItem *b = &g_nb[g_nn++]; memset(b, 0, sizeof *b); snprintf(b->id, sizeof b->id, "%s", j_str(c, "id", "")); snprintf(b->mon, sizeof b->mon, "%s", j_str(c, "mon", "")); snprintf(b->game, sizeof b->game, "%s", j_str(c, "game", "")); snprintf(b->lang, sizeof b->lang, "%s", j_str(c, "lang", ""));
            snprintf(b->state, sizeof b->state, "%s", j_str(c, "state", "held")); snprintf(b->to, sizeof b->to, "%s", j_str(c, "to", "")); b->settle = j_bool(c, "settle", 0); b->ts = j_int(c, "ts", 0);
            snprintf(b->tid, sizeof b->tid, "%s", j_str(c, "tid", "")); snprintf(b->with, sizeof b->with, "%s", j_str(c, "with", "")); b->open = j_bool(c, "open", 0); b->ends = j_int(c, "ends", 0);
        }
        if (g_nn < total && g_nn > from && g_nn < BMAX) { ask_list(g_nn); return; }
        memcpy(g_b, g_nb, sizeof g_b); g_n = g_nn; g_total = total;
        g_load = 1; if (g_last && g_n) g_sel = g_n - 1; g_last = 0; if (g_list && g_sel >= g_n) g_sel = g_n ? g_n - 1 : 0; app_dirty(); return;
    }
    if (!strcmp(t, "bank_error")) { if (here && !strcmp(j_str(ev, "reason", ""), "old_save")) { app_pop_to(&scr_bank); if (pk_old_show()) return; }
        if (here && !(top == &scr_bank && !strcmp(j_str(ev, "reason", ""), "offline"))) msg("Pokemon Bank", reason(j_str(ev, "reason", "")), top == &scr_move); return; }
    if (!strcmp(t, "bank_settled")) { if (here) ask_list(0); return; }
    if (!strcmp(t, "bank_status")) {
        const char *st = j_str(ev, "state", ""), *op = j_str(ev, "op", "");
        if (top != &scr_move) return;
        if (!strcmp(st, "asked")) snprintf(g_mv.op, sizeof g_mv.op, "%s", op);
        else if (strcmp(op, g_mv.op)) return;
        else if (!strcmp(st, "written")) { char l[60]; g_mv.st = MV_RUN; g_mv.t = 0; g_mv.last = SDL_GetTicks(); g_mv.dest = !strcmp(j_str(ev, "dest", "box"), "party"); g_mv.full = (int)j_int(ev, "full", 0); if (g_mv.in) g_last = 1;
            snprintf(l, sizeof l, "{\"t\":\"bank_sfx\",\"name\":\"%s\"}", g_mv.in ? "in" : "out"); ipc_send(l); }
        else { g_mv.st = MV_FAIL; const char *r = j_str(ev, "reason", ""); msg(!strcmp(r, "full") ? "Bank full" : !strcmp(r, "unsure") ? "Move cut off" : "Nothing was moved", reason(r), 1); }
        app_dirty(); return;
    }
    if (!strcmp(t, "bank_ack")) { if (!strcmp(j_str(ev, "op", ""), g_mv.op)) g_mv.ack = 1; if (top == &scr_bank) ask_list(0); app_dirty(); }
}
