/* Pokemon check: before every trade and every bank move, all Pokemon in all Pokemon saves on the card (and in the bank) are written down with their
 * stats, and the changed save is compared with the old one: only the Pokemon that was moved may differ. This runs on the new save in memory first (a
 * mistake is never written), and again on the file after it was written. The lists are text files the player can read:
 *   Saves/Trade backups/Checks/<game> - <time>.txt, same name as the backup made just before. The newest SC_KEEP per game stay. */
#define SC_KEEP 60
#define SC_MAX 300
typedef struct { int party, box, idx, sp, egg; uint8_t raw[48], ot[11], nick[11]; } SMon;          /* sp = the byte in the species list; raw = 44/48 bytes in the party, 33/32 in a box */
/* move names: pokecrystal, data/moves/names.asm (Gen 1 uses the same numbers up to 165) */
static const char *const sc_moves[251] = {
    "POUND", "KARATE CHOP", "DOUBLESLAP", "COMET PUNCH", "MEGA PUNCH", "PAY DAY", "FIRE PUNCH", "ICE PUNCH", "THUNDERPUNCH", "SCRATCH",
    "VICEGRIP", "GUILLOTINE", "RAZOR WIND", "SWORDS DANCE", "CUT", "GUST", "WING ATTACK", "WHIRLWIND", "FLY", "BIND",
    "SLAM", "VINE WHIP", "STOMP", "DOUBLE KICK", "MEGA KICK", "JUMP KICK", "ROLLING KICK", "SAND-ATTACK", "HEADBUTT", "HORN ATTACK",
    "FURY ATTACK", "HORN DRILL", "TACKLE", "BODY SLAM", "WRAP", "TAKE DOWN", "THRASH", "DOUBLE-EDGE", "TAIL WHIP", "POISON STING",
    "TWINEEDLE", "PIN MISSILE", "LEER", "BITE", "GROWL", "ROAR", "SING", "SUPERSONIC", "SONICBOOM", "DISABLE",
    "ACID", "EMBER", "FLAMETHROWER", "MIST", "WATER GUN", "HYDRO PUMP", "SURF", "ICE BEAM", "BLIZZARD", "PSYBEAM",
    "BUBBLEBEAM", "AURORA BEAM", "HYPER BEAM", "PECK", "DRILL PECK", "SUBMISSION", "LOW KICK", "COUNTER", "SEISMIC TOSS", "STRENGTH",
    "ABSORB", "MEGA DRAIN", "LEECH SEED", "GROWTH", "RAZOR LEAF", "SOLARBEAM", "POISONPOWDER", "STUN SPORE", "SLEEP POWDER", "PETAL DANCE",
    "STRING SHOT", "DRAGON RAGE", "FIRE SPIN", "THUNDERSHOCK", "THUNDERBOLT", "THUNDER WAVE", "THUNDER", "ROCK THROW", "EARTHQUAKE", "FISSURE",
    "DIG", "TOXIC", "CONFUSION", "PSYCHIC", "HYPNOSIS", "MEDITATE", "AGILITY", "QUICK ATTACK", "RAGE", "TELEPORT",
    "NIGHT SHADE", "MIMIC", "SCREECH", "DOUBLE TEAM", "RECOVER", "HARDEN", "MINIMIZE", "SMOKESCREEN", "CONFUSE RAY", "WITHDRAW",
    "DEFENSE CURL", "BARRIER", "LIGHT SCREEN", "HAZE", "REFLECT", "FOCUS ENERGY", "BIDE", "METRONOME", "MIRROR MOVE", "SELFDESTRUCT",
    "EGG BOMB", "LICK", "SMOG", "SLUDGE", "BONE CLUB", "FIRE BLAST", "WATERFALL", "CLAMP", "SWIFT", "SKULL BASH",
    "SPIKE CANNON", "CONSTRICT", "AMNESIA", "KINESIS", "SOFTBOILED", "HI JUMP KICK", "GLARE", "DREAM EATER", "POISON GAS", "BARRAGE",
    "LEECH LIFE", "LOVELY KISS", "SKY ATTACK", "TRANSFORM", "BUBBLE", "DIZZY PUNCH", "SPORE", "FLASH", "PSYWAVE", "SPLASH",
    "ACID ARMOR", "CRABHAMMER", "EXPLOSION", "FURY SWIPES", "BONEMERANG", "REST", "ROCK SLIDE", "HYPER FANG", "SHARPEN", "CONVERSION",
    "TRI ATTACK", "SUPER FANG", "SLASH", "SUBSTITUTE", "STRUGGLE", "SKETCH", "TRIPLE KICK", "THIEF", "SPIDER WEB", "MIND READER",
    "NIGHTMARE", "FLAME WHEEL", "SNORE", "CURSE", "FLAIL", "CONVERSION2", "AEROBLAST", "COTTON SPORE", "REVERSAL", "SPITE",
    "POWDER SNOW", "PROTECT", "MACH PUNCH", "SCARY FACE", "FAINT ATTACK", "SWEET KISS", "BELLY DRUM", "SLUDGE BOMB", "MUD-SLAP", "OCTAZOOKA",
    "SPIKES", "ZAP CANNON", "FORESIGHT", "DESTINY BOND", "PERISH SONG", "ICY WIND", "DETECT", "BONE RUSH", "LOCK-ON", "OUTRAGE",
    "SANDSTORM", "GIGA DRAIN", "ENDURE", "CHARM", "ROLLOUT", "FALSE SWIPE", "SWAGGER", "MILK DRINK", "SPARK", "FURY CUTTER",
    "STEEL WING", "MEAN LOOK", "ATTRACT", "SLEEP TALK", "HEAL BELL", "RETURN", "PRESENT", "FRUSTRATION", "SAFEGUARD", "PAIN SPLIT",
    "SACRED FIRE", "MAGNITUDE", "DYNAMICPUNCH", "MEGAHORN", "DRAGONBREATH", "BATON PASS", "ENCORE", "PURSUIT", "RAPID SPIN", "SWEET SCENT",
    "IRON TAIL", "METAL CLAW", "VITAL THROW", "MORNING SUN", "SYNTHESIS", "MOONLIGHT", "HIDDEN POWER", "CROSS CHOP", "TWISTER", "RAIN DANCE",
    "SUNNY DAY", "CRUNCH", "MIRROR COAT", "PSYCH UP", "EXTREMESPEED", "ANCIENTPOWER", "SHADOW BALL", "FUTURE SIGHT", "ROCK SMASH", "WHIRLPOOL",
    "BEAT UP",
};

static int sc_boxes(int gen) { return gen == 2 ? G2_BOXES : 12; }
static uint8_t *sc_box(int gen, uint8_t *b, int bx) { return gen == 2 ? g2_boxdata(b, bx) : g1_boxdata(b, bx); }
static int sc_boxbad(int gen, uint8_t *b, int bx) { return sc_box(gen, b, bx)[0] > (gen == 2 ? G2_BOXCAP : G1_BOXCAP); }
/* every slot, also eggs and things that are no known Pokemon: nothing is left out here, unlike in the lists for trading */
static int sc_list(int gen, uint8_t *b, SMon *out) {
    int n = 0, pa = gen == 2 ? G2_PARTY : G1_PARTY, ps = gen == 2 ? 48 : 44, bs = gen == 2 ? 32 : 33, pc = b[pa] > 6 ? 6 : b[pa];
    for (int i = 0; i < pc; i++) {
        SMon *m = &out[n++]; memset(m, 0, sizeof *m); m->party = 1; m->idx = i; m->sp = b[pa + 1 + i]; m->egg = gen == 2 && m->sp == G2_EGG;
        memcpy(m->raw, b + pa + 8 + i * ps, ps); memcpy(m->ot, b + pa + 8 + 6 * ps + i * 11, 11); memcpy(m->nick, b + pa + 8 + 6 * ps + 66 + i * 11, 11);
    }
    for (int bx = 0; bx < sc_boxes(gen); bx++) {
        uint8_t *d = sc_box(gen, b, bx); if (sc_boxbad(gen, b, bx)) continue;
        for (int i = 0; i < d[0] && n < SC_MAX; i++) {
            SMon *m = &out[n++]; memset(m, 0, sizeof *m); m->box = bx; m->idx = i; m->sp = d[1 + i]; m->egg = gen == 2 && m->sp == G2_EGG;
            memcpy(m->raw, d + 22 + i * bs, bs); memcpy(m->ot, d + 22 + 20 * bs + i * 11, 11); memcpy(m->nick, d + 22 + 20 * bs + 220 + i * 11, 11);
        }
    }
    return n;
}
static int sc_level(int gen, const SMon *m) { return gen == 2 ? m->raw[31] : m->party ? m->raw[33] : m->raw[3]; }
static int sc_nameeq(const uint8_t *a, const uint8_t *b) { for (int i = 0; i < 11; i++) { if (a[i] != b[i]) return 0; if (a[i] == 0x50) return 1; } return 1; }          /* up to the end mark */
/* is this slot that Pokemon? Not compared: what arriving changes (HP and status in Gen 1, friendship in Gen 2) */
static int sc_is(int gen, const SMon *a, const TMon *t) {
    if (t->gen != gen || a->raw[0] != t->raw[0] || !sc_nameeq(a->ot, t->ot) || !sc_nameeq(a->nick, t->nick)) return 0;
    return gen == 2 ? !memcmp(a->raw, t->raw, 27) : !memcmp(a->raw + 7, t->raw + 7, 26);
}
static SMon g_sc_a[SC_MAX], g_sc_b[SC_MAX]; static char g_sc_gone[SC_MAX], g_sc_new[SC_MAX]; static int g_sc_na, g_sc_nb;
/* compare two states of a save: gone / got = the Pokemon that may leave / arrive (NULL = none). 1 = everything else is there, byte for byte, in the same party or box */
static int sc_diff(int gen, uint8_t *old, uint8_t *now, const TMon *gone, const TMon *got) {
    g_sc_na = sc_list(gen, old, g_sc_a); g_sc_nb = sc_list(gen, now, g_sc_b); memset(g_sc_gone, 1, sizeof g_sc_gone); memset(g_sc_new, 1, sizeof g_sc_new);
    for (int i = 0; i < g_sc_na; i++) for (int k = 0; k < g_sc_nb; k++) {
        const SMon *a = &g_sc_a[i], *b = &g_sc_b[k];
        if (!g_sc_new[k] || a->party != b->party || a->box != b->box || a->sp != b->sp || memcmp(a->raw, b->raw, 48) || memcmp(a->ot, b->ot, 11) || memcmp(a->nick, b->nick, 11)) continue;
        g_sc_gone[i] = g_sc_new[k] = 0; break;
    }
    int ng = 0, nn = 0, ok = 1;
    for (int i = 0; i < g_sc_na; i++) if (g_sc_gone[i]) { ng++; if (!gone || !sc_is(gen, &g_sc_a[i], gone)) ok = 0; }
    for (int k = 0; k < g_sc_nb; k++) if (g_sc_new[k]) { nn++; if (!got || !sc_is(gen, &g_sc_b[k], got)) ok = 0; }
    for (int bx = 0; bx < sc_boxes(gen); bx++) if (sc_boxbad(gen, old, bx) && memcmp(sc_box(gen, old, bx), sc_box(gen, now, bx), gen == 2 ? G2_BOXLEN : G1_BOXLEN)) ok = 0;          /* a box this code cannot read must stay as it is */
    return ok && ng == (gone != NULL) && nn == (got != NULL);
}
static int sc_check(int gen, uint8_t *old, uint8_t *now, const TMon *gone, const TMon *got) {
#ifdef XFER_TEST
    if (getenv("MIYCHAT_SCAN_BREAK")) now[(gen == 2 ? G2_PARTY + 8 + 12 : G1_PARTY + 8 + 18)] ^= 1;          /* test: some other Pokemon would be changed */
#endif
    int ok = sc_diff(gen, old, now, gone, got); if (!ok) logf_("Pokemon check: the new save would change more than the moved Pokemon (%d before, %d after): nothing was written", g_sc_na, g_sc_nb); return ok;
}
/* write the save, read it back from the card and compare; a bad copy is replaced with the old save */
static int sc_store(const char *path, const uint8_t *work, const uint8_t *orig) {
    if (!g1_store(path, work)) return 0;
    static uint8_t back[G1_SIZE + 1]; FILE *f = fopen(path, "rb"); size_t n = f ? fread(back, 1, G1_SIZE + 1, f) : 0; if (f) fclose(f);
    if (n == G1_SIZE && !memcmp(back, work, G1_SIZE)) return 1;
    logf_("Pokemon check: %s reads back differently from what was written, the old save goes back", path); g1_store(path, orig); return 0;
}

/* ---- the text file ---- */
static void sc_line_at(FILE *f, int gen, const SMon *m, const char *where) {
    char nk[24], ot[24]; const uint8_t *r = m->raw; int known = !m->egg && (gen == 2 ? g2_valid_species(r[0]) : g1_valid_species(r[0])), lv = sc_level(gen, m), st[6] = {0};
    if (gen == 2) { g2_text(m->nick, 11, nk); g2_text(m->ot, 11, ot); } else { g1_text(m->nick, 11, nk); g1_text(m->ot, 11, ot); }
    const uint8_t *mv = r + (gen == 2 ? 2 : 8), *id = r + (gen == 2 ? 6 : 12), *ex = r + (gen == 2 ? 8 : 14), *se = r + (gen == 2 ? 11 : 17), *dv = r + (gen == 2 ? 21 : 27), *pp = r + (gen == 2 ? 23 : 29);
    fprintf(f, "%-9s %-11s L%-3d \"%s\"  OT %s/%05d  EXP %d%s%s\n", where, m->egg ? "EGG" : known ? tx_name(gen, r[0]) : "(unknown)", lv, nk, ot, id[0] << 8 | id[1], ex[0] << 16 | ex[1] << 8 | ex[2], gen == 2 && r[1] ? "  holds " : "", gen == 2 && r[1] ? g2_item_name(r[1]) : "");
    if (m->party) { const uint8_t *s = r + 34; for (int i = 0; i < (gen == 2 ? 6 : 5); i++) st[i] = s[(gen == 2 ? 2 : 0) + i * 2] << 8 | s[(gen == 2 ? 3 : 1) + i * 2]; }
    else if (known && lv >= 1 && lv <= 100) { if (gen == 2) g2_calc_stats(r, lv, st); else g1_calc_stats(r, lv, r[0], st); }
    fprintf(f, "          HP %d Atk %d Def %d Spd %d ", st[0], st[1], st[2], st[3]); if (gen == 2) fprintf(f, "SpA %d SpD %d", st[4], st[5]); else fprintf(f, "Spc %d", st[4]);
    fprintf(f, " | DV %d/%d/%d/%d | Stat exp", dv[0] >> 4, dv[0] & 15, dv[1] >> 4, dv[1] & 15); for (int i = 0; i < 5; i++) fprintf(f, "%s%d", i ? "/" : " ", se[i * 2] << 8 | se[i * 2 + 1]);
    fprintf(f, "\n          Moves:"); for (int i = 0; i < 4; i++) if (mv[i]) fprintf(f, "%s %s %d", i ? "," : "", mv[i] <= 251 ? sc_moves[mv[i] - 1] : "?", pp[i] & 63); fprintf(f, "\n");
}
static void sc_line(FILE *f, int gen, const SMon *m) { char w[32]; if (m->party) snprintf(w, sizeof w, "Party %d", m->idx + 1); else snprintf(w, sizeof w, "Box %d-%d", m->box + 1, m->idx + 1); sc_line_at(f, gen, m, w); }
static void sc_save(FILE *f, int gen, uint8_t *b) {
    static SMon l[SC_MAX]; int n = sc_list(gen, b, l), p = 0; for (int i = 0; i < n; i++) p += l[i].party;
    fprintf(f, "%d Pokemon: %d in the party, %d in boxes\n", n, p, n - p); for (int i = 0; i < n; i++) sc_line(f, gen, &l[i]);
    for (int bx = 0; bx < sc_boxes(gen); bx++) if (sc_boxbad(gen, b, bx)) fprintf(f, "Box %d has never been used, or cannot be read. It is left exactly as it is.\n", bx + 1);
}
static void sc_dir(char *o, size_t n) { char bd[500]; tr_backupdir(bd, sizeof bd); snprintf(o, n, "%s/Checks", bd); }
static int sc_file(const char *pre, char *o, size_t n) {          /* the list that belongs to a backup */
    const char *b = strrchr(pre, '/'); b = b ? b + 1 : pre; size_t l = strlen(b); char d[520]; if (l < 5) return 0; sc_dir(d, sizeof d); return snprintf(o, n, "%s/%.*s.txt", d, (int)(l - 4), b) < (int)n;
}
static int sc_cmp(const void *a, const void *b) { return strcmp((const char *)b, (const char *)a); }
static void sc_prune(const char *path) {
    char d[520], stem[300], p[900]; sc_dir(d, sizeof d); g1_stem(path, stem, sizeof stem); size_t sl = strlen(stem); static char nm[400][300]; int n = 0; DIR *h = opendir(d); struct dirent *e; if (!h) return;
    while ((e = readdir(h)) && n < 400) { size_t l = strlen(e->d_name); if (l > sl + 18 && !strncmp(e->d_name, stem, sl) && !strncmp(e->d_name + sl, " - ", 3) && !strcmp(e->d_name + l - 4, ".txt")) snprintf(nm[n++], 300, "%s", e->d_name); }
    closedir(h); qsort(nm, n, 300, sc_cmp); for (int i = SC_KEEP; i < n; i++) { snprintf(p, sizeof p, "%s/%s", d, nm[i]); unlink(p); }
}
static void bk_print(FILE *f);          /* bank.h: the Pokemon in the bank, as far as known */
/* before the save is changed. pre = the backup that was just made of it. 0 = the list could not be written (then nothing else may happen) */
static int sc_begin(const char *what, int gen, const char *path, uint8_t *old, const char *pre) {
    char d[520], fn[900], stem[300], ts[32]; sc_dir(d, sizeof d); mkdir(d, 0755); if (!sc_file(pre, fn, sizeof fn)) return 0;
    FILE *f = fopen(fn, "w"); if (!f) return 0; g1_stem(path, stem, sizeof stem); time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm);
    const char *b = strrchr(pre, '/');
    fprintf(f, "MIYCHAT POKEMON CHECK\n%s: %s\nGame: %s\nBackup of this save: %s\n\nBEFORE - %s\n", ts, what, stem, b ? b + 1 : pre, stem); sc_save(f, gen, old);
    const G2Layout *lay = g2_L; static uint8_t ob[G1_SIZE + 1];                              /* loading another Gen 2 game switches the layout: put back below */
    for (int i = 0; i < TR_NV; i++) {
        char op[1100] = "", lang[4], game[300]; int rom, og = tx_gen_of(TR_V[i]); if (!tr_game_for(TR_V[i], op, sizeof op, lang, game, sizeof game, &rom) || !strcmp(op, path) || !tx_load(og, op, ob)) continue;
        fprintf(f, "\nOTHER GAME, NOT TOUCHED - %s\n", game); sc_save(f, og, ob);
    }
    g2_L = lay; bk_print(f); fprintf(f, "\nIf nothing follows here, the move was not made.\n");
    int ok = !ferror(f) && fflush(f) == 0 && fsync(fileno(f)) == 0; if (fclose(f) != 0) ok = 0; if (ok) sc_prune(path); else unlink(fn); return ok;
}
static void sc_note(const char *pre, const char *text) { char fn[900]; if (!sc_file(pre, fn, sizeof fn)) return; FILE *f = fopen(fn, "a"); if (!f) return; fprintf(f, "\n%s\n", text); fflush(f); fsync(fileno(f)); fclose(f); }
/* after the save was written: compare the file on the card with the backup. Returns how many Pokemon the save has now, -1 = something is not right */
static int sc_end(int gen, const char *path, const char *pre, const TMon *gone, const TMon *got) {
    static uint8_t a[G1_SIZE + 1], b[G1_SIZE + 1]; char fn[900]; if (!tx_load(gen, pre, a) || !tx_load(gen, path, b)) { logf_("Pokemon check: cannot read %s or its backup", path); return -1; }
    int ok = sc_diff(gen, a, b, gone, got), same = 0; for (int i = 0; i < g_sc_na; i++) same += !g_sc_gone[i];
    logf_("Pokemon check after the move: %d before, %d now, %d unchanged: %s", g_sc_na, g_sc_nb, same, ok ? "ok" : "NOT RIGHT");
    FILE *f = sc_file(pre, fn, sizeof fn) ? fopen(fn, "a") : NULL;
    if (f) {
        fprintf(f, "\nAFTER - read back from the card\n%d Pokemon before, %d now, %d unchanged\n", g_sc_na, g_sc_nb, same);
        for (int i = 0; i < g_sc_na; i++) if (g_sc_gone[i]) { fprintf(f, "LEFT:\n"); sc_line(f, gen, &g_sc_a[i]); }
        for (int i = 0; i < g_sc_nb; i++) if (g_sc_new[i]) { fprintf(f, "ARRIVED:\n"); sc_line(f, gen, &g_sc_b[i]); }
        fprintf(f, "\nRESULT: %s\n", ok ? "OK. Only the moved Pokemon changed, nothing else is missing." : "NOT RIGHT. Something else changed too. Your save from before is in the backup named above."); fflush(f); fsync(fileno(f)); fclose(f);
    }
    return ok ? g_sc_nb : -1;
}
