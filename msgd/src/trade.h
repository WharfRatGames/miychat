/* trade.h - Pokemon trades by swapping save data (Gen 1: Red/Blue/Yellow, Gen 2: Crystal/Gold/Silver). See server/trade.py for the frames,
 * gen1.h / gen2.h for the save code and gen12.h for converting between the generations (docs/trade-gen2-protocol.md).
 *
 * App -> msgd:  trade_games | trade_mons {v,from,fg} (fg 1 = the friend only has Gen 1 games: say which Gen 2 Pokemon cannot go) | trade_peer {who} | trade_backups {v} | trade_restore {v,f} | trade_offer {to,v,w,b,i} | trade_pick {tid,v,w,b,i,dest} | trade_confirm {tid,dest} | trade_cancel {tid} | trade_retry {tid}
 * msgd -> app:  trade_games, trade_mons, trade_error {reason}; the server's trade_* frames reach the app as they are.
 * Server -> msgd: trade_offer / trade_counter (kept for the app, banner), trade_prepare (check + back up + get the new save ready, write nothing),
 *                 trade_go (write it), trade_undo (put the backup back), trade_cancelled / trade_complete (forget).
 * Before an offer is sent and before a save is changed the .srm is backed up (Saves/Trade backups). Nothing is written unless the game is closed
 * and the save is exactly what it was when the trade was prepared.
 */
#ifndef TRADE_H
#define TRADE_H

/* ---- one Pokemon of either generation: gen 1 = 33 data bytes, gen 2 = 32 (+ trainer and nickname text, 11 bytes each) ---- */
static void mv_log(const char *pre, const char *post, const char *kind, const char *name); static void mv_unlog(const char *pre, const char *post, const char *kind);          /* bank.h: the list of moves the Backups screen warns with */
static void bk_revert(App *a, const char *line);          /* bank.h */
static void bk_after(const char *stem, const char *backup, char *out, size_t cap);          /* bank.h: what the bank moved after this backup */
typedef struct { int gen; uint8_t raw[33]; uint8_t ot[11], nick[11]; } TMon;
typedef struct { g1_ref ref; int species, level, item, no; char nick[12]; } TEnt;
enum { NO_OK = 0, NO_GEN2ONLY, NO_ITEM, NO_MOVE, NO_MAIL };
static const char *const NO_NAME[] = { "", "gen2_only", "item", "move", "mail" };

static const char *const TR_V[] = { "red", "blue", "yellow", "crystal", "gold", "silver" };
#define TR_NV 6
static int tx_gen_of(const char *v) { return !strcmp(v, "crystal") || !strcmp(v, "gold") || !strcmp(v, "silver") ? 2 : 1; }
static const char *tx_variant_of(const char *rom) { const char *v = g1_is_trade_rom(rom) ? g1_variant_of(rom) : ""; return v[0] ? v : g2_variant_of(rom); }
static int tx_load(int gen, const char *path, uint8_t *b) { return gen == 2 ? g2_load(path, b) : g1_load(path, b); }
static int tx_find(int gen, const char *root, const char *game, char *out, size_t n) { return gen == 2 ? g2_find(root, game, out, n) : g1_find(root, game, out, n); }
static const char *tx_name(int gen, int sp) { return gen == 2 ? g2_name(sp) : (g1_valid_species(sp) ? g1_names[sp] : ""); }
static void tx_from_g1(const g1_mon *a, TMon *m) { memset(m, 0, sizeof *m); m->gen = 1; memcpy(m->raw, a->raw, 33); memcpy(m->ot, a->ot, 11); memcpy(m->nick, a->nick, 11); }
static void tx_to_g1(const TMon *m, g1_mon *a) { memcpy(a->raw, m->raw, 33); memcpy(a->ot, m->ot, 11); memcpy(a->nick, m->nick, 11); }
static void tx_from_g2(const g2_mon *a, TMon *m) { memset(m, 0, sizeof *m); m->gen = 2; memcpy(m->raw, a->raw, 32); memcpy(m->ot, a->ot, 11); memcpy(m->nick, a->nick, 11); }
static void tx_to_g2(const TMon *m, g2_mon *a) { memcpy(a->raw, m->raw, 32); memcpy(a->ot, m->ot, 11); memcpy(a->nick, m->nick, 11); }
static int tx_same(const TMon *a, const TMon *b) { return a->gen == b->gen && !memcmp(a->raw, b->raw, 33) && !memcmp(a->ot, b->ot, 11) && !memcmp(a->nick, b->nick, 11); }
static int tx_hex(const TMon *m, char *out) { if (m->gen == 2) { g2_mon x; tx_to_g2(m, &x); g2_mon_hex(&x, out); } else { g1_mon x; tx_to_g1(m, &x); g1_mon_hex(&x, out); } return 1; }       /* 111 chars + NUL */
static int tx_unhex(const char *h, TMon *m) {                      /* 110 hex chars = Gen 1, 108 = Gen 2 */
    size_t n = strlen(h);
    if (n == 110) { g1_mon x; if (!g1_mon_unhex(h, &x)) return 0; tx_from_g1(&x, m); return 1; }
    if (n == 108) { g2_mon x; if (!g2_mon_unhex(h, &x)) return 0; tx_from_g2(&x, m); return 1; }
    return 0;
}
static int tx_ok(TMon *m) { if (m->gen == 2) { g2_mon x; tx_to_g2(m, &x); int ok = g2_mon_ok(&x); tx_from_g2(&x, m); return ok; } g1_mon x; tx_to_g1(m, &x); int ok = g1_mon_ok(&x); tx_from_g1(&x, m); return ok; }
static int tx_evolve(TMon *m) { if (m->gen == 2) { g2_mon x; tx_to_g2(m, &x); int r = g2_evolve(&x); tx_from_g2(&x, m); return r; } g1_mon x; tx_to_g1(m, &x); int r = g1_evolve(&x); tx_from_g1(&x, m); return r; }
static int tx_take(int gen, uint8_t *b, const g1_ref *r, TMon *m) {
    if (gen == 2) { g2_mon x; if (!g2_take(b, r, &x)) return 0; tx_from_g2(&x, m); return 1; }
    g1_mon x; if (!g1_take(b, r, &x)) return 0; tx_from_g1(&x, m); return 1;
}
static int tx_put(int gen, uint8_t *b, const TMon *m) { if (gen == 2) { g2_mon x; tx_to_g2(m, &x); return g2_put(b, &x); } g1_mon x; tx_to_g1(m, &x); return g1_put(b, &x); }
static int tx_put_party(int gen, uint8_t *b, const TMon *m) { if (gen == 2) { g2_mon y; tx_to_g2(m, &y); return g2_put_party(b, &y); } g1_mon x; tx_to_g1(m, &x); return g1_put_party(b, &x); }      /* Gen 2 arrivals go to a box for now */
/* why a Pokemon cannot be offered to a game of generation to_gen (NO_OK = it can) */
static int tx_no_reason(const TMon *m, int to_gen) {
    if (m->gen == 1) return NO_OK;
    if (g2_is_mail(m->raw[1])) return NO_MAIL;
    if (to_gen == 1) { g2_mon x; tx_to_g2(m, &x); if (m->raw[0] > 151) return NO_GEN2ONLY; if (m->raw[1]) return NO_ITEM; if (!g12_fits_gen1(&x)) return NO_MOVE; }
    return NO_OK;
}
/* the Pokemon as the receiving game of generation to_gen gets it; 0 = it cannot be converted */
static int tx_convert(const TMon *in, int to_gen, TMon *out) {
    if (in->gen == to_gen) { *out = *in; return 1; }
    if (in->gen == 1) { g1_mon a; g2_mon b; tx_to_g1(in, &a); if (!g12_to_gen2(&a, &b)) return 0; tx_from_g2(&b, out); return 1; }
    g2_mon a; g1_mon b; tx_to_g2(in, &a); if (!g12_to_gen1(&a, &b)) return 0; tx_from_g1(&b, out); return 1;
}
static int tx_list(int gen, uint8_t *b, TEnt *out, int max, int to_gen) {
    int n = 0;
    if (gen == 2) {
        static g2_ent en[300]; int c = g2_list(b, en, 300 < max ? 300 : max);
        for (int i = 0; i < c; i++) {
            out[n].ref = en[i].ref; out[n].species = en[i].species; out[n].level = en[i].level; out[n].item = en[i].item; snprintf(out[n].nick, sizeof out[n].nick, "%s", en[i].nick);
            g2_mon x; g1_ref r = en[i].ref; out[n].no = NO_OK;
            if (g2_peek(b, &r, &x)) { TMon t; tx_from_g2(&x, &t); out[n].no = tx_no_reason(&t, to_gen); }
            n++;
        }
    } else {
        static g1_ent en[300]; int c = g1_list(b, en, 300 < max ? 300 : max);
        for (int i = 0; i < c; i++) { out[n].ref = en[i].ref; out[n].species = en[i].species; out[n].level = en[i].level; out[n].item = 0; out[n].no = NO_OK; snprintf(out[n].nick, sizeof out[n].nick, "%s", en[i].nick); n++; }
    }
    return n;
}

#define TR_MAXOPEN 8
#define TR_PAGE 24
typedef struct { char tid[32]; char line[900]; time_t at; } TrOpen;
static TrOpen g_tro[TR_MAXOPEN];
typedef struct { char tid[32]; int party; } TrDest;          /* where the player wants the Pokemon they receive: party (1) or a PC box (0); set with trade_pick / trade_confirm */
static TrDest g_dest[8]; static int g_dest_n;
static int tr_dest_of(const char *tid) { for (int i = 0; i < 8; i++) if (!strcmp(g_dest[i].tid, tid)) return g_dest[i].party; return 1; }          /* default: the party */
static void tr_dest_set(const char *tid, int party) { int i; for (i = 0; i < 8; i++) if (!strcmp(g_dest[i].tid, tid)) break; if (i == 8) i = g_dest_n++ % 8; snprintf(g_dest[i].tid, sizeof g_dest[i].tid, "%s", tid); g_dest[i].party = party; }
typedef struct {
    char tid[32]; int active, committed, gen, nosave; int landed_party, party_full; char path[1100], backup[1100]; int state_moved; char st_from[1100], st_to[1100];
    uint8_t orig[G1_SIZE], work[G1_SIZE];
} TrPrep;
static TrPrep g_trp;

static const char *tr_savesroot(void) { static char p[400]; const char *e = getenv("MIYCHAT_SAVES"); if (e && *e) return e; snprintf(p, sizeof p, "%s/Saves/CurrentProfile/saves", xroot()); return p; }
static void tr_backupdir(char *out, size_t n) { snprintf(out, n, "%s/Saves/Trade backups", xroot()); }

/* the ROM + save for "red" / "blue" / "yellow" / "crystal" / "gold" / "silver": a ROM that has a valid save is preferred */
static int tr_game_for(const char *variant, char *path, size_t pn, char *lang, char *game, size_t gn, int *has_rom) {
    static const char *sys[] = {"GB", "GBC"}; int found = 0; *has_rom = 0;
    for (int k = 0; k < 2; k++) {
        char dir[500]; snprintf(dir, sizeof dir, "%s/Roms/%s", xroot(), sys[k]); DIR *d = opendir(dir); struct dirent *e; if (!d) continue;
        while ((e = readdir(d))) {
            if (strcmp(tx_variant_of(e->d_name), variant)) continue;
            char g[300], p[1100]; g1_game_of(e->d_name, g, sizeof g); *has_rom = 1;
            if (tx_find(tx_gen_of(variant), tr_savesroot(), g, p, sizeof p)) { snprintf(path, pn, "%s", p); snprintf(game, gn, "%s", g); snprintf(lang, 4, "%s", g1_lang_of(e->d_name)); found = 1; }
            else if (!found && !path[0]) { snprintf(game, gn, "%s", g); snprintf(lang, 4, "%s", g1_lang_of(e->d_name)); }
        }
        closedir(d);
        if (found) break;
    }
    return found;
}

static int tx_ident(const TMon *a, const TMon *b);               /* bank.h: the same Pokemon, whatever it has done since */
#include "scan.h"
static void tr_err(App *a, const char *reason) { char l[160]; snprintf(l, sizeof l, "{\"t\":\"trade_error\",\"reason\":\"%s\"}", reason); if (a) app_send(a, l); else apps_broadcast(l); }
static void tr_to_server(const char *l) { if (g_conn && g_authed) ws_send(g_conn, 1, l, strlen(l)); }

static void tr_games(App *a) {
    char l[2400]; int n = snprintf(l, sizeof l, "{\"t\":\"trade_games\",\"games\":["); const G2Layout *lay = g2_L; static uint8_t sv[G1_SIZE + 1]; static TEnt en[300];
    for (int i = 0; i < TR_NV; i++) {
        const char *Vi = TR_V[i];
        char path[1100] = "", lang[4] = "en", game[300] = ""; int rom; int has = tr_game_for(Vi, path, sizeof path, lang, game, sizeof game, &rom);
        if (!rom) continue;
        char eg[340]; jesc_buf(eg, sizeof eg, game); int party = 0, boxes = 0, gen = tx_gen_of(Vi);
        if (has && tx_load(gen, path, sv)) { int c = tx_list(gen, sv, en, 300, gen); for (int k = 0; k < c; k++) { if (en[k].ref.party) party++; else boxes++; } }
        n += snprintf(l + n, sizeof l - n, "%s{\"v\":\"%s\",\"gen\":%d,\"game\":\"%s\",\"lang\":\"%s\",\"save\":%s,\"party\":%d,\"boxes\":%d}", l[n - 1] == '[' ? "" : ",", Vi, gen, eg, lang, has ? "true" : "false", party, boxes);
    }
    g2_L = lay;
    snprintf(l + n, sizeof l - n, "]}"); app_send(a, l);
}

/* ---- backups: list the saved copies of a game's save and put one back ---- */
static int tr_stem_for(const char *v, char *path, size_t pn, char *stem, size_t sn) {
    char lang[4], game[300]; int rom; if (!tr_game_for(v, path, pn, lang, game, sizeof game, &rom)) return 0;
    g1_stem(path, stem, sn); return 1;
}
static void tr_backup_list(App *a, const char *line) {
    char v[12] = "", path[1100] = "", stem[300]; jstr(line, "v", v, sizeof v);
    if (!tr_stem_for(v, path, sizeof path, stem, sizeof stem)) { tr_err(a, "no_save"); return; }
    char bd[500]; tr_backupdir(bd, sizeof bd); static char names[G1_KEEP + 2][300]; int n = g1_backups(bd, stem, names, G1_KEEP); int gen = tx_gen_of(v);
    char *l = malloc(n * 1000 + 200); if (!l) return; int o = snprintf(l, 200, "{\"t\":\"trade_backups\",\"v\":\"%s\",\"items\":[", v);
    static uint8_t sv[G1_SIZE + 1]; static TEnt en[300];
    for (int i = 0; i < n; i++) {
        char p[1100]; snprintf(p, sizeof p, "%.500s/%.300s", bd, names[i]); int party = 0, boxes = 0, ok = tx_load(gen, p, sv);
        if (ok) { int c = tx_list(gen, sv, en, 300, gen); for (int k = 0; k < c; k++) { if (en[k].ref.party) party++; else boxes++; } }
        const char *ts = names[i] + strlen(stem) + 3; char when[24] = "";                                        /* YYYYMMDD-HHMMSS -> "YYYY-MM-DD HH:MM" */
        if (strlen(ts) >= 15 && ts[8] == '-') snprintf(when, sizeof when, "%.4s-%.2s-%.2s %.2s:%.2s", ts, ts + 4, ts + 6, ts + 9, ts + 11);
        char ef[640]; jesc_buf(ef, sizeof ef, names[i]);
        char moves[200], em[280]; bk_after(stem, names[i], moves, sizeof moves); jesc_buf(em, sizeof em, moves);
        o += snprintf(l + o, 1000, "%s{\"f\":\"%s\",\"when\":\"%s\",\"ok\":%s,\"party\":%d,\"boxes\":%d,\"bank\":\"%s\"}", l[o - 1] == '[' ? "" : ",", ef, when, ok ? "true" : "false", party, boxes, em);
    }
    snprintf(l + o, 8, "]}"); app_send(a, l); free(l);
}
static int tr_state_move(const char *savepath, char *from, size_t fn, char *to, size_t tn) {          /* 1 = the game had an automatic state and it is now set aside */
    const char *sv = strstr(savepath, "/saves/"), *last = NULL; while (sv) { last = sv; sv = strstr(sv + 1, "/saves/"); }
    size_t n = strlen(savepath); if (!last || n < 5 || strcmp(savepath + n - 4, ".srm")) return 0;
    snprintf(from, fn, "%.*s/states/%.*s.state.auto", (int)(last - savepath), savepath, (int)(n - 4 - (last + 7 - savepath)), last + 7);
    snprintf(to, tn, "%s.before-trade", from);
    struct stat a, o; if (stat(from, &a) != 0) return 0;
    if (stat(to, &o) == 0) {                                                                                       /* one from an earlier trade: keep it under its own date */
        char ts[24], keep[1200], kp[1210], tp[1210]; struct tm tb; time_t mt = o.st_mtime; localtime_r(&mt, &tb); strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", &tb);
        snprintf(keep, sizeof keep, "%.1100s-%s", to, ts);
        for (int k = 2; stat(keep, &a) == 0 && k < 100; k++) snprintf(keep, sizeof keep, "%.1100s-%s-%d", to, ts, k);
        if (rename(to, keep) != 0) return 0;
        snprintf(tp, sizeof tp, "%.1190s.png", to); snprintf(kp, sizeof kp, "%.1190s.png", keep); rename(tp, kp);
    }
    if (rename(from, to) != 0) return 0;
    char x[1200], y[1200]; snprintf(x, sizeof x, "%s.png", from); snprintf(y, sizeof y, "%s.png", to); rename(x, y); return 1;
}
static void tr_state_undo(const char *from, const char *to) {          /* the save was not written after all: the state goes back, unless the game made a new one */
    char a[1210], b[1210]; struct stat st; if (stat(from, &st) != 0) rename(to, from);
    snprintf(a, sizeof a, "%.1200s.png", from); snprintf(b, sizeof b, "%.1200s.png", to); if (stat(a, &st) != 0) rename(b, a);
}
/* The rule for everything that writes a save: first the automatic state goes aside, and if one is still there nothing is written (the game would start from it and undo the change). 0 = stop */
static int tr_state_clear(const char *savepath, char *from, size_t fn, char *to, size_t tn, int *moved) {
    struct stat st; from[0] = 0; *moved = tr_state_move(savepath, from, fn, to, tn);
    if (*moved || !from[0] || stat(from, &st) != 0) return 1;
    logf_("the automatic state of %s cannot be set aside: the save is not changed", savepath); return 0;
}
/* ---------- save guard: a game that goes back to a save from before a trade or a bank move ----------
 * RetroArch can start from an old save state and write its memory over the save on exit. For every game with a move in the last TG_DAYS days this
 * remembers the moves (what left, what came) and keeps a copy of its latest good save (guard_<id>.srm; what is played honestly after a move updates it).
 * When RetroArch is not running and the save changed:
 *   the same bytes as a copy from right before a move: nothing was played on it, the good save goes back by itself;
 *   what left is there again, or what came is missing while the play time went backwards: an older state was loaded and played on. The player decides
 *   (trade_old -> trade_old_put = the good save goes back, trade_old_keep = only after bank moves: the bank is corrected instead, bank_fix);
 *   else it was played: this is the good save now.
 * While the player has not decided, that game cannot trade or use the bank. File "trade_guard"; a restore from the Backups screen forgets the game. */
#define TG_MAX 8
#define TG_MOVES 12
#define TG_DAYS 30
enum { ASK_NO = 0, ASK_YES, ASK_FIXING };                         /* FIXING: the bank was asked to correct itself and has not answered; then the good save must not go back any more */
typedef struct { char kind[8], gone[112], got[112], ref[20], who[40], pre[320], post[320]; } TGMove;          /* kind: trade / in / out; ref: the bank's op; pre, post: names of the backups */
typedef struct { char path[1100], post[1100], v[12]; int gen, ask, nm; long long t; TGMove m[TG_MOVES]; } TGuard;
static TGuard g_tg[TG_MAX]; static int g_tg_n;
static int bk_countf(int gen, uint8_t *sv, const TMon *m, int fam); static int bk_family(const TMon *a, const TMon *b); static void bk_fix_ask(const TGuard *g);          /* bank.h */
static void tg_id(const char *path, char *out) { uint32_t h = 2166136261u; for (; *path; path++) h = (h ^ (uint8_t)*path) * 16777619u; sprintf(out, "%08x", (unsigned)h); }
static void tg_file(const char *path, char *out, size_t n) { char id[12], nm[32]; tg_id(path, id); snprintf(nm, sizeof nm, "guard_%s.srm", id); cfg_path(out, n, nm); }
static int tg_save(void) {
    char p[400], tmp[420]; cfg_path(p, sizeof p, "trade_guard"); snprintf(tmp, sizeof tmp, "%s.tmp", p); if (!g_tg_n) { unlink(p); return 1; }
    FILE *f = fopen(tmp, "w"); if (!f) return 0;
    for (int i = 0; i < g_tg_n; i++) {
        TGuard *g = &g_tg[i]; fprintf(f, "%d\t%lld\t%s\t%s\t%s\t%d\t%s\n", g->gen, g->t, g->path, g->nm ? g->m[g->nm - 1].pre : "-", g->post, g->ask, g->v);
        for (int k = 0; k < g->nm; k++) { TGMove *m = &g->m[k]; fprintf(f, "M\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", m->kind, m->gone[0] ? m->gone : "-", m->got[0] ? m->got : "-", m->ref[0] ? m->ref : "-", m->who[0] ? m->who : "-", m->pre, m->post); }
    }
    int ok = !ferror(f) && fflush(f) == 0 && fsync(fileno(f)) == 0; if (fclose(f) != 0) ok = 0; return ok && rename(tmp, p) == 0;
}
static void tg_load(void) {
    char p[400]; cfg_path(p, sizeof p, "trade_guard"); FILE *f = fopen(p, "r"); g_tg_n = 0; if (!f) return;
    static char line[3600]; TGuard *g = NULL;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0; char *a[8] = {0}; int n = 0; for (char *q = strtok(line, "\t"); q && n < 8; q = strtok(NULL, "\t")) a[n++] = q;
        if (n && !strcmp(a[0], "M")) {
            if (!g || n < 8 || g->nm >= TG_MOVES) continue; TGMove *m = &g->m[g->nm++]; memset(m, 0, sizeof *m);
#define TGF(field, k) snprintf(m->field, sizeof m->field, "%.*s", (int)sizeof m->field - 1, strcmp(a[k], "-") ? a[k] : "")
            TGF(kind, 1); TGF(gone, 2); TGF(got, 3); TGF(ref, 4); TGF(who, 5); TGF(pre, 6); TGF(post, 7);
#undef TGF
            continue;
        }
        g = NULL; if (n < 5 || g_tg_n >= TG_MAX || strlen(a[2]) >= sizeof g->path || strlen(a[4]) >= sizeof g->post) continue;          /* 5 fields: written by an older Miychat */
        g = &g_tg[g_tg_n++]; memset(g, 0, sizeof *g); g->gen = atoi(a[0]); g->t = atoll(a[1]); snprintf(g->path, sizeof g->path, "%s", a[2]); snprintf(g->post, sizeof g->post, "%s", a[4]);
        if (n >= 7) { g->ask = atoi(a[5]); snprintf(g->v, sizeof g->v, "%.11s", a[6]); }
        else { const char *b = strrchr(a[3], '/'); TGMove *m = &g->m[g->nm++]; snprintf(m->kind, sizeof m->kind, "old"); snprintf(m->pre, sizeof m->pre, "%.319s", b ? b + 1 : a[3]); snprintf(m->post, sizeof m->post, "-"); }
    }
    fclose(f);
}
static TGuard *tg_find(const char *path) { for (int i = 0; i < g_tg_n; i++) if (!strcmp(g_tg[i].path, path)) return &g_tg[i]; return NULL; }
static TGuard *tg_byid(const char *id) { char x[12]; for (int i = 0; i < g_tg_n; i++) { tg_id(g_tg[i].path, x); if (!strcmp(x, id)) return &g_tg[i]; } return NULL; }
static void tg_drop(const char *path) {
    tg_load(); TGuard *g = tg_find(path); if (!g) return;
    char f[420]; tg_file(path, f, sizeof f); int i = (int)(g - g_tg); memmove(g, g + 1, sizeof *g * (size_t)(g_tg_n - i - 1)); g_tg_n--; tg_save(); unlink(f);
}
static void tg_add(const char *path, const char *pre, const char *post, int gen, const char *v, const char *kind, const TMon *gone, const TMon *got, const char *ref, const char *who) {
    if (strpbrk(path, "\t\n") || strpbrk(pre, "\t\n") || strpbrk(post, "\t\n")) return;
    tg_load(); TGuard *g = tg_find(path);
    if (!g) { if (g_tg_n >= TG_MAX) { char old[1100]; snprintf(old, sizeof old, "%s", g_tg[0].path); tg_drop(old); } g = &g_tg[g_tg_n++]; memset(g, 0, sizeof *g); snprintf(g->path, sizeof g->path, "%s", path); }
    if (g->nm >= TG_MOVES) { memmove(g->m, g->m + 1, sizeof g->m[0] * (TG_MOVES - 1)); g->nm = TG_MOVES - 1; }
    TGMove *m = &g->m[g->nm++]; memset(m, 0, sizeof *m); const char *b0 = strrchr(pre, '/'), *b1 = strrchr(post, '/');
    snprintf(m->kind, sizeof m->kind, "%s", kind); if (gone) tx_hex(gone, m->gone); if (got) tx_hex(got, m->got); snprintf(m->ref, sizeof m->ref, "%s", ref); snprintf(m->who, sizeof m->who, "%.39s", who);
    for (char *c = m->who; *c; c++) if (*c == '\t' || *c == '\n') *c = ' ';
    snprintf(m->pre, sizeof m->pre, "%.319s", b0 ? b0 + 1 : pre); snprintf(m->post, sizeof m->post, "%.319s", b1 ? b1 + 1 : post);
    snprintf(g->post, sizeof g->post, "%s", post); snprintf(g->v, sizeof g->v, "%s", v); g->gen = gen; g->ask = ASK_NO; g->t = (long long)time(NULL);
    static uint8_t now[G1_SIZE + 1]; char f[420]; tg_file(path, f, sizeof f); if (!tx_load(gen, path, now) || !g1_store(f, now)) unlink(f);          /* without this copy the backup from after the move is used */
    tg_save();
}
static void tg_undo(const char *path) {                          /* the last move was taken back: as if it never happened */
    tg_load(); TGuard *g = tg_find(path); if (!g) return; if (g->nm <= 1) { tg_drop(path); return; }
    g->nm--; static uint8_t now[G1_SIZE + 1]; char f[420]; tg_file(path, f, sizeof f); if (tx_load(g->gen, path, now)) g1_store(f, now); tg_save();
}
static int tg_good(const TGuard *g, uint8_t *b) { char f[420]; tg_file(g->path, f, sizeof f); return tx_load(g->gen, f, b) || tx_load(g->gen, g->post, b); }
static long tg_time(int gen, const uint8_t *b) {                  /* the play time in the save, in seconds. Places: pokered / pokecrystal / pokegold symbol files */
    if (gen == 1) return b[0x2CED] * 3600L + b[0x2CEF] * 60 + b[0x2CF0];
    const uint8_t *t = b + (g2_L == &G2_CRYSTAL ? 0x2052 : 0x2053); return (t[0] << 8 | t[1]) * 3600L + t[2] * 60 + t[3];
}
/* which moves are undone in cur? For each Pokemon only its last move counts. Fills un[], returns how many */
static int tg_undone(TGuard *g, uint8_t *cur, uint8_t *good, char *un) {
    int n = 0, back = tg_time(g->gen, cur) < tg_time(g->gen, good); memset(un, 0, TG_MOVES);
    for (int side = 0; side < 2; side++) for (int k = 0; k < g->nm; k++) {
        const char *h = side ? g->m[k].got : g->m[k].gone; TMon m, o; if (!h[0] || !tx_unhex(h, &m)) continue;
        int later = 0;
        for (int q = k; q < g->nm && !later; q++) for (int s2 = 0; s2 < 2; s2++) {          /* moved again after this: that one decides */
            const char *h2 = s2 ? g->m[q].got : g->m[q].gone; if ((q == k && s2 <= side) || !h2[0] || !tx_unhex(h2, &o)) continue;
            if (tx_ident(&m, &o) && bk_family(&m, &o)) later = 1;
        }
        if (later) continue;
        int a = bk_countf(g->gen, cur, &m, 1), b = bk_countf(g->gen, good, &m, 1);
        if (side ? (a < b && back) : a > b) { if (!un[k]) n++; un[k] = 1; }
    }
    return n;
}
static void tg_tell(TGuard *g, App *a) {                          /* ask the player */
    static uint8_t cur[G1_SIZE + 1], good[G1_SIZE + 1]; char un[TG_MOVES], id[12], l[700], ew[90]; if (!tx_load(g->gen, g->path, cur) || !tg_good(g, good) || !tg_undone(g, cur, good, un)) return;
    int last = -1, n = 0, trade = 0; for (int k = 0; k < g->nm; k++) if (un[k]) { last = k; n++; if (!strcmp(g->m[k].kind, "trade")) trade = 1; }
    if (trade) for (int k = 0; k < g->nm; k++) if (un[k] && !strcmp(g->m[k].kind, "trade")) last = k;
    TGMove *m = &g->m[last]; TMon x; char gone[20] = "", got[20] = ""; if (m->gone[0] && tx_unhex(m->gone, &x)) snprintf(gone, sizeof gone, "%s", tx_name(x.gen, x.raw[0])); if (m->got[0] && tx_unhex(m->got, &x)) snprintf(got, sizeof got, "%s", tx_name(x.gen, x.raw[0]));
    tg_id(g->path, id); jesc_buf(ew, sizeof ew, m->who);
    snprintf(l, sizeof l, "{\"t\":\"trade_old\",\"id\":\"%s\",\"v\":\"%s\",\"kind\":\"%s\",\"gone\":\"%s\",\"got\":\"%s\",\"who\":\"%s\",\"moves\":%d,\"keep\":%s}", id, g->v, m->kind, gone, got, ew, n, trade ? "false" : "true");
    if (a) app_send(a, l); else apps_broadcast(l);
}
/* look at one game now (the game is closed). 1 = the player has to decide first */
static int tg_look(TGuard *g) {
    static uint8_t cur[G1_SIZE + 1], good[G1_SIZE + 1], pre[G1_SIZE + 1]; char un[TG_MOVES], f[420], bd[500];
    if (g->ask == ASK_FIXING) return 1;
    if (!tx_load(g->gen, g->path, cur) || !tg_good(g, good)) return g->ask != ASK_NO;          /* no readable save now: look again later */
    if (!memcmp(cur, good, G1_SIZE)) { if (g->ask) { g->ask = ASK_NO; tg_save(); } return 0; }
    tr_backupdir(bd, sizeof bd);
    for (int k = g->nm - 1; k >= 0; k--) {
        char pp[900]; snprintf(pp, sizeof pp, "%s/%s", bd, g->m[k].pre); if (!tx_load(g->gen, pp, pre) || memcmp(cur, pre, G1_SIZE)) continue;
        char sf[1100], st[1100]; int moved; if (!tr_state_clear(g->path, sf, sizeof sf, st, sizeof st, &moved)) return 0;
        if (!sc_store(g->path, good, cur)) { if (moved) tr_state_undo(sf, st); return 0; }                                       /* reverted, nothing played on it: the good save goes back */
        int bank = strcmp(g->m[k].kind, "trade") && strcmp(g->m[k].kind, "old");
        logf_("save guard: %s was reverted by the game, the good save is back%s", g->path, moved ? " (automatic state set aside)" : "");
        char l[300]; snprintf(l, sizeof l, "{\"t\":\"trade_reverted\",\"kind\":\"%s\",\"auto_state\":%d}", bank ? "bank" : "trade", moved); apps_broadcast(l);
        notify_as(&g_plcfg, bank ? "BANK" : "TRADE", "Miychat", bank ? "The game put the old save back. It is right again." : "The game put the old save back. Your traded Pokemon is back.");
        g->ask = ASK_NO; tg_save(); return 0;
    }
    int n = tg_undone(g, cur, good, un);
    if (!n) { tg_file(g->path, f, sizeof f); g1_store(f, cur); if (g->ask) { g->ask = ASK_NO; tg_save(); } return 0; }          /* played on: this is the good save now */
    if (!g->ask) {
        g->ask = ASK_YES; tg_save(); logf_("save guard: %s went back to before %d move(s) and was played on: asking the player", g->path, n);
        tg_tell(g, NULL); notify_as(&g_plcfg, "POKEMON", "Miychat", "An older save was loaded. Open Miychat to put it right.");
    }
    return 1;
}
static int tg_blocked(const char *path) { tg_load(); TGuard *g = tg_find(path); if (!g || !tg_look(g)) return 0; if (g->ask == ASK_YES) tg_tell(g, NULL); return 1; }          /* before a trade or a bank move with this game */
static void trade_tick(void) {
    static long long next; long long now = mono_ms(); if (now < next) return;
    const char *iv = getenv("MIYCHAT_GUARD_MS"); next = now + (iv ? atoi(iv) : 15000);
    if (g_trp.active) return;
    char gp[400]; struct stat gs; cfg_path(gp, sizeof gp, "trade_guard"); if (stat(gp, &gs) != 0) return;                      /* nothing is guarded */
    static struct { char id[12]; struct timespec t; } seen[TG_MAX]; static int was = 1;                                       /* only look when the file changed, or right after a game was closed */
    if (retroarch_running(&g_plcfg)) { was = 1; return; }
    if (was) { memset(seen, 0, sizeof seen); was = 0; }
    tg_load();
    for (int i = 0; i < g_tg_n; i++) {
        TGuard *g = &g_tg[i]; struct stat st; char id[12]; tg_id(g->path, id);
        if ((long long)time(NULL) - g->t > TG_DAYS * 86400LL && !g->ask) { char p[1100]; snprintf(p, sizeof p, "%s", g->path); tg_drop(p); return; }
        if (g->ask == ASK_FIXING) { bk_fix_ask(g); continue; }
        if (stat(g->path, &st) != 0 || (!strcmp(seen[i].id, id) && st.st_mtim.tv_sec == seen[i].t.tv_sec && st.st_mtim.tv_nsec == seen[i].t.tv_nsec)) continue;
        tg_look(g); if (stat(g->path, &st) == 0) { snprintf(seen[i].id, sizeof seen[i].id, "%s", id); seen[i].t = st.st_mtim; }
    }
}
static void tg_result(const char *id, const char *how, const char *why) { char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_old_done\",\"id\":\"%s\",\"how\":\"%s\",\"reason\":\"%s\"}", id, how, why); apps_broadcast(l); }
static void tg_put(const char *id) {                             /* "Put the save back" */
    static uint8_t cur[G1_SIZE + 1], good[G1_SIZE + 1]; char bd[500], sf[1100], st[1100]; tg_load(); TGuard *g = tg_byid(id);
    if (!g || !g->ask) { tg_result(id, "put", "gone"); return; }
    if (g->ask == ASK_FIXING || g_trp.active) { tg_result(id, "put", "busy"); return; }
    if (retroarch_running(&g_plcfg)) { tg_result(id, "put", "game_running"); return; }
    if (!tx_load(g->gen, g->path, cur) || !tg_good(g, good)) { tg_result(id, "put", "no_save"); return; }
    tr_backupdir(bd, sizeof bd); if (!g1_backup(g->path, bd)) { tg_result(id, "put", "backup_failed"); return; }
    int moved; if (!tr_state_clear(g->path, sf, sizeof sf, st, sizeof st, &moved)) { tg_result(id, "put", "write_failed"); return; }
    if (!sc_store(g->path, good, cur)) { if (moved) tr_state_undo(sf, st); tg_result(id, "put", "write_failed"); return; }
    logf_("save guard: %s: the player put the good save back", g->path); g->ask = ASK_NO; tg_save(); tg_result(id, "put", "");
}
static void tg_keep(const char *id) {                            /* "Keep this save": the bank is corrected */
    static uint8_t cur[G1_SIZE + 1], good[G1_SIZE + 1]; char un[TG_MOVES]; tg_load(); TGuard *g = tg_byid(id);
    if (!g || !g->ask) { tg_result(id, "keep", "gone"); return; }
    if (!g_conn || !g_authed) { tg_result(id, "keep", "offline"); return; }
    if (retroarch_running(&g_plcfg)) { tg_result(id, "keep", "game_running"); return; }
    if (g->ask == ASK_YES) {
        if (!tx_load(g->gen, g->path, cur) || !tg_good(g, good) || !tg_undone(g, cur, good, un)) { tg_result(id, "keep", "gone"); return; }
        for (int k = 0; k < g->nm; k++) if (un[k] && (!strcmp(g->m[k].kind, "trade") || !g->m[k].ref[0])) { tg_result(id, "keep", "trade"); return; }
        for (int k = 0; k < g->nm; k++) if (un[k]) g->m[k].kind[7] = 0, snprintf(g->m[k].who, sizeof g->m[k].who, "fix");          /* these are being corrected */
        g->ask = ASK_FIXING; if (!tg_save()) { tg_result(id, "keep", "write_failed"); return; }
    }
    bk_fix_ask(g);
}
static void tg_fixed(const char *id, const char *why) {           /* the bank answered */
    tg_load(); TGuard *g = tg_byid(id); if (!g || g->ask != ASK_FIXING) return;
    if (why[0]) { for (int k = 0; k < g->nm; k++) if (!strcmp(g->m[k].who, "fix")) g->m[k].who[0] = 0; g->ask = ASK_YES; tg_save(); tg_result(id, "keep", why); return; }
    static uint8_t cur[G1_SIZE + 1]; char f[420], path[1100]; int w = 0; snprintf(path, sizeof path, "%s", g->path); tg_file(path, f, sizeof f); if (tx_load(g->gen, path, cur)) g1_store(f, cur);          /* this is the good save now */
    for (int k = 0; k < g->nm; k++) if (!strcmp(g->m[k].who, "fix")) mv_unlog(g->m[k].pre, g->m[k].post, g->m[k].kind); else g->m[w++] = g->m[k];
    g->nm = w; g->ask = ASK_NO; logf_("save guard: %s: the player kept the older save, the bank is corrected", path); if (w) tg_save(); else tg_drop(path);
    tg_result(id, "keep", "");
}
static void sf_app(App *a, const char *line, int write);            /* safe.h */
static void safe_server_msg(const char *t, const char *line);

static void tr_mons(App *a, const char *line) {
    char v[12] = ""; long long from = 0, fg = 0; jstr(line, "v", v, sizeof v); jint(line, "from", &from); jint(line, "fg", &fg);
    char path[1100] = "", lang[4], game[300]; int rom, gen = tx_gen_of(v); static uint8_t sv[G1_SIZE + 1]; static TEnt en[300];
    if (!tr_game_for(v, path, sizeof path, lang, game, sizeof game, &rom) || !tx_load(gen, path, sv)) { tr_err(a, "no_save"); return; }
    int n = tx_list(gen, sv, en, 300, fg == 1 ? 1 : gen); if (from < 0) from = 0;
    char *l = malloc(TR_PAGE * 220 + 200); if (!l) return;
    int o = snprintf(l, 200, "{\"t\":\"trade_mons\",\"v\":\"%s\",\"gen\":%d,\"from\":%lld,\"total\":%d,\"mons\":[", v, gen, from, n);
    for (int i = (int)from; i < n && i < from + TR_PAGE; i++) {
        char nk[40], it[48]; jesc_buf(nk, sizeof nk, en[i].nick); jesc_buf(it, sizeof it, en[i].item ? g2_item_name(en[i].item) : "");
        o += snprintf(l + o, 220, "%s{\"w\":\"%c\",\"b\":%d,\"i\":%d,\"sp\":%d,\"name\":\"%s\",\"lv\":%d,\"nick\":\"%s\",\"it\":\"%s\",\"iid\":%d,\"no\":\"%s\"}", l[o - 1] == '[' ? "" : ",", en[i].ref.party ? 'p' : 'b', en[i].ref.box, en[i].ref.idx, en[i].species, tx_name(gen, en[i].species), en[i].level, nk, it, en[i].item, NO_NAME[en[i].no]);
    }
    snprintf(l + o, 8, "]}"); app_send(a, l); free(l);
}

/* read one Pokemon out of the save without changing it; back the save up first (this is what is about to be offered) */
static int tr_read_mon(const char *line, const char *v, char *hex, char *lang, char *game, size_t gn, char *why) {
    char path[1100] = "", wh[16] = ""; long long b = 0, i = 0; int rom, gen = tx_gen_of(v); static uint8_t sv[G1_SIZE + 1];
    jstr(line, "w", wh, sizeof wh); jint(line, "b", &b); jint(line, "i", &i);
    if (!tr_game_for(v, path, sizeof path, lang, game, gn, &rom) || !tx_load(gen, path, sv)) { strcpy(why, "no_save"); return 0; }
    if (retroarch_running(&g_plcfg)) { strcpy(why, "game_running"); return 0; }
    if (tg_blocked(path)) { strcpy(why, "old_save"); return 0; }
    if (!tx_load(gen, path, sv)) { strcpy(why, "no_save"); return 0; }
    g1_ref r = {wh[0] == 'p', (int)b, (int)i}; TMon m;
    if (!tx_take(gen, sv, &r, &m) || !tx_ok(&m)) { strcpy(why, "cannot_offer"); return 0; }          /* taken from a copy in memory only */
    if (tx_no_reason(&m, gen) == NO_MAIL) { strcpy(why, "mail"); return 0; }
    char bd[500]; tr_backupdir(bd, sizeof bd); if (!g1_backup(path, bd)) { strcpy(why, "backup_failed"); return 0; }
    tx_hex(&m, hex); return 1;
}

static void tr_remember(const char *line) {
    char tid[32] = ""; jstr(line, "tid", tid, sizeof tid); if (!tid[0] || strlen(line) >= sizeof g_tro[0].line) return;
    int slot = -1; for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid)) slot = i;
    if (slot < 0) for (int i = 0; i < TR_MAXOPEN; i++) if (!g_tro[i].tid[0]) { slot = i; break; }
    if (slot < 0) slot = 0;
    snprintf(g_tro[slot].tid, sizeof g_tro[slot].tid, "%s", tid); snprintf(g_tro[slot].line, sizeof g_tro[slot].line, "%s", line); g_tro[slot].at = time(NULL);
}
static void tr_forget(const char *tid) { for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid)) g_tro[i].tid[0] = 0; }
/* tell the server this Miychat can trade: an offer to a friend who is online without it is refused up front (their app would never show it) */
#define TRADE_PROTO 5                                               /* 2 = knows Gen 2 games, 3 = shows the final confirm to the answering side too, 4 = bank sides, 5 = the owner can revert a move; hello says which generations have a ROM here */
static int tr_gens_mask(void) {
    static const char *sys[] = {"GB", "GBC"}; int mask = 0;
    for (int k = 0; k < 2; k++) {
        char dir[500]; snprintf(dir, sizeof dir, "%s/Roms/%s", xroot(), sys[k]); DIR *d = opendir(dir); struct dirent *e; if (!d) continue;
        while ((e = readdir(d))) { const char *v = tx_variant_of(e->d_name); if (v[0]) mask |= 1 << (tx_gen_of(v) - 1); }
        closedir(d);
    }
    return mask;
}
/* The last "done" / "failed" report for a trade stays here until the server closes the trade: if the connection is down when it is sent (a server restart
 * in the moment the saves are written), it goes out again after the next login, so the other side is not left without the answer. */
static TMon g_tr_gone, g_tr_got; static char g_tr_v[12], g_tr_who[40], g_tr_moved[60], g_tr_post[1100];                       /* "KADABRA was traded for GRAVELER", and the copy of the save from after the trade */
static struct { char tid[32]; char line[220]; int tries; } g_rep;
static void tr_report(const char *tid, const char *line) {
    snprintf(g_rep.tid, sizeof g_rep.tid, "%s", tid); snprintf(g_rep.line, sizeof g_rep.line, "%s", line); g_rep.tries = 0; tr_to_server(line);
}
/* ... and in the file "trade_move" (the journal), from before the save is written until the server closes the trade: a power cut in between is settled at the next start (trade_start). */
static struct { char tid[32], user[64], path[1100], pre[1100], gone[120], got[120], h0[36], h1[36]; int cnt; } g_trj;          /* cnt: how many of the leaving one (or of the arriving one) were in the save before */
static void bk_hash(const uint8_t *b, char *out); static void bk_ask_list(int from);          /* bank.h */
#ifdef XFER_TEST
static void tr_crash(const char *at) { const char *e = getenv("MIYCHAT_TRADE_CRASH"); if (e && !strcmp(e, at)) _exit(9); }          /* tests: the power goes out here */
#else
#define tr_crash(at) ((void)0)
#endif
static int trj_save(const char *ph) {
    char p[400], t[410]; cfg_path(p, sizeof p, "trade_move"); snprintf(t, sizeof t, "%s.tmp", p); if (strpbrk(g_trj.path, "\t\n") || strpbrk(g_trj.pre, "\t\n")) return 0;
    FILE *f = fopen(t, "w"); if (!f) return 0;
    fprintf(f, "%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%d\n%s\n%s\n%s\nend\n", ph, g_trj.tid, g_trj.user, g_trj.path, g_trj.pre, g_trj.gone, g_trj.got, g_trj.h0, g_trj.h1, g_trj.cnt, g_tr_v, g_tr_who, g_tr_moved);
    int ok = !ferror(f) && fflush(f) == 0 && fsync(fileno(f)) == 0; if (fclose(f) != 0) ok = 0;
    if (!ok || rename(t, p) != 0) { unlink(t); return 0; }
    int d = open(g_dir, O_RDONLY); if (d >= 0) { (void)fsync(d); close(d); } return 1;
}
static int trj_load(char *ph, size_t pn) {
    char p[400], line[1300], cnt[16] = "", end[8] = ""; cfg_path(p, sizeof p, "trade_move"); FILE *f = fopen(p, "r"); if (!f) return 0;
    struct { char *o; size_t n; } F[] = { { ph, pn }, { g_trj.tid, sizeof g_trj.tid }, { g_trj.user, sizeof g_trj.user }, { g_trj.path, sizeof g_trj.path }, { g_trj.pre, sizeof g_trj.pre }, { g_trj.gone, sizeof g_trj.gone }, { g_trj.got, sizeof g_trj.got },
        { g_trj.h0, sizeof g_trj.h0 }, { g_trj.h1, sizeof g_trj.h1 }, { cnt, sizeof cnt }, { g_tr_v, sizeof g_tr_v }, { g_tr_who, sizeof g_tr_who }, { g_tr_moved, sizeof g_tr_moved }, { end, sizeof end } };
    for (size_t i = 0; i < sizeof F / sizeof *F && fgets(line, sizeof line, f); i++) { line[strcspn(line, "\n")] = 0; snprintf(F[i].o, F[i].n, "%s", line); }
    fclose(f); g_trj.cnt = atoi(cnt); if (!strcmp(end, "end")) return 1; logf_("trade: the journal cannot be read"); return 0;
}
static void trj_drop(const char *tid) { char p[400]; if (strcmp(g_trj.tid, tid)) return; cfg_path(p, sizeof p, "trade_move"); unlink(p); }
static void tr_report_clear(const char *tid) { trj_drop(tid); if (!strcmp(g_rep.tid, tid)) g_rep.tid[0] = 0; }
static void tr_report_resend(void) {
    Cfg c; cfg_load(&c); if (!g_rep.tid[0] || (!strcmp(g_rep.tid, g_trj.tid) && g_trj.user[0] && strcasecmp(c.user, g_trj.user))) return;          /* somebody else is logged in now */
    if (g_rep.tries < 3) { g_rep.tries++; tr_to_server(g_rep.line); } else tr_report_clear(g_rep.tid);
}
static int g_hello_mask = -1;                                      /* the generations last announced to the server */
static void tr_hello(void) {
    int m = tr_gens_mask(); char l[96]; snprintf(l, sizeof l, "{\"t\":\"trade_hello\",\"v\":%d,\"gens\":[%s%s%s]}", TRADE_PROTO, m & 1 ? "1" : "", m == 3 ? "," : "", m & 2 ? "2" : ""); tr_to_server(l); g_hello_mask = m;
}
static void trade_on_auth(void) { tr_hello(); tr_report_resend(); }
static void trade_app_attached(App *a) { tg_load(); for (int i = 0; i < g_tg_n; i++) if (g_tg[i].ask == ASK_YES) tg_tell(&g_tg[i], a);
    for (int i = 0; i < TR_MAXOPEN; i++) if (g_tro[i].tid[0]) app_send(a, g_tro[i].line); }

static void tr_notready(const char *tid, const char *why) {
    logf_("trade %s: cannot go on (%s)", tid, why);
    char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_notready\",\"tid\":\"%s\",\"reason\":\"%s\"}", tid, why); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"blocked\",\"reason\":\"%s\"}", tid, why); apps_broadcast(l);
    g_trp.active = 0;
}

/* trade_prepare: everything is checked and the new save is built in memory; nothing is written.
 * mine = what I give (my game's generation), theirs = what I get (their game's generation, converted for my game when the generations differ). */
static void tr_prepare(const char *line) {
    char tid[32] = "", mine[120] = "", theirs[120] = "", v[12] = "", tv[12] = "", lang[8] = "", from[12] = "", put[16] = "";
    jstr(line, "from", from, sizeof from); jstr(line, "put", put, sizeof put); int fb = !strcmp(from, "bank"), tb = !strcmp(put, "bank");          /* out of my bank / into my bank */
    jstr(line, "tid", tid, sizeof tid); jstr(line, "mine", mine, sizeof mine); jstr(line, "theirs", theirs, sizeof theirs); jstr(line, "game", v, sizeof v); jstr(line, "their_game", tv, sizeof tv); jstr(line, "lang", lang, sizeof lang);
    if (g_trp.active && g_trp.committed) return;                                        /* a write is in flight */
    g_trp.active = 0; g_trp.committed = 0; g_trp.nosave = 0; snprintf(g_trp.tid, sizeof g_trp.tid, "%s", tid);
    int gen = tx_gen_of(v), tgen = tv[0] ? tx_gen_of(tv) : gen;                           /* an older server frame has no their_game: same generation */
    int rev = jtrue(line, "revert"); TMon mm, tm0, tm;                                    /* the owner reverts a trade: back goes what came, wherever it is in the save and whatever it did since; nothing evolves */
    if (!tx_unhex(mine, &mm) || !tx_unhex(theirs, &tm0) || (!rev && mm.gen != gen) || tm0.gen != tgen || !tx_ok(&tm0)) { tr_notready(tid, "bad_pokemon"); return; }
    if (fb && tb) {                                                                       /* no save on this side: nothing to prepare, the server knows */
        tm = tm0; if (!rev) tx_evolve(&tm); g_trp.nosave = 1; char l[200];
        snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"ready\",\"get\":%d,\"gen\":%d,\"dest\":\"bank\",\"full\":0,\"nosave\":true}", tid, tm.raw[0], tm.gen); apps_broadcast(l); return;
    }
    if (fb) { snprintf(v, sizeof v, "%.11s", put); gen = tx_gen_of(v); }                    /* the save on this side is the one it goes into */
    if (!tb && (tx_no_reason(&tm0, gen) != NO_OK || !tx_convert(&tm0, gen, &tm))) { tr_notready(tid, "gen_mismatch"); return; }
    if (tb) tm = tm0; else if (!tx_ok(&tm)) { tr_notready(tid, "gen_mismatch"); return; }          /* e.g. a Gen 2 only Pokemon for a Gen 1 game */
    char path[1100] = "", gl[4] = "", game[300]; int rom;
    if (!tr_game_for(v, path, sizeof path, gl, game, sizeof game, &rom) || !tx_load(gen, path, g_trp.orig)) { tr_notready(tid, "no_save"); return; }
    if (strcmp(gl, lang)) { tr_notready(tid, "language"); return; }
    if (retroarch_running(&g_plcfg)) { tr_notready(tid, "game_running"); return; }
    if (tg_blocked(path)) { tr_notready(tid, "old_save"); return; }
    if (!tx_load(gen, path, g_trp.orig)) { tr_notready(tid, "no_save"); return; }                                   /* the guard may have put the good save back */
    if (rev && !fb) { TMon c; if (!tx_convert(&mm, gen, &c)) { tr_notready(tid, "gen_mismatch"); return; } mm = c; tx_ok(&mm); }
    memcpy(g_trp.work, g_trp.orig, G1_SIZE);
    static TEnt en[300]; int n = tx_list(gen, g_trp.work, en, 300, gen), hit = -1;
    for (int i = 0; i < n && hit < 0 && !fb; i++) {                                       /* our Pokemon must still be in the save, unchanged */
        static uint8_t sc[G1_SIZE]; memcpy(sc, g_trp.work, G1_SIZE); TMon x;
        if ((rev || en[i].species == mm.raw[0]) && tx_take(gen, sc, &en[i].ref, &x) && tx_ok(&x) && (rev ? tx_ident(&x, &mm) && bk_family(&x, &mm) : tx_same(&x, &mm))) hit = i;          /* tx_ok cleans leftovers after the name end mark, as at offer time */
    }
    if (hit < 0 && !fb) { tr_notready(tid, "changed"); return; }
    TMon gone; if (!fb && !tx_take(gen, g_trp.work, &en[hit].ref, &gone)) { tr_notready(tid, "cannot_offer"); return; }
    if (rev && !fb) { mm = gone; tx_ok(&mm); if (tx_no_reason(&mm, gen) == NO_MAIL) { tr_notready(tid, "mail"); return; } }
    if (fb) snprintf(g_tr_moved, sizeof g_tr_moved, "%s came in a trade", tx_name(tm.gen, tm.raw[0])); else if (tb) snprintf(g_tr_moved, sizeof g_tr_moved, "%s was traded away", tx_name(mm.gen, mm.raw[0]));
    else snprintf(g_tr_moved, sizeof g_tr_moved, "%s was traded for %s", tx_name(mm.gen, mm.raw[0]), tx_name(tm.gen, tm.raw[0]));
    g_tr_post[0] = 0; if (!rev) tx_evolve(&tm);
    int want = tr_dest_of(tid); g_trp.landed_party = 0; g_trp.party_full = 0;
    if (want && !tb) { if (tx_put_party(gen, g_trp.work, &tm)) g_trp.landed_party = 1; else g_trp.party_full = 1; }          /* party full: it goes to a box instead */
    if (!tb && !g_trp.landed_party && tx_put(gen, g_trp.work, &tm) < 0) { tr_notready(tid, "boxes_full"); return; }
    g_tr_gone = mm; g_tr_got = tm; snprintf(g_tr_v, sizeof g_tr_v, "%s", v); jstr(line, "with", g_tr_who, sizeof g_tr_who); if (!sc_check(gen, g_trp.orig, g_trp.work, fb ? NULL : &g_tr_gone, tb ? NULL : &g_tr_got)) { tr_notready(tid, "check_failed"); return; }          /* every other Pokemon must stay as it is */
    char bd[500]; tr_backupdir(bd, sizeof bd); if (!g1_backup(path, bd)) { tr_notready(tid, "backup_failed"); return; }
    { char w[120]; snprintf(w, sizeof w, "Trade, %s", g_tr_moved); if (!sc_begin(w, gen, path, g_trp.orig, g1_last_backup)) { tr_notready(tid, "backup_failed"); return; } }
    snprintf(g_trp.path, sizeof g_trp.path, "%s", path); snprintf(g_trp.backup, sizeof g_trp.backup, "%s", g1_last_backup); g_trp.gen = gen; g_trp.active = 1;
    { Cfg c; cfg_load(&c); memset(&g_trj, 0, sizeof g_trj); snprintf(g_trj.tid, sizeof g_trj.tid, "%s", tid); snprintf(g_trj.user, sizeof g_trj.user, "%s", c.user); snprintf(g_trj.path, sizeof g_trj.path, "%s", path); snprintf(g_trj.pre, sizeof g_trj.pre, "%s", g_trp.backup);
      if (!fb) tx_hex(&g_tr_gone, g_trj.gone); if (!tb) tx_hex(&g_tr_got, g_trj.got); bk_hash(g_trp.orig, g_trj.h0); bk_hash(g_trp.work, g_trj.h1); g_trj.cnt = bk_countf(gen, g_trp.orig, fb ? &g_tr_got : &g_tr_gone, 0);
      for (char *q = g_tr_who; *q; q++) if (*q == '\n') *q = ' '; }
    char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_ready\",\"tid\":\"%s\"}", tid); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"ready\",\"get\":%d,\"gen\":%d,\"dest\":\"%s\",\"full\":%d}", tid, tm.raw[0], tm.gen, tb ? "bank" : g_trp.landed_party ? "party" : "box", g_trp.party_full); apps_broadcast(l);
}

/* RetroArch loads the game's automatic save state when it starts (Onion turns that on) and writes its memory back to the .srm on exit: that would
 * put the old Pokemon back over the trade. So the .state.auto of that game is renamed next to itself; an undo renames it back. */
static int tr_state_aside(void) { return tr_state_clear(g_trp.path, g_trp.st_from, sizeof g_trp.st_from, g_trp.st_to, sizeof g_trp.st_to, &g_trp.state_moved); }
static void tr_state_back(void) {
    if (g_trp.state_moved) tr_state_undo(g_trp.st_from, g_trp.st_to);
    g_trp.state_moved = 0;
}
/* the save is written: a copy of the NEW save (to restore, and for the save guard), the logs and the Pokemon check. Returns how many Pokemon were checked */
static int tr_written(void) {
    const TMon *go = g_trj.gone[0] ? &g_tr_gone : NULL, *co = g_trj.got[0] ? &g_tr_got : NULL; char bd[500]; tr_backupdir(bd, sizeof bd);
    if (g1_backup(g_trp.path, bd)) { tg_add(g_trp.path, g_trp.backup, g1_last_backup, g_trp.gen, g_tr_v, "trade", go, co, "", g_tr_who); snprintf(g_tr_post, sizeof g_tr_post, "%s", g1_last_backup); mv_log(g_trp.backup, g_tr_post, "trade", g_tr_moved); }
    return sc_end(g_trp.gen, g_trp.path, g_trp.backup, go, co);
}
static void tr_go(const char *tid) {
    char l[260];
    if (g_trp.nosave && !strcmp(g_trp.tid, tid)) {                                        /* from the bank and into the bank: the server does it all */
        snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"go\"}", tid); apps_broadcast(l);
        snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"written\",\"auto_state\":0,\"checked\":0,\"nosave\":true}", tid); apps_broadcast(l); return;
    }
    if (!g_trp.active || strcmp(g_trp.tid, tid)) { snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"not_prepared\"}", tid); tr_to_server(l); return; }
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"go\"}", tid); apps_broadcast(l);          /* the app starts its scene; the result follows at once */
    static uint8_t now[G1_SIZE + 1]; const char *why = NULL; g_trp.state_moved = 0;
    if (retroarch_running(&g_plcfg)) why = "game_running";
    else if (!tx_load(g_trp.gen, g_trp.path, now) || memcmp(now, g_trp.orig, G1_SIZE)) why = "save_changed";                      /* the save is not what we prepared */
    else if (!trj_save("write")) why = "write_failed";
    else {
        tr_crash("journal"); int clear = tr_state_aside(); tr_crash("aside");                   /* before the save: a game started right after a power cut must not load the old state over it */
        g_trp.committed = clear; if (!clear) why = "write_failed"; else if (!sc_store(g_trp.path, g_trp.work, g_trp.orig)) { g_trp.committed = 0; tr_state_back(); why = "write_failed"; }
        tr_crash("stored");
    }
    if (why) { trj_drop(tid); snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"%s\"}", tid, why); tr_report(tid, l); g_trp.active = 0;
               snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"failed\",\"reason\":\"%s\"}", tid, why); apps_broadcast(l); return; }
    int nchk = tr_written(); trj_save("done"); tr_crash("done");
    snprintf(l, sizeof l, "{\"t\":\"trade_done\",\"tid\":\"%s\"}", tid); tr_report(tid, l); tr_crash("told");
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"written\",\"auto_state\":%d,\"checked\":%d}", tid, g_trp.state_moved, nchk); apps_broadcast(l);
}

/* at the start of msgd: a trade that was cut off while its save was written. What does the save say? The answer goes to the server after the login */
static void trade_start(void) {
    static uint8_t cur[G1_SIZE + 1]; char ph[8], h[36], l[260]; if (!trj_load(ph, sizeof ph)) return; int done = !strcmp(ph, "done");
    snprintf(g_trp.tid, sizeof g_trp.tid, "%s", g_trj.tid); snprintf(g_trp.path, sizeof g_trp.path, "%s", g_trj.path); snprintf(g_trp.backup, sizeof g_trp.backup, "%s", g_trj.pre); g_trp.gen = tx_gen_of(g_tr_v); g_trp.active = 0;
    int ok = tx_load(g_trp.gen, g_trp.path, cur), go = tx_unhex(g_trj.gone, &g_tr_gone), co = tx_unhex(g_trj.got, &g_tr_got); if (ok) bk_hash(cur, h); else h[0] = 0;
    if (!strcmp(ph, "write")) {
        if (ok && !strcmp(h, g_trj.h1)) { char sf[1100], st[1100]; tr_state_move(g_trp.path, sf, sizeof sf, st, sizeof st); tr_written(); done = 1; }
        else if (ok && !strcmp(h, g_trj.h0)) done = 0;
        else if (ok) {                                                                       /* played on since: did the Pokemon leave (or arrive)? */
            done = go ? bk_countf(g_trp.gen, cur, &g_tr_gone, 0) < g_trj.cnt : co && bk_countf(g_trp.gen, cur, &g_tr_got, 0) > g_trj.cnt;
            if (done) tg_add(g_trp.path, g_trp.backup, g_trp.path, g_trp.gen, g_tr_v, "trade", go ? &g_tr_gone : NULL, co ? &g_tr_got : NULL, "", g_tr_who);
        }
        logf_("trade %s was cut off while the save was written: %s", g_trj.tid, done ? "it is written" : "nothing was written"); trj_save(done ? "done" : "fail");
        if (!done && ok && !strcmp(h, g_trj.h0)) sc_note(g_trp.backup, "NOT WRITTEN: the power went out first. The save is as it was.");
    }
    if (done && ok && !strcmp(h, g_trj.h1)) { memcpy(g_trp.work, cur, G1_SIZE); g_trp.committed = 1; }          /* it can still be undone if the friend's side failed */
    if (done) snprintf(l, sizeof l, "{\"t\":\"trade_done\",\"tid\":\"%s\"}", g_trj.tid); else snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"power_cut\"}", g_trj.tid);
    tr_report(g_trj.tid, l);
}

static void tr_undo(const char *tid) {                                                  /* the other side could not write: put our save back (only if it is still the one we wrote) */
    char l[200]; static uint8_t cur[G1_SIZE + 1], bk[G1_SIZE + 1]; int undone = 0;
    if (g_trp.nosave && !strcmp(g_trp.tid, tid)) undone = 1;
    else if (g_trp.committed && !strcmp(g_trp.tid, tid) && tx_load(g_trp.gen, g_trp.path, cur) && !memcmp(cur, g_trp.work, G1_SIZE) && !retroarch_running(&g_plcfg) && tx_load(g_trp.gen, g_trp.backup, bk) && g1_store(g_trp.path, bk)) {
        undone = 1; tr_state_back(); if (g_tr_post[0]) { tg_undo(g_trp.path); mv_unlog(g_trp.backup, g_tr_post, "trade"); }
        sc_note(g_trp.backup, "UNDONE: the friend's side could not be saved, so the trade was undone and the save from before is back.");
    } else { snprintf(l, sizeof l, "{\"t\":\"trade_undo_failed\",\"tid\":\"%s\"}", tid); tr_to_server(l); }
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"%s\"}", tid, undone ? "undone" : "undo_failed");
    apps_broadcast(l); g_trp.active = 0; g_trp.committed = 0; g_trp.nosave = 0;
}

static void trade_server_msg(const char *t, const char *line) {
    char tid[32] = ""; jstr(line, "tid", tid, sizeof tid);
    if (!strcmp(t, "trade_offer") || !strcmp(t, "trade_counter")) {
        int fresh = 1; for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid) && !strcmp(g_tro[i].line, line)) fresh = 0;
        tr_remember(line); if (!fresh) return;
        char who[40] = "", hx[120] = "", what[60] = "a trade"; TMon m; jstr(line, !strcmp(t, "trade_offer") ? "from" : "by", who, sizeof who); jstr(line, "mon", hx, sizeof hx);
        if (tx_unhex(hx, &m) && tx_name(m.gen, m.raw[0])[0]) snprintf(what, sizeof what, "%s for a trade", tx_name(m.gen, m.raw[0]));
        Cfg c; cfg_load(&c); notify_as(&c, !strcmp(t, "trade_offer") ? "TRADE OFFER" : "TRADE REPLY", who, what);
    }
    else if (!strcmp(t, "trade_review")) tr_remember(line);                              /* the answering side's confirm screen: kept for an app that attaches later */
    else if (!strcmp(t, "trade_prepare")) { chime_warm(); tr_remember(line); tr_prepare(line); }
    else if (!strcmp(t, "trade_go")) tr_go(tid);
    else if (!strcmp(t, "trade_revert")) {                                                 /* the owner of the server reverts a move: the app asks the player */
        int fresh = 1; for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid)) fresh = 0;
        tr_remember(line); if (fresh) { Cfg c; cfg_load(&c); notify_as(&c, "POKEMON", "Miychat", "A move is being undone. Open Miychat."); }
    }
    else if (!strcmp(t, "trade_revert_end") || !strcmp(t, "trade_note_end")) tr_forget(tid);
    else if (!strcmp(t, "trade_here") || !strcmp(t, "trade_where_end")) safe_server_msg(t, line);
    else if (!strcmp(t, "trade_note")) {                                                   /* a question or a message about one Pokemon: kept for the app until it is answered */
        int fresh = 1; char k[16] = ""; for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid)) fresh = 0;
        jstr(line, "kind", k, sizeof k); tr_remember(line); Cfg c; cfg_load(&c);
        if (fresh) notify_as(&c, "POKEMON", "Miychat", !strcmp(k, "lost") ? "Is a Pokemon missing? Open Miychat." : !strcmp(k, "back") ? "You got a Pokemon back. It is in your bank." : "A bank move was cut off. Open Miychat.");
    }
    else if (!strcmp(t, "trade_closed")) tr_report_clear(tid);
    else if (!strcmp(t, "trade_undo")) { tr_report_clear(tid); tr_undo(tid); }
    else if (!strcmp(t, "trade_cancelled") || !strcmp(t, "trade_complete")) {
        tr_forget(tid); tr_report_clear(tid);
        if (g_trp.active && !strcmp(g_trp.tid, tid) && (!g_trp.committed || !strcmp(t, "trade_complete"))) { g_trp.active = 0; g_trp.committed = 0; }          /* done: nothing left to undo */
        if (!strcmp(g_trp.tid, tid)) g_trp.nosave = 0;
        bk_ask_list(0);
    }
}

static void tr_kill_sound(void) {                                                           /* a failed trade cuts the scene sound short */
    DIR *d = opendir("/proc"); if (!d) return; struct dirent *e;
    while ((e = readdir(d))) {
        int pid = atoi(e->d_name); if (pid <= 1) continue;
        char f[40], nm[40] = ""; snprintf(f, sizeof f, "/proc/%d/comm", pid); FILE *fp = fopen(f, "r"); if (!fp) continue;
        if (fgets(nm, sizeof nm, fp) && !strncmp(nm, "ffplay", 6)) kill(pid, SIGTERM);
        fclose(fp);
    }
    closedir(d);
}

static void trade_app(App *a, const char *line) {
    char t[24] = "", tid[32] = "", to[40] = "", v[12] = ""; jstr(line, "t", t, sizeof t); jstr(line, "tid", tid, sizeof tid); jstr(line, "to", to, sizeof to); jstr(line, "v", v, sizeof v);
    cfg_load(&g_plcfg);
    if (!strcmp(t, "trade_sfx")) {                                                         /* the trade scene's sound (one WAV per scene, started with the animation); obeys the Message sound setting */
        char nm[24] = ""; jstr(line, "name", nm, sizeof nm);
        static const char *const ok[] = { "trade_party", "trade_box", "trade_party_evo", "trade_box_evo", "trade_fail" };
        for (size_t i = 0; i < sizeof ok / sizeof *ok; i++) if (!strcmp(nm, ok[i])) { Cfg c; cfg_load(&c); if (!strcmp(nm, "trade_fail")) tr_kill_sound(); chime_secs(&c, nm, 14); break; }
        return;
    }
    if (!strcmp(t, "trade_games")) { if (g_conn && g_authed && tr_gens_mask() != g_hello_mask) tr_hello(); tr_games(a); return; }          /* a ROM was added since the last hello: tell the server */
    if (!strcmp(t, "trade_mons")) { tr_mons(a, line); return; }
    if (!strcmp(t, "trade_old_put") || !strcmp(t, "trade_old_keep")) { char id[20] = ""; jstr(line, "id", id, sizeof id); if (!strcmp(t, "trade_old_put")) tg_put(id); else tg_keep(id); return; }
    if (!strcmp(t, "trade_backups")) { tr_backup_list(a, line); return; }
    if (!strcmp(t, "trade_restore")) { sf_app(a, line, 1); return; }
    if (!strcmp(t, "trade_restore_look")) { sf_app(a, line, 0); return; }
    if (!g_conn || !g_authed) { tr_err(a, "offline"); return; }
    char hex[120], lang[8] = "en", game[300], why[24] = "", l[500], et[60], ei[40];
    if (!strcmp(t, "trade_peer")) { char w[40] = "", ew[90]; jstr(line, "who", w, sizeof w); jesc_buf(ew, sizeof ew, w); snprintf(l, sizeof l, "{\"t\":\"trade_peer\",\"who\":\"%s\"}", ew); tr_to_server(l); return; }
    if (!strcmp(t, "trade_note_ok")) { jesc_buf(ei, sizeof ei, tid); snprintf(l, sizeof l, "{\"t\":\"trade_note_ok\",\"tid\":\"%s\",\"yes\":%s}", ei, jtrue(line, "yes") ? "true" : "false"); tr_to_server(l); return; }
    if (!strcmp(t, "trade_revert_ok")) {
        for (int i = 0; i < TR_MAXOPEN; i++) if (tid[0] && !strcmp(g_tro[i].tid, tid) && strstr(g_tro[i].line, "\"trade_revert\"")) {
            char k[16] = ""; jstr(g_tro[i].line, "kind", k, sizeof k); if (strcmp(k, "trade")) { bk_revert(a, g_tro[i].line); return; }
            jesc_buf(ei, sizeof ei, tid); snprintf(l, sizeof l, "{\"t\":\"trade_revert_ok\",\"tid\":\"%s\"}", ei); tr_to_server(l); return;
        }
        tr_err(a, "no_trade"); return;
    }
    if (!strcmp(t, "trade_pick") || !strcmp(t, "trade_confirm")) { char d[12] = ""; jstr(line, "dest", d, sizeof d); if (d[0] && tid[0]) tr_dest_set(tid, !strcmp(d, "party")); }
    if (!strcmp(t, "trade_offer") || !strcmp(t, "trade_pick")) {
        char bid[32] = ""; jstr(line, "bank", bid, sizeof bid); jesc_buf(et, sizeof et, to); jesc_buf(ei, sizeof ei, tid);
        if (bid[0]) {                                                                      /* one from the bank: the server has it */
            for (char *q = bid; *q; q++) if (!isxdigit((unsigned char)*q)) { tr_err(a, "not_there"); return; }
            if (!strcmp(t, "trade_offer")) snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"bank\":\"%s\"}", et, bid); else snprintf(l, sizeof l, "{\"t\":\"trade_counter\",\"tid\":\"%s\",\"bank\":\"%s\"}", ei, bid);
            tr_to_server(l); return;
        }
        if (!tr_read_mon(line, v, hex, lang, game, sizeof game, why)) { tr_err(a, why); return; }
        if (!strcmp(t, "trade_offer")) snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"mon\":\"%s\"}", et, v, lang, hex);
        else snprintf(l, sizeof l, "{\"t\":\"trade_counter\",\"tid\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"mon\":\"%s\"}", ei, v, lang, hex);
        tr_to_server(l); return;
    }
    if (!strcmp(t, "trade_confirm")) chime_warm();
    if (!strcmp(t, "trade_confirm") || !strcmp(t, "trade_cancel")) { char put[16] = "", ep[40]; jstr(line, "put", put, sizeof put); jesc_buf(ep, sizeof ep, put); jesc_buf(ei, sizeof ei, tid);
        if (put[0]) snprintf(l, sizeof l, "{\"t\":\"%s\",\"tid\":\"%s\",\"put\":\"%s\"}", t, ei, ep); else snprintf(l, sizeof l, "{\"t\":\"%s\",\"tid\":\"%s\"}", t, ei); tr_to_server(l); return; }
    if (!strcmp(t, "trade_retry")) {                                                      /* the player fixed what blocked the trade (closed the game...): ask for the prepare again */
        for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid) && strstr(g_tro[i].line, "trade_prepare")) { tr_prepare(g_tro[i].line); return; }
        tr_err(a, "no_trade"); return;
    }
    tr_err(a, "unknown");
}
#endif
