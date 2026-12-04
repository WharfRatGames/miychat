/* Quick replies, add friend, settings (filled in next). */
#include "app.h"
static void draw_stub(SDL_Surface *s) { ui_background(s); ui_title(s, "Coming next", ""); ui_hints(s, "B|Back"); }
static void key_stub(int b) { if (b == B_B) app_pop(); }
const Screen scr_quick = { "quick", NULL, draw_stub, key_stub, NULL };
const Screen scr_addfriend = { "addfriend", NULL, draw_stub, key_stub, NULL };
const Screen scr_settings = { "settings", NULL, draw_stub, key_stub, NULL };
