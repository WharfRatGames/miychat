/* Miychat app. 3.2: renderer + screenshot harness with demo screens.
 *   miychat --shots OUTDIR     write BMPs of every demo screen (headless)
 *   miychat                    on-device preview; L/R switch screens, Menu quits */
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name; void (*draw)(SDL_Surface *); } Screen;
static const Screen SCREENS[] = { { "friends", scr_friends_demo }, { "chat", scr_chat_demo } };
#define NSCR ((int)(sizeof SCREENS / sizeof SCREENS[0]))

static SDL_Surface *new_surface(void) {
    return SDL_CreateRGBSurface(SDL_SWSURFACE, SCR_W, SCR_H, 32, 0xff0000, 0x00ff00, 0x0000ff, 0);
}

int main(int argc, char **argv) {
    const char *assets = getenv("MC_ASSETS"); char fp[400];
    snprintf(fp, sizeof fp, "%s/fonts.dat", assets ? assets : ".");
    int shots = argc >= 3 && !strcmp(argv[1], "--shots");
    if (SDL_Init(SDL_INIT_VIDEO) < 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    atexit(SDL_Quit);
    if (ui_init(fp)) { fprintf(stderr, "cannot load fonts from %s\n", fp); return 1; }
    SDL_Surface *back = new_surface();
    if (shots) {
        for (int i = 0; i < NSCR; i++) {
            char out[400]; SCREENS[i].draw(back); snprintf(out, sizeof out, "%s/%02d_%s.bmp", argv[2], i + 1, SCREENS[i].name);
            if (gfx_save_bmp(back, out)) { fprintf(stderr, "cannot write %s\n", out); return 1; }
            printf("wrote %s\n", out);
        }
        return 0;
    }
    SDL_Surface *screen = SDL_SetVideoMode(SCR_W, SCR_H, 32, SDL_SWSURFACE);
    if (!screen) { fprintf(stderr, "video: %s\n", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    const char *r = getenv("MC_ROTATE"); int rot = r && !strcmp(r, "180"), cur = 0, dirty = 3, run = 1;
    while (run) {
        if (dirty) {                                   /* draw BEFORE waiting; a few extra frames cover a multi-page display */
            SCREENS[cur].draw(back); gfx_present(screen, back, rot); dirty--;
            if (dirty) { SDL_Delay(60); continue; }
        }
        SDL_Event e;
        if (!SDL_WaitEvent(&e)) break;
        do {
            if (e.type == SDL_QUIT) run = 0;
            else if (e.type == SDL_KEYDOWN) {
                SDLKey k = e.key.keysym.sym;
                if (k == SDLK_ESCAPE) run = 0;
                else if (k == SDLK_t) { cur = (cur + 1) % NSCR; dirty = 3; }
                else if (k == SDLK_e) { cur = (cur + NSCR - 1) % NSCR; dirty = 3; }
            } else if (e.type == SDL_VIDEOEXPOSE) dirty = 3;
        } while (SDL_PollEvent(&e));
    }
    return 0;
}
