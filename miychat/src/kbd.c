/* On-screen keyboard (modal screen): D-pad moves, A types, B deletes, X space, Y shift, Start confirms, Menu cancels. */
#include "app.h"
#include <stdio.h>
#include <string.h>

static KbdArg g_a;
static int g_mode = 0;                 /* 0 lower, 1 upper (next letter only), 2 symbols */
static int g_row = 0, g_col = 0;

static const char *const LOWER[4][11] = {
    { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", 0 },
    { "a", "s", "d", "f", "g", "h", "j", "k", "l", 0 },
    { "<sh>", "z", "x", "c", "v", "b", "n", "m", "<bs>", 0 },
    { "<sym>", ",", "<sp>", ".", "<ok>", 0 } };
static const char *const UPPER[4][11] = {
    { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", 0 },
    { "A", "S", "D", "F", "G", "H", "J", "K", "L", 0 },
    { "<sh>", "Z", "X", "C", "V", "B", "N", "M", "<bs>", 0 },
    { "<sym>", ",", "<sp>", ".", "<ok>", 0 } };
static const char *const SYMS[4][11] = {
    { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", 0 },
    { "-", "/", ":", ";", "(", ")", "$", "&", "@", "\"", 0 },
    { "+", ".", ",", "?", "!", "'", "#", "%", "<bs>", 0 },
    { "<abc>", ",", "<sp>", ".", "<ok>", 0 } };

static const char *const (*layout(void))[11] { return g_mode == 2 ? SYMS : g_mode == 1 ? UPPER : LOWER; }
static float weight(const char *k) { if (!strcmp(k, "<sp>")) return 4.5f; if (!strcmp(k, "<ok>")) return 2.2f; if (k[0] == '<') return 1.6f; return 1.0f; }
static int nkeys(int row) { int n = 0; while (layout()[row][n]) n++; return n; }

#define KB_X 8
#define KB_W (SCR_W - 16)
#define KH 30
#define KGAP 4
#define KB_H (4 * KH + 3 * KGAP + 16)
#define KB_Y (SCR_H - HINTS_H - KB_H)

static void key_rect(int row, int col, int *x, int *w) {
    int n = nkeys(row); float sum = 0; for (int i = 0; i < n; i++) sum += weight(layout()[row][i]);
    float unit = (KB_W - (n - 1) * KGAP) / sum, cx = 0;
    for (int i = 0; i < col; i++) cx += weight(layout()[row][i]) * unit + KGAP;
    *x = KB_X + (int)cx; *w = (int)(weight(layout()[row][col]) * unit);
}

void kbd_open(const KbdArg *a) { g_a = *a; g_mode = 0; g_row = 0; g_col = 0; app_push(&scr_kbd, NULL); }
static void enter(void *arg) { (void)arg; }

static void put_char(const char *c) {
    size_t n = strlen(g_a.text); if ((int)n + (int)strlen(c) > g_a.maxlen || n + strlen(c) >= sizeof g_a.text) return;
    strcat(g_a.text, c); if (g_mode == 1) g_mode = 0;
}
static void backspace(void) {
    size_t n = strlen(g_a.text); if (!n) return;
    do n--; while (n > 0 && ((unsigned char)g_a.text[n] & 0xC0) == 0x80);
    g_a.text[n] = 0;
}
void kbd_inject(const char *t) { size_t n = strlen(g_a.text); snprintf(g_a.text + n, sizeof g_a.text - n, "%s", t); app_dirty(); }

static void close_kbd(int ok) {
    KbdArg a = g_a; app_pop();
    if (a.cb) a.cb(a.text, ok, a.ud);
}

static void press(const char *k) {
    if (!strcmp(k, "<sh>")) g_mode = g_mode == 1 ? 0 : 1;
    else if (!strcmp(k, "<sym>")) { g_mode = 2; g_row = g_row > 3 ? 3 : g_row; if (g_col >= nkeys(g_row)) g_col = nkeys(g_row) - 1; }
    else if (!strcmp(k, "<abc>")) { g_mode = 0; if (g_col >= nkeys(g_row)) g_col = nkeys(g_row) - 1; }
    else if (!strcmp(k, "<bs>")) backspace();
    else if (!strcmp(k, "<sp>")) put_char(" ");
    else if (!strcmp(k, "<ok>")) close_kbd(1);
    else put_char(k);
}

static void key(int b) {
    switch (b) {
    case B_LEFT: g_col = (g_col + nkeys(g_row) - 1) % nkeys(g_row); break;
    case B_RIGHT: g_col = (g_col + 1) % nkeys(g_row); break;
    case B_UP: case B_DOWN: {
        int x, w; key_rect(g_row, g_col, &x, &w); int cx = x + w / 2;
        int nr = (g_row + (b == B_DOWN ? 1 : 3)) % 4, best = 0, bd = 1 << 30;
        for (int i = 0; i < nkeys(nr); i++) { int kx, kw; key_rect(nr, i, &kx, &kw); int d = cx - (kx + kw / 2); if (d < 0) d = -d; if (d < bd) { bd = d; best = i; } }
        g_row = nr; g_col = best; break; }
    case B_A: press(layout()[g_row][g_col]); break;
    case B_B: if (g_a.text[0]) backspace(); else close_kbd(0); break;                  /* B deletes; with nothing left to delete it backs out */
    case B_X: put_char(" "); break;
    case B_Y: g_mode = g_mode == 1 ? 0 : 1; break;
    case B_START: close_kbd(1); break;
    case B_MENU: case B_SELECT: close_kbd(0); break;
    }
}

static void draw(SDL_Surface *s) {
    ui_background(s);
    char cnt[24]; snprintf(cnt, sizeof cnt, "%d / %d", (int)strlen(g_a.text), g_a.maxlen);
    ui_title(s, g_a.title, cnt);
    /* text field */
    int fx = 12, fy = TITLE_H + 12, fw = SCR_W - 24, fh = KB_Y - fy - 12;
    gfx_box(s, fx, fy, fw, fh, 3, C_INK, C_WHITE, 3);
    char shown[300]; size_t n = strlen(g_a.text);
    if (g_a.password) { size_t k = 0; for (const char *p = g_a.text; *p && k < sizeof shown - 2; p++) if (((unsigned char)*p & 0xC0) != 0x80) shown[k++] = '*'; shown[k] = 0; }
    else snprintf(shown, sizeof shown, "%s", g_a.text);
    char lines[8][256]; int nl = text_wrap(F.s20, shown, fw - 30, lines, 8); if (!nl) { nl = 1; lines[0][0] = 0; }
    for (int i = 0; i < nl; i++) {
        int ty = fy + 12 + i * (font_height(F.s20) + 2);
        text_draw(s, F.s20, fx + 14, ty, lines[i], C_INK);
        if (i == nl - 1) {                                            /* caret: wrapping drops trailing spaces, so add them back */
            int sp = 0; for (size_t k = strlen(shown); k > 0 && shown[k - 1] == ' '; k--) sp++;
            int spw = text_width(F.s20, "a a") - text_width(F.s20, "aa"); if (spw < 4) spw = 4;
            gfx_rect(s, fx + 14 + text_width(F.s20, lines[i]) + sp * spw + 2, ty + font_height(F.s20) - 6, 12, 4, C_INK);   /* caret */
        }
    }
    (void)n;
    /* keys */
    gfx_rect(s, 0, KB_Y - 4, SCR_W, KB_H + 4, 0xdff1ff); gfx_rect(s, 0, KB_Y - 4, SCR_W, 4, C_INK);
    for (int r = 0; r < 4; r++) for (int c = 0; c < nkeys(r); c++) {
        int x, w; key_rect(r, c, &x, &w); int y = KB_Y + 8 + r * (KH + KGAP); const char *k = layout()[r][c]; int sel = r == g_row && c == g_col;
        gfx_box(s, x, y, w, KH, 2, C_INK, sel ? C_SELBAR : C_WHITE, 0);
        const char *label = k; char lb[8];
        if (!strcmp(k, "<sh>")) label = g_mode == 1 ? "SHIFT" : "Shift"; else if (!strcmp(k, "<bs>")) label = "Del"; else if (!strcmp(k, "<sym>")) label = "123";
        else if (!strcmp(k, "<abc>")) label = "abc"; else if (!strcmp(k, "<sp>")) label = "space"; else if (!strcmp(k, "<ok>")) label = g_a.ok_label ? g_a.ok_label : "OK";
        (void)lb;
        Font *f = (k[0] == '<') ? F.s16b : F.s20b;
        text_draw(s, f, x + (w - text_width(f, label)) / 2, y + (KH - font_height(f)) / 2 + 1, label, sel ? C_WHITE : C_INK);
    }
    char hint[120]; snprintf(hint, sizeof hint, g_a.text[0] ? "A|Key;B|Delete;X|Space;Y|Shift;Start|%s" : "A|Key;B|Back;X|Space;Y|Shift;Start|%s", g_a.ok_label ? g_a.ok_label : "OK");
    ui_hints(s, hint);
}

const Screen scr_kbd = { "keyboard", enter, draw, key, NULL };
