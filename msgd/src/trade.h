/* trade.h - Pokemon trades by swapping save data (Gen 1). See server/trade.py for the frames and gen1.h for the save code.
 *
 * App -> msgd:  trade_games | trade_mons {v,from} | trade_backups {v} | trade_restore {v,f} | trade_offer {to,v,w,b,i} | trade_pick {tid,v,w,b,i,dest} | trade_confirm {tid,dest} | trade_cancel {tid} | trade_retry {tid}
 * msgd -> app:  trade_games, trade_mons, trade_error {reason}; the server's trade_* frames reach the app as they are.
 * Server -> msgd: trade_offer / trade_counter (kept for the app, banner), trade_prepare (check + back up + get the new save ready, write nothing),
 *                 trade_go (write it), trade_undo (put the backup back), trade_cancelled / trade_complete (forget).
 * Before an offer is sent and before a save is changed the .srm is backed up (Saves/Trade backups). Nothing is written unless the game is closed
 * and the save is exactly what it was when the trade was prepared.
 */
#ifndef TRADE_H
#define TRADE_H

#define TR_MAXOPEN 8
#define TR_PAGE 24
typedef struct { char tid[32]; char line[900]; time_t at; } TrOpen;
static TrOpen g_tro[TR_MAXOPEN];
typedef struct { char tid[32]; int party; } TrDest;          /* where the player wants the Pokemon they receive: party (1) or a PC box (0); set with trade_pick / trade_confirm */
static TrDest g_dest[8]; static int g_dest_n;
static int tr_dest_of(const char *tid) { for (int i = 0; i < 8; i++) if (!strcmp(g_dest[i].tid, tid)) return g_dest[i].party; return 1; }          /* default: the party */
static void tr_dest_set(const char *tid, int party) { int i; for (i = 0; i < 8; i++) if (!strcmp(g_dest[i].tid, tid)) break; if (i == 8) i = g_dest_n++ % 8; snprintf(g_dest[i].tid, sizeof g_dest[i].tid, "%s", tid); g_dest[i].party = party; }
typedef struct {
    char tid[32]; int active, committed; int landed_party, party_full; char path[1100], backup[1100];
    uint8_t orig[G1_SIZE], work[G1_SIZE];
} TrPrep;
static TrPrep g_trp;

static const char *tr_savesroot(void) { static char p[400]; const char *e = getenv("MIYCHAT_SAVES"); if (e && *e) return e; snprintf(p, sizeof p, "%s/Saves/CurrentProfile/saves", xroot()); return p; }
static void tr_backupdir(char *out, size_t n) { snprintf(out, n, "%s/Saves/Trade backups", xroot()); }

/* the ROM + save for "red" / "blue" / "yellow": a ROM that has a valid save is preferred */
static int tr_game_for(const char *variant, char *path, size_t pn, char *lang, char *game, size_t gn, int *has_rom) {
    static const char *sys[] = {"GB", "GBC"}; int found = 0; *has_rom = 0;
    for (int k = 0; k < 2; k++) {
        char dir[500]; snprintf(dir, sizeof dir, "%s/Roms/%s", xroot(), sys[k]); DIR *d = opendir(dir); struct dirent *e; if (!d) continue;
        while ((e = readdir(d))) {
            if (!g1_is_trade_rom(e->d_name) || strcmp(g1_variant_of(e->d_name), variant)) continue;
            char g[300], p[1100]; g1_game_of(e->d_name, g, sizeof g); *has_rom = 1;
            if (g1_find(tr_savesroot(), g, p, sizeof p)) { snprintf(path, pn, "%s", p); snprintf(game, gn, "%s", g); snprintf(lang, 4, "%s", g1_lang_of(e->d_name)); found = 1; }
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
    char l[900]; int n = snprintf(l, sizeof l, "{\"t\":\"trade_games\",\"games\":["); static const char *V[] = {"red", "blue", "yellow"};
    for (int i = 0; i < 3; i++) {
        char path[1100] = "", lang[4] = "en", game[300] = ""; int rom; int has = tr_game_for(V[i], path, sizeof path, lang, game, sizeof game, &rom);
        if (!rom) continue;
        char eg[340]; jesc_buf(eg, sizeof eg, game);
        n += snprintf(l + n, sizeof l - n, "%s{\"v\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"save\":%s}", l[n - 1] == '[' ? "" : ",", V[i], eg, lang, has ? "true" : "false");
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
    char bd[500]; tr_backupdir(bd, sizeof bd); static char names[G1_KEEP + 2][300]; int n = g1_backups(bd, stem, names, G1_KEEP);
    char *l = malloc(n * 700 + 200); if (!l) return; int o = snprintf(l, 200, "{\"t\":\"trade_backups\",\"v\":\"%s\",\"items\":[", v);
    static uint8_t sv[G1_SIZE + 1]; static g1_ent en[300];
    for (int i = 0; i < n; i++) {
        char p[1100]; snprintf(p, sizeof p, "%.500s/%.300s", bd, names[i]); int party = 0, boxes = 0, ok = g1_load(p, sv);
        if (ok) { int c = g1_list(sv, en, 300); for (int k = 0; k < c; k++) { if (en[k].ref.party) party++; else boxes++; } }
        const char *ts = names[i] + strlen(stem) + 3; char when[24] = "";                                        /* YYYYMMDD-HHMMSS -> "YYYY-MM-DD HH:MM" */
        if (strlen(ts) >= 15 && ts[8] == '-') snprintf(when, sizeof when, "%.4s-%.2s-%.2s %.2s:%.2s", ts, ts + 4, ts + 6, ts + 9, ts + 11);
        char ef[640]; jesc_buf(ef, sizeof ef, names[i]);
        o += snprintf(l + o, 700, "%s{\"f\":\"%s\",\"when\":\"%s\",\"ok\":%s,\"party\":%d,\"boxes\":%d}", l[o - 1] == '[' ? "" : ",", ef, when, ok ? "true" : "false", party, boxes);
    }
    snprintf(l + o, 8, "]}"); app_send(a, l); free(l);
}
static void tr_restore(App *a, const char *line) {
    char v[12] = "", f[300] = "", path[1100] = "", stem[300]; jstr(line, "v", v, sizeof v); jstr(line, "f", f, sizeof f);
    if (!tr_stem_for(v, path, sizeof path, stem, sizeof stem)) { tr_err(a, "no_save"); return; }
    size_t sl = strlen(stem), fl = strlen(f);                                                              /* only one of this game's own backups, never a path */
    if (strchr(f, '/') || strncmp(f, stem, sl) || strncmp(f + sl, " - ", 3) || fl < 5 || strcmp(f + fl - 4, ".srm")) { tr_err(a, "bad_backup"); return; }
    if (g_trp.active) { tr_err(a, "busy"); return; }                                                       /* a trade is half done */
    if (retroarch_running(&g_plcfg)) { tr_err(a, "game_running"); return; }
    char bd[500], bp[1100]; tr_backupdir(bd, sizeof bd); snprintf(bp, sizeof bp, "%.500s/%.300s", bd, f);
    static uint8_t data[G1_SIZE + 1]; if (!g1_load(bp, data)) { tr_err(a, "bad_backup"); return; }           /* read first: the backup of the current save below may prune the oldest copy */
    if (!g1_backup(path, bd)) { tr_err(a, "backup_failed"); return; }
    if (!g1_store(path, data)) { tr_err(a, "write_failed"); return; }
    char l[400], ef[340]; jesc_buf(ef, sizeof ef, f); snprintf(l, sizeof l, "{\"t\":\"trade_restored\",\"v\":\"%s\",\"f\":\"%s\"}", v, ef); app_send(a, l);
}

static void tr_mons(App *a, const char *line) {
    char v[12] = ""; long long from = 0; jstr(line, "v", v, sizeof v); jint(line, "from", &from);
    char path[1100] = "", lang[4], game[300]; int rom; static uint8_t sv[G1_SIZE + 1]; static g1_ent en[300];
    if (!tr_game_for(v, path, sizeof path, lang, game, sizeof game, &rom) || !g1_load(path, sv)) { tr_err(a, "no_save"); return; }
    int n = g1_list(sv, en, 300); if (from < 0) from = 0;
    char *l = malloc(TR_PAGE * 150 + 200); if (!l) return;
    int o = snprintf(l, 200, "{\"t\":\"trade_mons\",\"v\":\"%s\",\"from\":%lld,\"total\":%d,\"mons\":[", v, from, n);
    for (int i = (int)from; i < n && i < from + TR_PAGE; i++) {
        char nk[40]; jesc_buf(nk, sizeof nk, en[i].nick);
        o += snprintf(l + o, 150, "%s{\"w\":\"%c\",\"b\":%d,\"i\":%d,\"sp\":%d,\"name\":\"%s\",\"lv\":%d,\"nick\":\"%s\"}", l[o - 1] == '[' ? "" : ",", en[i].ref.party ? 'p' : 'b', en[i].ref.box, en[i].ref.idx, en[i].species, g1_names[en[i].species], en[i].level, nk);
    }
    snprintf(l + o, 8, "]}"); app_send(a, l); free(l);
}

/* read one Pokemon out of the save without changing it; back the save up first (this is what is about to be offered) */
static int tr_read_mon(const char *line, const char *v, char *hex, char *lang, char *game, size_t gn, char *why) {
    char path[1100] = "", wh[16] = ""; long long b = 0, i = 0; int rom; static uint8_t sv[G1_SIZE + 1];
    jstr(line, "w", wh, sizeof wh); jint(line, "b", &b); jint(line, "i", &i);
    if (!tr_game_for(v, path, sizeof path, lang, game, gn, &rom) || !g1_load(path, sv)) { strcpy(why, "no_save"); return 0; }
    if (retroarch_running(&g_plcfg)) { strcpy(why, "game_running"); return 0; }
    g1_ref r = {wh[0] == 'p', (int)b, (int)i}; g1_mon m;
    if (!g1_take(sv, &r, &m) || !g1_mon_ok(&m)) { strcpy(why, "cannot_offer"); return 0; }          /* taken from a copy in memory only */
    char bd[500]; tr_backupdir(bd, sizeof bd); if (!g1_backup(path, bd)) { strcpy(why, "backup_failed"); return 0; }
    g1_mon_hex(&m, hex); return 1;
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
#define TRADE_PROTO 1
static void trade_on_auth(void) { char l[64]; snprintf(l, sizeof l, "{\"t\":\"trade_hello\",\"v\":%d}", TRADE_PROTO); tr_to_server(l); }
static void trade_app_attached(App *a) { for (int i = 0; i < TR_MAXOPEN; i++) if (g_tro[i].tid[0]) app_send(a, g_tro[i].line); }

static void tr_notready(const char *tid, const char *why) {
    logf_("trade %s: cannot go on (%s)", tid, why);
    char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_notready\",\"tid\":\"%s\",\"reason\":\"%s\"}", tid, why); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"blocked\",\"reason\":\"%s\"}", tid, why); apps_broadcast(l);
    g_trp.active = 0;
}

/* trade_prepare: everything is checked and the new save is built in memory; nothing is written */
static void tr_prepare(const char *line) {
    char tid[32] = "", mine[120] = "", theirs[120] = "", v[12] = "", lang[8] = "";
    jstr(line, "tid", tid, sizeof tid); jstr(line, "mine", mine, sizeof mine); jstr(line, "theirs", theirs, sizeof theirs); jstr(line, "game", v, sizeof v); jstr(line, "lang", lang, sizeof lang);
    if (g_trp.active && g_trp.committed) return;                                        /* a write is in flight */
    g_trp.active = 0; g_trp.committed = 0; snprintf(g_trp.tid, sizeof g_trp.tid, "%s", tid);
    g1_mon mm, tm;
    if (!g1_mon_unhex(mine, &mm) || !g1_mon_unhex(theirs, &tm) || !g1_mon_ok(&tm)) { tr_notready(tid, "bad_pokemon"); return; }
    char path[1100] = "", gl[4] = "", game[300]; int rom;
    if (!tr_game_for(v, path, sizeof path, gl, game, sizeof game, &rom) || !g1_load(path, g_trp.orig)) { tr_notready(tid, "no_save"); return; }
    if (strcmp(gl, lang)) { tr_notready(tid, "language"); return; }
    if (retroarch_running(&g_plcfg)) { tr_notready(tid, "game_running"); return; }
    memcpy(g_trp.work, g_trp.orig, G1_SIZE);
    static g1_ent en[300]; int n = g1_list(g_trp.work, en, 300), hit = -1;
    for (int i = 0; i < n && hit < 0; i++) {                                              /* our Pokemon must still be in the save, unchanged */
        static uint8_t sc[G1_SIZE]; memcpy(sc, g_trp.work, G1_SIZE); g1_mon x;
        if (en[i].species == mm.raw[0] && g1_take(sc, &en[i].ref, &x) && g1_mon_ok(&x) && !memcmp(&x, &mm, sizeof x)) hit = i;          /* g1_mon_ok cleans leftovers after the name end mark, as at offer time */
    }
    if (hit < 0) { tr_notready(tid, "changed"); return; }
    g1_mon gone; if (!g1_take(g_trp.work, &en[hit].ref, &gone)) { tr_notready(tid, "cannot_offer"); return; }
    g1_evolve(&tm);
    int want = tr_dest_of(tid); g_trp.landed_party = 0; g_trp.party_full = 0;
    if (want) { if (g1_put_party(g_trp.work, &tm)) g_trp.landed_party = 1; else g_trp.party_full = 1; }          /* party full: it goes to a box instead */
    if (!g_trp.landed_party && g1_put(g_trp.work, &tm) < 0) { tr_notready(tid, "boxes_full"); return; }
    char bd[500]; tr_backupdir(bd, sizeof bd); if (!g1_backup(path, bd)) { tr_notready(tid, "backup_failed"); return; }
    snprintf(g_trp.path, sizeof g_trp.path, "%s", path); snprintf(g_trp.backup, sizeof g_trp.backup, "%s", g1_last_backup); g_trp.active = 1;
    char l[200]; snprintf(l, sizeof l, "{\"t\":\"trade_ready\",\"tid\":\"%s\"}", tid); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"ready\",\"get\":%d,\"dest\":\"%s\",\"full\":%d}", tid, tm.raw[0], g_trp.landed_party ? "party" : "box", g_trp.party_full); apps_broadcast(l);
}

static void tr_go(const char *tid) {
    char l[200];
    if (!g_trp.active || strcmp(g_trp.tid, tid)) { snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"not_prepared\"}", tid); tr_to_server(l); return; }
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"go\"}", tid); apps_broadcast(l);          /* the app starts its scene; the result follows at once */
    static uint8_t now[G1_SIZE + 1]; const char *why = NULL;
    if (retroarch_running(&g_plcfg)) why = "game_running";
    else if (!g1_load(g_trp.path, now) || memcmp(now, g_trp.orig, G1_SIZE)) why = "save_changed";                      /* the save is not what we prepared */
    else { g_trp.committed = 1; if (!g1_store(g_trp.path, g_trp.work)) { g_trp.committed = 0; why = "write_failed"; } }
    if (why) { snprintf(l, sizeof l, "{\"t\":\"trade_fail\",\"tid\":\"%s\",\"reason\":\"%s\"}", tid, why); tr_to_server(l); g_trp.active = 0;
               snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"failed\",\"reason\":\"%s\"}", tid, why); apps_broadcast(l); return; }
    snprintf(l, sizeof l, "{\"t\":\"trade_done\",\"tid\":\"%s\"}", tid); tr_to_server(l);
    snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"written\"}", tid); apps_broadcast(l);
}

static void tr_undo(const char *tid) {                                                  /* the other side could not write: put our save back (only if it is still the one we wrote) */
    char l[200]; static uint8_t cur[G1_SIZE + 1], bk[G1_SIZE + 1];
    if (g_trp.committed && !strcmp(g_trp.tid, tid) && g1_load(g_trp.path, cur) && !memcmp(cur, g_trp.work, G1_SIZE) && g1_load(g_trp.backup, bk) && g1_store(g_trp.path, bk))
        snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"undone\"}", tid);
    else snprintf(l, sizeof l, "{\"t\":\"trade_status\",\"tid\":\"%s\",\"state\":\"undo_failed\"}", tid);
    apps_broadcast(l); g_trp.active = 0; g_trp.committed = 0;
}

static void trade_server_msg(const char *t, const char *line) {
    char tid[32] = ""; jstr(line, "tid", tid, sizeof tid);
    if (!strcmp(t, "trade_offer") || !strcmp(t, "trade_counter")) {
        int fresh = 1; for (int i = 0; i < TR_MAXOPEN; i++) if (!strcmp(g_tro[i].tid, tid) && !strcmp(g_tro[i].line, line)) fresh = 0;
        tr_remember(line); if (!fresh) return;
        char who[40] = "", hx[120] = "", what[60] = "a trade"; g1_mon m; jstr(line, !strcmp(t, "trade_offer") ? "from" : "by", who, sizeof who); jstr(line, "mon", hx, sizeof hx);
        if (g1_mon_unhex(hx, &m) && g1_valid_species(m.raw[0])) snprintf(what, sizeof what, "%s for a trade", g1_names[m.raw[0]]);
        Cfg c; cfg_load(&c); notify_as(&c, !strcmp(t, "trade_offer") ? "TRADE OFFER" : "TRADE REPLY", who, what);
    }
    else if (!strcmp(t, "trade_prepare")) { tr_remember(line); tr_prepare(line); }
    else if (!strcmp(t, "trade_go")) tr_go(tid);
    else if (!strcmp(t, "trade_undo")) tr_undo(tid);
    else if (!strcmp(t, "trade_cancelled") || !strcmp(t, "trade_complete")) {
        tr_forget(tid);
        if (g_trp.active && !strcmp(g_trp.tid, tid) && (!g_trp.committed || !strcmp(t, "trade_complete"))) { g_trp.active = 0; g_trp.committed = 0; }          /* done: nothing left to undo */
    }
}

static void trade_app(App *a, const char *line) {
    char t[24] = "", tid[32] = "", to[40] = "", v[12] = ""; jstr(line, "t", t, sizeof t); jstr(line, "tid", tid, sizeof tid); jstr(line, "to", to, sizeof to); jstr(line, "v", v, sizeof v);
    cfg_load(&g_plcfg);
    if (!strcmp(t, "trade_games")) { tr_games(a); return; }
    if (!strcmp(t, "trade_mons")) { tr_mons(a, line); return; }
    if (!strcmp(t, "trade_backups")) { tr_backup_list(a, line); return; }
    if (!strcmp(t, "trade_restore")) { tr_restore(a, line); return; }
    if (!g_conn || !g_authed) { tr_err(a, "offline"); return; }
    char hex[120], lang[8] = "en", game[300], why[24] = "", l[500], et[60], ei[40];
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
