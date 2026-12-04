/* One conversation: scrollable bubbles, compose with X, quick replies with Y, L/R to switch friend. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

static char g_user[20];
static int g_scroll = 0;                                   /* pixels scrolled up from the newest message */
#define AREA_TOP (TITLE_H + 8)
#define AREA_BOT (SCR_H - HINTS_H - 8)
#define MAXW 400

static void open_user(const char *u) { snprintf(g_user, sizeof g_user, "%s", u); g_scroll = 0; model_open_chat(g_user); app_dirty(); }
static void enter(void *arg) { if (arg) open_user((const char *)arg); }

static void sent_cb(const char *t, int ok, void *ud) { (void)ud; if (ok && t[0]) { model_send_text(g_user, t); g_scroll = 0; } }
static void compose(void) { char title[40]; snprintf(title, sizeof title, "To: %.20s", g_user); KbdArg a = { title, "Send", "", 200, 0, sent_cb, NULL }; a.title = strdup(title); kbd_open(&a); }

static void step_friend(int d) {
    int i = -1; for (int k = 0; k < M.nf; k++) if (!strcmp(M.f[k].user, g_user)) i = k;
    if (i < 0 || M.nf < 2) return;
    open_user(M.f[(i + d + M.nf) % M.nf].user);
}

static void key(int b) {
    switch (b) {
    case B_UP: g_scroll += 48; break;
    case B_DOWN: g_scroll -= 48; if (g_scroll < 0) g_scroll = 0; break;
    case B_X: case B_A: compose(); break;
    case B_Y: app_push(&scr_quick, g_user); break;
    case B_L: step_friend(-1); break;
    case B_R: step_friend(1); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}

typedef struct { int h, bw, nl; char lines[10][256]; } Lay;

static void layout(const Msg *m, Lay *L) {
    L->nl = text_wrap(F.s20, m->text, MAXW, L->lines, 10); if (!L->nl) { L->nl = 1; L->lines[0][0] = 0; }
    int tw = 0; for (int i = 0; i < L->nl; i++) { int w = text_width(F.s20, L->lines[i]); if (w > tw) tw = w; }
    char clk[16]; fmt_clock(m->ts, clk); int sw = text_width(F.s16, clk) + (m->mine ? 44 : 0); if (sw > tw) tw = sw;
    L->bw = tw + 30; L->h = 6 + L->nl * font_height(F.s20) + font_height(F.s16) + 6 + 6;
}

static void draw(SDL_Surface *s) {
    Conv *c = model_conv(g_user); const Friend *f = model_friend(g_user);
    ui_background(s);
    char right[64] = "";
    if (f) { if (f->online) snprintf(right, sizeof right, "%s", f->playing[0] ? f->playing : "online"); else fmt_ago(f->last_seen, right); }
    char pr[80]; snprintf(pr, sizeof pr, "%s", right); ui_title(s, "", pr);
    ui_dot(s, 12, 10, f && f->online); text_draw_shadow(s, F.s20b, 36, (TITLE_H - 4 - font_height(F.s20b)) / 2, f && f->display[0] ? f->display : g_user, C_WHITE, C_INK);

    int total = 0; static Lay L[MAX_MSGS];
    for (int i = 0; i < c->n; i++) { layout(&c->msgs[i], &L[i]); total += L[i].h + 12; }
    int vis = AREA_BOT - AREA_TOP; int maxs = total > vis ? total - vis : 0; if (g_scroll > maxs) g_scroll = maxs; if (g_scroll < 0) g_scroll = 0;
    SDL_Rect clip = { 0, AREA_TOP, SCR_W, vis }; SDL_SetClipRect(s, &clip);
    int bottom = AREA_BOT + g_scroll;
    for (int i = c->n - 1; i >= 0; i--) {
        const Msg *m = &c->msgs[i]; int y = bottom - L[i].h;
        if (y + L[i].h > AREA_TOP && y < AREA_BOT) {
            int bw = L[i].bw, bx = m->mine ? SCR_W - 15 - bw : 12;
            gfx_box(s, bx, y, bw, L[i].h, 3, C_INK, m->mine ? C_BLUE : C_WHITE, 3);
            uint32_t fg = m->mine ? C_WHITE : C_INK, sub = m->mine ? 0xd8f0ff : C_SUB;
            for (int k = 0; k < L[i].nl; k++) text_draw(s, F.s20, bx + 15, y + 6 + k * font_height(F.s20), L[i].lines[k], fg);
            char clk[16]; fmt_clock(m->ts, clk); int ty = y + 6 + L[i].nl * font_height(F.s20);
            text_draw(s, F.s16, bx + 15, ty, clk, sub);
            if (m->mine) {
                int tx = bx + 15 + text_width(F.s16, clk) + 8;
                if (m->state == 0) text_draw(s, F.s16, tx, ty, "...", sub);
                else if (m->state < 0) text_draw(s, F.s16b, tx, ty, "failed", 0xffd0cc);
                else ui_tick(s, tx, ty + 3, m->state >= 2, m->state == 3 ? 0xb4f06a : 0xd8f0ff);
            }
        }
        bottom = y - 12;
    }
    SDL_SetClipRect(s, NULL);
    if (!c->n) text_draw(s, F.s20, 40, AREA_TOP + 80, c->loaded ? "No messages yet. Press X to say hi!" : "Loading…", C_INK);
    if (g_scroll > 0) text_draw(s, F.s16b, SCR_W - 90, AREA_BOT - 18, "v newer", C_INK);
    ui_hints(s, "X|Compose;Y|Quick;L|;R|Switch;B|Back");
}

static void event(const J *ev) {
    if (strcmp(j_str(ev, "t", ""), "msg") || strcmp(j_str(ev, "from", ""), g_user)) return;
    Friend *f = model_friend(g_user); if (f) f->unread = 0;
    char line[160]; snprintf(line, sizeof line, "{\"t\":\"read\",\"with\":\"%s\",\"upto\":%lld}", g_user, j_int(ev, "id", 0)); ipc_send(line);
    if (g_scroll <= 60) g_scroll = 0;
}

const Screen scr_chat = { "chat", enter, draw, key, event };
