/* Update screen: check, download, install, restart. */
#include "app.h"
#include "ota.h"
#include <stdio.h>
#include <string.h>

static void u_enter(void *arg) { (void)arg; if (O.state == OTA_IDLE || O.state == OTA_ERROR || O.state == OTA_UPTODATE) ota_check(0); O.silent = 0; }
static void u_key(int b) {
    switch (b) {
    case B_A:
        if (O.state == OTA_AVAILABLE) ota_install();
        else if (O.state == OTA_READY) app_restart();
        else if (O.state == OTA_ERROR || O.state == OTA_UPTODATE) ota_check(0);
        break;
    case B_B: if (O.state == OTA_CHECKING || O.state == OTA_DOWNLOADING) ota_cancel(); app_pop(); app_route(); break;
    case B_MENU: app_quit(); break;
    }
}
static void centre(SDL_Surface *s, const Font *f, int y, const char *t, uint32_t c) { text_draw(s, f, (SCR_W - text_width(f, t)) / 2, y, t, c); }
static void u_draw(SDL_Surface *s) {
    char ver[40]; snprintf(ver, sizeof ver, "installed v%s", O.cur); ui_background(s); ui_title(s, "Updates", ver);
    int x = 30, w = SCR_W - 60, y = TITLE_H + 40; char t[160]; const char *hints = "B|Back";
    gfx_box(s, x, y, w, 190, 3, C_INK, C_WHITE, 3);
    switch (O.state) {
    case OTA_IDLE: case OTA_CHECKING:
        centre(s, F.s24b, y + 40, "Checking for updates...", C_INK); centre(s, F.s16, y + 100, "Talking to the update server", C_SUB); break;
    case OTA_UPTODATE:
        centre(s, F.s24b, y + 40, "You're up to date", C_INK); snprintf(t, sizeof t, "Miychat v%s is the newest version", O.cur); centre(s, F.s16, y + 100, t, C_SUB); hints = "A|Check again;B|Back"; break;
    case OTA_AVAILABLE:
        centre(s, F.s24b, y + 26, "Update available", C_INK); snprintf(t, sizeof t, "New: v%s", O.new_ver); centre(s, F.s20b, y + 78, t, 0x1f8a2c);
        snprintf(t, sizeof t, "Download size: %lld KB", (O.total + 1023) / 1024); centre(s, F.s16, y + 116, t, C_SUB);
        if (O.notes[0]) { char fit[160]; ui_fit(F.s16, O.notes, w - 30, fit, sizeof fit); centre(s, F.s16, y + 144, fit, C_INK); }
        hints = "A|Install;B|Not now"; break;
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
