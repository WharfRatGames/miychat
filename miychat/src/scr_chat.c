/* One conversation: scrollable bubbles, compose with X, quick replies with Y, L/R to switch friend. */
#include "app.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static char g_user[20];
static int g_scroll = 0, g_bar = -1;                       /* g_bar: -1 = messages focused, 0..2 = a button on the action bar */
#define NBAR 3                                   /* pixels scrolled up from the newest message */
#define AREA_TOP (TITLE_H + 8)
#define CARD_H 66
#define MAXW 400

static void open_user(const char *u) { snprintf(g_user, sizeof g_user, "%s", u); g_scroll = 0; g_bar = -1; model_open_chat(g_user); app_dirty(); }
int chat_quiet = 0;                                       /* set while other screens are popped through the chat: do not mark messages read */
static void enter(void *arg) { if (arg && !chat_quiet) open_user((const char *)arg); }

static void sent_cb(const char *t, int ok, void *ud) { (void)ud; if (ok && t[0]) { model_send_text(g_user, t); g_scroll = 0; } }
void chat_compose(void);
static void compose(void) { chat_compose(); }
void chat_compose(void) { char title[48]; const Friend *tf = model_friend(g_user); snprintf(title, sizeof title, "To: %.30s", tf && tf->display[0] ? tf->display : g_user); KbdArg a = { title, "Send", "", 200, 0, sent_cb, NULL }; a.title = strdup(title); kbd_open(&a); }

/* a file card docked under the messages: an offer waiting for an answer, a transfer in progress, or one that just finished (mockup 20) */
static const Xfer *card(void) {
    const Xfer *x = model_xfer_pending(g_user); if (x) return x;
    x = model_xfer_live(g_user); if (x) return x;
    for (int i = M.nx - 1; i >= 0; i--) if (!strcmp(M.x[i].peer, g_user) && M.x[i].st >= XS_DONE) return net_now() - M.x[i].t_last < 60 ? &M.x[i] : NULL;
    return NULL;
}
static int area_bot(void) { return BAR_Y - 8 - (card() ? CARD_H + 6 : 0); }

static void step_friend(int d) {
    int i = -1; for (int k = 0; k < M.nf; k++) if (!strcmp(M.f[k].user, g_user)) i = k;
    if (i < 0 || M.nf < 2) return;
    open_user(M.f[(i + d + M.nf) % M.nf].user);
}

static int is_group(void) { return g_user[0] == '#'; }
static void bar_run(int i) {
    if (i == 0) compose(); else if (i == 1) app_push(&scr_quick, g_user); else app_push(is_group() ? &scr_group : &scr_sendmenu, g_user);
}

static void key(int b) {
    if (g_bar >= 0 && (b == B_LEFT || b == B_RIGHT || b == B_UP || b == B_A)) {      /* the action bar has focus */
        if (b == B_LEFT) g_bar = g_bar > 0 ? g_bar - 1 : NBAR - 1; else if (b == B_RIGHT) g_bar = g_bar < NBAR - 1 ? g_bar + 1 : 0;
        else if (b == B_UP) g_bar = -1; else if (b == B_A) bar_run(g_bar);
        return;
    }
    switch (b) {
    case B_UP: g_scroll += 48; break;
    case B_DOWN: if (g_scroll > 0) { g_scroll -= 48; if (g_scroll < 0) g_scroll = 0; } else g_bar = 0; break;
    case B_A: { Xfer *p = model_xfer_pending(g_user), *l = model_xfer_live(g_user);
        if (p) dest_start(p->xid); else if (l) files_open_xfer(l->xid, l->out ? l->cid : 0); else compose(); break; }
    case B_X: { Xfer *p = model_xfer_pending(g_user); if (p) { model_file_simple("file_decline", p); p->st = XS_DECLINED; } else app_push(is_group() ? &scr_group : &scr_sendmenu, g_user); break; }
    case B_Y: app_push(&scr_quick, g_user); break;
    case B_L: step_friend(-1); break;
    case B_R: step_friend(1); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}

typedef struct { int h, bw, nl, nm; char lines[10][256]; } Lay;
#define SEEN_LINES 8                                        /* room for a full group of the longest names */
static const char *gm_label(const Friend *g, const char *user) {
    if (g) for (int i = 0; i < g->ngm; i++) if (!strcasecmp(g->gm[i].user, user)) return g->gm[i].display[0] ? g->gm[i].display : g->gm[i].user;
    return user;
}

static void layout(const Msg *m, Lay *L) {
    L->nm = is_group() && !m->mine && !m->sys;                  /* a group: the sender's name above what they wrote */
    if (m->sys) { L->nl = 1; snprintf(L->lines[0], sizeof L->lines[0], "%s", m->text); L->bw = text_width(F.s16, L->lines[0]) + 24; L->h = font_height(F.s16) + 8; return; }
    L->nl = text_wrap(F.s20, m->text, MAXW, L->lines, 10); if (!L->nl) { L->nl = 1; L->lines[0][0] = 0; }
    int tw = 0; for (int i = 0; i < L->nl; i++) { int w = text_width(F.s20, L->lines[i]); if (w > tw) tw = w; }
    char clk[16]; fmt_clock(m->ts, clk); int sw = text_width(F.s16, clk) + (m->mine ? 8 + text_width(F.s16, "delivered") : 0);          /* room for the longest status word, so a bubble does not change width when it goes sent -> delivered -> read */ if (sw > tw) tw = sw;
    if (L->nm) { const Friend *g = model_friend(g_user); int nw = text_width(F.s16b, gm_label(g, m->from)); if (nw > tw) tw = nw; }
    L->bw = tw + 30; L->h = 6 + (L->nm ? font_height(F.s16b) + 2 : 0) + L->nl * font_height(F.s20) + 4 + font_height(F.s16) + 6 + 6;
}

/* a group: the newest of my messages that somebody has read (0: none). The names of its readers go under it; older ones just say "read" */
static int has_read(const Friend *g, int i, long long id) { return strcasecmp(g->gm[i].user, M.user) && g->gm[i].upto >= id && id > g->gm[i].since; }       /* somebody who joined later has not seen it */
static int any_read(const Friend *g, long long id) { if (g && g->group && id > 0) for (int i = 0; i < g->ngm; i++) if (has_read(g, i, id)) return 1; return 0; }
static long long newest_read(const Conv *c, const Friend *g) {
    long long id = 0; if (!g || !g->group) return 0;
    for (int i = 0; i < c->n; i++) if (c->msgs[i].mine && c->msgs[i].id > id && any_read(g, c->msgs[i].id)) id = c->msgs[i].id;
    return id;
}
static int seen_lines(const Friend *g, long long id, char out[SEEN_LINES][256], int *w) {
    char t[400] = "seen by "; size_t n = strlen(t); int k = 0; *w = 0;
    for (int i = 0; i < g->ngm; i++) if (has_read(g, i, id) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "%s%s", k++ ? ", " : "", g->gm[i].display[0] ? g->gm[i].display : g->gm[i].user);
    int nl = text_wrap(F.s16, t, 440, out, SEEN_LINES);
    for (int i = 0; i < nl; i++) { int lw = text_width(F.s16, out[i]); if (lw > *w) *w = lw; }
    return nl;
}

const char *chat_seen(void) {                               /* for the test script: the names shown now, "" when there are none */
    static char out[400]; out[0] = 0; const Friend *g = model_friend(g_user); long long id = newest_read(model_conv(g_user), g); if (!id) return out;
    char ln[SEEN_LINES][256]; int w, n = seen_lines(g, id, ln, &w); size_t k = 0;
    for (int i = 0; i < n && k < sizeof out; i++) k += snprintf(out + k, sizeof out - k, "%s%s", i ? " " : "", ln[i]);
    return out;
}

static void draw_bar(SDL_Surface *s) {
    static const char *const lab[NBAR] = { "Write", "Quick reply|Quick", "Send file|File" }, *const glab[NBAR] = { "Write", "Quick reply|Quick", "People" };
    ui_actionbar(s, is_group() ? glab : lab, NULL, NBAR, g_bar);
}

static void draw(SDL_Surface *s) {
    Conv *c = model_conv(g_user); const Friend *f = model_friend(g_user);
    ui_background(s);
    char right[64] = "";
    if (f && f->group) snprintf(right, sizeof right, "%d people%s", f->ngm, f->muted ? " - muted" : "");
    else if (f) { if (f->online) { if (f->idle) { char d[16]; fmt_dur(net_now() - f->idle_since, d); snprintf(right, sizeof right, "idle %s", d); } else snprintf(right, sizeof right, "%s", f->playing[0] ? f->playing : "online"); } else fmt_ago(f->last_seen, right); }
    char pr[80]; snprintf(pr, sizeof pr, "%s", right); const char *who = f && f->display[0] ? f->display : g_user;
    { char all[64]; snprintf(all, sizeof all, "%s", right); int max = SCR_W - 24 - text_width(F.s20b, who) - 34 - 12 - 78; if (max >= 90) ui_fit(F.s16, all, max, pr, sizeof pr); }          /* a long game name gives way to the name and the battery */
    if (f && f->group) ui_title(s, who, pr); else ui_title_dot(s, who, pr);
    if (!(f && f->group)) ui_dot(s, SCR_W - 12 - text_width(F.s16, pr) - 28, 8, friend_state(f));

    int total = 0; static Lay L[MAX_MSGS];
    char seen[SEEN_LINES][256]; int sw = 0; long long rid = newest_read(c, f); int sn = rid ? seen_lines(f, rid, seen, &sw) : 0, sh = sn ? 14 + sn * font_height(F.s16) : 0;
    total += sh;
    for (int i = 0; i < c->n; i++) { layout(&c->msgs[i], &L[i]); total += L[i].h + 12; }
    int vis = area_bot() - AREA_TOP; int maxs = total > vis ? total - vis : 0; if (g_scroll > maxs) g_scroll = maxs; if (g_scroll < 0) g_scroll = 0;
    SDL_Rect clip = { 0, AREA_TOP, SCR_W, vis }; SDL_SetClipRect(s, &clip);
    int bottom = area_bot() + g_scroll;
    for (int i = c->n - 1; i >= 0; i--) {
        const Msg *m = &c->msgs[i];
        if (sn && m->mine && m->id == rid) {
            int bw = sw + 42, bx = SCR_W - 15 - bw, by = bottom - sh + 6;
            if (bottom > AREA_TOP && by < area_bot()) {
                gfx_box(s, bx, by, bw, sh - 6, 2, C_INK, C_PANEL, 2); ui_tick(s, bx + 9, by + 6, 0, 0x1c7a2c);
                for (int k = 0; k < sn; k++) text_draw(s, F.s16, bx + 30, by + 4 + k * font_height(F.s16), seen[k], C_INK);
            }
            bottom -= sh;
        }
        int y = bottom - L[i].h, rd = m->state == 3 || (m->mine && any_read(f, m->id));
        if (m->sys) {
            if (y + L[i].h > AREA_TOP && y < area_bot()) { int bw = L[i].bw, bx = (SCR_W - bw) / 2; gfx_box(s, bx, y, bw, L[i].h, 2, C_INK, C_PANEL, 2); text_draw(s, F.s16, bx + 12, y + 4, L[i].lines[0], C_SUB); }
            bottom = y - 12; continue;
        }
        if (y + L[i].h > AREA_TOP && y < area_bot()) {
            int bw = L[i].bw, bx = m->mine ? SCR_W - 15 - bw : 12;
            gfx_box(s, bx, y, bw, L[i].h, 3, C_INK, m->mine ? C_BLUE : C_WHITE, 3);
            uint32_t fg = m->mine ? C_WHITE : C_INK, sub = m->mine ? 0xd8f0ff : C_SUB;
            int nmh = L[i].nm ? font_height(F.s16b) + 2 : 0;
            if (L[i].nm) text_draw(s, F.s16b, bx + 15, y + 5, gm_label(model_friend(g_user), m->from), 0x1f6fd0);
            for (int k = 0; k < L[i].nl; k++) text_draw(s, F.s20, bx + 15, y + 6 + nmh + k * font_height(F.s20), L[i].lines[k], fg);
            char clk[16]; fmt_clock(m->ts, clk); int ty = y + 6 + nmh + L[i].nl * font_height(F.s20) + 4;
            text_draw(s, F.s16, bx + 15, ty, clk, sub);
            if (m->mine) {
                int tx = bx + 15 + text_width(F.s16, clk) + 8;
                if (m->state == 0) text_draw(s, F.s16, tx, ty, "...", sub);
                else if (m->state < 0) text_draw(s, F.s16b, tx, ty, "failed", 0xffd0cc);
                else if (rd) { ui_tick(s, tx, ty + 3, 0, 0xb4f06a); text_draw(s, F.s16, tx + 18, ty, "read", 0xb4f06a); }          /* a green check and "read" only once the friend has opened the message in the app */
                else if (m->state == 1) text_draw(s, F.s16, tx, ty, "sent", sub);
                else if (m->state == 2) text_draw(s, F.s16, tx, ty, "delivered", sub);
            }
        }
        bottom = y - 12;
    }
    SDL_SetClipRect(s, NULL);
    if (!c->n) text_draw(s, F.s20, 40, AREA_TOP + 80, c->loaded ? "No messages yet. Press X to say hi!" : "Loading...", C_INK);
    if (g_scroll > 0) text_draw(s, F.s16b, SCR_W - 90, area_bot() - 18, "v newer", C_INK);
    const Xfer *cx = card();
    if (cx) {
        int cy = BAR_Y - 8 - CARD_H; char name[140], l2[140], z[24]; fmt_size(cx->size, z, sizeof z);
        gfx_box(s, 12, cy, SCR_W - 24, CARD_H, 3, C_INK, C_PANEL, 3); ui_fit(F.s20b, cx->name, SCR_W - 80, name, sizeof name);
        text_draw(s, F.s20b, 24, cy + 6, name, C_INK);
        if (cx->st == XS_OFFER) snprintf(l2, sizeof l2, "%s - wants to send you a file", z);
        else if (cx->st == XS_HASH) snprintf(l2, sizeof l2, "Getting ready...");
        else if (cx->st == XS_WAIT) snprintf(l2, sizeof l2, "Waiting for %s to accept...", cx->peer);
        else if (cx->st <= XS_P2PFAIL) snprintf(l2, sizeof l2, cx->st == XS_P2PFAIL ? "Didn't work - press A" : "%s %d%%", cx->out ? "Sending" : "Receiving", cx->size ? (int)(cx->done * 100 / cx->size) : 0);
        else if (cx->st == XS_DONE) snprintf(l2, sizeof l2, cx->out ? "Sent!" : "Saved!");
        else if (cx->st == XS_DECLINED) snprintf(l2, sizeof l2, "Declined");
        else if (cx->st == XS_CANCELLED) snprintf(l2, sizeof l2, "Cancelled");
        else snprintf(l2, sizeof l2, "Didn't work");
        text_draw(s, F.s16, 24, cy + 34, l2, C_SUB);
        if (cx->st == XS_ACTIVE && cx->size) bar(s, SCR_W - 190, cy + 40, 160, 14, cx->done, cx->size);
        draw_bar(s);
        if (g_bar >= 0) ui_hints(s, "A|Choose;Left/Right|Move;Up|Messages;B|Back"); else
        ui_hints(s, cx->st == XS_OFFER ? "A|Accept;X|Decline;B|Back" : cx->st <= XS_P2PFAIL ? "A|Details;X|Send;B|Back" : "X|Send;Y|Quick;B|Back"); return;
    }
    draw_bar(s);
    ui_hints(s, g_bar >= 0 ? "A|Choose;Left/Right|Move;Up|Messages;B|Back" : is_group() ? "A|Write;X|People;Y|Quick;L|;R|Switch;B|Back" : "A|Write;X|File;Y|Quick;L|;R|Switch;B|Back");
}

static void event(const J *ev) {
    const char *et = j_str(ev, "t", "");
    if (is_group()) {
        char key[20]; snprintf(key, sizeof key, "#%lld", j_int(ev, "gid", 0));
        if (!strcmp(et, "group_gone") && !strcmp(key, g_user)) { app_pop(); return; }          /* removed from the group, or left it */
        if (!strcmp(et, "gmsg") && !strcmp(key, g_user)) {
            Friend *g = model_friend(g_user); if (g) g->unread = 0;
            char line[100]; snprintf(line, sizeof line, "{\"t\":\"group_read\",\"gid\":%s,\"upto\":%lld}", g_user + 1, j_int(ev, "id", 0)); ipc_send(line);
            if (g_scroll <= 60) g_scroll = 0;
        }
        return;
    }
    if (strcmp(et, "msg") || strcmp(j_str(ev, "from", ""), g_user)) return;
    Friend *f = model_friend(g_user); if (f) f->unread = 0;
    char line[160]; snprintf(line, sizeof line, "{\"t\":\"read\",\"with\":\"%s\",\"upto\":%lld}", g_user, j_int(ev, "id", 0)); ipc_send(line);
    if (g_scroll <= 60) g_scroll = 0;
}

const Screen scr_chat = { "chat", enter, draw, key, event };
