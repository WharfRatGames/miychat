/* App framework: screen stack, buttons, shared helpers. */
#ifndef APP_H
#define APP_H
#include "ui.h"
#include "json.h"
#include "model.h"

enum { B_NONE, B_A, B_B, B_X, B_Y, B_L, B_R, B_START, B_SELECT, B_MENU, B_UP, B_DOWN, B_LEFT, B_RIGHT };

#define GICON 40
SDL_Surface *gicon_get(const char *id);          /* NULL until the game icon (RetroAchievements id) has arrived */
void gicon_event(const J *ev);
SDL_Surface *ra_badge_img(const char *name);      /* a cheevo badge (44x44), NULL until it has arrived */
void ra_badge_event(const J *ev);
void gicon_draw(SDL_Surface *s, int x, int y, const char *id);

typedef struct Screen {
    const char *name;
    void (*enter)(void *arg);               /* pushed / re-shown */
    void (*draw)(SDL_Surface *s);
    void (*key)(int btn);
    void (*event)(const J *ev);             /* a frame from msgd (after the model has applied it) */
} Screen;

void app_push(const Screen *s, void *arg);
void app_pop(void);
void app_replace(const Screen *s, void *arg);       /* swap the top screen */
void app_pop_to(const Screen *s);                    /* close everything above s (only s is entered again) */
void app_reset(const Screen *s, void *arg);        /* clear the stack, show s */
const Screen *app_top(void);
int app_depth(void);
void app_dirty(void);
int app_take_dirty(void);
void app_animate(void);                              /* call from draw() while something moves (a scrolling title): the screen is redrawn soon */
void app_quit(void);
void app_restart(void);                             /* quit with code 42: launch.sh relaunches */
extern int app_exit_code;
int app_running(void);
void app_key(int btn);
void app_event(const J *ev);
void app_draw(SDL_Surface *s);
void app_route(void);                               /* choose login vs friends from the msgd state */

const char *fmt_clock(long long ts, char out[16]);  /* "9:41 PM" */
void fmt_dur(long long secs, char out[16]);
void fmt_ago_short(long long ts, char out[24]);
const char *fmt_ago(long long ts, char out[32]);    /* "last seen 2h ago" */

enum { BR_SEND, BR_FOLDER, BR_PLAY };
extern int chat_quiet;
void chat_compose(void);                            /* open the keyboard to write to the friend in the open chat */
void browse_start(int mode, const char *start, const char *base, const char *peer);
void dest_start(const char *xid);                   /* "where to put it" for an incoming offer */
void files_open_xfer(const char *xid, int cid);
void fmt_size(long long n, char *out, int cap);     /* "32 KB" */
void bar(SDL_Surface *s, int x, int y, int w, int h, long long done, long long total);   /* progress bar */

void signup_reset(void);
void reset_open(const char *user);                  /* open the password-recovery flow */
void row_bg(SDL_Surface *s, int x, int y, int w, int h, int sel, int line);          /* shared drawing bits (scr_files.c) */
void centered(SDL_Surface *s, const Font *f, int y, const char *t, uint32_t c);
void wrapped(SDL_Surface *s, const Font *f, int x, int y, int w, const char *t, uint32_t c, int center);
extern const Screen scr_offer, scr_invite, scr_note;
void trade_open(const char *peer);                  /* Trade Pokemon with peer: pick a game, a Pokemon, send the offer */
void trade_event(const J *ev);                       /* trade_* frames from msgd */
void bank_event(const J *ev);                        /* bank_* frames: the Pokemon Bank */
extern const Screen scr_bank;
void trade_maybe(void);                              /* put the screen up for a trade that waits for an answer */
void play_event(const J *ev);                        /* play_* frames from msgd: invitations, launch, errors */
void invite_maybe(void);                             /* put the invitation screen up if one is waiting */
void play_browse(const char *peer);                  /* pick a game to play together with peer */
void offer_maybe(void);                              /* put the "File offer" screen up if an offer is waiting and the screen on top may be interrupted */
extern const Screen scr_sendmenu, scr_sendcat, scr_browse, scr_dest, scr_clash, scr_xfer;
extern const Screen scr_login, scr_signup, scr_reset, scr_friends, scr_chat, scr_kbd, scr_quick, scr_addfriend, scr_profile, scr_myfield, scr_exit, scr_activity, scr_settings, scr_logout, scr_rmfriend, scr_fmenu, scr_update, scr_nohelper, scr_ra, scr_verify, scr_group, scr_gpick, scr_avatar;
void settings_email_verified(void);                 /* Settings shows "email verified" for a moment */
void verify_open(void);                              /* the "enter the emailed code" screen for M.pending_email */

/* on-screen keyboard (modal). cb(text, ok, ud) runs when it closes. */
typedef struct { const char *title; const char *ok_label; char text[256]; int maxlen; int password; void (*cb)(const char *text, int ok, void *ud); void *ud; } KbdArg;
void kbd_open(const KbdArg *a);
void kbd_inject(const char *text);                  /* test hook: type text into the open keyboard */
const char *chat_seen(void);
#endif
