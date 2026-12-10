/* Verify the recovery email: the server mailed a 6-digit code to M.pending_email; the address is only saved once it is entered.
 * Numbers only: six big boxes and an on-screen number pad on the same screen (no pop-up keyboard). */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

static char g_code[8]; static int g_len, g_key = 4; static long long g_seen; static int g_sent;
static const char *const KEYS[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "Del", "0", "Send" };   /* row-major, 3 columns */

void verify_open(void) { g_code[0] = 0; g_len = 0; g_key = 4; g_seen = M.err_seq; g_sent = 0; if (app_top() != &scr_verify) app_push(&scr_verify, NULL); app_dirty(); }
static void v_enter(void *a) { (void)a; }
static void submit(void) {
    if (g_len < 6 || M.busy) return;
    char line[100]; snprintf(line, sizeof line, "{\"t\":\"confirm_email\",\"code\":\"%s\"}", g_code);
    g_seen = M.err_seq; g_sent = 0; if (ipc_send(line) == 0) M.busy = 1;
}
static void digit(char c) { if (g_len >= 6 || M.busy) return; g_code[g_len++] = c; g_code[g_len] = 0; g_seen = M.err_seq; if (g_len == 6) submit(); }
static void back(void) { if (g_len > 0 && !M.busy) { g_code[--g_len] = 0; } else if (!g_len) app_pop(); }
static void resend(void) {
    if (!M.pending_email[0]) return; char e[200], line[300]; j_escape(e, sizeof e, M.pending_email);
    snprintf(line, sizeof line, "{\"t\":\"set_email\",\"email\":\"%s\"}", e);
    g_seen = M.err_seq; g_code[0] = 0; g_len = 0; g_sent = 0; ipc_send(line);
}
static void press(void) {
    if (g_key < 9 || g_key == 10) digit(g_key == 10 ? '0' : (char)('1' + g_key));
    else if (g_key == 9) { if (g_len > 0 && !M.busy) g_code[--g_len] = 0; }
    else submit();
}
static void v_key(int b) {
    switch (b) {
    case B_LEFT: g_key = g_key % 3 ? g_key - 1 : g_key + 2; break;
    case B_RIGHT: g_key = g_key % 3 < 2 ? g_key + 1 : g_key - 2; break;
    case B_UP: g_key = g_key >= 3 ? g_key - 3 : g_key + 9; break;
    case B_DOWN: g_key = g_key < 9 ? g_key + 3 : g_key - 9; break;
    case B_A: press(); break;
    case B_B: back(); break;
    case B_X: resend(); break;
    case B_START: submit(); break;
    case B_MENU: app_quit(); break;
    }
}
static void v_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Verify email", "step 2 of 2");
    int py = TITLE_H + 6; gfx_box(s, 12, py, SCR_W - 24, 158, 3, C_INK, C_PANEL, 3);
    text_draw(s, F.s24b, 28, py + 6, "Check your email", C_INK);
    char fit[100]; int lw = text_width(F.s16, "Code sent to ");
    text_draw(s, F.s16, 28, py + 44, "Code sent to ", C_SUB);
    ui_fit(F.s20b, M.pending_email[0] ? M.pending_email : "your new address", SCR_W - 80 - lw, fit, sizeof fit); text_draw(s, F.s20b, 28 + lw, py + 40, fit, C_INK);
    int bx0 = (SCR_W - (6 * 62 + 5 * 10)) / 2, by = py + 68;
    for (int i = 0; i < 6; i++) {
        int bx = bx0 + i * 72; gfx_box(s, bx, by, 62, 62, 3, C_INK, C_WHITE, 3);
        if (i == g_len && g_len < 6 && !M.busy) gfx_box(s, bx + 3, by + 3, 56, 56, 3, C_GREEN, C_WHITE, 0);
        if (i < g_len) { char c[2] = { g_code[i], 0 }; text_draw(s, F.s24b, bx + (62 - text_width(F.s24b, c)) / 2, by + (62 - font_height(F.s24b)) / 2, c, C_INK); }
    }
    int my = py + 136;
    if (M.busy) text_draw(s, F.s16b, 28, my, "Checking...", C_INK);
    else if (M.err_seq != g_seen && M.err_msg[0]) text_draw(s, F.s16b, 28, my, M.err_msg, C_RED);
    else if (g_sent) text_draw(s, F.s16b, 28, my, "A new code is on its way", 0x1f8a2c);
    else text_draw(s, F.s16, 28, my, "Works for 15 minutes. B deletes, Start checks.", C_INK);
    int kx = (SCR_W - 340) / 2, ky = py + 158 + 12;
    for (int i = 0; i < 12; i++) {
        int x = kx + (i % 3) * 116, y = ky + (i / 3) * 54, on = i == g_key; const Font *f = strlen(KEYS[i]) > 1 ? F.s20b : F.s24b;
        gfx_box(s, x, y, 108, 46, 3, C_INK, on ? C_GREEN : C_BLUE, 3);
        int tx = x + (108 - text_width(f, KEYS[i])) / 2, ty = y + (46 - font_height(f)) / 2;
        if (on) text_draw(s, f, tx, ty, KEYS[i], C_INK); else text_draw_shadow(s, f, tx, ty, KEYS[i], C_WHITE, C_INK);
    }
    ui_hints(s, "A|Press;B|Delete;X|Resend;Start|Check");
}
static void v_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "email_set") && !M.pending_email[0]) { M.busy = 0; if (M.has_email) settings_email_verified(); app_pop(); app_dirty(); }      /* verified (or removed): back to Settings */
    else if (!strcmp(t, "email_code_sent")) { M.busy = 0; g_sent = 1; g_seen = M.err_seq; g_code[0] = 0; g_len = 0; app_dirty(); }
    else if (!strcmp(t, "error")) { M.busy = 0; g_code[0] = 0; g_len = 0; app_dirty(); }                                   /* wrong code: boxes clear, message shows */
}
const Screen scr_verify = { "verify", v_enter, v_draw, v_key, v_event };
