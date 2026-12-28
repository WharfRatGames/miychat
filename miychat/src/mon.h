/* Pokemon icons (original art, one look per species of Gen 1 to 3) and type tags. */
#ifndef MON_H
#define MON_H
#include "gfx.h"
int mon_dex(int gen, int species);                                  /* species as a save stores it -> Pokedex number, 0 = unknown */
void mon_icon(SDL_Surface *s, int x, int y, int size, int dex);     /* a square of size pixels; an unknown number draws nothing */
void mon_flat(SDL_Surface *s, int x, int y, int size, int dex, uint32_t rgb);      /* the same shape in one colour */
void mon_type_tag(SDL_Surface *s, int right_x, int y, int dex);     /* its first type, ending at right_x */
#endif
