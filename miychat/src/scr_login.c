/* First run / signed out: Log in or Sign up. Focus: 0 tabs, 1 username, 2 password, 3 go. */
#include "app.h"
#include "ipc.h"
#include "cfg.h"
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

static int g_focus = 1;
static char g_user[20], g_pass[64];
static long long g_seen_err = 0;

static void enter(void *arg) { (void)arg; g_seen_err = M.err_seq; if (M.notice[0]) g_focus = 1; }

static void got_user(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(g_user, sizeof g_user, "%s", t); g_focus = 2; } }
static void got_pass(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(g_pass, sizeof g_pass, "%s", t); g_focus = 3; } }

static void edit_user(void) { KbdArg a = { "Username", "OK", "", 16, 0, got_user, NULL }; snprintf(a.text, sizeof a.text, "%s", g_user); kbd_open(&a); }
static void edit_pass(void) { KbdArg a = { "Password", "OK", "", 64, 1, got_pass, NULL }; snprintf(a.text, sizeof a.text, "%s", g_pass); kbd_open(&a); }
static void submit(void) {
    if (M.busy) return;
    M.notice[0] = 0;
    if (!g_user[0] || !g_pass[0]) { snprintf(M.err_msg, sizeof M.err_msg, "Enter a username and password"); g_seen_err = -1; return; }
    g_seen_err = M.err_seq; model_login("login", g_user, g_pass);
}

static void key(int b) {
    switch (b) {
    case B_UP: if (g_focus > 0) g_focus--; else g_focus = 4; break;
    case B_DOWN: if (g_focus < 4) g_focus++; else g_focus = 0; break;
    case B_LEFT: case B_RIGHT:
        if (g_focus == 0) { signup_reset(); app_push(&scr_signup, NULL); }
        else if (g_focus == 3 && b == B_RIGHT) g_focus = 4;        /* Forgot password? sits to the right of Go */
        else if (g_focus == 4 && b == B_LEFT) g_focus = 3;
        break;
    case B_A: if (g_focus == 0) (signup_reset(), app_push(&scr_signup, NULL)); else if (g_focus == 1) edit_user(); else if (g_focus == 2) edit_pass(); else if (g_focus == 3) submit(); else reset_open(g_user); break;
    case B_X: if (g_focus == 1) edit_user(); else if (g_focus == 2) edit_pass(); break;
    case B_START: submit(); break;
    case B_B: case B_MENU: app_quit(); break;
    }
}

static void draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Miychat", "Sign in");
    int y = TITLE_H + 14;
    const char *tabs[2] = { "Log in", "Sign up" }; int x = 14;
    for (int i = 0; i < 2; i++) {
        int sel = i == 0, w = text_width(F.s20b, tabs[i]) + 44;
        gfx_box(s, x, y, w, 36, 3, C_INK, C_WHITE, 3);
        if (sel) gfx_rect(s, x + 6, y + 6, w - 12, 24, C_SELBAR);
        text_draw(s, F.s20b, x + 22, y + (36 - font_height(F.s20b)) / 2, tabs[i], sel ? C_WHITE : C_INK); x += w + 14;
    }
    y += 56;
    const char *lbl[2] = { "Username", "Password" };
    for (int i = 0; i < 2; i++) {
        text_draw(s, F.s16, 14, y, lbl[i], C_INK); y += 22;
        int sel = g_focus == i + 1;
        gfx_box(s, 12, y, SCR_W - 24, 42, 3, C_INK, C_WHITE, 3);
        if (sel) gfx_box(s, 15, y + 3, SCR_W - 30, 36, 3, C_SELBAR, C_WHITE, 0);
        char shown[80]; if (i == 0) snprintf(shown, sizeof shown, "%s", g_user); else { size_t k; for (k = 0; k < strlen(g_pass) && k < 40; k++) shown[k] = '*'; shown[k] = 0; }
        text_draw(s, F.s20, 26, y + 8, shown, C_INK);
        if (sel) gfx_rect(s, 28 + text_width(F.s20, shown), y + 28, 12, 4, C_INK);
        y += 54;
    }
    {   int w = text_width(F.s20b, M.busy ? "Please wait" : "Go") + 60; const char *t = M.busy ? "Please wait" : "Go";
        w = text_width(F.s20b, t) + 60;
        gfx_box(s, 12, y, w, 38, 3, C_INK, C_WHITE, 3); if (g_focus == 3) gfx_rect(s, 18, y + 6, w - 12, 26, C_SELBAR);
        text_draw(s, F.s20b, 12 + 30, y + (38 - font_height(F.s20b)) / 2, t, g_focus == 3 ? C_WHITE : C_INK); }
    { const char *fp = "Forgot password?"; int w = text_width(F.s16b, fp) + 24;
      gfx_box(s, 12 + (text_width(F.s20b, M.busy ? "Please wait" : "Go") + 60) + 14, y + 4, w, 30, 3, C_INK, g_focus == 4 ? C_SELBAR : C_WHITE, 3);
      text_draw(s, F.s16b, 12 + (text_width(F.s20b, M.busy ? "Please wait" : "Go") + 60) + 26, y + 4 + (30 - font_height(F.s16b)) / 2, fp, g_focus == 4 ? C_WHITE : C_INK); }
    y += 52;
    if (M.notice[0]) text_draw(s, F.s16b, 14, y, M.notice, 0x1f8a2c);
    else if (M.err_msg[0] && (g_seen_err != M.err_seq || g_seen_err == -1)) { char fit[120]; ui_fit(F.s16b, M.err_msg, SCR_W - 28, fit, sizeof fit); text_draw(s, F.s16b, 14, y, fit, C_RED); }
    else text_draw(s, F.s16, 14, y, "Your login is saved. You only type this once.", C_INK);
    ui_hints(s, "A|Select;X|Type;Start|Go;B|Exit");
}

static void event(const J *ev) { (void)ev; }
const Screen scr_login = { "login", enter, draw, key, event };

/* shown while msgd (the message helper) isn't reachable: say why, from what is on the card (checked about once a second) */
static void nh_diag(char out[3][160]) {
    static char c[3][160]; static time_t at;
    if (!at || time(NULL) != at) {
        at = time(NULL); const char *d = cfg_dir(); char p[300]; c[0][0] = c[1][0] = c[2][0] = 0;
        snprintf(p, sizeof p, "%s/msgd", d);
        if (access(p, F_OK) != 0) { snprintf(c[0], 160, "The helper file is missing."); snprintf(c[1], 160, "Copy the .miychat folder from the zip to the card root (hidden folder!), then restart."); }
        else if (access(p, X_OK) != 0) { snprintf(c[0], 160, "The helper file can't be run."); snprintf(c[1], 160, "Copy .miychat/msgd from the zip again, then restart."); }
        else {
            snprintf(c[0], 160, "The helper isn't running yet.");
            snprintf(p, sizeof p, "%s/../.tmp_update/startup/msgd.sh", d);
            if (access(p, F_OK) != 0) snprintf(c[1], 160, "Boot starter missing: copy .tmp_update/startup/msgd.sh from the zip.");
            snprintf(p, sizeof p, "%s/msgd.log", d); FILE *f = fopen(p, "r");
            if (f) { char ln[200], last[200] = ""; while (fgets(ln, sizeof ln, f)) if (ln[0] > ' ') snprintf(last, sizeof last, "%s", ln); fclose(f); size_t n = strlen(last); while (n && last[n - 1] <= ' ') last[--n] = 0; if (last[0]) snprintf(c[2], 160, "Log: %s", last); }
        }
    }
    memcpy(out, c, sizeof c);
}
static void nh_draw(SDL_Surface *s) {
    char d[3][160]; nh_diag(d); char fit[160];
    ui_background(s); ui_title(s, "Miychat", "Starting");
    text_draw(s, F.s24b, 40, 70, "Waiting for the", C_INK); text_draw(s, F.s24b, 40, 102, "message helper...", C_INK);
    int y = 150;
    for (int i = 0; i < 3; i++) if (d[i][0]) {
        char ln[4][256]; int n = text_wrap(F.s16, d[i], SCR_W - 80, ln, 4);
        for (int k = 0; k < n; k++, y += font_height(F.s16) + 2) text_draw(s, F.s16, 40, y, ln[k], i == 0 ? C_RED : C_INK);
        y += 8;
    }
    (void)fit;
    text_draw(s, F.s16, 40, y + 4, "If it stays, restart the Miyoo.", C_SUB);
    ui_hints(s, "B|Exit");
}
static void nh_key(int b) { if (b == B_MENU || b == B_B) app_quit(); }
const Screen scr_nohelper = { "nohelper", NULL, nh_draw, nh_key, NULL };

/* ---------- sign up: username, password, repeat; live rules ---------- */
static int sf = 0;                       /* 0 user, 1 pass, 2 repeat, 3 email (optional), 4 create */
static char su[20], sp1[64], sp2[64], se[100]; static long long s_seen = 0; static char s_local[80];
static int name_ok(const char *n) { size_t l = strlen(n); if (l < 3 || l > 16) return 0; for (; *n; n++) if (!((*n >= 'a' && *n <= 'z') || (*n >= 'A' && *n <= 'Z') || (*n >= '0' && *n <= '9') || *n == '_')) return 0; return 1; }
void signup_reset(void) { sf = 0; su[0] = sp1[0] = sp2[0] = se[0] = 0; s_local[0] = 0; s_seen = M.err_seq; }
static void su_enter(void *a) { (void)a; }
static void su_u(const char *t, int ok, void *ud) { (void)ud; s_local[0] = 0; if (ok) { snprintf(su, sizeof su, "%s", t); sf = 1; } }
static void su_p(const char *t, int ok, void *ud) { (void)ud; s_local[0] = 0; if (ok) { snprintf(sp1, sizeof sp1, "%s", t); sf = 2; } }
static void su_e(const char *t, int ok, void *ud) { (void)ud; s_local[0] = 0; if (ok) { snprintf(se, sizeof se, "%s", t); sf = 4; } }
static void su_r(const char *t, int ok, void *ud) { (void)ud; s_local[0] = 0; if (ok) { snprintf(sp2, sizeof sp2, "%s", t); sf = 3; } }
static void su_edit(int f) {
    if (f == 0) { KbdArg a = { "Pick a username", "OK", "", 16, 0, su_u, NULL }; snprintf(a.text, sizeof a.text, "%s", su); kbd_open(&a); }
    else if (f == 1) { KbdArg a = { "Choose a password", "OK", "", 64, 1, su_p, NULL }; snprintf(a.text, sizeof a.text, "%s", sp1); kbd_open(&a); }
    else if (f == 3) { KbdArg a = { "Email (for password recovery)", "OK", "", 90, 0, su_e, NULL }; snprintf(a.text, sizeof a.text, "%s", se); kbd_open(&a); }
    else { KbdArg a = { "Repeat the password", "OK", "", 64, 1, su_r, NULL }; snprintf(a.text, sizeof a.text, "%s", sp2); kbd_open(&a); }
}
static void signup_send(void) {
    char eu[80], ep[300], ee[200], line[700]; j_escape(eu, sizeof eu, su); j_escape(ep, sizeof ep, sp1); j_escape(ee, sizeof ee, se);
    if (se[0]) snprintf(line, sizeof line, "{\"t\":\"signup\",\"user\":\"%s\",\"pass\":\"%s\",\"email\":\"%s\"}", eu, ep, ee);
    else snprintf(line, sizeof line, "{\"t\":\"signup\",\"user\":\"%s\",\"pass\":\"%s\"}", eu, ep);
    M.err_code[0] = M.err_msg[0] = 0;
    if (ipc_send(line) == 0) M.busy = 1; else { snprintf(M.err_msg, sizeof M.err_msg, "Can't reach the message helper"); M.err_seq++; }
    M.seq++;
}
static void su_submit(void) {
    if (M.busy) return; s_local[0] = 0;
    if (!name_ok(su)) snprintf(s_local, sizeof s_local, "Username: 3-16 letters, numbers or _");
    else if (strlen(sp1) < 6) snprintf(s_local, sizeof s_local, "Password needs at least 6 characters");
    else if (strcmp(sp1, sp2)) snprintf(s_local, sizeof s_local, "The two passwords don't match");
    else if (se[0] && !(strchr(se, '@') && strchr(strchr(se, '@'), '.'))) snprintf(s_local, sizeof s_local, "That email doesn't look right");
    if (s_local[0]) { s_seen = M.err_seq; return; }
    s_seen = M.err_seq; signup_send();
}
static void su_key(int b) {
    switch (b) {
    case B_UP: if (sf > 0) sf--; else sf = 4; break;
    case B_DOWN: if (sf < 4) sf++; else sf = 0; break;
    case B_A: if (sf < 4) su_edit(sf); else su_submit(); break;
    case B_X: if (sf < 4) su_edit(sf); break;
    case B_START: su_submit(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void su_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Create account", "free, takes a minute");
    int y = TITLE_H + 6; const char *lbl[4] = { "Username", "Password", "Repeat password", "Email (optional, for password recovery)" };
    for (int i = 0; i < 4; i++) {
        text_draw(s, F.s16, 14, y, lbl[i], C_INK); y += 20; int sel = sf == i;
        gfx_box(s, 12, y, SCR_W - 24, 34, 3, C_INK, C_WHITE, 3); if (sel) gfx_box(s, 15, y + 3, SCR_W - 30, 28, 3, C_SELBAR, C_WHITE, 0);
        char shown[110]; if (i == 0) snprintf(shown, sizeof shown, "%s", su); else if (i == 3) snprintf(shown, sizeof shown, "%s", se); else { const char *p = i == 1 ? sp1 : sp2; size_t k; for (k = 0; k < strlen(p) && k < 40; k++) shown[k] = '*'; shown[k] = 0; }
        text_draw(s, F.s20, 26, y + 4, shown, C_INK);
        /* little live check beside each field */
        int ok = i == 0 ? name_ok(su) : i == 1 ? strlen(sp1) >= 6 : i == 2 ? (sp2[0] && !strcmp(sp1, sp2)) : (strchr(se, '@') != NULL);
        if (ok) ui_tick(s, SCR_W - 46, y + 10, 0, C_GREEN);
        y += 42;
    }
    const char *t = M.busy ? "Please wait" : "Create account"; int w = text_width(F.s20b, t) + 60;
    gfx_box(s, 12, y, w, 36, 3, C_INK, C_WHITE, 3); if (sf == 4) gfx_rect(s, 18, y + 6, w - 12, 24, C_SELBAR); text_draw(s, F.s20b, 42, y + (36 - font_height(F.s20b)) / 2, t, sf == 4 ? C_WHITE : C_INK); y += 44;
    if (s_local[0] && s_seen == M.err_seq) text_draw(s, F.s16b, 14, y, s_local, C_RED);
    else if (M.err_msg[0] && s_seen != M.err_seq) { char fit[120]; ui_fit(F.s16b, M.err_msg, SCR_W - 28, fit, sizeof fit); text_draw(s, F.s16b, 14, y, fit, C_RED); }
    else text_draw(s, F.s16, 14, y, "No email = no way to recover a lost password.", C_INK);
    ui_hints(s, "A|Select;X|Type;Start|Create;B|Back");
}
const Screen scr_signup = { "signup", su_enter, su_draw, su_key, NULL };
