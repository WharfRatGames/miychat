/* App state built from msgd's frames: connection, friends, requests, conversations. */
#ifndef MODEL_H
#define MODEL_H
#include "json.h"

#define MAX_FRIENDS 96                      /* friends and group chats (a group is a Friend row whose user is "#<gid>") */
#define MAX_GM 12
#define MAX_REQ 16
#define MAX_MSGS 200

typedef struct { char game[64], system[16], icon[12]; long long ts, total, d14; int now; } Played;   /* total/d14: seconds played (-1: not known); ts: when it was last played (closed) */
typedef struct { char user[20], display[24], playing[64], system[16]; int online, idle, unread, nrecent, ra; long long last_seen, since, idle_since; char preview[64]; long long preview_ts; Played recent[5]; char status[44], bio[170];
    int icon, bg;                                            /* profile picture: 1-20 and background colour 1-7 (icon 0: none picked, a letter is shown) */
    int muted;                                               /* notifications for this chat are off (pop-up, sound, buzz); unread still counts */
    int group, gid, ngm; char owner[20]; struct { char user[20], display[24]; int online; long long upto, since; } gm[MAX_GM]; } Friend;   /* group: a group chat; its members are in gm (upto: the last message that member has read; since: the newest one when they joined) */
typedef struct { long long id; char from[20], text[256]; long long ts; int mine, state, cid, sys; } Msg;   /* state: 0 sending, 1 sent, 2 delivered, 3 read */
typedef struct { char with[20]; Msg msgs[MAX_MSGS]; int n; int loaded; } Conv;

/* a file transfer as the app sees it (msgd does the work; these are its events) */
enum { XS_HASH, XS_WAIT, XS_OFFER, XS_ACTIVE, XS_P2PFAIL, XS_DONE, XS_FAILED, XS_DECLINED, XS_CANCELLED };
typedef struct { char xid[24], peer[20], name[112], reason[28], path[400], mode[8]; int out, st, cid, relay_ok, later; long long size, done; long long t0, t_last, b_last; double rate; } Xfer;
#define MAX_X 12

typedef struct {
    char state[16], user[24];                       /* msgd status: not_logged_in connecting connected offline banned */
    int msgd_up;                                    /* are we talking to msgd at all */
    Friend f[MAX_FRIENDS]; int nf;
    char incoming[MAX_REQ][20]; int ni;
    char outgoing[MAX_REQ][20]; int no;
    char err_code[32], err_msg[100]; long long err_seq;   /* last server error; err_seq bumps on each new one */
    char pending_email[100];                        /* a new address whose emailed code has not been entered yet */
    char email[100];                                /* that email address (only ever sent to the account owner) */
    int my_icon, my_bg; char my_status[44], my_bio[170]; Played my_recent[5]; int my_nrecent;   /* my own profile texts and recent activity */
    char ra_user[40];                               /* my linked RetroAchievements name, "" if none */
    int has_email;                                  /* account has a recovery email on the server */
    char notice[80];                                /* one-shot message for the login screen (e.g. password changed) */
    int busy;                                       /* a login/signup request is in flight */
    Xfer x[MAX_X]; int nx;                          /* recent transfers, newest last */
    long long clock_off;                            /* server time minus this device's clock (devices often have no battery clock) */
    long long seq;                                  /* bumps on any change (drives redraws) */
} Model;
extern Model M;

long long net_now(void);                            /* current time by the server's clock */
void model_init(void);
int model_apply(const J *ev);                       /* 1 if the frame changed something */
Friend *model_friend(const char *user);
Conv *model_conv(const char *user);                 /* creates on demand */
int model_online_count(void);
int model_idle_count(void);
int friend_state(const Friend *f);
void model_send_text(const char *to, const char *text);
void model_group_make(const char *name, const char (*users)[20], int n);   /* create a group chat with these friends */
void model_group_add(int gid, const char *user);
void model_group_leave(int gid);
void model_mute(const char *key, int on);              /* key: a friend's name or "#<gid>" */
void model_open_chat(const char *user);             /* requests history, marks read */
Xfer *model_xfer(const char *xid);                  /* by id, or NULL */
Xfer *model_xfer_cid(int cid);                      /* an outgoing one by the cid we sent it with */
Xfer *model_xfer_first_offer(void);                  /* oldest incoming offer that is waiting and was not put off with "Later", or NULL */
Xfer *model_xfer_pending(const char *peer);         /* an incoming offer waiting for an answer, or NULL */
Xfer *model_xfer_live(const char *peer);            /* newest transfer with that friend that is not finished, or NULL */
int model_file_send(const char *to, const char *path);
void model_file_accept(Xfer *x, const char *dir, int mode);
void model_file_simple(const char *t, const Xfer *x);   /* file_decline / file_cancel / file_use_relay */
void model_login(const char *kind, const char *user, const char *pass);
#endif
