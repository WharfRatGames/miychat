/* Update screen: check, download, install, restart. */
#include "app.h"
#include "ota.h"
#include <stdio.h>
#include <string.h>

static int g_nscroll = 0;                                        /* first visible line of the release notes */
static void u_enter(void *arg) { (void)arg; g_nscroll = 0; if (O.state == OTA_IDLE || O.state == OTA_ERROR || O.state == OTA_UPTODATE) ota_check(0); O.silent = 0; }
static void u_key(int b) {
    switch (b) {
    case B_A:
        if (O.state == OTA_AVAILABLE) ota_install();
        else if (O.state == OTA_READY) app_restart();
        else if (O.state == OTA_ERROR || O.state == OTA_UPTODATE) ota_check(0);
        break;
    case B_B: if (O.state == OTA_CHECKING || O.state == OTA_DOWNLOADING) ota_cancel(); app_pop(); app_route(); break;
    case B_UP: if (O.state == OTA_AVAILABLE && g_nscroll > 0) g_nscroll--; break;
    case B_DOWN: if (O.state == OTA_AVAILABLE) g_nscroll++; break;                  /* clamped when drawn */
    case B_MENU: app_quit(); break;
    }
}
static void centre(SDL_Surface *s, const Font *f, int y, const char *t, uint32_t c) { text_draw(s, f, (SCR_W - text_width(f, t)) / 2, y, t, c); }
static void u_draw(SDL_Surface *s) {
    char ver[40]; snprintf(ver, sizeof ver, "installed v%s", O.cur); ui_background(s); ui_title(s, "Updates", ver);
    int x = 30, w = SCR_W - 60, y = TITLE_H + 40; char t[160]; const char *hints = "B|Back";
    if (O.state != OTA_AVAILABLE) gfx_box(s, x, y, w, 190, 3, C_INK, C_WHITE, 3);
    switch (O.state) {
    case OTA_IDLE: case OTA_CHECKING:
        centre(s, F.s24b, y + 40, "Checking for updates...", C_INK); centre(s, F.s16, y + 100, "Talking to the update server", C_SUB); break;
    case OTA_UPTODATE:
        centre(s, F.s24b, y + 40, "You're up to date", C_INK); snprintf(t, sizeof t, "Miychat v%s is the newest version", O.cur); centre(s, F.s16, y + 100, t, C_SUB); hints = "A|Check again;B|Back"; break;
    case OTA_AVAILABLE: {                              /* compact header + the whole release note, wrapped, scrolling with Up/Down (mockup: update-notes) */
        gfx_box(s, 12, TITLE_H + 10, SCR_W - 24, 92, 3, C_INK, C_WHITE, 3);
        centre(s, F.s24b, TITLE_H + 18, "Update available", C_INK);
        snprintf(t, sizeof t, "New: v%s", O.new_ver); int tw = text_width(F.s20b, t);
        char sz[24]; snprintf(sz, sizeof sz, "%lld KB", (O.total + 1023) / 1024); int gw = text_width(F.s16, sz) + 14, x0 = (SCR_W - tw - gw) / 2;
        text_draw(s, F.s20b, x0, TITLE_H + 56, t, 0x1f8a2c); text_draw(s, F.s16, x0 + tw + 14, TITLE_H + 60, sz, C_SUB);
        int py = TITLE_H + 110, ph = SCR_H - HINTS_H - 10 - py;
        gfx_box(s, 12, py, SCR_W - 24, ph, 3, C_INK, C_PANEL, 3); text_draw(s, F.s20b, 24, py + 8, "What's new", 0x1f8a2c);
        static char ln[80][256]; int n = 0; char para[1024]; snprintf(para, sizeof para, "%s", O.notes);
        for (char *p = para, *e; p && *p && n < 80; p = e ? e + 1 : NULL) { e = strchr(p, '\n'); if (e) *e = 0; if (*p) n += text_wrap(F.s20, p, SCR_W - 24 - 24 - 26, ln + n, 80 - n); else if (n < 80) ln[n++][0] = 0; }
        int lh = font_height(F.s20) + 4, top = py + 42, vis = (py + ph - 8 - top) / lh; if (vis < 1) vis = 1;
        if (g_nscroll > n - vis) g_nscroll = n - vis;
        if (g_nscroll < 0) g_nscroll = 0;
        for (int i = 0; i < vis && g_nscroll + i < n; i++) text_draw(s, F.s20, 24, top + i * lh, ln[g_nscroll + i], C_INK);
        if (n > vis) {                                  /* scroll bar on the right + "more" while there is more below */
            int bx = SCR_W - 12 - 10 - 12, by = top, bh = vis * lh - 4; gfx_box(s, bx, by, 10, bh, 3, C_INK, C_WHITE, 0);
            int kh = bh * vis / n; if (kh < 14) kh = 14; int ky = by + (bh - kh) * g_nscroll / (n - vis); gfx_rect(s, bx + 3, ky + 3 > by + bh - 6 ? by + 3 : ky + 3, 4, kh - 6 > 4 ? kh - 6 : 4, C_GREEN);
            if (g_nscroll + vis < n) text_draw(s, F.s16, bx - 44, py + ph - 26, "more", C_SUB);
        }
        hints = n > vis ? "A|Install;B|Not now;Up/Down|Scroll" : "A|Install;B|Not now"; break; }
    case OTA_DOWNLOADING: {
        centre(s, F.s24b, y + 30, "Downloading update...", C_INK);
        int pct = O.total > 0 ? (int)(O.done * 100 / O.total) : 0; if (pct > 100) pct = 100;
        int bx = x + 40, bw = w - 80, by = y + 90; gfx_box(s, bx, by, bw, 34, 3, C_INK, C_WHITE, 0);
        int fw = (bw - 12) * pct / 100; for (int px = 0; px < fw; px += 18) gfx_rect(s, bx + 6 + px, by + 6, (px + 14 < fw ? 14 : fw - px), 22, C_GREEN);
        snprintf(t, sizeof t, "%d%%", pct); centre(s, F.s20b, y + 138, t, C_INK); hints = "B|Cancel"; break; }
    case OTA_READY: {
        static Uint32 since = 0; if (!since) since = SDL_GetTicks();
        centre(s, F.s24b, y + 40, "Update installed!", C_INK); snprintf(t, sizeof t, "Now on v%s", O.cur); centre(s, F.s20b, y + 90, t, 0x1f8a2c);
        centre(s, F.s16, y + 130, "Restarting Miychat...", C_SUB); hints = "A|Restart now";
        if (SDL_GetTicks() - since > 1800) app_restart(); else app_dirty();                  /* restart by itself: the new app and helper load */
        break; }
    case OTA_ERROR:
        centre(s, F.s24b, y + 30, "Update failed", C_RED); { char fit[160]; ui_fit(F.s20, O.err, w - 30, fit, sizeof fit); centre(s, F.s20, y + 90, fit, C_INK); }
        if (strstr(O.err, "reach") || strstr(O.err, "Download")) centre(s, F.s16, y + 134, "Check the WiFi and try again", C_SUB); hints = "A|Try again;B|Back"; break;
    }
    ui_hints(s, hints);
}
const Screen scr_update = { "update", u_enter, u_draw, u_key, NULL };
