/* Quick replies, add friend (with requests), settings. */
#include "app.h"
#include <sys/stat.h>
#include "cfg.h"
#include "ipc.h"
#include "ota.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---------- quick replies ---------- */
#define MAXQ 12
static char g_q[MAXQ][64]; static int g_nq = 0, g_qsel = 0; static char g_qto[20];
static const char *DEFAULT_Q[] = { "brb", "gg!", "on my way", "can't talk, playing", "lol", "call me later", "ok", "thanks!" };

static void q_load(void) {
    char p[300], line[200]; snprintf(p, sizeof p, "%s/quick.txt", cfg_dir()); g_nq = 0;
    FILE *f = fopen(p, "r");
    while (f && g_nq < MAXQ && fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; if (line[0]) snprintf(g_q[g_nq++], 64, "%s", line); }
    if (f) fclose(f);
    if (!g_nq) for (unsigned i = 0; i < sizeof DEFAULT_Q / sizeof *DEFAULT_Q; i++) snprintf(g_q[g_nq++], 64, "%s", DEFAULT_Q[i]);
}
static void q_enter(void *arg) { if (arg) snprintf(g_qto, sizeof g_qto, "%s", (const char *)arg); q_load(); if (g_qsel >= g_nq) g_qsel = 0; }
static void q_key(int b) {
    switch (b) {
    case B_UP: if (g_qsel > 0) g_qsel--; else g_qsel = g_nq - 1; break;
    case B_DOWN: if (g_qsel < g_nq - 1) g_qsel++; else g_qsel = 0; break;
    case B_A: model_send_text(g_qto, g_q[g_qsel]); app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void q_draw(SDL_Surface *s) {
    ui_background(s); const Friend *qf = model_friend(g_qto); ui_title(s, "Quick replies", qf && qf->display[0] ? qf->display : g_qto);
    int rowh = 50, y = TITLE_H + 12, vis = (SCR_H - HINTS_H - y - 10) / rowh, top = g_qsel >= vis ? g_qsel - vis + 1 : 0;
    for (int i = top; i < g_nq && i < top + vis; i++, y += rowh) {
        int sel = i == g_qsel; gfx_box(s, 12, y, SCR_W - 24, rowh - 6, 3, C_INK, sel ? C_SELBAR : C_WHITE, 3);
        char fit[80]; ui_fit(F.s20b, g_q[i], SCR_W - 70, fit, sizeof fit); text_draw(s, F.s20b, 28, y + (rowh - 6 - font_height(F.s20b)) / 2, fit, sel ? C_WHITE : C_INK);
    }
    ui_hints(s, "A|Send;B|Back");
}
const Screen scr_quick = { "quick", q_enter, q_draw, q_key, NULL };

/* ---------- add friend + requests ---------- */
static int g_asel = 0; static char g_amsg[100]; static long long g_aerr = 0;
static int a_rows(void) { return 1 + M.ni; }                      /* row 0 = "Add by username", then incoming requests */
static void a_enter(void *arg) { (void)arg; g_asel = 0; g_amsg[0] = 0; g_aerr = M.err_seq; }
static void a_got(const char *t, int ok, void *ud) {
    (void)ud; if (!ok || !t[0]) return; char e[80], line[160]; j_escape(e, sizeof e, t);
    snprintf(line, sizeof line, "{\"t\":\"friend_req\",\"user\":\"%s\"}", e); ipc_send(line);
    snprintf(g_amsg, sizeof g_amsg, "Request sent to %s", t);
}
static void a_key(int b) {
    switch (b) {
    case B_UP: if (g_asel > 0) g_asel--; else g_asel = a_rows() - 1; break;
    case B_DOWN: if (g_asel < a_rows() - 1) g_asel++; else g_asel = 0; break;
    case B_A:
        if (g_asel == 0) { KbdArg a = { "Friend's username", "Send", "", 16, 0, a_got, NULL }; kbd_open(&a); }
        else { char line[100]; snprintf(line, sizeof line, "{\"t\":\"friend_ok\",\"user\":\"%s\"}", M.incoming[g_asel - 1]); ipc_send(line); }
        break;
    case B_X: if (g_asel > 0) { char line[100]; snprintf(line, sizeof line, "{\"t\":\"friend_rm\",\"user\":\"%s\"}", M.incoming[g_asel - 1]); ipc_send(line); } break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
    if (g_asel >= a_rows()) g_asel = a_rows() - 1;
}
static void a_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Add friend", "");
    int y = TITLE_H + 12, fh = font_height(F.s20b);
    gfx_box(s, 12, y, SCR_W - 24, 56, 3, C_INK, g_asel == 0 ? C_SELBAR : C_WHITE, 3); text_draw(s, F.s20b, 28, y + (56 - fh) / 2, "Add by username...", g_asel == 0 ? C_WHITE : C_INK); y += 70;
    if (M.ni) { text_draw(s, F.s16b, 14, y, "Friend requests", C_INK); y += 30; }
    for (int i = 0; i < M.ni && y < SCR_H - HINTS_H - 110; i++, y += 60) {
        int sel = g_asel == i + 1; gfx_box(s, 12, y, SCR_W - 24, 54, 3, C_INK, sel ? C_SELBAR : C_WHITE, 3); uint32_t fc = sel ? C_WHITE : C_INK;
        text_draw(s, F.s20b, 28, y + (54 - fh) / 2, M.incoming[i], fc);
        const char *t = sel ? "A Accept  X Decline" : "wants to add you"; text_draw(s, F.s16, SCR_W - 26 - text_width(F.s16, t), y + (54 - font_height(F.s16)) / 2, t, fc);
    }
    if (M.no) { char t[120] = "Waiting for:"; for (int i = 0; i < M.no; i++) { strncat(t, " ", sizeof t - strlen(t) - 1); strncat(t, M.outgoing[i], sizeof t - strlen(t) - 1); } text_draw(s, F.s16, 14, SCR_H - HINTS_H - 62, t, C_INK); }
    if (g_aerr != M.err_seq && M.err_msg[0]) text_draw(s, F.s16b, 14, SCR_H - HINTS_H - 34, M.err_msg, C_RED);
    else if (g_amsg[0]) text_draw(s, F.s16b, 14, SCR_H - HINTS_H - 34, g_amsg, C_INK);
    ui_hints(s, g_asel ? "A|Accept;X|Decline;B|Back" : "A|Add;B|Back");
}
const Screen scr_addfriend = { "addfriend", a_enter, a_draw, a_key, NULL };

/* ---------- settings ---------- */
typedef struct { const char *label, *key; int def; } Tog;
static const Tog TOGS[] = { { "Receive messages", "receive", 1 }, { "Pop-ups over games", "popups", 1 }, { "Reply from games", "reply", 1 }, { "Vibration", "vibe", 1 }, { "Do not disturb", "dnd", 0 }, { "Unread icon on menu", "icon", 1 }, { "Message sound", "sound", 1 }, { "Charging sounds", "charge_sound", 1 }, { "Friend online alerts", "online_alerts", 0 }, { "Syncthing skips trade files", "st_ignore", 0 } };
#define NT ((int)(sizeof TOGS / sizeof *TOGS))
static int g_ssel = 0;      /* 0..NT-1 toggles, NT activity, NT+1 font, NT+2 email, NT+3 updates, NT+4 log out */
static int g_email_wait = 0; static long long g_email_seen = 0; static Uint32 g_note_until = 0; static char g_note[60];       /* settings: show the answer to an email request in the title bar */
static void s_email(const char *t, int ok, void *ud) { (void)ud; if (!ok) return; char e[200], line[300]; j_escape(e, sizeof e, t); snprintf(line, sizeof line, "{\"t\":\"set_email\",\"email\":\"%s\"}", e); g_email_seen = M.err_seq; g_email_wait = 1; g_note[0] = 0; ipc_send(line); }
void settings_email_verified(void) { snprintf(g_note, sizeof g_note, "email verified"); g_note_until = SDL_GetTicks() + 4000; }
static void s_event(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if (!strcmp(t, "email_code_sent")) verify_open();
    else if (!strcmp(t, "email_set") && M.has_email) { settings_email_verified(); app_dirty(); }
}
static void s_ra(const char *t, int ok, void *ud) { (void)ud; if (!ok) return; char e[80], line[140]; j_escape(e, sizeof e, t); snprintf(line, sizeof line, "{\"t\":\"set_ra\",\"user\":\"%s\"}", e); ipc_send(line); }
/* Syncthing: a trade sets the game's automatic state aside as "<name>.state.auto.before-trade" (+ .png) in the states folder. With "Syncthing skips trade files" on,
 * the line "*.before-trade*" is kept in the .stignore of the synced saves and states folders (this device only: .stignore is never synced). Off removes it again. */
#define ST_LINE "*.before-trade*"
#define ST_NOTE "// Miychat: files a trade sets aside stay on this device"
static void st_ignore_one(const char *dir, int on) {
    const char *r = getenv("MC_ROOT"); char p[400], tmp[420], buf[4000] = ""; size_t n = 0; FILE *f;
    snprintf(p, sizeof p, "%s/Saves/CurrentProfile/%s", r && *r ? r : "/mnt/SDCARD", dir); struct stat st; if (stat(p, &st) != 0 || !S_ISDIR(st.st_mode)) return;
    snprintf(p, sizeof p, "%s/Saves/CurrentProfile/%s/.stignore", r && *r ? r : "/mnt/SDCARD", dir); snprintf(tmp, sizeof tmp, "%s.tmp", p);
    if ((f = fopen(p, "r"))) { n = fread(buf, 1, sizeof buf - 200, f); fclose(f); } buf[n] = 0;
    char out[4200] = ""; size_t o = 0;
    for (char *ln = strtok(buf, "\n"); ln; ln = strtok(NULL, "\n")) {                   /* keep every line except ours */
        char t[300]; snprintf(t, sizeof t, "%s", ln); size_t l = strlen(t); while (l && (t[l - 1] == '\r' || t[l - 1] == ' ')) t[--l] = 0;
        if (!strcmp(t, ST_LINE) || !strcmp(t, ST_NOTE)) continue;
        o += (size_t)snprintf(out + o, sizeof out - o, "%s\n", ln);
    }
    if (on) o += (size_t)snprintf(out + o, sizeof out - o, "%s\n%s\n", ST_NOTE, ST_LINE);
    if (!(f = fopen(tmp, "w"))) return;
    int ok = fwrite(out, 1, o, f) == o; ok = fclose(f) == 0 && ok;
    if (ok) rename(tmp, p); else unlink(tmp);
}
static void st_ignore_apply(int on) { st_ignore_one("saves", on); st_ignore_one("states", on); }
static void s_toggle(int i) {
    int v = !cfg_get_int(TOGS[i].key, TOGS[i].def); cfg_set_val(TOGS[i].key, v ? "1" : "0");
    if (!strcmp(TOGS[i].key, "st_ignore")) st_ignore_apply(v);
    if (i == 0) { if (!v) ipc_send("{\"t\":\"quit\"}"); else { const char *sh = getenv("MC_START_MSGD"); if (sh) { if (system(sh)) {} } } }
}
/* ---------- log out confirmation (No is the default) ---------- */
static int g_lsel = 0;      /* 0 = No, 1 = Yes */
static void l_enter(void *arg) { (void)arg; g_lsel = 0; }
static void l_key(int b) {
    switch (b) {
    case B_LEFT: g_lsel = 0; break;
    case B_RIGHT: g_lsel = 1; break;
    case B_A: if (g_lsel) ipc_send("{\"t\":\"logout\"}"); else app_pop(); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void l_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Log out?", M.user);
    int w = SCR_W - 60, x = 30, y = TITLE_H + 40;
    gfx_box(s, x, y, w, 110, 3, C_INK, C_WHITE, 3);
    const char *l1 = "You will need your password", *l2 = "to sign in again.";
    text_draw(s, F.s20b, x + (w - text_width(F.s20b, l1)) / 2, y + 22, l1, C_INK);
    text_draw(s, F.s20b, x + (w - text_width(F.s20b, l2)) / 2, y + 56, l2, C_INK);
    int bw = 150, bh = 46, by = y + 140, gap = 30, bx = (SCR_W - 2 * bw - gap) / 2;
    const char *lab[2] = { "No, stay", "Yes, log out" };
    for (int i = 0; i < 2; i++) {
        int sel = i == g_lsel, xx = bx + i * (bw + gap);
        gfx_box(s, xx, by, bw, bh, 3, C_INK, C_WHITE, 3); if (sel) gfx_rect(s, xx + 8, by + 6, bw - 16, bh - 12, C_SELBAR);
        text_draw(s, F.s20b, xx + (bw - text_width(F.s20b, lab[i])) / 2, by + 10, lab[i], sel ? C_WHITE : i ? C_RED : C_INK);
    }
    ui_hints(s, "A|Choose;B|Cancel");
}
const Screen scr_logout = { "logout", l_enter, l_draw, l_key, NULL };

/* ---------- who sees my games ---------- */
static const struct { const char *key, *label, *desc; } ACTS[] = {
    { "everything", "Everything", "online, game, time, recent" }, { "game", "Game only", "online and the game, no history" },
    { "online", "Online only", "only that you are online" }, { "invisible", "Invisible", "look offline; messages arrive" } };
static int act_current(void) { char v[16]; cfg_get("activity", v, sizeof v, "everything"); for (int i = 0; i < 4; i++) if (!strcmp(v, ACTS[i].key)) return i; return 0; }
static const char *act_label(int i) { return ACTS[i].label; }
static int g_asel2 = 0;
static void ac_enter(void *arg) { (void)arg; g_asel2 = act_current(); }
static void ac_key(int b) {
    switch (b) {
    case B_UP: if (g_asel2 > 0) g_asel2--; else g_asel2 = 3; break;
    case B_DOWN: if (g_asel2 < 3) g_asel2++; else g_asel2 = 0; break;
    case B_A: cfg_set_val("activity", ACTS[g_asel2].key); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void ac_draw(SDL_Surface *s) {
    ui_background(s); ui_title(s, "Settings", "who sees my games");
    int y = TITLE_H + 12, rh = 56; ui_list_frame(s, 12, y, SCR_W - 24, 4 * rh + 6); int cur = act_current();
    for (int i = 0; i < 4; i++) {
        int ry = y + 3 + i * rh, sel = i == g_asel2;
        if (sel) { gfx_rect(s, 15, ry, SCR_W - 30, rh, C_SELBAR); gfx_rect(s, 15, ry, SCR_W - 30, 3, C_INK); gfx_rect(s, 15, ry + rh - 3, SCR_W - 30, 3, C_INK); gfx_selband(ry, ry + rh); }
        else if (i < 3) gfx_rect(s, 15, ry + rh - 3, SCR_W - 30, 3, C_ROWLINE);
        text_draw(s, F.s20b, 30, ry + 5, ACTS[i].label, C_INK);
        char fit[96]; ui_fit(F.s16, ACTS[i].desc, SCR_W - 110, fit, sizeof fit); text_draw(s, F.s16, 30, ry + 32, fit, sel ? C_INK : C_SUB);
        gfx_box(s, SCR_W - 52, ry + rh / 2 - 9, 18, 18, 3, C_INK, i == cur ? C_INK : C_WHITE, 0);
    }
    text_draw(s, F.s16, 16, y + 4 * rh + 16, "Only your accepted friends ever see this.", C_INK);
    ui_hints(s, "A|Choose;B|Back");
}
const Screen scr_activity = { "activity", ac_enter, ac_draw, ac_key, NULL };

static void s_key(int b) {
    switch (b) {
    case B_UP: if (g_ssel > 0) g_ssel--; else g_ssel = NT + 5; break;
    case B_DOWN: if (g_ssel < NT + 5) g_ssel++; else g_ssel = 0; break;
    case B_A: case B_LEFT: case B_RIGHT:
        if (g_ssel < NT) s_toggle(g_ssel);
        else if (g_ssel == NT) { if (b == B_A) app_push(&scr_activity, NULL); }
        else if (g_ssel == NT + 1) { int n = ui_font_count(); if (n) ui_set_font((ui_font_current() + (b == B_LEFT ? n - 1 : 1)) % n); }
        else if (g_ssel == NT + 2) { if (b == B_A) { KbdArg a = { "Recovery email (we email you a code)", "Send code", "", 90, 0, s_email, NULL }; snprintf(a.text, sizeof a.text, "%s", M.pending_email); kbd_open(&a); } }
        else if (g_ssel == NT + 3) { if (b == B_A) app_push(&scr_update, NULL); }
        else if (g_ssel == NT + 4) { if (b == B_A) { KbdArg a = { "RetroAchievements name (empty unlinks)", "Link", "", 32, 0, s_ra, NULL }; snprintf(a.text, sizeof a.text, "%s", M.ra_user); kbd_open(&a); } }
        else if (b == B_A) app_push(&scr_logout, NULL);
        break;
    case B_X: if (g_ssel == NT + 4 && M.ra_user[0]) app_push(&scr_ra, M.user); break;
    case B_B: app_pop(); break;
    case B_MENU: app_quit(); break;
    }
}
static void s_draw(SDL_Surface *s) {
    ui_background(s);
    { const char *r = M.user; if (g_note[0] && SDL_GetTicks() < g_note_until) r = g_note; else if (g_email_wait && M.err_seq != g_email_seen && M.err_msg[0]) r = M.err_msg; ui_title(s, "Settings", r); }
    const int TY = (44 - font_height(F.s20b)) / 2;
    int y = TITLE_H + 8, rowh = 44, total = NT + 6, vis = (SCR_H - HINTS_H - 30 - y - 6) / rowh, top = g_ssel >= vis ? g_ssel - vis + 1 : 0;
    ui_list_frame(s, 12, y, SCR_W - 24, vis * rowh + 6);
    for (int i = top; i < total && i < top + vis; i++) {
        int ry = y + 3 + (i - top) * rowh, sel = i == g_ssel;
        if (sel) { gfx_rect(s, 15, ry, SCR_W - 30, rowh, C_SELBAR); gfx_rect(s, 15, ry, SCR_W - 30, 3, C_INK); gfx_rect(s, 15, ry + rowh - 3, SCR_W - 30, 3, C_INK); gfx_selband(ry, ry + rowh); }
        if (i < NT) {
            text_draw(s, F.s20b, 30, ry + TY, TOGS[i].label, C_INK); int on = cfg_get_int(TOGS[i].key, TOGS[i].def);
            text_draw(s, F.s20b, SCR_W - 30 - text_width(F.s20b, on ? "ON" : "OFF"), ry + TY, on ? "ON" : "OFF", on ? 0x1f8a2c : C_SUB);
        } else if (i == NT) {
            text_draw(s, F.s20b, 30, ry + TY, "Who sees my games", C_INK); const char *v = act_label(act_current());
            text_draw(s, F.s20b, SCR_W - 30 - text_width(F.s20b, v), ry + TY, v, C_INK);
        } else if (i == NT + 1) {
            text_draw(s, F.s20b, 30, ry + TY, "Font", C_INK); const char *v = ui_font_label(ui_font_current());
            text_draw(s, F.s20b, SCR_W - 30 - text_width(F.s20b, v), ry + TY, v, C_INK);
        } else if (i == NT + 2) {
            text_draw(s, F.s20b, 30, ry + (M.pending_email[0] ? 2 : TY), "Recovery email", C_INK); if (M.pending_email[0]) { char pw[100], pf[100]; snprintf(pw, sizeof pw, "waiting for code: %s", M.pending_email); ui_fit(F.s16, pw, SCR_W - 60, pf, sizeof pf); text_draw(s, F.s16, 30, ry + 24, pf, M.has_email || sel ? C_INK : C_SUB); } char ef[100]; if (M.has_email && M.email[0]) ui_fit(F.s20b, M.email, SCR_W - 60 - text_width(F.s20b, "Recovery email") - 16, ef, sizeof ef); else snprintf(ef, sizeof ef, "%s", M.has_email ? "set" : "not set"); const char *v = ef;
            text_draw(s, F.s20b, SCR_W - 30 - text_width(F.s20b, v), ry + TY, v, M.has_email ? 0x1f8a2c : C_RED);
        } else if (i == NT + 3) {
            text_draw(s, F.s20b, 30, ry + TY, "Check for updates", C_INK);
            const char *v = O.state == OTA_AVAILABLE ? "NEW!" : O.state == OTA_READY ? "restart" : NULL; char vb[40];
            if (!v) { if (!strcmp(O.cur, "unknown")) v = "not checked"; else { snprintf(vb, sizeof vb, "v%s", O.cur); v = vb; } }
            text_draw(s, F.s20b, SCR_W - 30 - text_width(F.s20b, v), ry + TY, v, O.state == OTA_AVAILABLE || O.state == OTA_READY ? 0x1f8a2c : C_SUB);
        } else if (i == NT + 4) {
            text_draw(s, F.s20b, 30, ry + TY, "RetroAchievements", C_INK); const char *v = M.ra_user[0] ? M.ra_user : "not linked";
            text_draw(s, F.s20b, SCR_W - 30 - text_width(F.s20b, v), ry + TY, v, g_ssel == NT + 4 ? C_INK : M.ra_user[0] ? 0x1f8a2c : C_SUB);
        } else text_draw(s, F.s20b, 30, ry + TY, "Log out", C_RED);
    }
    ui_arrow(s, SCR_W - 70, y + vis * rowh + 20, 1, top > 0); ui_arrow(s, SCR_W - 30, y + vis * rowh + 20, 0, top + vis < total);
    if (g_ssel == 2) { char fit[120]; ui_fit(F.s16, "Hardcore: the game restarts from power on", SCR_W - 24, fit, sizeof fit); text_draw_shadow(s, F.s16b, 12, y + vis * rowh + 10, fit, C_WHITE, C_INK); }
    ui_hints(s, g_ssel == NT + 1 ? "A|Next font;B|Back" : g_ssel == NT + 4 && M.ra_user[0] ? "A|Link;X|View mine;B|Back" : "A|Change;B|Back");
}
const Screen scr_settings = { "settings", NULL, s_draw, s_key, s_event };
