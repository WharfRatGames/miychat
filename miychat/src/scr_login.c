/* First run / signed out: Log in or Sign up. Focus: 0 tabs, 1 username, 2 password, 3 go. */
#include "app.h"
#include <stdio.h>
#include <string.h>

static int g_focus = 1, g_signup = 0;
static char g_user[20], g_pass[64];
static long long g_seen_err = 0;

static void enter(void *arg) { (void)arg; g_seen_err = M.err_seq; }

static void got_user(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(g_user, sizeof g_user, "%s", t); g_focus = 2; } }
static void got_pass(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(g_pass, sizeof g_pass, "%s", t); g_focus = 3; } }

static void edit_user(void) { KbdArg a = { "Username", "OK", "", 16, 0, got_user, NULL }; snprintf(a.text, sizeof a.text, "%s", g_user); kbd_open(&a); }
static void edit_pass(void) { KbdArg a = { "Password", "OK", "", 64, 1, got_pass, NULL }; snprintf(a.text, sizeof a.text, "%s", g_pass); kbd_open(&a); }
static void submit(void) {
    if (M.busy) return;
    if (!g_user[0] || !g_pass[0]) { snprintf(M.err_msg, sizeof M.err_msg, "Enter a username and password"); g_seen_err = -1; return; }
    g_seen_err = M.err_seq; model_login(g_signup ? "signup" : "login", g_user, g_pass);
}

static void key(int b) {
    switch (b) {
    case B_UP: if (g_focus > 0) g_focus--; break;
    case B_DOWN: if (g_focus < 3) g_focus++; break;
    case B_LEFT: case B_RIGHT: if (g_focus == 0) g_signup = !g_signup; break;
    case B_A: if (g_focus == 0) g_signup = !g_signup; else if (g_focus == 1) edit_user(); else if (g_focus == 2) edit_pass(); else submit(); break;
    case B_X: if (g_focus == 1) edit_user(); else if (g_focus == 2) edit_pass(); break;
    case B_START: submit(); break;
    case B_MENU: app_quit(); break;
    }
}

static void draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Miychat", g_signup ? "Sign up" : "Sign in");
    int y = TITLE_H + 14;
    const char *tabs[2] = { "Log in", "Sign up" }; int x = 14;
    for (int i = 0; i < 2; i++) {
        int sel = (i == 1) == g_signup, w = text_width(F.s20b, tabs[i]) + 44;
        gfx_box(s, x, y, w, 36, 3, C_INK, sel ? C_GREEN : C_BLUE, 3);
        if (g_focus == 0 && sel) gfx_box(s, x - 5, y - 5, w + 10, 46, 3, C_INK, sel ? C_GREEN : C_BLUE, 0), gfx_box(s, x, y, w, 36, 3, C_INK, C_GREEN, 0);
        text_draw(s, F.s20b, x + 22, y + 5, tabs[i], sel ? C_INK : C_WHITE); x += w + 14;
    }
    y += 56;
    const char *lbl[2] = { "Username", "Password" };
    for (int i = 0; i < 2; i++) {
        text_draw(s, F.s16, 14, y, lbl[i], C_INK); y += 22;
        int sel = g_focus == i + 1;
        gfx_box(s, 12, y, SCR_W - 24, 42, 3, C_INK, C_WHITE, 3);
        if (sel) gfx_box(s, 15, y + 3, SCR_W - 30, 36, 3, C_GREEN, C_WHITE, 0);
        char shown[80]; if (i == 0) snprintf(shown, sizeof shown, "%s", g_user); else { size_t k; for (k = 0; k < strlen(g_pass) && k < 40; k++) shown[k] = '*'; shown[k] = 0; }
        text_draw(s, F.s20, 26, y + 8, shown, C_INK);
        if (sel) gfx_rect(s, 28 + text_width(F.s20, shown), y + 28, 12, 4, C_INK);
        y += 54;
    }
    {   int w = text_width(F.s20b, M.busy ? "Please wait…" : "Go") + 60; const char *t = M.busy ? "Please wait" : "Go";
        w = text_width(F.s20b, t) + 60;
        gfx_box(s, 12, y, w, 38, 3, C_INK, g_focus == 3 ? C_GREEN : C_BLUE, 3);
        text_draw(s, F.s20b, 12 + 30, y + 6, t, g_focus == 3 ? C_INK : C_WHITE); }
    y += 52;
    if (M.err_msg[0] && (g_seen_err != M.err_seq || g_seen_err == -1)) text_draw(s, F.s16b, 14, y, M.err_msg, C_RED);
    else text_draw(s, F.s16, 14, y, "Your login is saved. You only type this once.", C_INK);
    ui_hints(s, "A|Select;X|Type;Start|Go;Menu|Exit");
}

static void event(const J *ev) { (void)ev; }
const Screen scr_login = { "login", enter, draw, key, event };

/* shown while msgd (the message helper) isn't reachable */
static void nh_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Miychat", "Starting");
    text_draw(s, F.s24b, 40, 150, "Waiting for the", C_INK); text_draw(s, F.s24b, 40, 182, "message helper…", C_INK);
    text_draw(s, F.s16, 40, 230, "If this stays, restart the Miyoo.", C_INK);
    ui_hints(s, "Menu|Exit");
}
static void nh_key(int b) { if (b == B_MENU || b == B_B) app_quit(); }
const Screen scr_nohelper = { "nohelper", NULL, nh_draw, nh_key, NULL };
