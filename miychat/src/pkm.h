/* what the Pokemon Bank screens share with the trade screens (scr_trade.c). A Pokemon is 110 hex characters (Gen 1) or 108 (Gen 2). */
#ifndef PKM_H
#define PKM_H
#include "gfx.h"
typedef struct { char v[10], game[200], lang[6]; int save, gen, party, boxes; } TGame;
typedef struct { char w; int b, i, sp, lv, gen, iid; char name[24], nick[24], item[32], no[12]; } TMon;        /* no = why it cannot go to the friend's game ("" = it can) */
void pk_button(SDL_Surface *s, int y, const char *label, uint32_t bg, int sel);
void pk_cart(SDL_Surface *s, int x, int y, int px, const char *v, int off);
void pk_notice_draw(SDL_Surface *s, const char *v, int kind, int sel);          /* "Save in the game first": kind 0 trade, 1 deposit, 2 withdraw */
const char *pk_label(const char *v);                 /* "Red Version" */
int pk_vgen(const char *v);
const char *pk_fit(const char *hex, int gen);        /* why it cannot go into a game of that generation, "" = it can */
int pk_dex(const char *hex);
int pk_level(const char *hex);
int pk_gen(const char *hex);
const char *pk_name(const char *hex);
const char *pk_item(const char *hex);
const char *pk_reason(const char *r);
void pk_games_req(void);                             /* ask msgd for the games; pk_games = how many, -1 = not known yet */
int pk_games(const TGame **g);
void pk_mons_req(const char *v);                     /* the same for the Pokemon in one game's save */
int pk_mons(const TMon **m);
void pk_backups(const char *v);                      /* open the Backups screen of a game */
int pk_old_show(void);                               /* the question "Older save loaded", when there is one: 1 = shown */
/* scr_bank.c for the trade screens */
void pk_bank_req(void);                              /* ask for the list */
int pk_bank_count(int *max);                         /* how many are in there, -1 = not known (yet), -2 = the server has no bank */
void pk_bank_pick(const char *peer, void (*cb)(const char *id, const char *hex, const char *game, const char *lang));          /* choose one that is not locked */
void pk_house(SDL_Surface *s, int x, int y, int px);
void pk_trade_cancel(const char *tid);               /* scr_trade.c: take an offer back */
#endif
