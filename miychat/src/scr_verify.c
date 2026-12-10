/* Verify the recovery email: the server mailed a 6-digit code to M.pending_email; the address is only saved once it is entered. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

static char g_code[8]; static long long g_seen; static int g_sent;

void verify_open(void) { g_code[0] = 0; g_seen = M.err_seq; g_sent = 0; if (app_top() != &scr_verify) app_push(&scr_verify, NULL); app_dirty(); }
static void v_enter(void *a) { (void)a; }
static void got_code(const char *t, int ok, void *ud) {
    (void)ud; if (!ok) return;
    snprintf(g_code, sizeof g_code, "%s", t); if (strlen(g_code) < 6) return;
    char e[24], line[100]; j_escape(e, sizeof e, g_code); snprintf(line, sizeof line, "{\"t\":\"confirm_email\",\"code\":\"%s\"}", e);
    g_seen = M.err_seq; if (ipc_send(line) == 0) M.busy = 1;
}
static void resend(void) {
    if (!M.pending_email[0]) return; char e[200], line[300]; j_escape(e, sizeof e, M.pending_email);
    snprintf(line, sizeof line, "{\"t\":\"set_email\",\"email\":\"%s\"}", e);
    g_seen = M.err_seq; g_code[0] = 0; g_sent = 0; ipc_send(line);
}
static void v_key(int b) {
    switch (b) {
    case B_A: case B_X: if (b == B_X) resend(); else { KbdArg a = { "6-digit code from the email", "Check", "", 6, 0, got_code, NULL }; snprintf(a.text, sizeof a.text, "%s", g_code); kbd_open(&a); } break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void v_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Verify email", "step 2 of 2");
    gfx_box(s, 12, TITLE_H + 12, SCR_W - 24, 250, 3, C_INK, C_PANEL, 3);
    int x = 32, y = TITLE_H + 28;
    text_draw(s, F.s24b, x, y, "Check your email", C_INK); y += 40;
    text_draw(s, F.s16, x, y, "We sent a 6-digit code to", C_SUB); y += 22;
    char fit[100]; ui_fit(F.s20b, M.pending_email[0] ? M.pending_email : "your new address", SCR_W - 80, fit, sizeof fit); text_draw(s, F.s20b, x, y, fit, C_INK); y += 38;
    for (int i = 0; i < 6; i++) {
        int bx = x + i * 56; gfx_box(s, bx, y, 46, 56, 3, C_INK, C_WHITE, 3);
        if (g_code[0] && i < (int)strlen(g_code)) { char c[2] = { g_code[i], 0 }; text_draw(s, F.s24b, bx + (46 - text_width(F.s24b, c)) / 2, y + 12, c, C_INK); }
    }
    y += 72;
    if (M.busy) text_draw(s, F.s16b, x, y, "Checking...", C_INK);
    else if (M.err_seq != g_seen && M.err_msg[0]) text_draw(s, F.s16b, x, y, M.err_msg, C_RED);
    else if (g_sent) text_draw(s, F.s16b, x, y, "A new code is on its way", 0x1f8a2c);
    else { text_draw(s, F.s16, x, y, "The code works for 15 minutes.", C_INK); }
    text_draw(s, F.s16, x, y + 22, "Your email only changes once you enter it.", C_INK);
    ui_hints(s, "A|Type code;X|Resend;B|Cancel");
}
static void v_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "email_set") && !M.pending_email[0]) { M.busy = 0; if (M.has_email) settings_email_verified(); app_pop(); app_dirty(); }      /* verified (or removed): back to Settings, which shows the result */
    else if (!strcmp(t, "email_code_sent")) { M.busy = 0; g_sent = 1; g_seen = M.err_seq; app_dirty(); }
}
const Screen scr_verify = { "verify", v_enter, v_draw, v_key, v_event };
