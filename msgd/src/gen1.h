/* gen1.h - Pokemon Red/Blue/Yellow (Game Boy, Gen 1) save files, for Miychat's save-swap trade.
 *
 * Works on the 32 KiB battery save (.srm) itself, so it does not matter which core wrote it.
 * Only what the trade needs: list the Pokemon, take one out, put one into a PC box, fix the checksums.
 * Layout (SRAM offsets): main data 0x2598..0x3522 + checksum at 0x3523; party at 0x2F2C; the box
 * being used is kept live at 0x30C0 (and copied to its bank slot when the game saves); box banks at
 * 0x4000 (boxes 1-6) and 0x6000 (boxes 7-12), 6 x 0x462 bytes each, then an all-boxes checksum and
 * one checksum per box. A received Pokemon goes into a box (the game works out its stats when it is
 * withdrawn), so no base-stat tables are needed.
 */
#ifndef GEN1_H
#define GEN1_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <dirent.h>
#include <strings.h>

#define G1_SIZE      0x8000
#define G1_MAIN_A    0x2598
#define G1_MAIN_CS   0x3523
#define G1_CURBOX_N  0x284C
#define G1_DEX_OWN   0x25A3
#define G1_DEX_SEEN  0x25B6
#define G1_PARTY     0x2F2C
#define G1_CURBOX    0x30C0
#define G1_BOXLEN    0x462
#define G1_BOXCAP    20

typedef struct { uint8_t raw[33]; uint8_t ot[11]; uint8_t nick[11]; } g1_mon;      /* what travels in an offer: 55 bytes */
typedef struct { int party; int box; int idx; } g1_ref;                            /* party: slot idx; else box 0..11, slot idx */

/* internal species id -> name ("" = unused). Gen 1 numbers Pokemon in its own order, not Pokedex order. */
static const char *const g1_names[0xBF] = {
    "", "RHYDON", "KANGASKHAN", "NIDORAN M", "CLEFAIRY", "SPEAROW", "VOLTORB", "NIDOKING", "SLOWBRO", "IVYSAUR", "EXEGGUTOR", "LICKITUNG", "EXEGGCUTE", "GRIMER", "GENGAR", "NIDORAN F",
    "NIDOQUEEN", "CUBONE", "RHYHORN", "LAPRAS", "ARCANINE", "MEW", "GYARADOS", "SHELLDER", "TENTACOOL", "GASTLY", "SCYTHER", "STARYU", "BLASTOISE", "PINSIR", "TANGELA", "", "",
    "GROWLITHE", "ONIX", "FEAROW", "PIDGEY", "SLOWPOKE", "KADABRA", "GRAVELER", "CHANSEY", "MACHOKE", "MR. MIME", "HITMONLEE", "HITMONCHAN", "ARBOK", "PARASECT", "PSYDUCK", "DROWZEE", "GOLEM",
    "", "MAGMAR", "", "ELECTABUZZ", "MAGNETON", "KOFFING", "", "MANKEY", "SEEL", "DIGLETT", "TAUROS", "", "", "", "FARFETCH'D", "VENONAT", "DRAGONITE", "", "", "", "DODUO", "POLIWAG",
    "JYNX", "MOLTRES", "ARTICUNO", "ZAPDOS", "DITTO", "MEOWTH", "KRABBY", "", "", "", "VULPIX", "NINETALES", "PIKACHU", "RAICHU", "", "", "DRATINI", "DRAGONAIR", "KABUTO", "KABUTOPS", "HORSEA",
    "SEADRA", "", "", "SANDSHREW", "SANDSLASH", "OMANYTE", "OMASTAR", "JIGGLYPUFF", "WIGGLYTUFF", "EEVEE", "FLAREON", "JOLTEON", "VAPOREON", "MACHOP", "ZUBAT", "EKANS", "PARAS", "POLIWHIRL",
    "POLIWRATH", "WEEDLE", "KAKUNA", "BEEDRILL", "", "DODRIO", "PRIMEAPE", "DUGTRIO", "VENOMOTH", "DEWGONG", "", "", "CATERPIE", "METAPOD", "BUTTERFREE", "MACHAMP", "", "GOLDUCK", "HYPNO",
    "GOLBAT", "MEWTWO", "SNORLAX", "MAGIKARP", "", "", "MUK", "", "KINGLER", "CLOYSTER", "", "ELECTRODE", "CLEFABLE", "WEEZING", "PERSIAN", "MAROWAK", "", "HAUNTER", "ABRA", "ALAKAZAM",
    "PIDGEOTTO", "PIDGEOT", "STARMIE", "BULBASAUR", "VENUSAUR", "TENTACRUEL", "", "GOLDEEN", "SEAKING", "", "", "", "", "PONYTA", "RAPIDASH", "RATTATA", "RATICATE", "NIDORINO", "NIDORINA",
    "GEODUDE", "PORYGON", "AERODACTYL", "", "MAGNEMITE", "", "", "CHARMANDER", "SQUIRTLE", "CHARMELEON", "WARTORTLE", "CHARIZARD", "", "", "", "", "ODDISH", "GLOOM", "VILEPLUME", "BELLSPROUT",
    "WEEPINBELL", "VICTREEBEL"};
/* Pokedex order of the same 151 (for the Pokedex owned/seen bits) */
static const char *const g1_dex[151] = {
    "BULBASAUR", "IVYSAUR", "VENUSAUR", "CHARMANDER", "CHARMELEON", "CHARIZARD", "SQUIRTLE", "WARTORTLE", "BLASTOISE", "CATERPIE", "METAPOD", "BUTTERFREE", "WEEDLE", "KAKUNA", "BEEDRILL",
    "PIDGEY", "PIDGEOTTO", "PIDGEOT", "RATTATA", "RATICATE", "SPEAROW", "FEAROW", "EKANS", "ARBOK", "PIKACHU", "RAICHU", "SANDSHREW", "SANDSLASH", "NIDORAN F", "NIDORINA", "NIDOQUEEN",
    "NIDORAN M", "NIDORINO", "NIDOKING", "CLEFAIRY", "CLEFABLE", "VULPIX", "NINETALES", "JIGGLYPUFF", "WIGGLYTUFF", "ZUBAT", "GOLBAT", "ODDISH", "GLOOM", "VILEPLUME", "PARAS", "PARASECT",
    "VENONAT", "VENOMOTH", "DIGLETT", "DUGTRIO", "MEOWTH", "PERSIAN", "PSYDUCK", "GOLDUCK", "MANKEY", "PRIMEAPE", "GROWLITHE", "ARCANINE", "POLIWAG", "POLIWHIRL", "POLIWRATH", "ABRA",
    "KADABRA", "ALAKAZAM", "MACHOP", "MACHOKE", "MACHAMP", "BELLSPROUT", "WEEPINBELL", "VICTREEBEL", "TENTACOOL", "TENTACRUEL", "GEODUDE", "GRAVELER", "GOLEM", "PONYTA", "RAPIDASH",
    "SLOWPOKE", "SLOWBRO", "MAGNEMITE", "MAGNETON", "FARFETCH'D", "DODUO", "DODRIO", "SEEL", "DEWGONG", "GRIMER", "MUK", "SHELLDER", "CLOYSTER", "GASTLY", "HAUNTER", "GENGAR", "ONIX",
    "DROWZEE", "HYPNO", "KRABBY", "KINGLER", "VOLTORB", "ELECTRODE", "EXEGGCUTE", "EXEGGUTOR", "CUBONE", "MAROWAK", "HITMONLEE", "HITMONCHAN", "LICKITUNG", "KOFFING", "WEEZING", "RHYHORN",
    "RHYDON", "CHANSEY", "TANGELA", "KANGASKHAN", "HORSEA", "SEADRA", "GOLDEEN", "SEAKING", "STARYU", "STARMIE", "MR. MIME", "SCYTHER", "JYNX", "ELECTABUZZ", "MAGMAR", "PINSIR", "TAUROS",
    "MAGIKARP", "GYARADOS", "LAPRAS", "DITTO", "EEVEE", "VAPOREON", "JOLTEON", "FLAREON", "PORYGON", "OMANYTE", "OMASTAR", "KABUTO", "KABUTOPS", "AERODACTYL", "SNORLAX", "ARTICUNO",
    "ZAPDOS", "MOLTRES", "DRATINI", "DRAGONAIR", "DRAGONITE", "MEWTWO", "MEW"};

static int g1_valid_species(int s) { return s > 0 && s < 0xBF && g1_names[s][0]; }
static int g1_dexnum(int s) {
    if (!g1_valid_species(s)) return 0;
    for (int i = 0; i < 151; i++) if (!strcmp(g1_dex[i], g1_names[s])) return i + 1;
    return 0;
}

/* Trade evolutions of Gen 1: the species changes on a trade (the type bytes stay the same for these four) */
static int g1_trade_evo(int s) {
    switch (s) { case 0x26: return 0x95; case 0x29: return 0x7E; case 0x27: return 0x31; case 0x93: return 0x0E; }
    return 0;
}

/* game text (0x80 = A, 0xA0 = a, 0xF6 = 0, 0x7F = space, 0x50 = end) <-> ASCII */
static void g1_text(const uint8_t *t, int n, char *out) {
    int o = 0;
    for (int i = 0; i < n && t[i] != 0x50; i++) {
        uint8_t c = t[i]; char ch = '?';
        if (c >= 0x80 && c <= 0x99) ch = 'A' + (c - 0x80); else if (c >= 0xA0 && c <= 0xB9) ch = 'a' + (c - 0xA0);
        else if (c >= 0xF6) ch = '0' + (c - 0xF6); else if (c == 0x7F) ch = ' '; else if (c == 0xE3) ch = '-'; else if (c == 0xE8) ch = '.';
        else if (c == 0xE7) ch = '!'; else if (c == 0xE6) ch = '?'; else if (c == 0xE0) ch = '\''; else if (c == 0xBA) ch = 'e';
        out[o++] = ch;
    }
    out[o] = 0;
}
static void g1_encode(const char *s, uint8_t *t, int n) {            /* default names are upper case */
    int i = 0;
    for (; s[i] && i < n - 1; i++) {
        char c = s[i];
        t[i] = (c >= 'A' && c <= 'Z') ? 0x80 + (c - 'A') : (c >= 'a' && c <= 'z') ? 0xA0 + (c - 'a') : (c >= '0' && c <= '9') ? 0xF6 + (c - '0')
             : c == ' ' ? 0x7F : c == '-' ? 0xE3 : c == '.' ? 0xE8 : c == '\'' ? 0xE0 : 0x7F;
    }
    for (; i < n; i++) t[i] = 0x50;
}
static int g1_text_ok(const uint8_t *t) {                            /* up to the end mark: letters/digits/punctuation (the game leaves old bytes after the mark) */
    for (int i = 0; i < 11; i++) {
        uint8_t c = t[i];
        if (c == 0x50) return i > 0;
        if (!(c == 0x7F || (c >= 0x80 && c <= 0xBF) || c >= 0xE0)) return 0;
    }
    return 0;                                                        /* no end mark */
}
static void g1_text_norm(uint8_t *t) { int i = 0; while (i < 11 && t[i] != 0x50) i++; for (; i < 11; i++) t[i] = 0x50; }
static uint8_t g1_sum(const uint8_t *b, int a, int z) { uint8_t s = 0; for (int i = a; i < z; i++) s = (uint8_t)(s + b[i]); return (uint8_t)~s; }
static int g1_curbox(const uint8_t *b) { return (b[G1_CURBOX_N] & 0x7F) % 12; }
static uint8_t *g1_boxp(uint8_t *b, int box) { return b + (box < 6 ? 0x4000 : 0x6000) + (box % 6) * G1_BOXLEN; }
static void g1_fix(uint8_t *b) {                                      /* every checksum, after an edit */
    int cur = g1_curbox(b);
    memcpy(g1_boxp(b, cur), b + G1_CURBOX, G1_BOXLEN);              /* the live box is also stored in its slot */
    for (int bank = 0; bank < 2; bank++) {
        int base = bank ? 0x6000 : 0x4000;
        for (int i = 0; i < 6; i++) b[base + 0x1A4D + i] = g1_sum(b, base + i * G1_BOXLEN, base + (i + 1) * G1_BOXLEN);
        b[base + 0x1A4C] = g1_sum(b, base, base + 0x1A4C);
    }
    b[G1_MAIN_CS] = g1_sum(b, G1_MAIN_A, G1_MAIN_CS);
}

/* 1 = a Gen 1 save whose main checksum is right; 0 = not one (never saved, other game, damaged) */
static int g1_valid(const uint8_t *b, long len) {
    if (len != G1_SIZE) return 0;
    if (b[G1_MAIN_CS] != g1_sum(b, G1_MAIN_A, G1_MAIN_CS)) return 0;
    if (b[G1_PARTY] > 6 || b[G1_CURBOX] > G1_BOXCAP) return 0;
    return 1;
}

static int g1_load(const char *path, uint8_t *b) {                    /* file -> 32 KiB buffer; 1 = valid Gen 1 save */
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    long n = (long)fread(b, 1, G1_SIZE + 1, f); fclose(f);
    return g1_valid(b, n);
}
static int g1_store(const char *path, const uint8_t *b) {            /* write via a temp file, then rename (a half-written save never replaces the old one) */
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%.1080s.miychat-tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd < 0) return 0;
    long off = 0; while (off < G1_SIZE) { ssize_t w = write(fd, b + off, G1_SIZE - off); if (w <= 0) { close(fd); unlink(tmp); return 0; } off += w; }
    fsync(fd); close(fd);
    if (rename(tmp, path)) { unlink(tmp); return 0; }
    return 1;
}

/* where a Pokemon's pieces sit */
static uint8_t *g1_boxdata(uint8_t *b, int box) { return box == g1_curbox(b) ? b + G1_CURBOX : g1_boxp(b, box); }

/* g1_list: fills out[] with every Pokemon (party first, then boxes 1..12); returns how many */
typedef struct { g1_ref ref; int species; int level; char nick[12]; } g1_ent;
static int g1_list(uint8_t *b, g1_ent *out, int max) {
    int n = 0;
    for (int i = 0; i < b[G1_PARTY] && n < max; i++) {
        const uint8_t *m = b + G1_PARTY + 8 + i * 44;
        if (!g1_valid_species(b[G1_PARTY + 1 + i])) continue;
        out[n].ref = (g1_ref){1, 0, i}; out[n].species = b[G1_PARTY + 1 + i]; out[n].level = m[33];
        g1_text(b + 0x307E + i * 11, 11, out[n].nick); n++;
    }
    for (int bx = 0; bx < 12; bx++) {
        uint8_t *d = g1_boxdata(b, bx); int c = d[0]; if (c > G1_BOXCAP) continue;
        for (int i = 0; i < c && n < max; i++) {
            if (!g1_valid_species(d[1 + i])) continue;
            out[n].ref = (g1_ref){0, bx, i}; out[n].species = d[1 + i]; out[n].level = d[22 + i * 33 + 3];
            g1_text(d + 902 + i * 11, 11, out[n].nick); n++;
        }
    }
    return n;
}

/* g1_take: copy the Pokemon out and remove it from the save (not the last party member). 1 = done */
static int g1_take(uint8_t *b, const g1_ref *r, g1_mon *m) {
    if (r->party) {
        int c = b[G1_PARTY]; if (r->idx < 0 || r->idx >= c || c <= 1) return 0;
        int s = b[G1_PARTY + 1 + r->idx]; if (!g1_valid_species(s)) return 0;
        memcpy(m->raw, b + G1_PARTY + 8 + r->idx * 44, 33);
        m->raw[3] = b[G1_PARTY + 8 + r->idx * 44 + 33];                 /* a party Pokemon keeps its level in the extra part; the box format needs it at byte 3 */
        memcpy(m->ot, b + 0x303C + r->idx * 11, 11); memcpy(m->nick, b + 0x307E + r->idx * 11, 11);
        for (int i = r->idx; i < c - 1; i++) {
            b[G1_PARTY + 1 + i] = b[G1_PARTY + 2 + i];
            memcpy(b + G1_PARTY + 8 + i * 44, b + G1_PARTY + 8 + (i + 1) * 44, 44);
            memcpy(b + 0x303C + i * 11, b + 0x303C + (i + 1) * 11, 11); memcpy(b + 0x307E + i * 11, b + 0x307E + (i + 1) * 11, 11);
        }
        memset(b + G1_PARTY + 8 + (c - 1) * 44, 0, 44); memset(b + 0x303C + (c - 1) * 11, 0x50, 11); memset(b + 0x307E + (c - 1) * 11, 0x50, 11);
        b[G1_PARTY + 1 + (c - 1)] = 0xFF; b[G1_PARTY] = (uint8_t)(c - 1);
    } else {
        uint8_t *d = g1_boxdata(b, r->box); int c = d[0];
        if (c > G1_BOXCAP || r->idx < 0 || r->idx >= c || !g1_valid_species(d[1 + r->idx])) return 0;
        memcpy(m->raw, d + 22 + r->idx * 33, 33); memcpy(m->ot, d + 682 + r->idx * 11, 11); memcpy(m->nick, d + 902 + r->idx * 11, 11);
        for (int i = r->idx; i < c - 1; i++) {
            d[1 + i] = d[2 + i];
            memcpy(d + 22 + i * 33, d + 22 + (i + 1) * 33, 33); memcpy(d + 682 + i * 11, d + 682 + (i + 1) * 11, 11); memcpy(d + 902 + i * 11, d + 902 + (i + 1) * 11, 11);
        }
        memset(d + 22 + (c - 1) * 33, 0, 33); memset(d + 682 + (c - 1) * 11, 0x50, 11); memset(d + 902 + (c - 1) * 11, 0x50, 11);
        d[1 + (c - 1)] = 0xFF; d[0] = (uint8_t)(c - 1);
    }
    g1_fix(b);
    return 1;
}

/* An offer is only used if it looks like a real Pokemon (a damaged one could break the receiving save). 1 = ok */
static int g1_mon_ok(g1_mon *m) {
    g1_text_norm(m->ot); g1_text_norm(m->nick);                        /* leftovers after the end mark are cleaned */
    const uint8_t *r = m->raw;
    if (!g1_valid_species(r[0])) return 0;
    if (r[3] < 1 || r[3] > 100) return 0;                              /* level */
    if (((r[1] << 8) | r[2]) > 999) return 0;                          /* current HP */
    for (int i = 0; i < 4; i++) { if (r[8 + i] > 165) return 0; if ((r[29 + i] & 0x3F) > 61) return 0; }
    if (!r[8]) return 0;                                               /* at least one move */
    if (!g1_text_ok(m->ot) || !g1_text_ok(m->nick)) return 0;
    return 1;
}

/* Evolve as a trade does. Returns the new species (0 = does not evolve). The nickname follows when it was the default one. */
static int g1_evolve(g1_mon *m) {
    int to = g1_trade_evo(m->raw[0]); if (!to) return 0;
    char cur[12]; g1_text(m->nick, 11, cur);
    int was_default = !strcmp(cur, g1_names[m->raw[0]]);
    m->raw[0] = (uint8_t)to;
    if (was_default) g1_encode(g1_names[to], m->nick, 11);
    return to;
}

/* g1_put: add to the first PC box with room (the box in use first). Returns the box 0..11, -1 = every box is full. Also marks the Pokedex. */
static int g1_put(uint8_t *b, const g1_mon *m) {
    int cur = g1_curbox(b);
    for (int k = 0; k < 12; k++) {
        int bx = (cur + k) % 12; uint8_t *d = g1_boxdata(b, bx); int c = d[0];
        if (c >= G1_BOXCAP) continue;
        d[1 + c] = m->raw[0]; d[2 + c] = 0xFF;
        memcpy(d + 22 + c * 33, m->raw, 33); memcpy(d + 682 + c * 11, m->ot, 11); memcpy(d + 902 + c * 11, m->nick, 11);
        d[0] = (uint8_t)(c + 1);
        int dn = g1_dexnum(m->raw[0]);
        if (dn) { b[G1_DEX_OWN + (dn - 1) / 8] |= (uint8_t)(1 << ((dn - 1) % 8)); b[G1_DEX_SEEN + (dn - 1) / 8] |= (uint8_t)(1 << ((dn - 1) % 8)); }
        g1_fix(b);
        return bx;
    }
    return -1;
}

/* Backup: a copy of the save next to the others in dir ("<game> - YYYYMMDD-HHMMSS.srm"). Called before an offer is sent, before any
 * change is written and before a restore; when it fails nothing else happens. Keeps the newest G1_KEEP per game. Returns 1 = backed up. */
#define G1_KEEP 10
static char g1_last_backup[1100];
static void g1_stem(const char *path, char *stem, size_t n) {          /* "<game>" from ".../<game>.srm" */
    const char *base = strrchr(path, '/'); base = base ? base + 1 : path;
    snprintf(stem, n, "%s", base); char *dot = strrchr(stem, '.'); if (dot) *dot = 0;
}
/* the backups of one game, newest first (names sort by time); returns how many (at most max) */
static int g1_backups(const char *dir, const char *stem, char names[][300], int max) {
    DIR *d = opendir(dir); if (!d) return 0;
    int cnt = 0, total = 0; struct dirent *e; size_t sl = strlen(stem); static char all[256][300];
    while ((e = readdir(d)) && total < 256) {
        size_t ln = strlen(e->d_name);
        if (!strncmp(e->d_name, stem, sl) && !strncmp(e->d_name + sl, " - ", 3) && ln > 4 && !strcmp(e->d_name + ln - 4, ".srm")) snprintf(all[total++], 300, "%s", e->d_name);
    }
    closedir(d);
    for (int a = 0; a < total; a++) for (int b = a + 1; b < total; b++) if (strcmp(all[b], all[a]) > 0) { char x[300]; memcpy(x, all[a], 300); memcpy(all[a], all[b], 300); memcpy(all[b], x, 300); }
    for (cnt = 0; cnt < total && cnt < max; cnt++) memcpy(names[cnt], all[cnt], 300);
    return cnt;
}
static int g1_backup(const char *path, const char *dir) {
    uint8_t *buf = malloc(G1_SIZE + 1); if (!buf) return 0;
    FILE *f = fopen(path, "rb"); if (!f) { free(buf); return 0; }
    long n = (long)fread(buf, 1, G1_SIZE + 1, f); fclose(f);
    if (n != G1_SIZE) { free(buf); return 0; }
    mkdir(dir, 0755);
    char stem[300]; g1_stem(path, stem, sizeof stem);
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    char out[1100]; int k = 0;
    do { snprintf(out, sizeof out, "%.600s/%.300s - %04d%02d%02d-%02d%02d%02d%s%d.srm", dir, stem, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, k ? "-" : "", k); k++; }
    while (k < 50 && access(out, F_OK) == 0);                          /* two backups in one second get a number */
    if (k >= 50) { free(buf); return 0; }
    int ok = g1_store(out, buf); free(buf);
    if (!ok) return 0;
    snprintf(g1_last_backup, sizeof g1_last_backup, "%s", out);
    static char names[256][300]; int cnt = g1_backups(dir, stem, names, 256);          /* prune: the oldest beyond G1_KEEP go */
    for (int i = G1_KEEP; i < cnt; i++) { char r[1100]; snprintf(r, sizeof r, "%.700s/%.300s", dir, names[i]); unlink(r); }
    return 1;
}

/* Find the game's save whatever core wrote it: <savesroot>/<any core folder>/<game>.srm. The newest one that is a valid Gen 1 save wins
 * (a core that never saved leaves an empty file, which is skipped). 1 = found, path in out. */
static int g1_find(const char *savesroot, const char *game, char *out, size_t outn) {
    DIR *d = opendir(savesroot); if (!d) return 0;
    uint8_t *buf = malloc(G1_SIZE + 1); if (!buf) { closedir(d); return 0; }
    struct dirent *e; time_t best = 0; int found = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1100]; snprintf(p, sizeof p, "%.400s/%.200s/%.400s.srm", savesroot, e->d_name, game);
        struct stat st; if (stat(p, &st) || !S_ISREG(st.st_mode) || st.st_size != G1_SIZE) continue;
        if (!g1_load(p, buf)) continue;
        if (!found || st.st_mtime > best) { best = st.st_mtime; snprintf(out, outn, "%s", p); found = 1; }
    }
    closedir(d); free(buf); return found;
}
/* The name a ROM file goes by for its save: the file name without its extension (a .zip too) */
static void g1_game_of(const char *romfile, char *out, size_t n) { snprintf(out, n, "%s", romfile); char *dot = strrchr(out, '.'); if (dot) *dot = 0; }
static const char *g1_variant_of(const char *name) { return strcasestr(name, "Red Version") ? "red" : strcasestr(name, "Blue Version") ? "blue" : strcasestr(name, "Yellow Version") ? "yellow" : ""; }
static const char *g1_lang_of(const char *name) {                    /* from the region in the ROM's name; USA / Europe / World = English */
    if (strcasestr(name, "(Japan")) return "ja";
    if (strcasestr(name, "(Germany")) return "de";
    if (strcasestr(name, "(France")) return "fr";
    if (strcasestr(name, "(Spain")) return "es";
    if (strcasestr(name, "(Italy")) return "it";
    return "en";
}
static int g1_is_trade_rom(const char *name) {                      /* Pokemon Red / Blue / Yellow (not Pinball, cards, Gold/Silver) */
    if (strncasecmp(name, "Pokemon", 7) && strncasecmp(name, "Pok\xc3\xa9mon", 8)) return 0;
    return strcasestr(name, "Red Version") || strcasestr(name, "Blue Version") || strcasestr(name, "Yellow Version");
}

static void g1_hex(const uint8_t *p, int n, char *out) { for (int i = 0; i < n; i++) sprintf(out + i * 2, "%02x", p[i]); }
static int g1_unhex(const char *s, uint8_t *p, int n) {
    for (int i = 0; i < n; i++) {
        unsigned v; if (sscanf(s + i * 2, "%2x", &v) != 1) return 0; p[i] = (uint8_t)v;
    }
    return strlen(s) == (size_t)n * 2;
}
static void g1_mon_hex(const g1_mon *m, char *out) { g1_hex(m->raw, 33, out); g1_hex(m->ot, 11, out + 66); g1_hex(m->nick, 11, out + 88); }  /* 110 chars + NUL */
static int g1_mon_unhex(const char *s, g1_mon *m) {
    if (strlen(s) != 110) return 0;
    char t[67];
    memcpy(t, s, 66); t[66] = 0; if (!g1_unhex(t, m->raw, 33)) return 0;
    memcpy(t, s + 66, 22); t[22] = 0; if (!g1_unhex(t, m->ot, 11)) return 0;
    memcpy(t, s + 88, 22); t[22] = 0; if (!g1_unhex(t, m->nick, 11)) return 0;
    return 1;
}
#endif
