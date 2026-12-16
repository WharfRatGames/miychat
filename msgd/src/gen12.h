/* gen12.h - converting a Pokemon between Gen 1 (g1_mon, Red/Blue/Yellow) and Gen 2 (g2_mon, Crystal), as the Time Capsule does.
 *   Gen 1 -> Gen 2: always works. Species index -> Pokedex number, held item none, friendship 70, moves / DVs / experience / stat experience / PP kept.
 *   Gen 2 -> Gen 1: only a Gen 1 species with no held item, no egg and only Gen 1 moves (g12_fits_gen1). Types are filled in from a table,
 *   current HP is the full HP worked out from the Gen 1 formula, catch rate is left 0 (the Time Capsule reads that byte as a held item).
 * Both generations use the same text alphabet and the same DV / PP byte layout, so names, DVs and PP are copied as they are.
 */
#ifndef GEN12_H
#define GEN12_H
#include "gen2.h"

enum { T_N = 0, T_FI = 1, T_FL = 2, T_PO = 3, T_GR = 4, T_RO = 5, T_BU = 7, T_GH = 8, T_FIRE = 20, T_WA = 21, T_GRS = 22, T_EL = 23, T_PS = 24, T_IC = 25, T_DR = 26 };
static const uint8_t g12_type[151][2] = {   /* by Pokedex number - 1: the two Gen 1 type bytes (a single type is repeated) */
    {T_GRS,T_PO},{T_GRS,T_PO},{T_GRS,T_PO},{T_FIRE,T_FIRE},{T_FIRE,T_FIRE},{T_FIRE,T_FL},{T_WA,T_WA},{T_WA,T_WA},{T_WA,T_WA},{T_BU,T_BU},
    {T_BU,T_BU},{T_BU,T_FL},{T_BU,T_PO},{T_BU,T_PO},{T_BU,T_PO},{T_N,T_FL},{T_N,T_FL},{T_N,T_FL},{T_N,T_N},{T_N,T_N},
    {T_N,T_FL},{T_N,T_FL},{T_PO,T_PO},{T_PO,T_PO},{T_EL,T_EL},{T_EL,T_EL},{T_GR,T_GR},{T_GR,T_GR},{T_PO,T_PO},{T_PO,T_PO},
    {T_PO,T_GR},{T_PO,T_PO},{T_PO,T_PO},{T_PO,T_GR},{T_N,T_N},{T_N,T_N},{T_FIRE,T_FIRE},{T_FIRE,T_FIRE},{T_N,T_N},{T_N,T_N},
    {T_PO,T_FL},{T_PO,T_FL},{T_GRS,T_PO},{T_GRS,T_PO},{T_GRS,T_PO},{T_BU,T_GRS},{T_BU,T_GRS},{T_BU,T_PO},{T_BU,T_PO},{T_GR,T_GR},
    {T_GR,T_GR},{T_N,T_N},{T_N,T_N},{T_WA,T_WA},{T_WA,T_WA},{T_FI,T_FI},{T_FI,T_FI},{T_FIRE,T_FIRE},{T_FIRE,T_FIRE},{T_WA,T_WA},
    {T_WA,T_WA},{T_WA,T_FI},{T_PS,T_PS},{T_PS,T_PS},{T_PS,T_PS},{T_FI,T_FI},{T_FI,T_FI},{T_FI,T_FI},{T_GRS,T_PO},{T_GRS,T_PO},
    {T_GRS,T_PO},{T_WA,T_PO},{T_WA,T_PO},{T_RO,T_GR},{T_RO,T_GR},{T_RO,T_GR},{T_FIRE,T_FIRE},{T_FIRE,T_FIRE},{T_WA,T_PS},{T_WA,T_PS},
    {T_EL,T_EL},{T_EL,T_EL},{T_N,T_FL},{T_N,T_FL},{T_N,T_FL},{T_WA,T_WA},{T_WA,T_IC},{T_PO,T_PO},{T_PO,T_PO},{T_WA,T_WA},
    {T_WA,T_IC},{T_GH,T_PO},{T_GH,T_PO},{T_GH,T_PO},{T_RO,T_GR},{T_PS,T_PS},{T_PS,T_PS},{T_WA,T_WA},{T_WA,T_WA},{T_EL,T_EL},
    {T_EL,T_EL},{T_GRS,T_PS},{T_GRS,T_PS},{T_GR,T_GR},{T_GR,T_GR},{T_FI,T_FI},{T_FI,T_FI},{T_N,T_N},{T_PO,T_PO},{T_PO,T_PO},
    {T_GR,T_RO},{T_GR,T_RO},{T_N,T_N},{T_GRS,T_GRS},{T_N,T_N},{T_WA,T_WA},{T_WA,T_WA},{T_WA,T_WA},{T_WA,T_WA},{T_WA,T_WA},
    {T_WA,T_PS},{T_PS,T_PS},{T_BU,T_FL},{T_IC,T_PS},{T_EL,T_EL},{T_FIRE,T_FIRE},{T_BU,T_BU},{T_N,T_N},{T_WA,T_WA},{T_WA,T_FL},
    {T_WA,T_IC},{T_N,T_N},{T_N,T_N},{T_WA,T_WA},{T_EL,T_EL},{T_FIRE,T_FIRE},{T_N,T_N},{T_RO,T_WA},{T_RO,T_WA},{T_RO,T_WA},
    {T_RO,T_WA},{T_RO,T_FL},{T_N,T_N},{T_IC,T_FL},{T_EL,T_FL},{T_FIRE,T_FL},{T_DR,T_DR},{T_DR,T_DR},{T_DR,T_FL},{T_PS,T_PS},{T_PS,T_PS}
};

static int g12_internal(int dex) { for (int i = 1; i < 0xBF; i++) if (g1_valid_species(i) && g1_dexnum(i) == dex) return i; return 0; }

/* 1 = a Gen 2 Pokemon that a Gen 1 game can take */
static int g12_fits_gen1(const g2_mon *m) {
    const uint8_t *r = m->raw;
    if (r[0] < 1 || r[0] > 151 || r[1] != 0) return 0;
    for (int i = 0; i < 4; i++) if (r[2 + i] > 165) return 0;
    return 1;
}

static int g12_to_gen2(const g1_mon *in, g2_mon *out) {
    const uint8_t *r = in->raw; int dn = g1_dexnum(r[0]); if (dn < 1 || dn > 151) return 0;
    memset(out, 0, sizeof *out);
    out->raw[0] = (uint8_t)dn;
    memcpy(out->raw + 2, r + 8, 4);          /* moves */
    memcpy(out->raw + 6, r + 12, 2);         /* trainer id */
    memcpy(out->raw + 8, r + 14, 3);         /* experience */
    memcpy(out->raw + 11, r + 17, 10);       /* stat experience: HP, Attack, Defense, Speed, Special */
    memcpy(out->raw + 21, r + 27, 2);        /* DVs */
    memcpy(out->raw + 23, r + 29, 4);        /* PP */
    out->raw[27] = 70;                       /* friendship */
    out->raw[31] = r[3];                     /* level */
    memcpy(out->ot, in->ot, 11); memcpy(out->nick, in->nick, 11);
    return 1;
}

static int g12_to_gen1(const g2_mon *in, g1_mon *out) {
    if (!g12_fits_gen1(in)) return 0;
    const uint8_t *r = in->raw; int dn = r[0], sp = g12_internal(dn); if (!sp) return 0;
    memset(out, 0, sizeof *out);
    out->raw[0] = (uint8_t)sp; out->raw[3] = r[31]; out->raw[4] = 0;
    out->raw[5] = g12_type[dn - 1][0]; out->raw[6] = g12_type[dn - 1][1]; out->raw[7] = 0;
    memcpy(out->raw + 8, r + 2, 4); memcpy(out->raw + 12, r + 6, 2); memcpy(out->raw + 14, r + 8, 3); memcpy(out->raw + 17, r + 11, 10);
    memcpy(out->raw + 27, r + 21, 2); memcpy(out->raw + 29, r + 23, 4);
    int st[5]; g1_calc_stats(out->raw, out->raw[3], sp, st); out->raw[1] = (uint8_t)(st[0] >> 8); out->raw[2] = (uint8_t)st[0];      /* full HP */
    memcpy(out->ot, in->ot, 11); memcpy(out->nick, in->nick, 11);
    return 1;
}
#endif
