/* bank.h - Pokemon Bank: move a Pokemon out of a save into the bank on the server, or from there into a save. See server/bank.py for the frames.
 *
 * App -> msgd:  bank_list {from} | bank_deposit {v,w,b,i} | bank_withdraw {id,v,dest} | bank_settle {id,keep} | bank_sfx {name} (only apps before 2026-12-28: the app plays its scene sounds itself)
 * msgd -> app:  bank_status {op,kind,state,reason,dest,full,auto_state} (state asked | written | failed), bank_error {reason}; the server's bank_* frames as they are.
 *
 * A Pokemon is never lost and never in two places, whatever stops halfway. One small file per user (bank_move.<user>, the journal) is on the card
 * before each step, so after a dropped connection, a crash or a power cut the next start knows what was going on:
 *   ask    the server was asked, the save is untouched        -> cancel
 *   write  the save may or may not have been written          -> compare it with the two fingerprints in the journal; if it is neither, count the Pokemon
 *   done / fail / unsure   the result                          -> told to the server again and again until it answers, then the journal goes
 * Only one move at a time. The save-file rules are those of a trade: game closed, backup first, automatic state set aside, revert guard. */
#ifndef BANK_H
#define BANK_H

typedef struct {
    char ph[8], kind[4], op[20], v[12], lang[8], path[1100], pre[1100], post[1100], mon[120], put[120], h0[36], h1[36], id[32], name[24];
    int cnt, st, dest, full;
} BMove;
static BMove g_bm; static int g_bm_on; static char g_bm_user[64]; static long long g_bm_sent, g_bm_t0;

#ifdef XFER_TEST
static void bk_crash(const char *at) { const char *e = getenv("MIYCHAT_BANK_CRASH"); if (e && !strcmp(e, at)) _exit(9); }          /* tests: the power goes out here */
#else
#define bk_crash(at) ((void)0)
#endif

/* ---- the journal ---- */
static void bk_file(char *out, size_t n) { char nm[90]; snprintf(nm, sizeof nm, "bank_move.%s", g_bm_user); for (char *p = nm; *p; p++) if (*p == '/') *p = '_'; else if (*p >= 'A' && *p <= 'Z') *p += 32; cfg_path(out, n, nm); }
static void bk_dirsync(void) { int d = open(g_dir, O_RDONLY); if (d >= 0) { (void)fsync(d); close(d); } }
static int bk_save(void) {                                         /* 1 = it is on the card */
    char p[400], t[410]; bk_file(p, sizeof p); snprintf(t, sizeof t, "%s.tmp", p); const BMove *m = &g_bm;
    FILE *f = fopen(t, "w"); if (!f) return 0;
    int ok = fprintf(f, "ph=%s\nkind=%s\nop=%s\nv=%s\nlang=%s\npath=%s\npre=%s\npost=%s\nmon=%s\nput=%s\nh0=%s\nh1=%s\nid=%s\nname=%s\ncnt=%d\nst=%d\ndest=%d\nfull=%d\nend=1\n",
                     m->ph, m->kind, m->op, m->v, m->lang, m->path, m->pre, m->post, m->mon, m->put, m->h0, m->h1, m->id, m->name, m->cnt, m->st, m->dest, m->full) > 0;
    if (fflush(f) || fsync(fileno(f))) ok = 0;
    if (fclose(f)) ok = 0;
    if (!ok || rename(t, p)) { unlink(t); return 0; }
    bk_dirsync(); return 1;
}
static void bk_load(const char *user) {                            /* the journal of this user, if a move is open */
    snprintf(g_bm_user, sizeof g_bm_user, "%s", user); g_bm_on = 0; memset(&g_bm, 0, sizeof g_bm); if (!user[0]) return;
    char p[400], line[1300]; bk_file(p, sizeof p); FILE *f = fopen(p, "r"); if (!f) return; BMove *m = &g_bm; int end = 0;
    struct { const char *k; char *o; size_t n; } S[] = { { "ph", m->ph, sizeof m->ph }, { "kind", m->kind, sizeof m->kind }, { "op", m->op, sizeof m->op }, { "v", m->v, sizeof m->v }, { "lang", m->lang, sizeof m->lang },
        { "path", m->path, sizeof m->path }, { "pre", m->pre, sizeof m->pre }, { "post", m->post, sizeof m->post }, { "mon", m->mon, sizeof m->mon }, { "put", m->put, sizeof m->put }, { "h0", m->h0, sizeof m->h0 }, { "h1", m->h1, sizeof m->h1 },
        { "id", m->id, sizeof m->id }, { "name", m->name, sizeof m->name } };
    struct { const char *k; int *o; } I[] = { { "cnt", &m->cnt }, { "st", &m->st }, { "dest", &m->dest }, { "full", &m->full }, { "end", &end } };
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0; char *q = strchr(line, '='); if (!q) continue; *q++ = 0;
        for (size_t i = 0; i < sizeof S / sizeof *S; i++) if (!strcmp(line, S[i].k)) snprintf(S[i].o, S[i].n, "%s", q);
        for (size_t i = 0; i < sizeof I / sizeof *I; i++) if (!strcmp(line, I[i].k)) *I[i].o = atoi(q);
    }
    fclose(f); if (end && strlen(m->op) == 16) g_bm_on = 1; else logf_("bank: the journal cannot be read");
}
static void bk_drop(void) { char p[400]; bk_file(p, sizeof p); unlink(p); bk_dirsync(); g_bm_on = 0; }

/* ---- small helpers ---- */
static void bk_hash(const uint8_t *b, char *out) { uint8_t h[16]; crypto_blake2b(h, 16, b, G1_SIZE); g1_hex(h, 16, out); }
static int tx_ident(const TMon *a, const TMon *b) {               /* the same individual, also after it levelled up, evolved or changed moves: trainer number and name, and the values it was born with */
    int o = a->gen == 2 ? 6 : 12, d = a->gen == 2 ? 21 : 27;
    return a->gen == b->gen && !memcmp(a->raw + o, b->raw + o, 2) && !memcmp(a->raw + d, b->raw + d, 2) && !memcmp(a->ot, b->ot, 11);
}
static int bk_family(const TMon *a, const TMon *b) {              /* can one be the other after evolving? Next to each other in the Pokedex, or one of the pairs that are not */
    static const uint8_t far[][2] = { { 41, 169 }, { 42, 169 }, { 43, 182 }, { 44, 182 }, { 60, 186 }, { 61, 186 }, { 79, 199 }, { 95, 208 }, { 113, 242 }, { 116, 230 }, { 117, 230 }, { 123, 212 }, { 133, 136 }, { 133, 196 }, { 133, 197 },
        { 137, 233 }, { 172, 25 }, { 172, 26 }, { 173, 35 }, { 173, 36 }, { 174, 39 }, { 174, 40 }, { 238, 124 }, { 239, 125 }, { 240, 126 }, { 236, 106 }, { 236, 107 }, { 236, 237 } };
    int x = a->gen == 2 ? a->raw[0] : g1_dexnum(a->raw[0]), y = b->gen == 2 ? b->raw[0] : g1_dexnum(b->raw[0]); if (abs(x - y) <= 2) return 1;
    for (size_t i = 0; i < sizeof far / sizeof *far; i++) if ((far[i][0] == x && far[i][1] == y) || (far[i][0] == y && far[i][1] == x)) return 1;
    return 0;
}
static int bk_countf(int gen, uint8_t *sv, const TMon *m, int fam) {          /* fam: only its evolution family (cheat-made Pokemon can all have the same values) */
    static TEnt en[300]; static uint8_t sc[G1_SIZE]; int n = tx_list(gen, sv, en, 300, gen), c = 0;
    for (int i = 0; i < n; i++) {
        TMon x; memcpy(sc, sv, G1_SIZE);
        if (!tx_take(gen, sc, &en[i].ref, &x)) {                  /* the last one in the party cannot be taken out: read it the other way */
            if (gen == 2) { g2_mon y; if (!g2_peek(sv, &en[i].ref, &y)) continue; tx_from_g2(&y, &x); memcpy(x.ot, m->ot, 11); }
            else { g1_mon y; g1_ref r = en[i].ref; if (!r.party) continue; memset(&y, 0, sizeof y); memcpy(y.raw, sv + G1_PARTY + 8 + r.idx * 44, 33); tx_from_g1(&y, &x); memcpy(x.ot, m->ot, 11); }
        } else tx_ok(&x);
        if (tx_ident(&x, m) && (!fam || bk_family(&x, m))) c++;
    }
    return c;
}
static int bk_count(int gen, uint8_t *sv, const TMon *m) { return bk_countf(gen, sv, m, 0); }
static int g_bk_chk;                                            /* Pokemon in the save at the check after the last move, -1 = not right */
static void bk_err(App *a, const char *why) { char l[120]; snprintf(l, sizeof l, "{\"t\":\"bank_error\",\"reason\":\"%s\"}", why); if (a) app_send(a, l); else apps_broadcast(l); }
static void bk_status(const char *state, const char *why, int moved) {
    char l[300]; snprintf(l, sizeof l, "{\"t\":\"bank_status\",\"op\":\"%s\",\"kind\":\"%s\",\"state\":\"%s\",\"reason\":\"%s\",\"dest\":\"%s\",\"full\":%d,\"auto_state\":%d,\"checked\":%d}", g_bm.op, g_bm.kind, state, why, g_bm.dest ? "party" : "box", g_bm.full, moved, strcmp(state, "written") ? 0 : g_bk_chk); apps_broadcast(l);
}
/* which moves came after a backup: the Backups screen warns with this. One line a move: the copy from before, the copy from after, in / out, name */
static const char *bk_base(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static void mv_log(const char *pre, const char *post, const char *kind, const char *name) {          /* kind: in / out = the bank, trade = a trade (name is then "KADABRA was traded for GRAVELER") */
    char p[400]; cfg_path(p, sizeof p, "bank_log"); struct stat st; if (stat(p, &st) == 0 && st.st_size > 200000) { char o[410]; snprintf(o, sizeof o, "%s.old", p); rename(p, o); }
    FILE *f = fopen(p, "a"); if (!f) return; fprintf(f, "%s\t%s\t%s\t%s\n", bk_base(pre), bk_base(post), kind, name); fflush(f); fsync(fileno(f)); fclose(f);
}
static void bk_log(void) { mv_log(g_bm.pre, g_bm.post, g_bm.kind, g_bm.name); }
static void mv_unlog(const char *pre, const char *post, const char *kind) {          /* a move that was undone: take its line out again */
    char p[400], tmp[410], line[800], key[700]; cfg_path(p, sizeof p, "bank_log"); snprintf(tmp, sizeof tmp, "%s.tmp", p); int n = snprintf(key, sizeof key, "%s\t%s\t%s\t", bk_base(pre), bk_base(post), kind); if (n >= (int)sizeof key) return;
    FILE *f = fopen(p, "r"); if (!f) return; FILE *o = fopen(tmp, "w"); if (!o) { fclose(f); return; }
    int ok = 1; while (fgets(line, sizeof line, f)) if (strncmp(line, key, n) && fputs(line, o) < 0) ok = 0;
    fclose(f); fflush(o); fsync(fileno(o)); if (fclose(o) != 0) ok = 0; if (ok) rename(tmp, p); else unlink(tmp);
}
static int bk_order(const char *a, const char *b) {          /* which copy is older? "YYYYMMDD-HHMMSS.srm", then "...-2.srm", "...-3.srm" within the same second */
    int c = strncmp(a, b, 15); if (c) return c; int x = a[15] == '-' ? atoi(a + 16) : 0, y = b[15] == '-' ? atoi(b + 16) : 0; return x - y;
}
static void bk_after(const char *stem, const char *backup, char *out, size_t cap) {          /* "PIDGEY went into your bank, PIKACHU came out" for the moves after this backup, "" = none */
    out[0] = 0; char p[400], line[800]; size_t sl = strlen(stem), o = 0; int more = 0; const char *ts = backup + sl + 3; if (strlen(backup) < sl + 18) return;
    for (int k = 0; k < 2; k++) {
        cfg_path(p, sizeof p, k ? "bank_log" : "bank_log.old"); FILE *f = fopen(p, "r"); if (!f) continue;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\n")] = 0; char *a = line, *b = strchr(a, '\t'); if (!b) continue; *b++ = 0; char *c = strchr(b, '\t'); if (!c) continue; *c++ = 0; char *d = strchr(c, '\t'); if (!d) continue; *d++ = 0;
            if (strncmp(a, stem, sl) || strncmp(a + sl, " - ", 3) || strlen(b) < sl + 18) continue;
            if (strcmp(backup, a) && bk_order(ts, b + sl + 3) >= 0) continue;
            if (o + 64 > cap) { more++; continue; }
            o += snprintf(out + o, cap - o, "%s%s %s", o ? ", " : "", d, !strcmp(c, "trade") ? "" : !strcmp(c, "in") ? "went into your bank" : "came out of your bank");
            if (!strcmp(c, "trade") && o && o < cap && out[o - 1] == ' ') out[--o] = 0;
        }
        fclose(f);
    }
    if (more && o + 20 < cap) snprintf(out + o, cap - o, " and %d more", more);
}

/* ---- telling the server the result ---- */
static void bk_tell(void) {
    if (!g_bm_on || !g_conn || !g_authed) return;
    char l[420]; g_bm_sent = mono_ms();
    if (!strcmp(g_bm.ph, "done")) snprintf(l, sizeof l, "{\"t\":\"bank_done\",\"op\":\"%s\",\"kind\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"mon\":\"%s\"}", g_bm.op, g_bm.kind, g_bm.v, g_bm.lang, g_bm.mon);
    else if (!strcmp(g_bm.ph, "fail") || !strcmp(g_bm.ph, "unsure")) snprintf(l, sizeof l, "{\"t\":\"bank_%s\",\"op\":\"%s\"}", g_bm.ph, g_bm.op);
    else return;
    tr_to_server(l);
}
static void bk_result(const char *ph) { snprintf(g_bm.ph, sizeof g_bm.ph, "%s", ph); if (!bk_save()) logf_("bank: cannot write the journal"); logf_("bank %s %s: %s", g_bm.kind, g_bm.op, ph); }
static void bk_failed(const char *why) { bk_result("fail"); bk_status("failed", why, 0); bk_tell(); }

/* the save is written: keep a copy of it, watch that the game does not put the old one back, and report */
static int bk_written(void) {
    char sf[1100], st[1100], bd[500]; int gen = tx_gen_of(g_bm.v), moved = tr_state_move(g_bm.path, sf, sizeof sf, st, sizeof st);
    tr_backupdir(bd, sizeof bd);
    if (g1_backup(g_bm.path, bd)) { snprintf(g_bm.post, sizeof g_bm.post, "%s", g1_last_backup); TMon pm; int in = !strcmp(g_bm.kind, "in"), ok = tx_unhex(g_bm.put, &pm); tg_add(g_bm.path, g_bm.pre, g1_last_backup, gen, g_bm.v, g_bm.kind, ok && in ? &pm : NULL, ok && !in ? &pm : NULL, g_bm.op, ""); }
    else { time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); char stem[300], ts[24]; g1_stem(g_bm.path, stem, sizeof stem); strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", &tm); snprintf(g_bm.post, sizeof g_bm.post, "%s - %s.srm", stem, ts); }
    { TMon m; int in = !strcmp(g_bm.kind, "in"); g_bk_chk = tx_unhex(g_bm.put, &m) ? sc_end(gen, g_bm.path, g_bm.pre, in ? &m : NULL, in ? NULL : &m) : -1; }
    bk_log(); bk_crash("logged"); bk_result("done"); return moved;
}
/* after a crash or a power cut in the middle of the write: what does the save say? */
static void bk_resolve(void) {
    static uint8_t cur[G1_SIZE + 1]; char h[36]; int gen = tx_gen_of(g_bm.v); TMon m;
    if (!tx_load(gen, g_bm.path, cur) || !tx_unhex(g_bm.put, &m)) { bk_result("unsure"); return; }
    bk_hash(cur, h);
    if (!strcmp(h, g_bm.h1)) { bk_written(); return; }
    if (!strcmp(h, g_bm.h0)) {                                                               /* nothing was written: the automatic state goes back where it was */
        if (g_bm.st) { char sf[1100], st[1110], a[1120], b[1120]; struct stat x; const char *sv = strstr(g_bm.path, "/saves/"), *last = NULL; while (sv) { last = sv; sv = strstr(sv + 1, "/saves/"); }
            size_t n = strlen(g_bm.path);
            if (last && n > 4) { snprintf(sf, sizeof sf, "%.*s/states/%.*s.state.auto", (int)(last - g_bm.path), g_bm.path, (int)(n - 4 - (last + 7 - g_bm.path)), last + 7); snprintf(st, sizeof st, "%.1090s.before-trade", sf);
                if (stat(sf, &x) != 0) { rename(st, sf); snprintf(a, sizeof a, "%s.png", st); snprintf(b, sizeof b, "%s.png", sf); rename(a, b); } } }
        bk_result("fail"); return;
    }
    int now = bk_count(gen, cur, &m);                                                          /* somebody played on it since: is that Pokemon in there? */
    int in = !strcmp(g_bm.kind, "in"), done = in ? now < g_bm.cnt : now > g_bm.cnt;
    if (done) tg_add(g_bm.path, g_bm.pre, g_bm.path, gen, g_bm.v, g_bm.kind, in ? &m : NULL, in ? NULL : &m, g_bm.op, "");          /* the save guard has to know this move too */
    bk_result(done ? "done" : in ? "fail" : "unsure");
}

/* ---- starting a move ---- */
static int bk_begin(const char *kind) {
    if (g_bm_on || !g_bm_user[0]) return 0;
    uint8_t r[8]; FILE *u = fopen("/dev/urandom", "r"); if (!u) return 0; size_t n = fread(r, 1, 8, u); fclose(u); if (n != 8) return 0;
    memset(&g_bm, 0, sizeof g_bm); g1_hex(r, 8, g_bm.op); snprintf(g_bm.kind, sizeof g_bm.kind, "%s", kind); snprintf(g_bm.ph, sizeof g_bm.ph, "ask"); g_bm_t0 = mono_ms(); return 1;
}
static const char *bk_ready(const char *v, char *path, size_t pn, char *lang, uint8_t *sv) {          /* why this game's save cannot be changed now, NULL = it can */
    char game[300]; int rom; path[0] = 0;
    if (g_trp.active) return "busy";
    if (!tr_game_for(v, path, pn, lang, game, sizeof game, &rom) || !tx_load(tx_gen_of(v), path, sv)) return "no_save";
    if (strchr(path, '\n')) return "no_save";
    if (retroarch_running(&g_plcfg)) return "game_running";
    if (tg_blocked(path)) return "old_save";
    if (!tx_load(tx_gen_of(v), path, sv)) return "no_save";                                   /* the guard may have put the good save back */
    return NULL;
}
static int bk_known(const char *v) { for (int i = 0; i < TR_NV; i++) if (!strcmp(v, TR_V[i])) return 1; return 0; }
static void bk_deposit(App *a, const char *line) {
    static uint8_t sv[G1_SIZE + 1]; char v[16] = "", wh[16] = "", path[1100], lang[8] = "", l[400]; long long b = 0, i = 0; TMon m;
    jstr(line, "v", v, sizeof v); jstr(line, "w", wh, sizeof wh); jint(line, "b", &b); jint(line, "i", &i); int gen = tx_gen_of(v);
    if (!bk_known(v)) { bk_err(a, "no_save"); return; }
    const char *why = bk_ready(v, path, sizeof path, lang, sv); if (why) { bk_err(a, why); return; }
    g1_ref r = { wh[0] == 'p', (int)b, (int)i };
    if (!tx_take(gen, sv, &r, &m) || !tx_ok(&m)) { bk_err(a, "cannot_offer"); return; }                /* in memory only */
    if (tx_no_reason(&m, gen) == NO_MAIL) { bk_err(a, "mail"); return; }
    if (!bk_begin("in")) { bk_err(a, "busy"); return; }
    snprintf(g_bm.v, sizeof g_bm.v, "%s", v); snprintf(g_bm.lang, sizeof g_bm.lang, "%s", lang); snprintf(g_bm.name, sizeof g_bm.name, "%s", tx_name(gen, m.raw[0])); tx_hex(&m, g_bm.mon); tx_hex(&m, g_bm.put);
    if (!bk_save()) { bk_err(a, "write_failed"); return; }
    g_bm_on = 1; bk_status("asked", "", 0);
    snprintf(l, sizeof l, "{\"t\":\"bank_put\",\"op\":\"%s\",\"game\":\"%s\",\"lang\":\"%s\",\"mon\":\"%s\"}", g_bm.op, v, lang, g_bm.mon); tr_to_server(l); bk_crash("asked");
}
static void bk_withdraw(App *a, const char *line) {
    static uint8_t sv[G1_SIZE + 1]; char v[16] = "", d[16] = "", id[32] = "", path[1100], lang[8] = "", l[200];
    jstr(line, "v", v, sizeof v); jstr(line, "dest", d, sizeof d); jstr(line, "id", id, sizeof id);
    if (!bk_known(v)) { bk_err(a, "no_save"); return; }
    const char *why = bk_ready(v, path, sizeof path, lang, sv); if (why) { bk_err(a, why); return; }
    for (char *p = id; *p; p++) if (!isxdigit((unsigned char)*p)) { bk_err(a, "not_there"); return; }
    if (!bk_begin("out")) { bk_err(a, "busy"); return; }
    snprintf(g_bm.v, sizeof g_bm.v, "%s", v); snprintf(g_bm.id, sizeof g_bm.id, "%s", id); g_bm.dest = strcmp(d, "box") != 0;
    if (!bk_save()) { bk_err(a, "write_failed"); return; }
    g_bm_on = 1; bk_status("asked", "", 0);
    snprintf(l, sizeof l, "{\"t\":\"bank_take\",\"op\":\"%s\",\"id\":\"%s\",\"game\":\"%s\"}", g_bm.op, id, v); tr_to_server(l); bk_crash("asked");
}

/* the owner reverts a deposit (it goes back into the game) or a withdrawal (it goes back into the bank): the opposite move. line = the server's trade_revert */
static void bk_revert(App *a, const char *line) {
    static uint8_t sv[G1_SIZE + 1], sc[G1_SIZE]; static TEnt en[300]; char k[16] = "", v[16] = "", id[32] = "", hx[128] = "", path[1100], lang[8] = "", l[200]; TMon b, m, x;
    jstr(line, "kind", k, sizeof k); jstr(line, "game", v, sizeof v); jstr(line, "id", id, sizeof id); jstr(line, "gone", hx, sizeof hx); int gen = tx_gen_of(v);
    if (!strcmp(k, "deposit")) { char ei[70], ev[40]; jesc_buf(ei, sizeof ei, id); jesc_buf(ev, sizeof ev, v); snprintf(l, sizeof l, "{\"id\":\"%s\",\"v\":\"%s\",\"dest\":\"party\"}", ei, ev); bk_withdraw(a, l); return; }
    if (!bk_known(v)) { bk_err(a, "no_save"); return; }
    const char *why = bk_ready(v, path, sizeof path, lang, sv); if (why) { bk_err(a, why); return; }
    if (!tx_unhex(hx, &b) || !tx_convert(&b, gen, &m)) { bk_err(a, "bad_pokemon"); return; }
    tx_ok(&m); int n = tx_list(gen, sv, en, 300, gen);
    for (int i = 0; i < n; i++) {
        memcpy(sc, sv, G1_SIZE); if (!tx_take(gen, sc, &en[i].ref, &x) || !tx_ok(&x) || !tx_ident(&x, &m) || !bk_family(&x, &m)) continue;
        snprintf(l, sizeof l, "{\"v\":\"%s\",\"w\":\"%c\",\"b\":%d,\"i\":%d}", v, en[i].ref.party ? 'p' : 'b', en[i].ref.box, en[i].ref.idx); bk_deposit(a, l); return;
    }
    bk_err(a, "changed");
}

/* the server has it safe (deposit) or locked for us (withdrawal): now the save. Everything is checked again and built in memory first. */
static void bk_go(const char *line) {
    static uint8_t sv[G1_SIZE + 1], work[G1_SIZE + 1]; char path[1100], lang[8] = ""; int gen = tx_gen_of(g_bm.v), in = !strcmp(g_bm.kind, "in"); TMon m, x;
    bk_crash("ok");
    const char *why = bk_ready(g_bm.v, path, sizeof path, lang, sv); if (why) { bk_failed(why); return; }
    memcpy(work, sv, G1_SIZE); snprintf(g_bm.path, sizeof g_bm.path, "%s", path);
    if (in) {
        if (!tx_unhex(g_bm.mon, &m)) { bk_failed("bad_pokemon"); return; }
        static TEnt en[300]; static uint8_t sc[G1_SIZE]; int n = tx_list(gen, sv, en, 300, gen), hit = -1;
        for (int i = 0; i < n && hit < 0; i++) { memcpy(sc, sv, G1_SIZE); if (en[i].species == m.raw[0] && tx_take(gen, sc, &en[i].ref, &x) && tx_ok(&x) && tx_same(&x, &m)) hit = i; }
        if (hit < 0 || !tx_take(gen, work, &en[hit].ref, &x)) { bk_failed("changed"); return; }
        g_bm.cnt = bk_count(gen, sv, &m);
    } else {
        char hx[128] = "", ml[16] = ""; TMon b; jstr(line, "mon", hx, sizeof hx); jstr(line, "lang", ml, sizeof ml);
        if (!tx_unhex(hx, &b) || !tx_ok(&b)) { bk_failed("bad_pokemon"); return; }
        if (strcmp(ml, lang)) { bk_failed("language"); return; }
        if (tx_no_reason(&b, gen) != NO_OK || !tx_convert(&b, gen, &m) || !tx_ok(&m)) { bk_failed("gen_mismatch"); return; }
        snprintf(g_bm.mon, sizeof g_bm.mon, "%s", hx); tx_hex(&m, g_bm.put); snprintf(g_bm.lang, sizeof g_bm.lang, "%s", ml); snprintf(g_bm.name, sizeof g_bm.name, "%s", tx_name(gen, m.raw[0]));
        g_bm.cnt = bk_count(gen, sv, &m);
        if (g_bm.dest && !tx_put_party(gen, work, &m)) { g_bm.dest = 0; g_bm.full = 1; }                  /* no room in the party: it goes to a box */
        if (!g_bm.dest && tx_put(gen, work, &m) < 0) { bk_failed("boxes_full"); return; }
    }
    if (!sc_check(gen, sv, work, in ? &m : NULL, in ? NULL : &m)) { bk_failed("check_failed"); return; }          /* every other Pokemon must stay as it is */
    char bd[500]; tr_backupdir(bd, sizeof bd); if (!g1_backup(path, bd)) { bk_failed("backup_failed"); return; }
    { char w[120]; snprintf(w, sizeof w, "%s goes %s the bank", g_bm.name, in ? "into" : "out of"); if (!sc_begin(w, gen, path, sv, g1_last_backup)) { bk_failed("backup_failed"); return; } }
    snprintf(g_bm.pre, sizeof g_bm.pre, "%s", g1_last_backup); bk_hash(sv, g_bm.h0); bk_hash(work, g_bm.h1);
    { const char *s0 = strstr(path, "/saves/"), *last = NULL; while (s0) { last = s0; s0 = strstr(s0 + 1, "/saves/"); } char sf[1200]; struct stat q; size_t n = strlen(path);
      g_bm.st = last && n > 4 && snprintf(sf, sizeof sf, "%.*s/states/%.*s.state.auto", (int)(last - path), path, (int)(n - 4 - (last + 7 - path)), last + 7) > 0 && stat(sf, &q) == 0; }
    snprintf(g_bm.ph, sizeof g_bm.ph, "write"); if (!bk_save()) { bk_failed("write_failed"); return; }
    bk_crash("journal");
    char sf[1100], st[1100]; int moved = tr_state_move(path, sf, sizeof sf, st, sizeof st);                /* before the save: a game started right after a power cut must not load the old state over it */
    bk_crash("aside");
    if (g_bm.st && !moved) { bk_failed("write_failed"); return; }                                          /* the state would bring the old save back */
    if (!sc_store(path, work, sv)) {
        static uint8_t now[G1_SIZE + 1]; char h[36] = ""; if (tx_load(gen, path, now)) bk_hash(now, h);
        if (strcmp(h, g_bm.h1)) { bk_resolve(); bk_status("failed", !strcmp(g_bm.ph, "fail") ? "write_failed" : "unsure", 0); bk_tell(); return; }
    }
    bk_crash("stored");
    bk_written(); bk_status("written", "", moved); bk_crash("done"); bk_tell(); bk_crash("told");
}

/* ---- what is in the bank, for the Pokemon check: every bank list that comes by is remembered, and asked for after a login and after each move ---- */
static struct { char mon[112], game[12], state[8]; } g_bl[128], g_bln[128]; static int g_bl_n = -1, g_bl_nn; static time_t g_bl_at; static char g_bl_user[40];
static void bk_ask_list(int from) { char l[64]; snprintf(l, sizeof l, "{\"t\":\"bank_list\",\"from\":%d}", from); tr_to_server(l); }
static void bk_list_in(const char *line) {
    long long from = 0, total = 0; jint(line, "from", &from); jint(line, "total", &total); if (from == 0) g_bl_nn = 0; if (from != g_bl_nn) return;
    for (const char *p = strstr(line, "\"id\""); p && g_bl_nn < 128; p = strstr(p + 4, "\"id\"")) {
        char mon[120] = "", gm[20] = "", st[16] = ""; jstr(p, "mon", mon, sizeof mon); jstr(p, "game", gm, sizeof gm); jstr(p, "state", st, sizeof st); if (!mon[0]) continue;
        snprintf(g_bln[g_bl_nn].mon, sizeof g_bln[0].mon, "%.111s", mon); snprintf(g_bln[g_bl_nn].game, sizeof g_bln[0].game, "%.11s", gm); snprintf(g_bln[g_bl_nn].state, sizeof g_bln[0].state, "%.7s", st); g_bl_nn++;
    }
    if (g_bl_nn < total && g_bl_nn > from && g_bl_nn < 128) { bk_ask_list(g_bl_nn); return; }
    memcpy(g_bl, g_bln, sizeof g_bl); g_bl_n = g_bl_nn; g_bl_at = time(NULL);
}
static void bk_print(FILE *f) {
    if (g_bl_n < 0) { fprintf(f, "\nIN THE BANK: the list was not here yet when this was written.\n"); return; }
    char ts[32]; struct tm tm; localtime_r(&g_bl_at, &tm); strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm); fprintf(f, "\nIN THE BANK, as of %s\n%d Pokemon\n", ts, g_bl_n);
    for (int i = 0; i < g_bl_n; i++) {
        TMon t; if (!tx_unhex(g_bl[i].mon, &t)) { fprintf(f, "(cannot be read: %s)\n", g_bl[i].mon); continue; }
        SMon s; memset(&s, 0, sizeof s); s.sp = t.raw[0]; s.idx = i; memcpy(s.raw, t.raw, t.gen == 2 ? 32 : 33); memcpy(s.ot, t.ot, 11); memcpy(s.nick, t.nick, 11);
        fprintf(f, "%d. from %s%s\n", i + 1, g_bl[i].game, !strcmp(g_bl[i].state, "held") ? "" : ", still moving"); sc_line_at(f, t.gen, &s, "Bank");
    }
}

/* ---- the player kept an older save: the bank takes those moves back (idempotent, asked again until it answers) ---- */
static void bk_fix_ask(const TGuard *g) {
    char l[600], id[12]; if (!g_conn || !g_authed) return; tg_id(g->path, id); int n = snprintf(l, sizeof l, "{\"t\":\"bank_fix\",\"ref\":\"%s\",\"ops\":[", id), c = 0;
    for (int k = 0; k < g->nm; k++) if (!strcmp(g->m[k].who, "fix")) n += snprintf(l + n, sizeof l - n, "%s{\"op\":\"%s\"}", c++ ? "," : "", g->m[k].ref);
    snprintf(l + n, sizeof l - n, "]}"); tr_to_server(l);
}

/* ---- wiring ---- */
static void bank_open_user(const char *user) { if (strcasecmp(user, g_bm_user)) bk_load(user); }
static void bank_start(void) {                                    /* at the start of msgd, before anything is online */
    Cfg c; cfg_load(&c); bank_open_user(c.user); if (!g_bm_on) return;
    if (!strcmp(g_bm.ph, "ask")) bk_result("fail"); else if (!strcmp(g_bm.ph, "write")) bk_resolve();
}
static void bank_on_auth(const char *user) {
    bank_open_user(user); if (strcasecmp(g_bl_user, user)) { g_bl_n = -1; snprintf(g_bl_user, sizeof g_bl_user, "%s", user); } bk_ask_list(0);
    if (!g_bm_on) return;
    if (!strcmp(g_bm.ph, "ask")) { bk_failed("offline"); return; }                                        /* the connection dropped before the answer: nothing was touched */
    if (!strcmp(g_bm.ph, "write")) bk_resolve();
    bk_tell();
}
static void bank_tick(void) {
    if (!g_bm_on || !g_conn || !g_authed) return;
    long long now = mono_ms();
    if (!strcmp(g_bm.ph, "ask")) { if (now - g_bm_t0 > 25000) bk_failed("offline"); }
    else if (now - g_bm_sent > 10000) bk_tell();
}
static void bank_server_msg(const char *t, const char *line) {
    if (!strcmp(t, "bank_list")) { bk_list_in(line); return; }
    if (!strcmp(t, "bank_fixed")) { char ref[20] = "", r[32] = ""; jstr(line, "ref", ref, sizeof ref); jstr(line, "reason", r, sizeof r); tg_fixed(ref, r); bk_ask_list(0); return; }
    char op[32] = "", why[32] = "", res[24] = "";                 /* jstr needs 5 bytes more than the text */ jstr(line, "op", op, sizeof op); if (!g_bm_on || strcmp(op, g_bm.op)) return;
    cfg_load(&g_plcfg);
    if (!strcmp(t, "bank_ok")) { if (!strcmp(g_bm.ph, "ask")) bk_go(line); }
    else if (!strcmp(t, "bank_no")) { jstr(line, "reason", why, sizeof why); if (!strcmp(g_bm.ph, "ask")) bk_failed(why); }
    else if (!strcmp(t, "bank_ack")) {                                                                    /* it knows: only an answer to what we last said closes the move */
        jstr(line, "res", res, sizeof res);
        if (!strcmp(res, !strcmp(g_bm.ph, "fail") ? "cancelled" : g_bm.ph)) { bk_drop(); bk_ask_list(0); }
    }
}
static void bank_app(App *a, const char *line) {
    char t[32] = "", id[32] = "", l[200]; long long from = 0; jstr(line, "t", t, sizeof t); cfg_load(&g_plcfg);
    if (!strcmp(t, "bank_sfx")) { char nm[16] = ""; jstr(line, "name", nm, sizeof nm); Cfg c; cfg_load(&c); if (!strcmp(nm, "in")) chime_at(&c, "bank", 0, 7); else if (!strcmp(nm, "out")) chime_at(&c, "bank", 8, 7); return; }
    if (!g_conn || !g_authed) { bk_err(a, "offline"); return; }
    if (!strcmp(t, "bank_list")) { jint(line, "from", &from); snprintf(l, sizeof l, "{\"t\":\"bank_list\",\"from\":%lld}", from); tr_to_server(l); }
    else if (!strcmp(t, "bank_deposit")) bk_deposit(a, line);
    else if (!strcmp(t, "bank_withdraw")) bk_withdraw(a, line);
    else if (!strcmp(t, "bank_settle")) { jstr(line, "id", id, sizeof id); for (char *p = id; *p; p++) if (!isxdigit((unsigned char)*p)) return; snprintf(l, sizeof l, "{\"t\":\"bank_settle\",\"id\":\"%s\",\"keep\":%s}", id, jtrue(line, "keep") ? "true" : "false"); tr_to_server(l); }
    else bk_err(a, "unknown");
}
#endif
