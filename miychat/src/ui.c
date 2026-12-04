#include "ui.h"
#include <stdio.h>
#include <string.h>

Fonts F;

int ui_init(const char *path) {
    if (fonts_load(path)) return -1;
    F.s16 = font_get(16, 400); F.s16b = font_get(16, 700); F.s20 = font_get(20, 400); F.s20b = font_get(20, 700); F.s24b = font_get(24, 700);
    return (F.s16 && F.s16b && F.s20 && F.s20b && F.s24b) ? 0 : -3;
}

void ui_background(SDL_Surface *s) {
    static const uint32_t sky[5] = { 0x38a8f0, 0x58b8f4, 0x7cc8f8, 0xa0d8fc, 0xc4e8fe };
    for (int i = 0; i < 5; i++) gfx_rect(s, 0, i * 96, SCR_W, 96, sky[i]);
    gfx_rect(s, 0, SCR_H - 70, SCR_W, 70, C_GRASS);                              /* pixel grass strip */
    for (int x = 0; x < SCR_W; x += 32) gfx_rect(s, x + 16, SCR_H - 70, 16, 14, 0x3fb83a);
}

void ui_title(SDL_Surface *s, const char *left, const char *right) {
    gfx_rect(s, 0, 0, SCR_W, TITLE_H, C_TITLE); gfx_rect(s, 0, TITLE_H - 4, SCR_W, 4, C_INK);
    int ty = (TITLE_H - 4 - font_height(F.s20b)) / 2;
    text_draw_shadow(s, F.s20b, 12, ty, left, C_WHITE, C_INK);
    if (right && right[0]) text_draw(s, F.s16, SCR_W - 12 - text_width(F.s16, right), (TITLE_H - 4 - font_height(F.s16)) / 2, right, 0xbfe6ff);
}

void ui_hints(SDL_Surface *s, const char *spec) {
    gfx_rect(s, 0, SCR_H - HINTS_H, SCR_W, HINTS_H, C_GRASS); gfx_rect(s, 0, SCR_H - HINTS_H, SCR_W, 4, C_INK);
    int x = 12, cy = SCR_H - HINTS_H + 4 + (HINTS_H - 4) / 2;
    char buf[256]; snprintf(buf, sizeof buf, "%s", spec);
    for (char *item = strtok(buf, ";"); item; item = strtok(NULL, ";")) {
        char *bar = strchr(item, '|'); if (!bar) continue; *bar = 0;
        const char *key = item, *label = bar + 1;
        int kw = text_width(F.s16b, key) + 10; if (kw < 22) kw = 22;
        gfx_box(s, x, cy - 11, kw, 22, 3, C_INK, C_WHITE, 0);
        text_draw(s, F.s16b, x + (kw - text_width(F.s16b, key)) / 2, cy - 11 + (22 - font_height(F.s16b)) / 2 + 1, key, C_INK);
        if (!label[0]) { x += kw + 4; continue; }
        x += kw + 5;
        text_draw_shadow(s, F.s16, x, cy - font_height(F.s16) / 2, label, C_WHITE, C_INK);
        x += text_width(F.s16, label) + 16;
    }
}

void ui_list_frame(SDL_Surface *s, int x, int y, int w, int h) { gfx_box(s, x, y, w, h, 3, C_INK, C_PANEL, 3); }

void ui_dot(SDL_Surface *s, int x, int y, int online) { gfx_box(s, x, y, 14, 14, 3, C_INK, online ? C_ONLINE : C_OFFLINE, 0); }

void ui_badge(SDL_Surface *s, int right_x, int y, const char *text) {
    int w = text_width(F.s16b, text) + 14;
    gfx_box(s, right_x - w, y, w, 24, 3, C_INK, C_RED, 0);
    text_draw(s, F.s16b, right_x - w + 7, y + (24 - font_height(F.s16b)) / 2, text, C_WHITE);
}

/* 7x6 pixel-art check mark; double = two overlapping ticks (delivered). Returns the width drawn. */
int ui_tick(SDL_Surface *s, int x, int y, int dbl, uint32_t rgb) {
    static const char *chk[6] = { "......#", ".....##", "#...##.", "##.##..", ".###...", "..#...." };
    for (int k = 0; k < (dbl ? 2 : 1); k++)
        for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) if (chk[r][c] == '#') gfx_rect(s, x + k * 16 + c * 2, y + r * 2, 2, 2, rgb);
    return dbl ? 30 : 14;
}

/* ---------- demo screens (mock data) ---------- */
void scr_friends_demo(SDL_Surface *s) {
    static const struct { const char *name, *sub; int online, unread; } fr[] = {
        { "Finkleroy", "playing Mario Tennis", 1, 2 }, { "retro_rae", "gg, rematch tmrw?", 1, 0 }, { "bigmike", "you up?", 1, 1 },
        { "sleepyjo", "last seen 2h ago", 0, 0 }, { "pixelpat", "last seen yesterday", 0, 0 } };
    ui_background(s); ui_title(s, "Friends", "3 online");
    const int X = 12, Y = TITLE_H + 12, W = SCR_W - 24, RH = 60;
    ui_list_frame(s, X, Y, W, 5 * RH + 6);
    for (int i = 0; i < 5; i++) {
        int ry = Y + 3 + i * RH, sel = i == 0;
        if (sel) { gfx_rect(s, X + 3, ry, W - 6, RH, C_GREEN); gfx_rect(s, X + 3, ry, W - 6, 3, C_INK); gfx_rect(s, X + 3, ry + RH - 3, W - 6, 3, C_INK); }
        else if (i < 4) gfx_rect(s, X + 3, ry + RH - 3, W - 6, 3, C_ROWLINE);
        ui_dot(s, X + 15, ry + RH / 2 - 7, fr[i].online);
        text_draw(s, F.s20b, X + 40, ry + 6, fr[i].name, C_INK);
        text_draw(s, F.s16, X + 40, ry + 6 + 26, fr[i].sub, sel ? C_INK : C_SUB);
        if (fr[i].unread) { char b[8]; snprintf(b, sizeof b, "%d", fr[i].unread); ui_badge(s, X + W - 14, ry + RH / 2 - 12, b); }
    }
    ui_hints(s, "A|Open;X|Add friend;Y|Settings;Menu|Exit");
}

void scr_chat_demo(SDL_Surface *s) {
    static const struct { const char *text, *time; int mine; } msg[] = {
        { "you up?", "9:41 PM", 0 }, { "yep, one sec", "9:42 PM", 2 }, { "rematch?", "9:42 PM", 0 },
        { "playing Zelda, brb", "9:43 PM", 1 }, { "k, ping me when done :)", "9:44 PM", 0 } };
    ui_background(s); ui_title(s, "Finkleroy", "playing Mario Tennis");
    ui_dot(s, SCR_W - 12 - text_width(F.s16, "playing Mario Tennis") - 22, 10, 1);
    int y = TITLE_H + 12;
    for (int i = 0; i < 5; i++) {
        int tw = text_width(F.s20, msg[i].text), sw = text_width(F.s16, msg[i].time) + (msg[i].mine ? 40 : 0);
        int bw = (tw > sw ? tw : sw) + 12 * 2 + 6, bh = 6 + font_height(F.s20) + font_height(F.s16) + 6 + 6;
        int bx = msg[i].mine ? SCR_W - 15 - bw : 12;
        gfx_box(s, bx, y, bw, bh, 3, C_INK, msg[i].mine ? C_BLUE : C_WHITE, 3);
        text_draw(s, F.s20, bx + 15, y + 6, msg[i].text, msg[i].mine ? C_WHITE : C_INK);
        text_draw(s, F.s16, bx + 15, y + 6 + font_height(F.s20), msg[i].time, msg[i].mine ? 0xd8f0ff : C_SUB);
        if (msg[i].mine) ui_tick(s, bx + 15 + text_width(F.s16, msg[i].time) + 8, y + 6 + font_height(F.s20) + 3, msg[i].mine == 2, 0xd8f0ff);
        y += bh + 12;
    }
    ui_hints(s, "X|Compose;Y|Quick;L|;R|Switch;B|Back");
}
