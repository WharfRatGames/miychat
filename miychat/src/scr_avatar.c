/* Pick your profile icon: 30 icons and a plain letter, then one of 7 background colours. Saved as soon as you press A. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

#define COLS 7
#define CELL 62
static int g_row, g_col;                                  /* the cursor: rows 0.. are pictures (0 = letter), the last row the colours */
static int n_items(void) { return 1 + ui_avatar_count(); }
static int grid_rows(void) { return (n_items() + COLS - 1) / COLS; }
static int row_cols(int row) { if (row == grid_rows()) return 7; int left = n_items() - row * COLS; return left < COLS ? left : COLS; }

static void save(void) {
    char line[80]; snprintf(line, sizeof line, "{\"t\":\"set_profile\",\"icon\":%d,\"bg\":%d}", M.my_icon, M.my_bg); ipc_send(line);
}
static void av_enter(void *arg) {
    (void)arg; int i = M.my_icon > 0 && M.my_icon <= ui_avatar_count() ? M.my_icon : 0; g_row = i / COLS; g_col = i % COLS;
    if (!M.my_bg) M.my_bg = 1;
}
static void av_key(int b) {
    int rows = grid_rows() + 1;
    switch (b) {
    case B_UP: g_row = (g_row + rows - 1) % rows; break;
    case B_DOWN: g_row = (g_row + 1) % rows; break;
    case B_LEFT: { int c = row_cols(g_row); g_col = (g_col + c - 1) % c; } break;
    case B_RIGHT: { int c = row_cols(g_row); g_col = (g_col + 1) % c; } break;
    case B_A:
        if (g_row == grid_rows()) M.my_bg = g_col + 1; else M.my_icon = g_row * COLS + g_col;
        save(); break;
    case B_B: app_pop(); return;
    case B_MENU: app_quit(); return;
    }
    if (g_col >= row_cols(g_row)) g_col = row_cols(g_row) - 1;
}
static void av_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Profile icon", M.user);
    int gx = 16, gy = TITLE_H + 12, rows = grid_rows();
    gfx_box(s, gx - 6, gy - 6, COLS * CELL + 12, rows * CELL + 12, 3, C_INK, C_PANEL, 3);
    for (int i = 0; i < n_items(); i++) {
        int cx = gx + (i % COLS) * CELL, cy = gy + (i / COLS) * CELL, on = g_row == i / COLS && g_col == i % COLS && g_row < rows;
        if (on) gfx_rect(s, cx - 4, cy - 4, 62, 62, C_SELBAR);
        ui_avatar(s, cx, cy, 54, i, M.my_bg, M.user);
        if (i == (M.my_icon > 0 && M.my_icon <= ui_avatar_count() ? M.my_icon : 0)) ui_dot(s, cx + 36, cy + 36, 1);
    }
    int sy = gy + rows * CELL + 14;
    static const uint32_t BGC[7] = { 0xbfe3fb, 0xffe1b8, 0xe6d6ff, 0xcdf2b5, 0xffd0dc, 0xfff0a8, 0xbdf0e6 };
    for (int i = 0; i < 7; i++) {
        int cx = gx + i * 48 + 2, on = g_row == rows && g_col == i;
        if (on) gfx_rect(s, cx - 4, sy - 4, 44, 44, C_SELBAR);
        gfx_box(s, cx, sy, 36, 36, 3, C_INK, BGC[i], 0);
        if (M.my_bg == i + 1) ui_dot(s, cx + 8, sy + 8, 1);
    }
    int px = gx + COLS * CELL + 40, sel_icon = g_row < rows ? g_row * COLS + g_col : M.my_icon;      /* a big preview of what is under the cursor */
    gfx_box(s, px - 12, gy - 6, SCR_W - px - 4, 214, 3, C_INK, C_PANEL, 3);
    ui_avatar(s, px + 12, gy + 12, 102, sel_icon, M.my_bg, M.user);
    text_draw(s, F.s16, px - 2, gy + 132, sel_icon ? "Icon" : "Your initial", C_SUB);
    char nm[40]; ui_fit(F.s20b, sel_icon ? ui_avatar_name(sel_icon) : M.user, SCR_W - px - 18, nm, sizeof nm); text_draw(s, F.s20b, px - 2, gy + 152, nm, C_INK);
    ui_hints(s, "A|Use this;Up/Down|Move;B|Back");
}
const Screen scr_avatar = { "avatar", av_enter, av_draw, av_key, NULL };
