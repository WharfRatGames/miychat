/* Miychat look: colours, background, title/hint bars and shared widgets (see mockups/retro.html). */
#ifndef UI_H
#define UI_H
#include "gfx.h"

#define C_INK     0x10223a
#define C_WHITE   0xffffff
#define C_PANEL   0xf2faff
#define C_ROWLINE 0xc3dff2
#define C_GREEN   0x58cf48
#define C_GRASS   0x2a9a2f
#define C_BLUE    0x38a8f0
#define C_TITLE   0x1b6fc8
#define C_SUB     0x3a5f80
#define C_RED     0xe2483d
#define C_ONLINE  0x58e03a
#define C_OFFLINE 0x9aa7b4

#define TITLE_H 40
#define HINTS_H 36

typedef struct { Font *s16, *s16b, *s20, *s20b, *s24b; } Fonts;
extern Fonts F;
int ui_init(const char *fonts_path);

void ui_background(SDL_Surface *s);
void ui_title(SDL_Surface *s, const char *left, const char *right);
/* spec: "A|Open;X|Add friend;Y|Settings;Menu|Exit" */
void ui_hints(SDL_Surface *s, const char *spec);
void ui_list_frame(SDL_Surface *s, int x, int y, int w, int h);
void ui_badge(SDL_Surface *s, int right_x, int y, const char *text);
int ui_tick(SDL_Surface *s, int x, int y, int dbl, uint32_t rgb);
void ui_dot(SDL_Surface *s, int x, int y, int online);

/* demo screens drawn with mock data (real screens arrive in step 3.3) */
void scr_friends_demo(SDL_Surface *s);
void scr_chat_demo(SDL_Surface *s);
#endif
