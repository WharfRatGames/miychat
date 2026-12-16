/* gen2.h - Pokemon Gold / Silver / Crystal (Game Boy Color, Gen 2) save files, for Miychat's save-swap trade.
 *
 * Same idea as gen1.h: edit the 32 KiB battery save (.srm) itself, whatever core wrote it. Every offset below was
 * checked against a real save made on a Miyoo (a Crystal one and a Gold one; Silver has the Gold layout).
 *                         Crystal            Gold / Silver
 *   main data             0x2009..0x2B82     0x2009..0x2D68      check byte 0x63 at 0x2008, 16-bit sum right after the data
 *   sum / second check    0x2D0D / 0x7F      0x2D69 / 0x7F       (the 0x7F sits two bytes after the sum)
 *   backup copy           0x1209 (mirror)    not touched         Crystal's is a plain mirror, kept in step; Gold's is laid out
 *                                            differently, and the game only reads it when the main copy is damaged
 *   party                 0x2865             0x288A              count, 7 species bytes, 6 x 48-byte Pokemon, 6 x 11 OT, 6 x 11 nicknames
 *   Pokedex owned / seen  0x2A27 / 0x2A47    0x2A4C / 0x2A6C     32 bytes each
 *   box in use (live)     0x2D10             0x2D6C
 * PC boxes 1-7 at 0x4000, 8-14 at 0x6000, 0x450 bytes each (both games): count, 21 species bytes, 20 x 32-byte Pokemon at +22,
 * OT names at +662, nicknames at +882. A box Pokemon is the first 32 bytes of a party one (level is byte 31 in both), so a
 * received Pokemon goes into a box and the game works out its stats and HP when it is withdrawn.
 * The box in use is wCurBox (Crystal 0x2700, Gold 0x2724); a received Pokemon goes into that live box first.
 */
#ifndef GEN2_H
#define GEN2_H
#include "gen1.h"

typedef struct { const char *name; int main_z, cs, bak_a, bak_cs, party, dex_own, dex_seen, live, curbox; } G2Layout;
#define G2_MAIN_A   0x2009
static const G2Layout G2_CRYSTAL = { "crystal", 0x2B83, 0x2D0D, 0x1209, 0x1F0D, 0x2865, 0x2A27, 0x2A47, 0x2D10, 0x2700 };
static const G2Layout G2_GOLD    = { "gold",    0x2D69, 0x2D69, 0,      0,      0x288A, 0x2A4C, 0x2A6C, 0x2D6C, 0x2724 };
static const G2Layout *g2_L = &G2_CRYSTAL;      /* the layout of the save loaded last (set by g2_valid) */
#define G2_PARTY    (g2_L->party)
#define G2_DEX_OWN  (g2_L->dex_own)
#define G2_DEX_SEEN (g2_L->dex_seen)
#define G2_CURBOX   (g2_L->live)
#define G2_BOXLEN   0x450
#define G2_BOXCAP   20
#define G2_EGG      0xFD

typedef struct { uint8_t raw[32]; uint8_t ot[11]; uint8_t nick[11]; } g2_mon;      /* what travels in an offer: 54 bytes */

static const char *const g2_extra[100] = { "CHIKORITA", "BAYLEEF", "MEGANIUM", "CYNDAQUIL", "QUILAVA", "TYPHLOSION", "TOTODILE", "CROCONAW", "FERALIGATR", "SENTRET", "FURRET", "HOOTHOOT", "NOCTOWL", "LEDYBA", "LEDIAN", "SPINARAK", "ARIADOS", "CROBAT", "CHINCHOU", "LANTURN", "PICHU", "CLEFFA", "IGGLYBUFF", "TOGEPI", "TOGETIC", "NATU", "XATU", "MAREEP", "FLAAFFY", "AMPHAROS", "BELLOSSOM", "MARILL", "AZUMARILL", "SUDOWOODO", "POLITOED", "HOPPIP", "SKIPLOOM", "JUMPLUFF", "AIPOM", "SUNKERN", "SUNFLORA", "YANMA", "WOOPER", "QUAGSIRE", "ESPEON", "UMBREON", "MURKROW", "SLOWKING", "MISDREAVUS", "UNOWN", "WOBBUFFET", "GIRAFARIG", "PINECO", "FORRETRESS", "DUNSPARCE", "GLIGAR", "STEELIX", "SNUBBULL", "GRANBULL", "QWILFISH", "SCIZOR", "SHUCKLE", "HERACROSS", "SNEASEL", "TEDDIURSA", "URSARING", "SLUGMA", "MAGCARGO", "SWINUB", "PILOSWINE", "CORSOLA", "REMORAID", "OCTILLERY", "DELIBIRD", "MANTINE", "SKARMORY", "HOUNDOUR", "HOUNDOOM", "KINGDRA", "PHANPY", "DONPHAN", "PORYGON2", "STANTLER", "SMEARGLE", "TYROGUE", "HITMONTOP", "SMOOCHUM", "ELEKID", "MAGBY", "MILTANK", "BLISSEY", "RAIKOU", "ENTEI", "SUICUNE", "LARVITAR", "PUPITAR", "TYRANITAR", "LUGIA", "HO-OH", "CELEBI" };
static const char *g2_name(int s) { return s >= 1 && s <= 151 ? g1_dex[s - 1] : s >= 152 && s <= 251 ? g2_extra[s - 152] : ""; }
/* Held item names by item id 1..190 (from the pokecrystal item name table; unused ids are "?") */
static const char *const g2_items[190] = { "MASTER BALL", "ULTRA BALL", "BRIGHTPOWDER", "GREAT BALL", "# BALL", "?", "BICYCLE", "MOON STONE", "ANTIDOTE", "BURN HEAL", "ICE HEAL", "AWAKENING", "PARLYZ HEAL", "FULL RESTORE", "MAX POTION", "HYPER POTION", "SUPER POTION", "POTION", "ESCAPE ROPE", "REPEL", "MAX ELIXER", "FIRE STONE", "THUNDERSTONE", "WATER STONE", "?", "HP UP", "PROTEIN", "IRON", "CARBOS", "LUCKY PUNCH", "CALCIUM", "RARE CANDY", "X ACCURACY", "LEAF STONE", "METAL POWDER", "NUGGET", "# DOLL", "FULL HEAL", "REVIVE", "MAX REVIVE", "GUARD SPEC.", "SUPER REPEL", "MAX REPEL", "DIRE HIT", "?", "FRESH WATER", "SODA POP", "LEMONADE", "X ATTACK", "?", "X DEFEND", "X SPEED", "X SPECIAL", "COIN CASE", "ITEMFINDER", "?", "EXP.SHARE", "OLD ROD", "GOOD ROD", "SILVER LEAF", "SUPER ROD", "PP UP", "ETHER", "MAX ETHER", "ELIXER", "RED SCALE", "SECRETPOTION", "S.S.TICKET", "MYSTERY EGG", "CLEAR BELL", "SILVER WING", "MOOMOO MILK", "QUICK CLAW", "PSNCUREBERRY", "GOLD LEAF", "SOFT SAND", "SHARP BEAK", "PRZCUREBERRY", "BURNT BERRY", "ICE BERRY", "POISON BARB", "KING'S ROCK", "BITTER BERRY", "MINT BERRY", "RED APRICORN", "TINYMUSHROOM", "BIG MUSHROOM", "SILVERPOWDER", "BLU APRICORN", "?", "AMULET COIN", "YLW APRICORN", "GRN APRICORN", "CLEANSE TAG", "MYSTIC WATER", "TWISTEDSPOON", "WHT APRICORN", "BLACKBELT", "BLK APRICORN", "?", "PNK APRICORN", "BLACKGLASSES", "SLOWPOKETAIL", "PINK BOW", "STICK", "SMOKE BALL", "NEVERMELTICE", "MAGNET", "MIRACLEBERRY", "PEARL", "BIG PEARL", "EVERSTONE", "SPELL TAG", "RAGECANDYBAR", "GS BALL", "BLUE CARD", "MIRACLE SEED", "THICK CLUB", "FOCUS BAND", "?", "ENERGYPOWDER", "ENERGY ROOT", "HEAL POWDER", "REVIVAL HERB", "HARD STONE", "LUCKY EGG", "CARD KEY", "MACHINE PART", "EGG TICKET", "LOST ITEM", "STARDUST", "STAR PIECE", "BASEMENT KEY", "PASS", "?", "?", "?", "CHARCOAL", "BERRY JUICE", "SCOPE LENS", "?", "?", "METAL COAT", "DRAGON FANG", "?", "LEFTOVERS", "?", "?", "?", "MYSTERYBERRY", "DRAGON SCALE", "BERSERK GENE", "?", "?", "?", "SACRED ASH", "HEAVY BALL", "FLOWER MAIL", "LEVEL BALL", "LURE BALL", "FAST BALL", "?", "LIGHT BALL", "FRIEND BALL", "MOON BALL", "LOVE BALL", "NORMAL BOX", "GORGEOUS BOX", "SUN STONE", "POLKADOT BOW", "?", "UP-GRADE", "BERRY", "GOLD BERRY", "SQUIRTBOTTLE", "?", "PARK BALL", "RAINBOW WING", "?", "BRICK PIECE", "SURF MAIL", "LITEBLUEMAIL", "PORTRAITMAIL", "LOVELY MAIL", "EON MAIL", "MORPH MAIL", "BLUESKY MAIL", "MUSIC MAIL", "MIRAGE MAIL", "?" };
static const char *g2_item_name(int id) { return id >= 1 && id <= 190 ? g2_items[id - 1] : ""; }
static int g2_valid_species(int s) { return s >= 1 && s <= 251; }

static void g2_text(const uint8_t *t, int n, char *out) {
    int k = 0;
    for (int i = 0; i < n && t[i] != 0x50; i++) {
        uint8_t c = t[i]; char ch = '?';
        if (c >= 0x80 && c <= 0x99) ch = (char)('A' + c - 0x80); else if (c >= 0xA0 && c <= 0xB9) ch = (char)('a' + c - 0xA0);
        else if (c >= 0xF6 && c <= 0xFF) ch = (char)('0' + c - 0xF6); else if (c == 0x7F) ch = ' ';
        else if (c == 0xE8) ch = '.'; else if (c == 0xE3) ch = '-'; else if (c == 0xE7) ch = '!'; else if (c == 0xE6) ch = '?'; else if (c == 0xF4) ch = ',';
        out[k++] = ch;
    }
    out[k] = 0;
}
static void g2_encode(const char *s, uint8_t *t, int n) {
    int i = 0;
    for (; s[i] && i < n - 1; i++) { char c = s[i]; t[i] = c >= 'A' && c <= 'Z' ? (uint8_t)(0x80 + c - 'A') : c >= 'a' && c <= 'z' ? (uint8_t)(0xA0 + c - 'a') : c >= '0' && c <= '9' ? (uint8_t)(0xF6 + c - '0') : c == '-' ? 0xE3 : c == '.' ? 0xE8 : 0x7F; }
    for (; i < n; i++) t[i] = 0x50;
}
static int g2_text_ok(const uint8_t *t) {                             /* a terminator within 11 bytes, and only text before it */
    for (int i = 0; i < 11; i++) { if (t[i] == 0x50) return i > 0; if (t[i] < 0x7F) return 0; }
    return 0;
}
static void g2_text_norm(uint8_t *t) { int i = 0; while (i < 11 && t[i] != 0x50) i++; for (; i < 11; i++) t[i] = 0x50; }

static uint16_t g2_sum(const uint8_t *b, int a, int z) { uint16_t s = 0; for (int i = a; i < z; i++) s = (uint16_t)(s + b[i]); return s; }
#define G2_BOXES 14
static uint8_t *g2_boxp(uint8_t *b, int box) { return b + (box < 7 ? 0x4000 : 0x6000) + (box % 7) * G2_BOXLEN; }
/* The box in use (wCurBox, 3 bytes before the box names; from the pokecrystal / pokegold source, both read 0 = box 1 on the real saves). */
static int g2_curbox(const uint8_t *b) { return (b[g2_L->curbox] & 0x7F) % G2_BOXES; }
static uint8_t *g2_boxdata(uint8_t *b, int box) { return box == g2_curbox(b) ? b + G2_CURBOX : g2_boxp(b, box); }
static void g2_fix(uint8_t *b) {                                      /* after an edit: store the live box in its slot (as the game does), refresh the backup, both sums */
    memcpy(g2_boxp(b, g2_curbox(b)), b + G2_CURBOX, G2_BOXLEN);
    uint16_t s = g2_sum(b, G2_MAIN_A, g2_L->main_z);
    b[g2_L->cs] = (uint8_t)s; b[g2_L->cs + 1] = (uint8_t)(s >> 8);
    if (g2_L->bak_a) {
        memcpy(b + g2_L->bak_a, b + G2_MAIN_A, g2_L->main_z - G2_MAIN_A);
        b[g2_L->bak_cs] = (uint8_t)s; b[g2_L->bak_cs + 1] = (uint8_t)(s >> 8);
    }
}
/* 1 = a Crystal or Gold/Silver save whose main checksum is right (never saved, other game, damaged = 0); sets g2_L */
static int g2_valid(const uint8_t *b, long len) {
    if (len != G1_SIZE || b[0x2008] != 0x63) return 0;
    static const G2Layout *const all[] = { &G2_CRYSTAL, &G2_GOLD };
    for (int k = 0; k < 2; k++) {
        const G2Layout *L = all[k];
        if (b[L->cs + 2] != 0x7F || (b[L->cs] | b[L->cs + 1] << 8) != g2_sum(b, G2_MAIN_A, L->main_z)) continue;
        if (b[L->party] > 6 || b[L->live] > G2_BOXCAP) continue;
        g2_L = L; return 1;
    }
    return 0;
}
static int g2_load(const char *path, uint8_t *b) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    long n = (long)fread(b, 1, G1_SIZE + 1, f); fclose(f);
    return g2_valid(b, n);
}

typedef struct { g1_ref ref; int species; int level; int item; char nick[12]; } g2_ent;
/* g2_list: every Pokemon that can be traded (party first, then boxes 1..14); eggs are left out */
static int g2_list(uint8_t *b, g2_ent *out, int max) {
    int n = 0;
    for (int i = 0; i < b[G2_PARTY] && n < max; i++) {
        const uint8_t *m = b + G2_PARTY + 8 + i * 48;
        if (b[G2_PARTY + 1 + i] == G2_EGG || !g2_valid_species(m[0])) continue;
        out[n].ref = (g1_ref){1, 0, i}; out[n].species = m[0]; out[n].level = m[31]; out[n].item = m[1];
        g2_text(b + G2_PARTY + 8 + 288 + 66 + i * 11, 11, out[n].nick); n++;
    }
    for (int bx = 0; bx < G2_BOXES; bx++) {
        uint8_t *d = g2_boxdata(b, bx); int c = d[0]; if (c > G2_BOXCAP) continue;
        for (int i = 0; i < c && n < max; i++) {
            const uint8_t *m = d + 22 + i * 32;
            if (d[1 + i] == G2_EGG || !g2_valid_species(m[0])) continue;
            out[n].ref = (g1_ref){0, bx, i}; out[n].species = m[0]; out[n].level = m[31]; out[n].item = m[1];
            g2_text(d + 662 + 220 + i * 11, 11, out[n].nick); n++;
        }
    }
    return n;
}

/* g2_peek: read the Pokemon's data without changing the save. 1 = there is one */
static int g2_peek(uint8_t *b, const g1_ref *r, g2_mon *m) {
    memset(m, 0, sizeof *m);
    if (r->party) { if (r->idx < 0 || r->idx >= b[G2_PARTY] || r->idx > 5) return 0; memcpy(m->raw, b + G2_PARTY + 8 + r->idx * 48, 32); return 1; }
    if (r->box < 0 || r->box >= G2_BOXES) return 0;
    uint8_t *d = g2_boxdata(b, r->box); if (d[0] > G2_BOXCAP || r->idx < 0 || r->idx >= d[0]) return 0;
    memcpy(m->raw, d + 22 + r->idx * 32, 32); return 1;
}
/* g2_take: copy the Pokemon out and remove it (never the last party member, never an egg). 1 = done */
static int g2_take(uint8_t *b, const g1_ref *r, g2_mon *m) {
    uint8_t *ot = b + G2_PARTY + 8 + 288, *nk = ot + 66;
    if (r->party) {
        int c = b[G2_PARTY]; if (r->idx < 0 || r->idx >= c || c <= 1) return 0;
        uint8_t *p = b + G2_PARTY + 8 + r->idx * 48;
        if (b[G2_PARTY + 1 + r->idx] == G2_EGG || !g2_valid_species(p[0])) return 0;
        memcpy(m->raw, p, 32); memcpy(m->ot, ot + r->idx * 11, 11); memcpy(m->nick, nk + r->idx * 11, 11);
        for (int i = r->idx; i < c - 1; i++) {
            b[G2_PARTY + 1 + i] = b[G2_PARTY + 2 + i];
            memcpy(b + G2_PARTY + 8 + i * 48, b + G2_PARTY + 8 + (i + 1) * 48, 48);
            memcpy(ot + i * 11, ot + (i + 1) * 11, 11); memcpy(nk + i * 11, nk + (i + 1) * 11, 11);
        }
        memset(b + G2_PARTY + 8 + (c - 1) * 48, 0, 48); memset(ot + (c - 1) * 11, 0x50, 11); memset(nk + (c - 1) * 11, 0x50, 11);
        b[G2_PARTY + 1 + (c - 1)] = 0xFF; b[G2_PARTY] = (uint8_t)(c - 1);
    } else {
        if (r->box < 0 || r->box >= G2_BOXES) return 0;
        uint8_t *d = g2_boxdata(b, r->box); int c = d[0];
        if (c > G2_BOXCAP || r->idx < 0 || r->idx >= c || d[1 + r->idx] == G2_EGG || !g2_valid_species(d[22 + r->idx * 32])) return 0;
        memcpy(m->raw, d + 22 + r->idx * 32, 32); memcpy(m->ot, d + 662 + r->idx * 11, 11); memcpy(m->nick, d + 882 + r->idx * 11, 11);
        for (int i = r->idx; i < c - 1; i++) {
            d[1 + i] = d[2 + i];
            memcpy(d + 22 + i * 32, d + 22 + (i + 1) * 32, 32); memcpy(d + 662 + i * 11, d + 662 + (i + 1) * 11, 11); memcpy(d + 882 + i * 11, d + 882 + (i + 1) * 11, 11);
        }
        memset(d + 22 + (c - 1) * 32, 0, 32); memset(d + 662 + (c - 1) * 11, 0x50, 11); memset(d + 882 + (c - 1) * 11, 0x50, 11);
        d[1 + (c - 1)] = 0xFF; d[0] = (uint8_t)(c - 1);
    }
    g2_fix(b);
    return 1;
}

static int g2_is_mail(int it) { return it == 0x9E || (it >= 0xB5 && it <= 0xBD); }      /* mail text is stored elsewhere, so it cannot travel */
/* An offer is only used if it looks like a real Pokemon. 1 = ok */
static int g2_mon_ok(g2_mon *m) {
    g2_text_norm(m->ot); g2_text_norm(m->nick);
    const uint8_t *r = m->raw;
    if (!g2_valid_species(r[0])) return 0;
    if (r[31] < 2 || r[31] > 100) return 0;                            /* level (an egg is not a level-1 Pokemon here) */
    if (g2_is_mail(r[1]) || r[1] > 190) return 0;
    for (int i = 0; i < 4; i++) if (r[2 + i] > 251) return 0;
    if (!r[2]) return 0;                                               /* at least one move */
    if (!g2_text_ok(m->ot) || !g2_text_ok(m->nick)) return 0;
    return 1;
}

/* Trade evolution: the old four and the five that need a held item (the item is used up). New species, 0 = none. */
static int g2_trade_evo(int s, int item, int *use_item) {
    *use_item = 0;
    switch (s) {
    case 64: return 65;  case 67: return 68;  case 75: return 76;  case 93: return 94;       /* Kadabra, Machoke, Graveler, Haunter */
    }
    *use_item = 1;
    if (s == 95 && item == 0x8F) return 208;   /* Onix + Metal Coat -> Steelix */
    if (s == 123 && item == 0x8F) return 212;  /* Scyther + Metal Coat -> Scizor */
    if (s == 61 && item == 0x52) return 186;   /* Poliwhirl + King's Rock -> Politoed */
    if (s == 79 && item == 0x52) return 199;   /* Slowpoke + King's Rock -> Slowking */
    if (s == 117 && item == 0x97) return 230;  /* Seadra + Dragon Scale -> Kingdra */
    if (s == 137 && item == 0xAC) return 233;  /* Porygon + Up-Grade -> Porygon2 */
    *use_item = 0; return 0;
}
static int g2_evolve(g2_mon *m) {
    int used; int to = g2_trade_evo(m->raw[0], m->raw[1], &used); if (!to) return 0;
    char cur[12]; g2_text(m->nick, 11, cur);
    int was_default = !strcasecmp(cur, g2_name(m->raw[0]));
    m->raw[0] = (uint8_t)to; if (used) m->raw[1] = 0;
    if (was_default) g2_encode(g2_name(to), m->nick, 11);
    return to;
}

/* g2_put: add to the box in use if it has room, else the next box with room. Returns the box 0..13, -1 = every box is full. Marks the Pokedex. */
static int g2_put(uint8_t *b, const g2_mon *m) {
    int cur = g2_curbox(b);
    for (int k = 0; k < G2_BOXES; k++) {
        int bx = (cur + k) % G2_BOXES; uint8_t *d = g2_boxdata(b, bx); int c = d[0];
        if (c >= G2_BOXCAP) continue;
        d[1 + c] = m->raw[0]; d[2 + c] = 0xFF;
        memcpy(d + 22 + c * 32, m->raw, 32); memcpy(d + 662 + c * 11, m->ot, 11); memcpy(d + 882 + c * 11, m->nick, 11);
        d[0] = (uint8_t)(c + 1);
        int dn = m->raw[0] - 1;
        b[G2_DEX_OWN + dn / 8] |= (uint8_t)(1 << (dn % 8)); b[G2_DEX_SEEN + dn / 8] |= (uint8_t)(1 << (dn % 8));
        g2_fix(b);
        return bx;
    }
    return -1;
}
/* Base stats (HP, Attack, Defense, Speed, Sp.Atk, Sp.Def) from the pokecrystal data, dex order 1..251 */
static const uint8_t g2_base[251][6] = {
    {45, 49, 49, 45, 65, 65},
    {60, 62, 63, 60, 80, 80},
    {80, 82, 83, 80, 100, 100},
    {39, 52, 43, 65, 60, 50},
    {58, 64, 58, 80, 80, 65},
    {78, 84, 78, 100, 109, 85},
    {44, 48, 65, 43, 50, 64},
    {59, 63, 80, 58, 65, 80},
    {79, 83, 100, 78, 85, 105},
    {45, 30, 35, 45, 20, 20},
    {50, 20, 55, 30, 25, 25},
    {60, 45, 50, 70, 80, 80},
    {40, 35, 30, 50, 20, 20},
    {45, 25, 50, 35, 25, 25},
    {65, 80, 40, 75, 45, 80},
    {40, 45, 40, 56, 35, 35},
    {63, 60, 55, 71, 50, 50},
    {83, 80, 75, 91, 70, 70},
    {30, 56, 35, 72, 25, 35},
    {55, 81, 60, 97, 50, 70},
    {40, 60, 30, 70, 31, 31},
    {65, 90, 65, 100, 61, 61},
    {35, 60, 44, 55, 40, 54},
    {60, 85, 69, 80, 65, 79},
    {35, 55, 30, 90, 50, 40},
    {60, 90, 55, 100, 90, 80},
    {50, 75, 85, 40, 20, 30},
    {75, 100, 110, 65, 45, 55},
    {55, 47, 52, 41, 40, 40},
    {70, 62, 67, 56, 55, 55},
    {90, 82, 87, 76, 75, 85},
    {46, 57, 40, 50, 40, 40},
    {61, 72, 57, 65, 55, 55},
    {81, 92, 77, 85, 85, 75},
    {70, 45, 48, 35, 60, 65},
    {95, 70, 73, 60, 85, 90},
    {38, 41, 40, 65, 50, 65},
    {73, 76, 75, 100, 81, 100},
    {115, 45, 20, 20, 45, 25},
    {140, 70, 45, 45, 75, 50},
    {40, 45, 35, 55, 30, 40},
    {75, 80, 70, 90, 65, 75},
    {45, 50, 55, 30, 75, 65},
    {60, 65, 70, 40, 85, 75},
    {75, 80, 85, 50, 100, 90},
    {35, 70, 55, 25, 45, 55},
    {60, 95, 80, 30, 60, 80},
    {60, 55, 50, 45, 40, 55},
    {70, 65, 60, 90, 90, 75},
    {10, 55, 25, 95, 35, 45},
    {35, 80, 50, 120, 50, 70},
    {40, 45, 35, 90, 40, 40},
    {65, 70, 60, 115, 65, 65},
    {50, 52, 48, 55, 65, 50},
    {80, 82, 78, 85, 95, 80},
    {40, 80, 35, 70, 35, 45},
    {65, 105, 60, 95, 60, 70},
    {55, 70, 45, 60, 70, 50},
    {90, 110, 80, 95, 100, 80},
    {40, 50, 40, 90, 40, 40},
    {65, 65, 65, 90, 50, 50},
    {90, 85, 95, 70, 70, 90},
    {25, 20, 15, 90, 105, 55},
    {40, 35, 30, 105, 120, 70},
    {55, 50, 45, 120, 135, 85},
    {70, 80, 50, 35, 35, 35},
    {80, 100, 70, 45, 50, 60},
    {90, 130, 80, 55, 65, 85},
    {50, 75, 35, 40, 70, 30},
    {65, 90, 50, 55, 85, 45},
    {80, 105, 65, 70, 100, 60},
    {40, 40, 35, 70, 50, 100},
    {80, 70, 65, 100, 80, 120},
    {40, 80, 100, 20, 30, 30},
    {55, 95, 115, 35, 45, 45},
    {80, 110, 130, 45, 55, 65},
    {50, 85, 55, 90, 65, 65},
    {65, 100, 70, 105, 80, 80},
    {90, 65, 65, 15, 40, 40},
    {95, 75, 110, 30, 100, 80},
    {25, 35, 70, 45, 95, 55},
    {50, 60, 95, 70, 120, 70},
    {52, 65, 55, 60, 58, 62},
    {35, 85, 45, 75, 35, 35},
    {60, 110, 70, 100, 60, 60},
    {65, 45, 55, 45, 45, 70},
    {90, 70, 80, 70, 70, 95},
    {80, 80, 50, 25, 40, 50},
    {105, 105, 75, 50, 65, 100},
    {30, 65, 100, 40, 45, 25},
    {50, 95, 180, 70, 85, 45},
    {30, 35, 30, 80, 100, 35},
    {45, 50, 45, 95, 115, 55},
    {60, 65, 60, 110, 130, 75},
    {35, 45, 160, 70, 30, 45},
    {60, 48, 45, 42, 43, 90},
    {85, 73, 70, 67, 73, 115},
    {30, 105, 90, 50, 25, 25},
    {55, 130, 115, 75, 50, 50},
    {40, 30, 50, 100, 55, 55},
    {60, 50, 70, 140, 80, 80},
    {60, 40, 80, 40, 60, 45},
    {95, 95, 85, 55, 125, 65},
    {50, 50, 95, 35, 40, 50},
    {60, 80, 110, 45, 50, 80},
    {50, 120, 53, 87, 35, 110},
    {50, 105, 79, 76, 35, 110},
    {90, 55, 75, 30, 60, 75},
    {40, 65, 95, 35, 60, 45},
    {65, 90, 120, 60, 85, 70},
    {80, 85, 95, 25, 30, 30},
    {105, 130, 120, 40, 45, 45},
    {250, 5, 5, 50, 35, 105},
    {65, 55, 115, 60, 100, 40},
    {105, 95, 80, 90, 40, 80},
    {30, 40, 70, 60, 70, 25},
    {55, 65, 95, 85, 95, 45},
    {45, 67, 60, 63, 35, 50},
    {80, 92, 65, 68, 65, 80},
    {30, 45, 55, 85, 70, 55},
    {60, 75, 85, 115, 100, 85},
    {40, 45, 65, 90, 100, 120},
    {70, 110, 80, 105, 55, 80},
    {65, 50, 35, 95, 115, 95},
    {65, 83, 57, 105, 95, 85},
    {65, 95, 57, 93, 100, 85},
    {65, 125, 100, 85, 55, 70},
    {75, 100, 95, 110, 40, 70},
    {20, 10, 55, 80, 15, 20},
    {95, 125, 79, 81, 60, 100},
    {130, 85, 80, 60, 85, 95},
    {48, 48, 48, 48, 48, 48},
    {55, 55, 50, 55, 45, 65},
    {130, 65, 60, 65, 110, 95},
    {65, 65, 60, 130, 110, 95},
    {65, 130, 60, 65, 95, 110},
    {65, 60, 70, 40, 85, 75},
    {35, 40, 100, 35, 90, 55},
    {70, 60, 125, 55, 115, 70},
    {30, 80, 90, 55, 55, 45},
    {60, 115, 105, 80, 65, 70},
    {80, 105, 65, 130, 60, 75},
    {160, 110, 65, 30, 65, 110},
    {90, 85, 100, 85, 95, 125},
    {90, 90, 85, 100, 125, 90},
    {90, 100, 90, 90, 125, 85},
    {41, 64, 45, 50, 50, 50},
    {61, 84, 65, 70, 70, 70},
    {91, 134, 95, 80, 100, 100},
    {106, 110, 90, 130, 154, 90},
    {100, 100, 100, 100, 100, 100},
    {45, 49, 65, 45, 49, 65},
    {60, 62, 80, 60, 63, 80},
    {80, 82, 100, 80, 83, 100},
    {39, 52, 43, 65, 60, 50},
    {58, 64, 58, 80, 80, 65},
    {78, 84, 78, 100, 109, 85},
    {50, 65, 64, 43, 44, 48},
    {65, 80, 80, 58, 59, 63},
    {85, 105, 100, 78, 79, 83},
    {35, 46, 34, 20, 35, 45},
    {85, 76, 64, 90, 45, 55},
    {60, 30, 30, 50, 36, 56},
    {100, 50, 50, 70, 76, 96},
    {40, 20, 30, 55, 40, 80},
    {55, 35, 50, 85, 55, 110},
    {40, 60, 40, 30, 40, 40},
    {70, 90, 70, 40, 60, 60},
    {85, 90, 80, 130, 70, 80},
    {75, 38, 38, 67, 56, 56},
    {125, 58, 58, 67, 76, 76},
    {20, 40, 15, 60, 35, 35},
    {50, 25, 28, 15, 45, 55},
    {90, 30, 15, 15, 40, 20},
    {35, 20, 65, 20, 40, 65},
    {55, 40, 85, 40, 80, 105},
    {40, 50, 45, 70, 70, 45},
    {65, 75, 70, 95, 95, 70},
    {55, 40, 40, 35, 65, 45},
    {70, 55, 55, 45, 80, 60},
    {90, 75, 75, 55, 115, 90},
    {75, 80, 85, 50, 90, 100},
    {70, 20, 50, 40, 20, 50},
    {100, 50, 80, 50, 50, 80},
    {70, 100, 115, 30, 30, 65},
    {90, 75, 75, 70, 90, 100},
    {35, 35, 40, 50, 35, 55},
    {55, 45, 50, 80, 45, 65},
    {75, 55, 70, 110, 55, 85},
    {55, 70, 55, 85, 40, 55},
    {30, 30, 30, 30, 30, 30},
    {75, 75, 55, 30, 105, 85},
    {65, 65, 45, 95, 75, 45},
    {55, 45, 45, 15, 25, 25},
    {95, 85, 85, 35, 65, 65},
    {65, 65, 60, 110, 130, 95},
    {95, 65, 110, 65, 60, 130},
    {60, 85, 42, 91, 85, 42},
    {95, 75, 80, 30, 100, 110},
    {60, 60, 60, 85, 85, 85},
    {48, 72, 48, 48, 72, 48},
    {190, 33, 58, 33, 33, 58},
    {70, 80, 65, 85, 90, 65},
    {50, 65, 90, 15, 35, 35},
    {75, 90, 140, 40, 60, 60},
    {100, 70, 70, 45, 65, 65},
    {65, 75, 105, 85, 35, 65},
    {75, 85, 200, 30, 55, 65},
    {60, 80, 50, 30, 40, 40},
    {90, 120, 75, 45, 60, 60},
    {65, 95, 75, 85, 55, 55},
    {70, 130, 100, 65, 55, 80},
    {20, 10, 230, 5, 10, 230},
    {80, 125, 75, 85, 40, 95},
    {55, 95, 55, 115, 35, 75},
    {60, 80, 50, 40, 50, 50},
    {90, 130, 75, 55, 75, 75},
    {40, 40, 40, 20, 70, 40},
    {50, 50, 120, 30, 80, 80},
    {50, 50, 40, 50, 30, 30},
    {100, 100, 80, 50, 60, 60},
    {55, 55, 85, 35, 65, 85},
    {35, 65, 35, 65, 65, 35},
    {75, 105, 75, 45, 105, 75},
    {45, 55, 45, 75, 65, 45},
    {65, 40, 70, 70, 80, 140},
    {65, 80, 140, 70, 40, 70},
    {45, 60, 30, 65, 80, 50},
    {75, 90, 50, 95, 110, 80},
    {75, 95, 95, 85, 95, 95},
    {90, 60, 60, 40, 40, 40},
    {90, 120, 120, 50, 60, 60},
    {85, 80, 90, 60, 105, 95},
    {73, 95, 62, 85, 85, 65},
    {55, 20, 35, 75, 20, 45},
    {35, 35, 35, 35, 35, 35},
    {50, 95, 95, 70, 35, 110},
    {45, 30, 15, 65, 85, 65},
    {45, 63, 37, 95, 65, 55},
    {45, 75, 37, 83, 70, 55},
    {95, 80, 105, 100, 40, 70},
    {255, 10, 10, 55, 75, 135},
    {90, 85, 75, 115, 115, 100},
    {115, 115, 85, 100, 90, 75},
    {100, 75, 115, 85, 90, 115},
    {50, 64, 50, 41, 45, 50},
    {70, 84, 70, 51, 65, 70},
    {100, 134, 110, 61, 95, 100},
    {106, 90, 130, 110, 90, 154},
    {106, 130, 90, 90, 110, 154},
    {100, 100, 100, 100, 100, 100},
};

/* g2_calc_stats: the five stats a party Pokemon carries (HP, Atk, Def, Spd, SpA, SpD = out[0..5]) from its DVs, stat exp and level */
static void g2_calc_stats(const uint8_t *raw, int level, int out[6]) {
    int sp = raw[0]; if (sp < 1 || sp > 251) { for (int i = 0; i < 6; i++) out[i] = 1; return; }
    int dv[6]; dv[1] = raw[21] >> 4; dv[2] = raw[21] & 15; dv[3] = raw[22] >> 4; dv[4] = dv[5] = raw[22] & 15;
    dv[0] = ((dv[1] & 1) << 3) | ((dv[2] & 1) << 2) | ((dv[3] & 1) << 1) | (dv[4] & 1);
    for (int i = 0; i < 6; i++) {
        int k = i == 5 ? 4 : i, e = raw[11 + k * 2] << 8 | raw[12 + k * 2];                        /* Special stat exp is shared by Sp.Atk and Sp.Def */
        int r = 0; while (r * r < e) r++; if (r > 255) r = 255;                                    /* ceil(sqrt(exp)) */
        int v = (((g2_base[sp - 1][i] + dv[i]) * 2 + r / 4) * level) / 100;
        out[i] = i == 0 ? v + level + 10 : v + 5;
    }
}
/* g2_put_party: add to the party when there is room (full heal, stats worked out). 1 = in the party, 0 = party full. Marks the Pokedex. */
static int g2_put_party(uint8_t *b, const g2_mon *m) {
    int c = b[G2_PARTY]; if (c >= 6) return 0;
    uint8_t *p = b + G2_PARTY + 8 + c * 48; int st[6], lv = m->raw[31];
    memset(p, 0, 48); memcpy(p, m->raw, 32); g2_calc_stats(m->raw, lv, st);
    for (int i = 0; i < 6; i++) { p[36 + i * 2] = (uint8_t)(st[i] >> 8); p[37 + i * 2] = (uint8_t)st[i]; }      /* MaxHP at 36, then Atk Def Spd SpA SpD */
    p[34] = p[36]; p[35] = p[37];                                                                   /* current HP = full */
    b[G2_PARTY + 1 + c] = m->raw[0]; b[G2_PARTY + 2 + c] = 0xFF; b[G2_PARTY] = (uint8_t)(c + 1);
    memcpy(b + G2_PARTY + 8 + 288 + c * 11, m->ot, 11); memcpy(b + G2_PARTY + 8 + 288 + 66 + c * 11, m->nick, 11);
    int dn = m->raw[0] - 1; b[G2_DEX_OWN + dn / 8] |= (uint8_t)(1 << (dn % 8)); b[G2_DEX_SEEN + dn / 8] |= (uint8_t)(1 << (dn % 8));
    g2_fix(b);
    return 1;
}
static void g2_mon_hex(const g2_mon *m, char *out) { g1_hex(m->raw, 32, out); g1_hex(m->ot, 11, out + 64); g1_hex(m->nick, 11, out + 86); }   /* 108 chars + NUL */
static int g2_mon_unhex(const char *s, g2_mon *m) {
    if (strlen(s) != 108) return 0;
    char t[65];
    memcpy(t, s, 64); t[64] = 0; if (!g1_unhex(t, m->raw, 32)) return 0;
    memcpy(t, s + 64, 22); t[22] = 0; if (!g1_unhex(t, m->ot, 11)) return 0;
    memcpy(t, s + 86, 22); t[22] = 0; return g1_unhex(t, m->nick, 11);
}

/* g2_find: like g1_find, for a Gen 2 save (newest valid one in any core's folder) */
static int g2_find(const char *savesroot, const char *game, char *out, size_t outn) {
    DIR *d = opendir(savesroot); if (!d) return 0;
    uint8_t *buf = malloc(G1_SIZE + 1); if (!buf) { closedir(d); return 0; }
    struct dirent *e; time_t best = 0; int found = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1100]; snprintf(p, sizeof p, "%.400s/%.200s/%.400s.srm", savesroot, e->d_name, game);
        struct stat st; if (stat(p, &st) || !S_ISREG(st.st_mode) || st.st_size != G1_SIZE) continue;
        if (!g2_load(p, buf)) continue;
        if (!found || st.st_mtime > best) { best = st.st_mtime; snprintf(out, outn, "%s", p); found = 1; }
    }
    closedir(d); free(buf); return found;
}
/* Pokemon Crystal / Gold / Silver ROM names (not Pinball, cards...) and which one */
static const char *g2_variant_of(const char *name) {
    if (strncasecmp(name, "Pokemon", 7) && strncasecmp(name, "Pok\xc3\xa9mon", 8)) return "";
    return strcasestr(name, "Crystal Version") ? "crystal" : strcasestr(name, "Gold Version") ? "gold" : strcasestr(name, "Silver Version") ? "silver" : "";
}
#endif
