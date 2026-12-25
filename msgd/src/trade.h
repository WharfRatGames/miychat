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
    char tid[32]; int active, committed, gen; int landed_party, party_full; char path[1100], backup[1100]; int state_moved; char st_from[1100], st_to[1100];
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

static void tr_err(App *a, const char *reason) { char l[160]; snprintf(l, sizeof l, "{\"t\":\"trade_error\",\"reason\":\"%s\"}", reason); if (a) app_send(a, l); else apps_broadcast(l); }
static void tr_to_server(const char *l) { if (g_conn && g_authed) ws_send(g_conn, 1, l, strlen(l)); }

static void tr_games(App *a) {
    char l[1800]; int n = snprintf(l, sizeof l, "{\"t\":\"trade_games\",\"games\":[");
    for (int i = 0; i < TR_NV; i++) {
        const char *Vi = TR_V[i];
        char path[1100] = "", lang[4] = "en", game[300] = ""; int rom; int has = tr_game_for(Vi, path, sizeof path, lang, game, sizeof game, &rom);
        if (!rom) continue;
        char eg[340]; jesc_buf(eg, sizeof eg, game);
        n += snprintf(l + n, sizeof l - n, "%s{\"v\":\"%s\",\"gen\":%d,\"game\":\"%s\",\"lang\":\"%s\",\"save\":%s}", l[n - 1] == '[' ? "" : ",", Vi, tx_gen_of(Vi), eg, lang, has ? "true" : "false");
    }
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
    char *l = malloc(n * 700 + 200); if (!l) return; int o = snprintf(l, 200, "{\"t\":\"trade_backups\",\"v\":\"%s\",\"items\":[", v);
    static uint8_t sv[G1_SIZE + 1]; static TEnt en[300];
    for (int i = 0; i < n; i++) {
        char p[1100]; snprintf(p, sizeof p, "%.500s/%.300s", bd, names[i]); int party = 0, boxes = 0, ok = tx_load(gen, p, sv);
        if (ok) { int c = tx_list(gen, sv, en, 300, gen); for (int k = 0; k < c; k++) { if (en[k].ref.party) party++; else boxes++; } }
        const char *ts = names[i] + strlen(stem) + 3; char when[24] = "";                                        /* YYYYMMDD-HHMMSS -> "YYYY-MM-DD HH:MM" */
        if (strlen(ts) >= 15 && ts[8] == '-') snprintf(when, sizeof when, "%.4s-%.2s-%.2s %.2s:%.2s", ts, ts + 4, ts + 6, ts + 9, ts + 11);
        char ef[640]; jesc_buf(ef, sizeof ef, names[i]);
        o += snprintf(l + o, 700, "%s{\"f\":\"%s\",\"when\":\"%s\",\"ok\":%s,\"party\":%d,\"boxes\":%d}", l[o - 1] == '[' ? "" : ",", ef, when, ok ? "true" : "false", party, boxes);
    }
    snprintf(l + o, 8, "]}"); app_send(a, l); free(l);
}
static int tr_state_move(const char *savepath, char *from, size_t fn, char *to, size_t tn) {          /* 1 = the game had an automatic state and it is now set aside */
    const char *sv = strstr(savepath, "/saves/"), *last = NULL; while (sv) { last = sv; sv = strstr(sv + 1, "/saves/"); }
    size_t n = strlen(savepath); if (!last || n < 5 || strcmp(savepath + n - 4, ".srm")) return 0;
    snprintf(from, fn, "%.*s/states/%.*s.state.auto", (int)(last - savepath), savepath, (int)(n - 4 - (last + 7 - savepath)), last + 7);
    snprintf(to, tn, "%s.before-trade", from);
    if (rename(from, to) != 0) return 0;
    char x[1200], y[1200]; snprintf(x, sizeof x, "%s.png", from); snprintf(y, sizeof y, "%s.png", to); rename(x, y); return 1;
}
/* ---------- revert guard: if a game puts the old save back after a trade, put the traded one back ----------
 * RetroArch can start from an old save state and write its memory over the save on exit. After each trade the save, the copy from before it and
 * the copy from after it are remembered (file "trade_guard"). When RetroArch is not running and the save is byte-identical to the PRE-trade copy,
 * nobody has played on it: it was reverted, so the post-trade copy is written back (and the game's automatic state set aside again).
 * Once the save differs from both (it was played) or after 3 days the entry is forgotten; a restore or an undo forgets it at once. */
#define TG_MAX 8
typedef struct { char path[1100], pre[1100], post[1100]; int gen; long long t; } TGuard;
static TGuard g_tg[TG_MAX]; static int g_tg_n;
static void tg_save(void) {
    char p[400], tmp[420]; cfg_path(p, sizeof p, "trade_guard"); snprintf(tmp, sizeof tmp, "%s.tmp", p); FILE *f = fopen(tmp, "w"); if (!f) return;
    for (int i = 0; i < g_tg_n; i++) fprintf(f, "%d\t%lld\t%s\t%s\t%s\n", g_tg[i].gen, g_tg[i].t, g_tg[i].path, g_tg[i].pre, g_tg[i].post);
    fclose(f); rename(tmp, p);
}
static void tg_load(void) {
    char p[400]; cfg_path(p, sizeof p, "trade_guard"); FILE *f = fopen(p, "r"); g_tg_n = 0; if (!f) return;
    char line[3400];
    while (g_tg_n < TG_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0; TGuard *g = &g_tg[g_tg_n]; char *a = strtok(line, "\t"), *b = strtok(NULL, "\t"), *c = strtok(NULL, "\t"), *d = strtok(NULL, "\t"), *e = strtok(NULL, "\t");
        if (!a || !b || !c || !d || !e || strlen(c) >= sizeof g->path || strlen(d) >= sizeof g->pre || strlen(e) >= sizeof g->post) continue;
        g->gen = atoi(a); g->t = atoll(b); snprintf(g->path, sizeof g->path, "%s", c); snprintf(g->pre, sizeof g->pre, "%s", d); snprintf(g->post, sizeof g->post, "%s", e); g_tg_n++;
    }
    fclose(f);
}
static void tg_drop(const char *path) {
    tg_load(); int w = 0; for (int i = 0; i < g_tg_n; i++) if (strcmp(g_tg[i].path, path)) g_tg[w++] = g_tg[i];
    if (w != g_tg_n) { g_tg_n = w; tg_save(); }
}
static void tg_add(const char *path, const char *pre, const char *post, int gen) {
    if (strchr(path, '\t') || strchr(pre, '\t') || strchr(post, '\t') || strchr(path, '\n') || strchr(pre, '\n') || strchr(post, '\n')) return;
    tg_load(); int w = 0; for (int i = 0; i < g_tg_n; i++) if (strcmp(g_tg[i].path, path)) g_tg[w++] = g_tg[i];
    g_tg_n = w; if (g_tg_n >= TG_MAX) { memmove(g_tg, g_tg + 1, sizeof g_tg[0] * (TG_MAX - 1)); g_tg_n = TG_MAX - 1; }
    TGuard *g = &g_tg[g_tg_n++]; snprintf(g->path, sizeof g->path, "%s", path); snprintf(g->pre, sizeof g->pre, "%s", pre); snprintf(g->post, sizeof g->post, "%s", post); g->gen = gen; g->t = (long long)time(NULL);
    tg_save();
}
static void trade_tick(void) {
    static long long next; long long now = mono_ms(); if (now < next) return;
    const char *iv = getenv("MIYCHAT_GUARD_MS"); next = now + (iv ? atoi(iv) : 15000);
    if (g_trp.active) return;
    char gp[400]; struct stat gs; cfg_path(gp, sizeof gp, "trade_guard"); if (stat(gp, &gs) != 0) return;                      /* nothing is guarded */
    tg_load(); if (!g_tg_n || retroarch_running(&g_plcfg)) return;
    static uint8_t cur[G1_SIZE + 1], pre[G1_SIZE + 1], post[G1_SIZE + 1];
    for (int i = 0; i < g_tg_n; i++) {
        TGuard g = g_tg[i];
        if ((long long)time(NULL) - g.t > 3 * 86400 || !tx_load(g.gen, g.path, cur) || !tx_load(g.gen, g.pre, pre) || !tx_load(g.gen, g.post, post)) { tg_drop(g.path); return; }
        if (!memcmp(cur, post, G1_SIZE)) continue;                                                                         /* still the traded save: keep watching */
        if (memcmp(cur, pre, G1_SIZE)) { tg_drop(g.path); return; }                                                        /* played, or changed on purpose: done */
        if (!g1_store(g.path, post)) continue;                                                                             /* reverted: put the traded save back */
        char sf[1100], st[1100]; int moved = tr_state_move(g.path, sf, sizeof sf, st, sizeof st);
        logf_("trade guard: %s was reverted by the game, the traded save is back%s", g.path, moved ? " (automatic state set aside)" : "");
        char l[300]; snprintf(l, sizeof l, "{\"t\":\"trade_reverted\",\"auto_state\":%d}", moved); apps_broadcast(l);
        notify_as(&g_plcfg, "TRADE", "Miychat", "The game put the old save back. Your traded Pokemon is back.");
        tg_drop(g.path); return;
    }
}
static void tr_restore(App *a, const char *line) {
    char v[12] = "", f[300] = "", path[1100] = "", stem[300]; jstr(line, "v", v, sizeof v); jstr(line, "f", f, sizeof f);
    if (!tr_stem_for(v, path, sizeof path, stem, sizeof stem)) { tr_err(a, "no_save"); return; }
    size_t sl = strlen(stem), fl = strlen(f);                                                              /* only one of this game's own backups, never a path */
    if (strchr(f, '/') || strncmp(f, stem, sl) || strncmp(f + sl, " - ", 3) || fl < 5 || strcmp(f + fl - 4, ".srm")) { tr_err(a, "bad_backup"); return; }
    if (g_trp.active) { tr_err(a, "busy"); return; }                                                       /* a trade is half done */
    if (retroarch_running(&g_plcfg)) { tr_err(a, "game_running"); return; }
    char bd[500], bp[1100]; tr_backupdir(bd, sizeof bd); snprintf(bp, sizeof bp, "%.500s/%.300s", bd, f);
    static uint8_t data[G1_SIZE + 1]; if (!tx_load(tx_gen_of(v), bp, data)) { tr_err(a, "bad_backup"); return; }           /* read first: the backup of the current save below may prune the oldest copy */
    if (!g1_backup(path, bd)) { tr_err(a, "backup_failed"); return; }
    if (!g1_store(path, data)) { tr_err(a, "write_failed"); return; }
    tg_drop(path);                                                                                              /* a deliberate roll-back: the guard must not undo it */
    char sf[1100], st[1100]; int moved = tr_state_move(path, sf, sizeof sf, st, sizeof st);                    /* the game must not load an old state over the restored save */
    char l[400], ef[340]; jesc_buf(ef, sizeof ef, f); snprintf(l, sizeof l, "{\"t\":\"trade_restored\",\"v\":\"%s\",\"f\":\"%s\",\"auto_state\":%d}", v, ef, moved); app_send(a, l);
}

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
#define TRADE_PROTO 3                                               /* 2 = knows Gen 2 games, 3 = shows the final confirm to the answering side too; hello says which generations have a ROM here */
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
static struct { char tid[32]; char line[220]; int tries; } g_rep;
static void tr_report(const char *tid, const char *line) {
    snprintf(g_rep.tid, sizeof g_rep.tid, "%s", tid); snprintf(g_rep.line, sizeof g_rep.line, "%s", line); g_rep.tries = 0; tr_to_server(line);
}
static void tr_report_resend(void) { if (g_rep.tid[0] && g_rep.tries < 3) { g_rep.tries++; tr_to_server(g_rep.line); } else if (g_rep.tid[0]) g_rep.tid[0] = 0; }
static void tr_report_clear(const char *tid) { if (!strcmp(g_rep.tid, tid)) g_rep.tid[0] = 0; }
static int g_hello_mask = -1;                                      /* the generations last announced to the server */
static void tr_hello(void) {
    int m = tr_gens_mask(); char l[96]; snprintf(l, sizeof l, "{\"t\":\"trade_hello\",\"v\":%d,\"gens\":[%s%s%s]}", TRADE_PROTO, m & 1 ? "1" : "", m == 3 ? "," : "", m & 2 ? "2" : ""); tr_to_server(l); g_hello_mask = m;
}
static void trade_on_auth(void) { tr_hello(); tr_report_resend(); }
static void trade_app_attached(App *a) { for (int i = 0; i < TR_MAXOPEN; i++) if (g_tro[i].tid[0]) app_send(a, g_tro[i].line); }

static void tr_notready(const char *tid, const char *why) {
    logf_("trade %s: cannot go on (%s)", tid, why);
    char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_notready\",\"tid\":\"%s\",\"reason\":\"%s\"}", tid, why); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"blocked\",\"reason\":\"%s\"}", tid, why); apps_broadcast(l);
    g_trp.active = 0;
}

/* trade_prepare: everything is checked and the new save is built in memory; nothing is written.
 * mine = what I give (my game's generation), theirs = what I get (their game's generation, converted for my game when the generations differ). */
static void tr_prepare(const char *line) {
    char tid[32] = "", mine[120] = "", theirs[120] = "", v[12] = "", tv[12] = "", lang[8] = "";
    jstr(line, "tid", tid, sizeof tid); jstr(line, "mine", mine, sizeof mine); jstr(line, "theirs", theirs, sizeof theirs); jstr(line, "game", v, sizeof v); jstr(line, "their_game", tv, sizeof tv); jstr(line, "lang", lang, sizeof lang);
    if (g_trp.active && g_trp.committed) return;                                        /* a write is in flight */
    g_trp.active = 0; g_trp.committed = 0; snprintf(g_trp.tid, sizeof g_trp.tid, "%s", tid);
    int gen = tx_gen_of(v), tgen = tv[0] ? tx_gen_of(tv) : gen;                           /* an older server frame has no their_game: same generation */
    TMon mm, tm0, tm;
    if (!tx_unhex(mine, &mm) || !tx_unhex(theirs, &tm0) || mm.gen != gen || tm0.gen != tgen || !tx_ok(&tm0)) { tr_notready(tid, "bad_pokemon"); return; }
    if (tx_no_reason(&tm0, gen) != NO_OK || !tx_convert(&tm0, gen, &tm) || !tx_ok(&tm)) { tr_notready(tid, "gen_mismatch"); return; }          /* e.g. a Gen 2 only Pokemon for a Gen 1 game */
    char path[1100] = "", gl[4] = "", game[300]; int rom;
    if (!tr_game_for(v, path, sizeof path, gl, game, sizeof game, &rom) || !tx_load(gen, path, g_trp.orig)) { tr_notready(tid, "no_save"); return; }
    if (strcmp(gl, lang)) { tr_notready(tid, "language"); return; }
    if (retroarch_running(&g_plcfg)) { tr_notready(tid, "game_running"); return; }
    memcpy(g_trp.work, g_trp.orig, G1_SIZE);
    static TEnt en[300]; int n = tx_list(gen, g_trp.work, en, 300, gen), hit = -1;
    for (int i = 0; i < n && hit < 0; i++) {                                              /* our Pokemon must still be in the save, unchanged */
        static uint8_t sc[G1_SIZE]; memcpy(sc, g_trp.work, G1_SIZE); TMon x;
        if (en[i].species == mm.raw[0] && tx_take(gen, sc, &en[i].ref, &x) && tx_ok(&x) && tx_same(&x, &mm)) hit = i;          /* tx_ok cleans leftovers after the name end mark, as at offer time */
    }
    if (hit < 0) { tr_notready(tid, "changed"); return; }
    TMon gone; if (!tx_take(gen, g_trp.work, &en[hit].ref, &gone)) { tr_notready(tid, "cannot_offer"); return; }
    tx_evolve(&tm);
    int want = tr_dest_of(tid); g_trp.landed_party = 0; g_trp.party_full = 0;
    if (want) { if (tx_put_party(gen, g_trp.work, &tm)) g_trp.landed_party = 1; else g_trp.party_full = 1; }          /* party full: it goes to a box instead */
    if (!g_trp.landed_party && tx_put(gen, g_trp.work, &tm) < 0) { tr_notready(tid, "boxes_full"); return; }
    char bd[500]; tr_backupdir(bd, sizeof bd); if (!g1_backup(path, bd)) { tr_notready(tid, "backup_failed"); return; }
    snprintf(g_trp.path, sizeof g_trp.path, "%s", path); snprintf(g_trp.backup, sizeof g_trp.backup, "%s", g1_last_backup); g_trp.gen = gen; g_trp.active = 1;
    char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_ready\",\"tid\":\"%s\"}", tid); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"ready\",\"get\":%d,\"gen\":%d,\"dest\":\"%s\",\"full\":%d}", tid, tm.raw[0], gen, g_trp.landed_party ? "party" : "box", g_trp.party_full); apps_broadcast(l);
}

/* RetroArch loads the game's automatic save state when it starts (Onion turns that on) and writes its memory back to the .srm on exit: that would
 * put the old Pokemon back over the trade. So the .state.auto of that game is renamed next to itself; an undo renames it back. */
static void tr_state_aside(void) { g_trp.state_moved = tr_state_move(g_trp.path, g_trp.st_from, sizeof g_trp.st_from, g_trp.st_to, sizeof g_trp.st_to); }
static void tr_state_back(void) {
    if (!g_trp.state_moved) return; char a[1200], b[1200]; struct stat st;
    if (stat(g_trp.st_from, &st) != 0) rename(g_trp.st_to, g_trp.st_from);                  /* only when the game has not made a new one meanwhile */
    snprintf(a, sizeof a, "%s.png", g_trp.st_from); snprintf(b, sizeof b, "%s.png", g_trp.st_to); if (stat(a, &st) != 0) rename(b, a);
    g_trp.state_moved = 0;
}
static void tr_go(const char *tid) {
    char l[200];
    if (!g_trp.active || strcmp(g_trp.tid, tid)) { snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"not_prepared\"}", tid); tr_to_server(l); return; }
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"go\"}", tid); apps_broadcast(l);          /* the app starts its scene; the result follows at once */
    static uint8_t now[G1_SIZE + 1]; const char *why = NULL;
    if (retroarch_running(&g_plcfg)) why = "game_running";
    else if (!tx_load(g_trp.gen, g_trp.path, now) || memcmp(now, g_trp.orig, G1_SIZE)) why = "save_changed";                      /* the save is not what we prepared */
    else { g_trp.committed = 1; if (!g1_store(g_trp.path, g_trp.work)) { g_trp.committed = 0; why = "write_failed"; } }
    if (why) { snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"%s\"}", tid, why); tr_report(tid, l); g_trp.active = 0;
               snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"failed\",\"reason\":\"%s\"}", tid, why); apps_broadcast(l); return; }
    tr_state_aside();
    { char bd[500]; tr_backupdir(bd, sizeof bd); if (g1_backup(g_trp.path, bd)) tg_add(g_trp.path, g_trp.backup, g1_last_backup, g_trp.gen); }          /* a copy of the NEW save too: to restore, and for the revert guard */
    snprintf(l, sizeof l, "{\"t\":\"trade_done\",\"tid\":\"%s\"}", tid); tr_report(tid, l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"written\",\"auto_state\":%d}", tid, g_trp.state_moved); apps_broadcast(l);
}

static void tr_undo(const char *tid) {                                                  /* the other side could not write: put our save back (only if it is still the one we wrote) */
    char l[200]; static uint8_t cur[G1_SIZE + 1], bk[G1_SIZE + 1];
    if (g_trp.committed && !strcmp(g_trp.tid, tid) && tx_load(g_trp.gen, g_trp.path, cur) && !memcmp(cur, g_trp.work, G1_SIZE) && tx_load(g_trp.gen, g_trp.backup, bk) && g1_store(g_trp.path, bk))
        snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"undone\"}", tid);
    else snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"undo_failed\"}", tid);
    if (strstr(l, "\"undone\"")) { tr_state_back(); tg_drop(g_trp.path); }
    apps_broadcast(l); g_trp.active = 0; g_trp.committed = 0;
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
    else if (!strcmp(t, "trade_prepare")) { tr_remember(line); tr_prepare(line); }
    else if (!strcmp(t, "trade_go")) tr_go(tid);
    else if (!strcmp(t, "trade_undo")) { tr_report_clear(tid); tr_undo(tid); }
    else if (!strcmp(t, "trade_cancelled") || !strcmp(t, "trade_complete")) {
        tr_forget(tid); tr_report_clear(tid);
        if (g_trp.active && !strcmp(g_trp.tid, tid) && (!g_trp.committed || !strcmp(t, "trade_complete"))) { g_trp.active = 0; g_trp.committed = 0; }          /* done: nothing left to undo */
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
    if (!strcmp(t, "trade_backups")) { tr_backup_list(a, line); return; }
    if (!strcmp(t, "trade_restore")) { tr_restore(a, line); return; }
    if (!g_conn || !g_authed) { tr_err(a, "offline"); return; }
    char hex[120], lang[8] = "en", game[300], why[24] = "", l[500], et[60], ei[40];
    if (!strcmp(t, "trade_peer")) { char w[40] = "", ew[90]; jstr(line, "who", w, sizeof w); jesc_buf(ew, sizeof ew, w); snprintf(l, sizeof l, "{\"t\":\"trade_peer\",\"who\":\"%s\"}", ew); tr_to_server(l); return; }
    if (!strcmp(t, "trade_pick") || !strcmp(t, "trade_confirm")) { char d[12] = ""; jstr(line, "dest", d, sizeof d); if (d[0] && tid[0]) tr_dest_set(tid, !strcmp(d, "party")); }
    if (!strcmp(t, "trade_offer") || !strcmp(t, "trade_pick")) {
        if (!tr_read_mon(line, v, hex, lang, game, sizeof game, why)) { tr_err(a, why); return; }
        jesc_buf(et, sizeof et, to); jesc_buf(ei, sizeof ei, tid);
        if (!strcmp(t, "trade_offer")) snprintf(l, sizeof l, "{\"t\":\"trade_offer\",\"to\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"mon\":\"%s\"}", et, v, lang, hex);
        else snprintf(l, sizeof l, "{\"t\":\"trade_counter\",\"tid\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"mon\":\"%s\"}", ei, v, lang, hex);
        tr_to_server(l); return;
    }
    if (!strcmp(t, "trade_confirm") || !strcmp(t, "trade_cancel")) { jesc_buf(ei, sizeof ei, tid); snprintf(l, sizeof l, "{\"t\":\"%s\",\"tid\":\"%s\"}", t, ei); tr_to_server(l); return; }
    if (!strcmp(t, "trade_retry")) {                                                      /* the player fixed what blocked the trade (closed the game...): ask for the prepare again */
        for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid) && strstr(g_tro[i].line, "trade_prepare")) { tr_prepare(g_tro[i].line); return; }
        tr_err(a, "no_trade"); return;
    }
    tr_err(a, "unknown");
}
#endif
