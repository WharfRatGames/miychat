/* safe.h - old saves and restored backups: rather two of a Pokemon than none. The server knows from its log where every Pokemon should be (server/monsafe.py).
 *
 *   after a login and when a save changed        the saves are compared with that list; one that is in none of them is reported (trade_lost) and the server has the player asked
 *   restoring a backup                          the moves made after it are done again in the restored save: what came later is put in, what left is taken out - only if it is
 *                                               certainly somewhere else. Not online or no answer: the backup goes back as it is and nothing is taken out.
 * App -> msgd:  trade_restore_look {v,f} -> trade_restore_plan {v,f,checked,items:[{mon,act,who,at}]}      act: put | take | left (stays, may be a copy) | bank (no room: into the bank) */
#ifndef SAFE_H
#define SAFE_H
#define SF_MAX 40
#define SF_CHECK 1
#define SF_LOOK 2
#define SF_DO 3
typedef struct { char mon[112], ref[24], game[12], at[12], who[24], act[6]; int away, sure, lost; } SFItem;
static SFItem g_sf[SF_MAX]; static int g_sfn, g_sf_mode, g_sf_id, g_sf_due; static long long g_sf_end, g_sf_next;
static struct { char v[12], path[1100]; struct timespec at; } g_sfg[TR_NV]; static int g_sfgn;          /* the games with a save on this card */
static char g_sf_v[12], g_sf_f[300]; static int g_sf_was = 1;

static void sf_games(void) {
    g_sfgn = 0;
    for (int i = 0; i < TR_NV; i++) { char p[1100] = "", lang[8], game[300]; int rom; if (tr_game_for(TR_V[i], p, sizeof p, lang, game, sizeof game, &rom)) { snprintf(g_sfg[g_sfgn].v, sizeof g_sfg[0].v, "%s", TR_V[i]); snprintf(g_sfg[g_sfgn].path, sizeof g_sfg[0].path, "%s", p); struct stat st; memset(&g_sfg[g_sfgn].at, 0, sizeof g_sfg[0].at); if (!stat(p, &st)) g_sfg[g_sfgn].at = st.st_mtim; g_sfgn++; } }
}
static const char *sf_path(const char *v) { for (int i = 0; i < g_sfgn; i++) if (!strcmp(g_sfg[i].v, v)) return g_sfg[i].path; return NULL; }
/* this individual in a save (any level, any stage of evolution); out = as it is now, ref = where. 2 = it is there but cannot be taken out: the last one in the party, or at the day care */
static int sf_find(int gen, uint8_t *sv, const TMon *want, TMon *out, g1_ref *ref) {
    static TEnt en[300]; static uint8_t sc[G1_SIZE]; TMon m, x; if (!tx_convert(want, gen, &m)) return 0; tx_ok(&m); int n = tx_list(gen, sv, en, 300, gen);
    for (int i = 0; i < n; i++) { memcpy(sc, sv, G1_SIZE); if (tx_take(gen, sc, &en[i].ref, &x) && tx_ok(&x) && tx_ident(&x, &m) && bk_family(&x, &m)) { if (out) *out = x; if (ref) *ref = en[i].ref; return 1; } }
    if (bk_countf(gen, sv, &m, 1) > 0) return 2;
    int o = gen == 2 ? 6 : 12, d = gen == 2 ? 21 : 27, a = gen == 2 ? G2_MAIN_A : 0x2CF4, z = gen == 2 ? g2_L->main_z - 32 : 0x2D2C, p0 = gen == 2 ? G2_PARTY : z, p1 = gen == 2 ? G2_PARTY + 0x1AC : z;
    if (gen == 1 && !sv[0x2CF4]) return 0;                                                       /* wDayCareInUse */
    for (int i = a; i < z; i++) if ((i + 32 < p0 || i >= p1) && !memcmp(sv + i + o, m.raw + o, 2) && !memcmp(sv + i + d, m.raw + d, 2)) return 2;
    return 0;
}
static int sf_has(const char *v, const TMon *m) { static uint8_t sv[G1_SIZE + 1]; const char *p = sf_path(v); int gen = tx_gen_of(v); return p && tx_load(gen, p, sv) && sf_find(gen, sv, m, NULL, NULL); }

static int sf_ask(int mode, const char *games, int away) {
    char l[300]; if (!g_conn || !g_authed) return 0;
    g_sf_mode = mode; g_sf_id++; g_sfn = 0; g_sf_end = mono_ms() + (mode == SF_CHECK ? 30000 : 6000);
    snprintf(l, sizeof l, "{\"t\":\"trade_where\",\"games\":[%s],\"away\":%s,\"n\":%d}", games, away ? "true" : "false", g_sf_id); tr_to_server(l); return 1;
}

/* ---- is one missing? ---- */
static void sf_check(void) {
    if (g_trp.active || g_bm_on || retroarch_running(&g_plcfg)) { g_sf_due = 1; return; }          /* the saves are changing now: later */
    for (int i = 0; i < g_sfn; i++) {
        SFItem *t = &g_sf[i]; TMon m; char l[160]; if (t->away || !sf_path(t->game) || !tx_unhex(t->mon, &m)) continue;
        static uint8_t sv[G1_SIZE + 1]; if (!tx_load(tx_gen_of(t->game), sf_path(t->game), sv)) continue;          /* no save to look into: nothing can be said */
        int have = sf_has(t->game, &m); for (int k = 0; k < g_sfgn && !have; k++) have = strcmp(g_sfg[k].v, t->game) && sf_has(g_sfg[k].v, &m);          /* it may have moved to another game over a link cable */
        if (have == !t->lost) continue;
        if (!have) logf_("missing: %s should be in %s", tx_name(m.gen, m.raw[0]), t->game);
        if (have) snprintf(l, sizeof l, "{\"t\":\"trade_found\",\"ref\":\"%s\"}", t->ref); else snprintf(l, sizeof l, "{\"t\":\"trade_lost\",\"ref\":\"%s\",\"game\":\"%s\"}", t->ref, t->game);
        tr_to_server(l);
    }
}

/* ---- restoring a backup ---- */
static int sf_step(int gen, uint8_t *work, const uint8_t *next, const TMon *gone, const TMon *got) {          /* one change: every other Pokemon has to stay as it is */
    static uint8_t a[G1_SIZE], b[G1_SIZE]; memcpy(a, work, G1_SIZE); memcpy(b, next, G1_SIZE); if (!sc_check(gen, a, b, gone, got)) return 0; memcpy(work, next, G1_SIZE); return 1;
}
static int sf_redo(int gen, uint8_t *work, uint8_t *cur) {          /* fills act of every item ("" = nothing to do); returns how many changes were made in work */
    static uint8_t t[G1_SIZE]; int n = 0; for (int i = 0; i < g_sfn; i++) g_sf[i].act[0] = 0;
    for (int pass = 0; pass < 3; pass++) for (int i = 0; i < g_sfn; i++) {
        SFItem *q = &g_sf[i]; TMon w, m, x; g1_ref r; if (strcmp(q->game, g_sf_v) || !tx_unhex(q->mon, &w)) continue;
        if (!q->away && pass != 1) {                                                                 /* put in: first, and once more after others made room */
            if (q->act[0] ? strcmp(q->act, "bank") : pass == 2 || sf_find(gen, work, &w, NULL, NULL)) continue;
            if (!cur || sf_find(gen, cur, &w, &m, NULL) != 1) { if (!tx_convert(&w, gen, &m)) { strcpy(q->act, "bank"); continue; } tx_ok(&m); }          /* as it is now, with the levels it won */
            memcpy(t, work, G1_SIZE); if ((tx_put(gen, t, &m) >= 0 || (memcpy(t, work, G1_SIZE), tx_put_party(gen, t, &m))) && sf_step(gen, work, t, NULL, &m)) { strcpy(q->act, "put"); n++; } else strcpy(q->act, "bank");
        } else if (q->away && pass == 1) {
            int f = sf_find(gen, work, &w, &x, &r); if (!f) continue; strcpy(q->act, "left");
            if (f != 1 || !q->sure || tx_no_reason(&x, gen) == NO_MAIL) continue;
            if (!q->who[0] && strcmp(q->at, "bank") && !sf_has(q->at, &w)) continue;                  /* it should be in another game of this card: is it? */
            memcpy(t, work, G1_SIZE); if (tx_take(gen, t, &r, &x) && tx_ok(&x) && sf_step(gen, work, t, &x, NULL)) { strcpy(q->act, "take"); n++; }
        }
    }
    return n;
}
static void sf_items(char *l, size_t cap) {          /* ,"checked":..,"items":[..] */
    size_t o = snprintf(l, cap, ",\"checked\":%s,\"items\":[", g_sf_mode ? "true" : "false"); int c = 0;
    for (int i = 0; g_sf_mode && i < g_sfn; i++) if (g_sf[i].act[0] && o + 300 < cap) { char e[60]; jesc_buf(e, sizeof e, g_sf[i].who); o += snprintf(l + o, cap - o, "%s{\"mon\":\"%s\",\"act\":\"%s\",\"who\":\"%s\",\"at\":\"%s\"}", c++ ? "," : "", g_sf[i].mon, g_sf[i].act, e, g_sf[i].at); }
    snprintf(l + o, cap - o, "]");
}
/* g_sf_mode 0 = the server could not be asked */
static void sf_restore(App *a, int write) {
    char path[1100] = "", stem[300], bd[500], bp[1100], ef[340]; const char *v = g_sf_v, *f = g_sf_f; static char l[14000], it[13000]; int gen = tx_gen_of(v), n = 0, moved = 0;
    static uint8_t data[G1_SIZE + 1], cur[G1_SIZE + 1];
    if (!tr_stem_for(v, path, sizeof path, stem, sizeof stem)) { tr_err(a, "no_save"); return; }
    size_t sl = strlen(stem), fl = strlen(f);                                                              /* only one of this game's own backups, never a path */
    if (strchr(f, '/') || strncmp(f, stem, sl) || strncmp(f + sl, " - ", 3) || fl < 5 || strcmp(f + fl - 4, ".srm")) { tr_err(a, "bad_backup"); return; }
    if (write && (g_trp.active || g_bm_on)) { tr_err(a, "busy"); return; }                                 /* a move is half done */
    if (write && retroarch_running(&g_plcfg)) { tr_err(a, "game_running"); return; }
    tr_backupdir(bd, sizeof bd); snprintf(bp, sizeof bp, "%.500s/%.300s", bd, f); sf_games();
    int hc = tx_load(gen, path, cur); if (!tx_load(gen, bp, data)) { tr_err(a, "bad_backup"); return; }    /* read first: the backup of the current save below may prune the oldest copy */
    if (g_sf_mode) n = sf_redo(gen, data, hc ? cur : NULL);
    if (write) {
        if (!g1_backup(path, bd)) { tr_err(a, "backup_failed"); return; }
        char sf[1100], st[1100]; if (!tr_state_clear(path, sf, sizeof sf, st, sizeof st, &moved)) { tr_err(a, "write_failed"); return; }          /* first: the game must not load an old state over the restored save */
        if (!g1_store(path, data)) { if (moved) tr_state_undo(sf, st); tr_err(a, "write_failed"); return; }
        tg_load(); TGuard *g = tg_find(path); char gf[420]; tg_file(path, gf, sizeof gf);
        if (n && g && g1_store(gf, data)) { g->ask = ASK_NO; tg_save(); } else tg_drop(path);              /* a deliberate roll-back: the guard must not undo it. With the moves done again it is the good save now */
        logf_("backup %s is back, %d moves done again%s", f, n, g_sf_mode ? "" : " (not online, nothing checked)");
        for (int i = 0; g_sf_mode && i < g_sfn; i++) if (!strcmp(g_sf[i].act, "bank")) { char q[160]; snprintf(q, sizeof q, "{\"t\":\"trade_lost\",\"ref\":\"%s\",\"game\":\"%s\",\"get\":true}", g_sf[i].ref, v); tr_to_server(q); }
        g_sf_due = 1;
    }
    sf_items(it, sizeof it); jesc_buf(ef, sizeof ef, f); snprintf(l, sizeof l, "{\"t\":\"%s\",\"v\":\"%s\",\"f\":\"%s\",\"auto_state\":%d%s}", write ? "trade_restored" : "trade_restore_plan", v, ef, moved, it);
    if (a) app_send(a, l); else apps_broadcast(l);
}
static void sf_app(App *a, const char *line, int write) {
    char v[16] = "", f[300] = "", g[24]; jstr(line, "v", v, sizeof v); jstr(line, "f", f, sizeof f); if (!bk_known(v)) { tr_err(a, "no_save"); return; }
    if (g_sf_mode == SF_DO) { tr_err(a, "busy"); return; }
    if (write && (g_trp.active || g_bm_on)) { tr_err(a, "busy"); return; }
    if (write && retroarch_running(&g_plcfg)) { tr_err(a, "game_running"); return; }
    if (g_sf_mode == SF_CHECK) g_sf_due = 1;
    snprintf(g_sf_v, sizeof g_sf_v, "%.11s", v); snprintf(g_sf_f, sizeof g_sf_f, "%s", f); snprintf(g, sizeof g, "\"%s\"", g_sf_v);
    if (!sf_ask(write ? SF_DO : SF_LOOK, g, 1)) { g_sf_mode = 0; sf_restore(a, write); }
}

/* ---- wiring ---- */
static void safe_server_msg(const char *t, const char *line) {
    long long n = -1; jint(line, "n", &n); if (!g_sf_mode || n != g_sf_id) return;
    if (!strcmp(t, "trade_here")) {
        if (g_sfn >= SF_MAX) return;
        SFItem *q = &g_sf[g_sfn]; char k[16] = "", b[130] = ""; memset(q, 0, sizeof *q); jstr(line, "kind", k, sizeof k); jstr(line, "mon", b, sizeof b); snprintf(q->mon, sizeof q->mon, "%.111s", b); q->away = !strcmp(k, "away");
        jstr(line, "ref", b, sizeof b); snprintf(q->ref, sizeof q->ref, "%.23s", b); jstr(line, "game", b, sizeof b); snprintf(q->game, sizeof q->game, "%.11s", b); jstr(line, "at", b, sizeof b); snprintf(q->at, sizeof q->at, "%.11s", b); jstr(line, "who", b, sizeof b); snprintf(q->who, sizeof q->who, "%.23s", b);
        for (char *p = q->ref; *p; p++) if (!isalnum((unsigned char)*p)) return;
        q->sure = jtrue(line, "sure"); q->lost = jtrue(line, "lost"); g_sfn++; return;
    }
    if (strcmp(t, "trade_where_end")) return;
    cfg_load(&g_plcfg); if (g_sf_mode == SF_CHECK) sf_check(); else sf_restore(NULL, g_sf_mode == SF_DO); g_sf_mode = 0;
}
static void safe_on_auth(void) { g_sf_mode = g_sf_mode == SF_CHECK ? 0 : g_sf_mode; g_sf_due = 1; g_sf_next = 0; }
static void safe_tick(void) {
    long long now = mono_ms();
    if (g_sf_mode) { if (now < g_sf_end) return; int m = g_sf_mode; g_sf_mode = 0; if (m == SF_CHECK) g_sf_due = 1; else { cfg_load(&g_plcfg); sf_restore(NULL, m == SF_DO); } return; }
    if (now < g_sf_next) return;
    const char *iv = getenv("MIYCHAT_GUARD_MS"); g_sf_next = now + (iv ? atoi(iv) : 15000);
    if (!g_conn || !g_authed || g_trp.active || g_bm_on) return;
    if (retroarch_running(&g_plcfg)) { g_sf_was = 1; return; }
    if (g_sf_was) { g_sf_was = 0; g_sf_due = 1; }
    for (int i = 0; i < g_sfgn && !g_sf_due; i++) { struct stat st; if (!stat(g_sfg[i].path, &st) && (st.st_mtim.tv_sec != g_sfg[i].at.tv_sec || st.st_mtim.tv_nsec != g_sfg[i].at.tv_nsec)) g_sf_due = 1; }          /* a short game session between two looks */
    if (!g_sf_due) return;
    g_sf_due = 0; sf_games(); char gl[120] = ""; size_t o = 0; tg_load();
    for (int i = 0; i < g_sfgn; i++) { TGuard *g = tg_find(g_sfg[i].path); if (g && tg_look(g)) { g_sf_due = 1; continue; }          /* "Older save loaded" comes first */
        o += snprintf(gl + o, sizeof gl - o, "%s\"%s\"", o ? "," : "", g_sfg[i].v); }
    if (o) sf_ask(SF_CHECK, gl, 0);
}
#endif
