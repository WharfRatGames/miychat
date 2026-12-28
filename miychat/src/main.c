/* Miychat app.
 *   miychat                           run on the device (talks to msgd over /tmp/msgd.sock)
 *   miychat --script FILE --out DIR   headless test: replay buttons/text, save screenshots (SDL_VIDEODRIVER=dummy)
 * Script lines:  demo | key NAME | text STR | event JSON | wait MS | shot NAME */
#include "app.h"
#include "ipc.h"
#include "ota.h"
#include "cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static SDL_Surface *new_surface(void) { return SDL_CreateRGBSurface(SDL_SWSURFACE, SCR_W, SCR_H, 32, 0xff0000, 0x00ff00, 0x0000ff, 0); }

static int map_key(SDLKey k) {
    switch (k) {
    case SDLK_SPACE: return B_A;      case SDLK_LCTRL: return B_B;    case SDLK_LSHIFT: return B_X;   case SDLK_LALT: return B_Y;
    case SDLK_e: return B_L;          case SDLK_t: return B_R;        case SDLK_RETURN: return B_START; case SDLK_RCTRL: return B_SELECT;
    case SDLK_ESCAPE: return B_MENU;  case SDLK_UP: return B_UP;      case SDLK_DOWN: return B_DOWN;  case SDLK_LEFT: return B_LEFT; case SDLK_RIGHT: return B_RIGHT;
    default: return B_NONE;
    }
}
static int name_key(const char *n) {
    static const struct { const char *n; int b; } t[] = { { "a", B_A }, { "b", B_B }, { "x", B_X }, { "y", B_Y }, { "l", B_L }, { "r", B_R }, { "start", B_START },
        { "select", B_SELECT }, { "menu", B_MENU }, { "up", B_UP }, { "down", B_DOWN }, { "left", B_LEFT }, { "right", B_RIGHT } };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(t[i].n, n)) return t[i].b;
    return B_NONE;
}

static int g_demo = 0;                               /* scripted demo data: don't treat the missing msgd as an outage */
static void pump_ipc(void) {
    int guard = 0; J *ev;
    while (guard++ < 40 && (ev = ipc_next())) { app_event(ev); j_free(ev); }
    if (ota_poll()) app_dirty();
    ui_charge_tick();
    { static int prompted = 0;                          /* start-up check found a newer version: ask once, before login too */
      if (!prompted && O.state == OTA_AVAILABLE && O.silent) { prompted = 1; if (app_top() != &scr_update) app_push(&scr_update, NULL); app_dirty(); } }
    if (!g_demo && !ipc_connected() && M.msgd_up) { M.msgd_up = 0; snprintf(M.state, sizeof M.state, "offline"); app_route(); app_dirty(); }
}

static void demo(void) {   /* the same fake data as the approved mockups, for screenshot tests */
    model_init(); M.msgd_up = 1; snprintf(M.state, sizeof M.state, "connected"); snprintf(M.user, sizeof M.user, "crumbo");
    static const struct { const char *u, *playing; int online, unread; long long seen; const char *prev; } fr[] = {
        { "Finkleroy", "Mario Tennis", 1, 2, 0, "rematch after this level?" }, { "retro_rae", "Super Metroid", 1, 0, 0, "gg, rematch tmrw?" }, { "turbo_tess", "", 1, 1, 0, "you up?" },
        { "nightowl", "", 0, 0, 1, "" }, { "pixelpat", "", 0, 0, 1, "" } };
    time_t now = time(NULL);
    for (int i = 0; i < 5; i++) { Friend *f = &M.f[M.nf++]; snprintf(f->user, 20, "%s", fr[i].u); snprintf(f->display, 24, "%s", fr[i].u); snprintf(f->playing, 64, "%s", fr[i].playing);
        f->online = fr[i].online; f->unread = fr[i].unread; snprintf(f->preview, 64, "%s", fr[i].prev); f->last_seen = i == 3 ? now - 7200 : i == 4 ? now - 100000 : 0;
        if (i == 0) { snprintf(f->system, 16, "GBC"); f->since = now - 24 * 60; snprintf(f->recent[0].game, 64, "Zelda - Minish Cap"); snprintf(f->recent[0].system, 16, "GBA"); snprintf(f->recent[0].icon, 12, "g102778"); f->recent[0].ts = now - 86400;
            snprintf(f->recent[1].game, 64, "Metroid Fusion"); snprintf(f->recent[1].system, 16, "GBA"); f->recent[1].ts = now - 172800; snprintf(f->recent[2].game, 64, "Kirby Nightmare in Dreamland"); snprintf(f->recent[2].system, 16, "GBA"); f->recent[2].ts = now - 4 * 86400; f->nrecent = 3; }
        if (i == 1) { snprintf(f->system, 16, "SNES"); f->since = now - 65 * 60; }
        if (i == 2) { f->idle = 1; f->idle_since = now - 14 * 60; }
        if (i == 3) { snprintf(f->recent[0].game, 64, "Tetris"); snprintf(f->recent[0].icon, 12, "g102778"); f->recent[0].ts = now - 7200; f->nrecent = 1; } }
    snprintf(M.f[0].status, 44, "grinding Zelda tonight, rematch anyone?"); snprintf(M.f[0].bio, 170, "Retro collector from Ohio. Hardcore RA runs, Metroid fan, always up for a rematch. Trading Gen 1 and Gen 2 Pokemon most weekends, ask me for a swap."); M.f[0].ra = 1;
    snprintf(M.f[0].recent[3].game, 64, "Mixtape"); snprintf(M.f[0].recent[3].system, 16, "APP"); M.f[0].recent[3].ts = now - 4 * 86400; M.f[0].nrecent = 4;
    M.f[0].icon = 1; M.f[0].bg = 1; M.f[1].icon = 13; M.f[1].bg = 2; M.f[2].icon = 16; M.f[2].bg = 3; M.my_icon = 11; M.my_bg = 4;      /* demo profile pictures (the last two friends have none) */
    snprintf(M.f[1].status, 44, "grinding Zelda"); snprintf(M.f[2].status, 44, "brb dinner");
    { static const long long tot[5] = { 51600, 4200, 24000, 32700, 2100 }, w2[5] = { 11100, 4200, 8100, 3000, 2100 };         /* demo play time */
      for (int k = 0; k < 5; k++) { M.f[0].recent[k].total = tot[k]; M.f[0].recent[k].d14 = w2[k]; }
      for (int fi = 1; fi < M.nf; fi++) for (int k = 0; k < M.f[fi].nrecent; k++) { M.f[fi].recent[k].total = tot[k]; M.f[fi].recent[k].d14 = w2[k]; }
      M.f[0].recent[0].now = 0; }
    snprintf(M.my_status, 44, "building Miychat"); snprintf(M.my_bio, 170, "Miyoo tinkerer."); snprintf(M.my_recent[0].game, 64, "Super Metroid"); snprintf(M.my_recent[0].system, 16, "SNES"); M.my_recent[0].ts = now - 3600; M.my_nrecent = 1;
    snprintf(M.incoming[M.ni++], 20, "zoomer99"); snprintf(M.incoming[M.ni++], 20, "noobslayer");
    Conv *c = model_conv("Finkleroy"); c->loaded = 1;
    static const struct { const char *t; int mine, st; } m[] = { { "you up?", 0, 3 }, { "yep, one sec", 1, 3 }, { "rematch?", 0, 3 }, { "playing Zelda, brb", 1, 1 }, { "k, ping me when done :)", 0, 3 } };
    for (int i = 0; i < 5; i++) { Msg *x = &c->msgs[c->n++]; x->id = i + 1; x->mine = m[i].mine; x->state = m[i].st; x->ts = 1796427660 + i * 60; snprintf(x->from, 20, "%s", m[i].mine ? "crumbo" : "Finkleroy"); snprintf(x->text, 256, "%s", m[i].t); }
    M.seq++; app_route();
}

static int run_script(const char *file, const char *outdir) {
    FILE *f = fopen(file, "r"); if (!f) { fprintf(stderr, "cannot read %s\n", file); return 1; }
    SDL_Surface *back = new_surface(); char line[600]; int rc = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0; if (!line[0] || line[0] == '#') continue;
        char *arg = strchr(line, ' '); if (arg) *arg++ = 0;
        if (!strcmp(line, "demo")) { g_demo = 1; demo(); }
        else if (!strcmp(line, "key")) { int b = name_key(arg ? arg : ""); if (!b) { fprintf(stderr, "bad key '%s'\n", arg ? arg : ""); rc = 1; } else app_key(b); }
        else if (!strcmp(line, "text")) kbd_inject(arg ? arg : "");
        else if (!strcmp(line, "textfile")) { char fl[500], buf[200] = ""; snprintf(fl, sizeof fl, "%s/../%s", outdir, arg ? arg : ""); FILE *g = fopen(fl, "r"); if (g) { if (fgets(buf, sizeof buf, g)) {} fclose(g); } buf[strcspn(buf, "\r\n")] = 0; kbd_inject(buf); }
        else if (!strcmp(line, "event")) { J *ev = j_parse(arg ? arg : ""); if (ev) { app_event(ev); j_free(ev); } else { fprintf(stderr, "bad event json\n"); rc = 1; } }   /* feed a frame as if msgd sent it */
        else if (!strcmp(line, "wait")) { int ms = arg ? atoi(arg) : 100; for (int t = 0; t < ms; t += 20) { pump_ipc(); SDL_Delay(20); } }
        else if (!strcmp(line, "sync")) {                 /* wait until the test creates OUTDIR/NAME (max 15 s) */
            char fl[500]; snprintf(fl, sizeof fl, "%s/%s", outdir, arg ? arg : "sync"); int ok = 0;
            for (int t = 0; t < 15000 && !ok; t += 20) { pump_ipc(); SDL_Delay(20); FILE *g = fopen(fl, "r"); if (g) { fclose(g); ok = 1; } }
            if (!ok) { fprintf(stderr, "sync '%s' timed out\n", arg ? arg : ""); rc = 1; }
        } else if (!strcmp(line, "expect")) {             /* expect screen NAME | seen [seen by A, B] | nf N | msg USER TEXT | mine USER TEXT | conn STATE | xfer STATE */
            char what[32] = "", a1[200] = "", a2[300] = ""; int okx = 0;
            sscanf(arg ? arg : "", "%31s %199s %299[^\n]", what, a1, a2);
            for (int t = 0; t < 4000 && !okx; t += 20) {      /* give async updates a moment to arrive */
                pump_ipc();
                if (!strcmp(what, "screen")) okx = app_top() && !strcmp(app_top()->name, a1);
                else if (!strcmp(what, "seen")) { char w[520]; snprintf(w, sizeof w, "%s%s%s", a1, a2[0] ? " " : "", a2); okx = !strcmp(chat_seen(), w); }      /* the names under my newest read message; nothing after "seen": no names */
                else if (!strcmp(what, "nf")) okx = M.nf == atoi(a1);
                else if (!strcmp(what, "conn")) okx = !strcmp(M.state, a1);
                else if (!strcmp(what, "xfer")) {           /* expect xfer hash|wait|offer|active|p2pfail|done|failed|declined|cancelled */
                    static const char *const xn[] = { "hash", "wait", "offer", "active", "p2pfail", "done", "failed", "declined", "cancelled" };
                    for (int i = 0; i < M.nx; i++) if (!strcmp(xn[M.x[i].st], a1)) okx = 1;
                }
                else if (!strcmp(what, "mine")) { Conv *c = model_conv(a1); for (int i = 0; i < c->n; i++) if (!strcmp(c->msgs[i].text, a2) && c->msgs[i].mine) okx = 1; }     /* a message of mine (right side) */
                else if (!strcmp(what, "msg")) { Conv *c = model_conv(a1); for (int i = 0; i < c->n; i++) if (!strcmp(c->msgs[i].text, a2)) okx = 1; }
                if (!okx) SDL_Delay(20);
            }
            if (!okx) { fprintf(stderr, "EXPECT FAILED: %s %s %s (screen=%s state=%s nf=%d)\n", what, a1, a2, app_top() ? app_top()->name : "-", M.state, M.nf); rc = 1; }
        }
        else if (!strcmp(line, "ota")) {                 /* ota check | ota install | ota wait STATE (max 20 s) */
            if (arg && !strcmp(arg, "check")) ota_check(0);
            else if (arg && !strcmp(arg, "quiet")) ota_check(1);       /* the start-up check */
            else if (arg && !strcmp(arg, "install")) ota_install();
            else if (arg && !strncmp(arg, "wait ", 5)) {
                static const char *nm[] = { "idle", "checking", "uptodate", "available", "downloading", "ready", "error" }; int okw = 0;
                for (int t = 0; t < 20000 && !okw; t += 20) { pump_ipc(); okw = !strcmp(nm[O.state], arg + 5); if (!okw) SDL_Delay(20); }
                if (!okw) { fprintf(stderr, "OTA WAIT FAILED: %s (state=%d err=%s)\n", arg + 5, O.state, O.err); rc = 1; }
            }
        }
        else if (!strcmp(line, "shot")) {
            char out[500]; snprintf(out, sizeof out, "%s/%s.bmp", outdir, arg ? arg : "shot"); pump_ipc(); app_draw(back);
            if (gfx_save_bmp(back, out)) { fprintf(stderr, "cannot write %s\n", out); rc = 1; } else printf("wrote %s\n", out);
        } else { fprintf(stderr, "unknown script command '%s'\n", line); rc = 1; }
        pump_ipc();
    }
    fclose(f); return rc;
}

int main(int argc, char **argv) {
    const char *assets = getenv("MC_ASSETS"); char fp[400]; snprintf(fp, sizeof fp, "%s", assets ? assets : ".");
    const char *script = NULL, *outdir = "."; for (int i = 1; i + 1 < argc; i++) { if (!strcmp(argv[i], "--script")) script = argv[i + 1]; if (!strcmp(argv[i], "--out")) outdir = argv[i + 1]; }
    if (SDL_Init(SDL_INIT_VIDEO) < 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    atexit(SDL_Quit);
    if (ui_init(fp)) { fprintf(stderr, "cannot load fonts from %s (need fonts/ or fonts.dat)\n", fp); return 1; }
    model_init(); ota_init(); ipc_init(getenv("MIYCHAT_SOCK")); app_route();
    if (script) return run_script(script, outdir);
    if (cfg_get_int("autoupdate", 1)) ota_check(1);             /* quiet check at start-up; Settings shows NEW! */

    SDL_Surface *back = new_surface(), *screen = SDL_SetVideoMode(SCR_W, SCR_H, 32, SDL_SWSURFACE);
    if (!screen) { fprintf(stderr, "video: %s\n", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    const char *r = getenv("MC_ROTATE"); int rot = r && !strcmp(r, "180");
    int rep_key = 0; Uint32 rep_at = 0, last_tick = 0; int extra = 3;
    while (app_running()) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) app_quit();
            else if (e.type == SDL_KEYDOWN) {
                int b = map_key(e.key.keysym.sym); if (!b) continue;
                app_key(b);
                if (b >= B_UP) { rep_key = b; rep_at = SDL_GetTicks() + 350; }
            } else if (e.type == SDL_KEYUP) { if (map_key(e.key.keysym.sym) == rep_key) rep_key = 0; }
            else if (e.type == SDL_VIDEOEXPOSE) extra = 3;
        }
        Uint32 now = SDL_GetTicks();
        if (rep_key && now >= rep_at) { app_key(rep_key); rep_at = now + 70; }
        pump_ipc();
        if (now - last_tick > 5000) { last_tick = now; app_dirty(); }                  /* refresh "last seen" texts */
        if (app_take_dirty() || extra) { app_draw(back); gfx_present(screen, back, rot); if (extra) extra--; }
        SDL_Delay(16);
    }
    return app_exit_code;
}
