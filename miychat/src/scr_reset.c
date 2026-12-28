/* Forgot password: ask for an emailed code, then set a new password. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

static int phase = 0, rf = 0;           /* phase 0: username + send; 1: code, new password, repeat, change */
static char ru[20], rc[16], rp1[64], rp2[64], rinfo[100]; static long long r_seen = 0;

void reset_open(const char *user) {
    phase = 0; rf = 0; rc[0] = rp1[0] = rp2[0] = rinfo[0] = 0; snprintf(ru, sizeof ru, "%s", user ? user : "");
    r_seen = M.err_seq; app_push(&scr_reset, NULL);
}
static void r_enter(void *a) { (void)a; }
static void got_u(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(ru, sizeof ru, "%s", t); rf = 1; } }
static void got_c(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(rc, sizeof rc, "%s", t); rf = 1; } }
static void got_p1(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(rp1, sizeof rp1, "%s", t); rf = 2; } }
static void got_p2(const char *t, int ok, void *ud) { (void)ud; if (ok) { snprintf(rp2, sizeof rp2, "%s", t); rf = 3; } }

static void send_code(void) {
    if (M.busy) return; char e[80], line[200]; j_escape(e, sizeof e, ru);
    if (!ru[0]) { snprintf(rinfo, sizeof rinfo, "Type your username first"); r_seen = -1; return; }
    snprintf(line, sizeof line, "{\"t\":\"reset_request\",\"user\":\"%s\"}", e); M.err_msg[0] = 0; r_seen = M.err_seq;
    if (ipc_send(line) == 0) M.busy = 1;
}
static void change(void) {
    if (M.busy) return; char eu[80], ec[40], ep[300], line[500];
    if (strcmp(rp1, rp2)) { snprintf(rinfo, sizeof rinfo, "The two passwords don't match"); r_seen = -1; return; }
    if (strlen(rp1) < 6) { snprintf(rinfo, sizeof rinfo, "Password needs at least 6 characters"); r_seen = -1; return; }
    j_escape(eu, sizeof eu, ru); j_escape(ec, sizeof ec, rc); j_escape(ep, sizeof ep, rp1);
    snprintf(line, sizeof line, "{\"t\":\"reset_confirm\",\"user\":\"%s\",\"code\":\"%s\",\"pass\":\"%s\"}", eu, ec, ep);
    M.err_msg[0] = 0; r_seen = M.err_seq; if (ipc_send(line) == 0) M.busy = 1;
}
static void edit(int f) {
    if (phase == 0) { KbdArg a = { "Your username", "OK", "", 16, 0, got_u, NULL }; snprintf(a.text, sizeof a.text, "%s", ru); kbd_open(&a); return; }
    if (f == 0) { KbdArg a = { "6-digit code from the email", "OK", "", 6, 0, got_c, NULL }; snprintf(a.text, sizeof a.text, "%s", rc); kbd_open(&a); }
    else if (f == 1) { KbdArg a = { "New password", "OK", "", 64, 1, got_p1, NULL }; snprintf(a.text, sizeof a.text, "%s", rp1); kbd_open(&a); }
    else { KbdArg a = { "Repeat new password", "OK", "", 64, 1, got_p2, NULL }; snprintf(a.text, sizeof a.text, "%s", rp2); kbd_open(&a); }
}
/* focus: phase0: 0 username, 1 send.  phase1: 0 code, 1 new, 2 repeat, 3 change */
static int last(void) { return phase == 0 ? 1 : 3; }
static void key(int b) {
    switch (b) {
    case B_UP: if (rf > 0) rf--; else rf = last(); break;
    case B_DOWN: if (rf < last()) rf++; else rf = 0; break;
    case B_A: case B_X:
        if (phase == 0) { if (rf == 0) edit(0); else if (b == B_A) send_code(); }
        else { if (rf < 3) edit(rf); else if (b == B_A) change(); }
        break;
    case B_START: if (phase == 0) send_code(); else change(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void field(SDL_Surface *s, int y, const char *label, const char *val, int pw, int sel) {
    text_draw(s, F.s16, 14, y, label, C_INK); y += 20;
    gfx_box(s, 12, y, SCR_W - 24, 36, 3, C_INK, C_WHITE, 3); if (sel) gfx_box(s, 15, y + 3, SCR_W - 30, 30, 3, C_SELBAR, C_WHITE, 0);
    char shown[80]; if (pw) { size_t k; for (k = 0; k < strlen(val) && k < 40; k++) shown[k] = '*'; shown[k] = 0; } else snprintf(shown, sizeof shown, "%s", val);
    text_draw(s, F.s20, 26, y + 5, shown, C_INK);
}
static void button(SDL_Surface *s, int y, const char *t, int sel) {
    int w = text_width(F.s20b, t) + 60; gfx_box(s, 12, y, w, 36, 3, C_INK, C_WHITE, 3); if (sel) gfx_rect(s, 18, y + 6, w - 12, 24, C_SELBAR); text_draw(s, F.s20b, 42, y + 5, t, sel ? C_WHITE : C_INK);
}
static int para(SDL_Surface *s, int y, const char *t) {              /* returns the y below it: one line, or two in the wide fonts */
    char ln[4][256]; int n = text_wrap(F.s16, t, SCR_W - 28, ln, 4); wrapped(s, F.s16, 14, y, SCR_W - 28, t, C_INK, 0); return y + (n - 1) * (font_height(F.s16) + 2);
}
static void draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Forgot password", phase ? "step 2 of 2" : "step 1 of 2");
    int y = TITLE_H + 10;
    if (phase == 0) {
        y = para(s, y, "We'll email a 6-digit code to the address on your account.") + 30;
        field(s, y, "Username", ru, 0, rf == 0); y += 58; button(s, y, M.busy ? "Sending" : "Email me a code", rf == 1); y += 50;
    } else {
        y = para(s, y, "If your account has an email, a code is on its way (15 min).") + 26;
        field(s, y, "Code", rc, 0, rf == 0); y += 56; field(s, y, "New password", rp1, 1, rf == 1); y += 56;
        field(s, y, "Repeat new password", rp2, 1, rf == 2); y += 56; button(s, y, M.busy ? "Please wait" : "Change password", rf == 3); y += 44;
    }
    if (rinfo[0] && r_seen == -1) text_draw(s, F.s16b, 14, y, rinfo, C_RED);
    else if (M.err_msg[0] && r_seen != M.err_seq) text_draw(s, F.s16b, 14, y, M.err_msg, C_RED);
    ui_hints(s, phase ? "A|Select;X|Type;Start|Change;B|Back" : "A|Select;X|Type;Start|Send;B|Back");
}
static void event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "reset_sent")) { M.busy = 0; phase = 1; rf = 0; r_seen = M.err_seq; rinfo[0] = 0; app_dirty(); }
    else if (!strcmp(t, "reset_ok")) {
        M.busy = 0; snprintf(M.notice, sizeof M.notice, "Password changed - log in with the new one."); app_pop(); app_dirty();
    }
}
const Screen scr_reset = { "reset", r_enter, draw, key, event };
