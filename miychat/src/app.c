#include "app.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MAXDEPTH 12
static struct { const Screen *s; void *arg; } g_stack[MAXDEPTH]; static int g_depth = 0, g_dirty = 1, g_run = 1;

void app_dirty(void) { g_dirty = 1; }
static int g_anim = 0; static unsigned g_anim_at = 0;
void app_animate(void) { if (!g_anim) { g_anim = 1; g_anim_at = SDL_GetTicks() + 50; } }      /* a screen shows something that moves: redraw about every 50 ms */
int app_take_dirty(void) {
    int d = g_dirty; g_dirty = 0;
    if (g_anim && SDL_GetTicks() >= g_anim_at) { d = 1; g_anim = 0; }
    return d;
}
int app_exit_code = 0;
void app_quit(void) { g_run = 0; }
void app_restart(void) { app_exit_code = 42; g_run = 0; }          /* launch.sh starts the (updated) app again */
int app_running(void) { return g_run; }
const Screen *app_top(void) { return g_depth ? g_stack[g_depth - 1].s : NULL; }
const char *app_screen_name(void) { const Screen *t = app_top(); return t ? t->name : "-"; }
int app_depth(void) { return g_depth; }

void app_push(const Screen *s, void *arg) { if (g_depth >= MAXDEPTH) return; g_stack[g_depth].s = s; g_stack[g_depth].arg = arg; g_depth++; if (s->enter) s->enter(arg); g_dirty = 1; }
void app_pop(void) { if (g_depth > 1) { g_depth--; const Screen *t = app_top(); if (t->enter) t->enter(g_stack[g_depth - 1].arg); offer_maybe(); invite_maybe(); trade_maybe(); } g_dirty = 1; }
void app_pop_to(const Screen *s) {
    int i = g_depth - 1; while (i > 0 && g_stack[i].s != s) i--;
    if (g_stack[i].s != s || i + 1 >= g_depth) return;
    g_depth = i + 2; app_pop();
}
void app_replace(const Screen *s, void *arg) { if (g_depth) g_depth--; app_push(s, arg); }
void app_reset(const Screen *s, void *arg) { g_depth = 0; app_push(s, arg); }

void app_key(int b) { if (ui_charge_close() && b != B_MENU) { g_dirty = 1; return; } const Screen *t = app_top(); if (t && t->key) t->key(b); g_dirty = 1; }
void app_draw(SDL_Surface *s) { const Screen *t = app_top(); if (t) t->draw(s); ui_charge_draw(s); }

static void open_chat_request(void);
void app_event(const J *ev) {
    int changed = model_apply(ev); gicon_event(ev); ra_badge_event(ev);
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "status") || !strcmp(t, "auth_ok")) app_route();
    else if (!strcmp(t, "friends")) open_chat_request();
    const Screen *top = app_top(); if (top && top->event) top->event(ev);
    if (!strcmp(t, "file_offer") || !strcmp(t, "status") || !strcmp(t, "auth_ok") || !strcmp(t, "friends")) offer_maybe();
    play_event(ev);
    trade_event(ev);
    bank_event(ev);
    if (changed) g_dirty = 1;
}

/* msgd (L+R twice in a game) leaves the friend's name in open_chat: go straight to that chat, once */
static void open_chat_request(void) {
    static char who[48]; const char *dir = getenv("MIYCHAT_DIR"); char p[300];
    if (app_top() != &scr_friends || !M.nf) return;
    snprintf(p, sizeof p, "%s/open_chat", dir ? dir : "/mnt/SDCARD/.miychat");
    FILE *f = fopen(p, "r"); if (!f) return;
    who[0] = 0; if (fgets(who, sizeof who, f)) who[strcspn(who, "\r\n")] = 0;
    fclose(f); remove(p);
    for (int i = 0; i < M.nf; i++) if (!strcmp(M.f[i].user, who)) { app_push(&scr_chat, M.f[i].user); return; }
}

/* login screen when msgd says we're not logged in; friends once we are (never steals focus from the keyboard etc.) */
void app_route(void) {
    const Screen *top = app_top();
    if (top == &scr_update) return;                     /* the update question stays up until answered */
    if (!M.msgd_up) { if (top != &scr_nohelper) app_reset(&scr_nohelper, NULL); return; }
    if (!strcmp(M.state, "not_logged_in")) { if (top != &scr_login && top != &scr_signup && top != &scr_reset && top != &scr_kbd) app_reset(&scr_login, NULL); return; }
    if (top == &scr_login || top == &scr_signup || top == &scr_reset || top == &scr_nohelper) app_reset(&scr_friends, NULL);
    open_chat_request();
}

const char *fmt_clock(long long ts, char out[16]) {
    time_t t = (time_t)ts; struct tm tm; localtime_r(&t, &tm);
    int h = tm.tm_hour % 12; if (!h) h = 12;
    snprintf(out, 16, "%d:%02d %s", h, tm.tm_min, tm.tm_hour < 12 ? "AM" : "PM"); return out;
}
const char *fmt_ago(long long ts, char out[32]) {
    if (!ts) { snprintf(out, 32, "offline"); return out; }
    long long d = net_now() - ts; if (d < 0) d = 0;
    if (d < 90) snprintf(out, 32, "last seen just now");
    else if (d < 3600) snprintf(out, 32, "last seen %lldm ago", d / 60);
    else if (d < 86400) snprintf(out, 32, "last seen %lldh ago", d / 3600);
    else if (d < 172800) snprintf(out, 32, "last seen yesterday");
    else snprintf(out, 32, "last seen %lldd ago", d / 86400);
    return out;
}
