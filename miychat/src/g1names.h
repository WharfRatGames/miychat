/* g1names.h - Pokemon Gen 1 species names by internal id, and trade evolutions. Same table as msgd/src/gen1.h (a test keeps them equal). */
#ifndef G1NAMES_H
#define G1NAMES_H
static const char *const g1n_names[0xBF] = {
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

static inline const char *g1n_name(int s) { return s > 0 && s < 0xBF && g1n_names[s][0] ? g1n_names[s] : "?"; }
static inline int g1n_trade_evo(int s) {
    switch (s) { case 0x26: return 0x95; case 0x29: return 0x7E; case 0x27: return 0x31; case 0x93: return 0x0E; }
    return 0;
}
#endif
