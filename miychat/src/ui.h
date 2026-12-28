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
#define C_SELBAR  0x1f6fd0                           /* the selector: dark blue, white text on it */
#define C_TITLE   0x1b6fc8
#define C_SUB     0x3a5f80
#define C_RED     0xe2483d
#define C_ONLINE  0x58e03a
#define C_OFFLINE 0x9aa7b4

#define TITLE_H 40
#define HINTS_H 40
#define BAR_H 48                                      /* action bar (row of D-pad selectable buttons) above the hint bar */
#define BAR_Y (SCR_H - HINTS_H - 6 - BAR_H)

typedef struct { Font *s16, *s16b, *s20, *s20b, *s24b; } Fonts;
extern Fonts F;
int ui_init(const char *assets_dir);                 /* loads the font chosen in Settings (config "font=", default Share Tech Mono) */
int ui_font_count(void);
const char *ui_font_name(int i);                      /* file name stem, e.g. "Jersey10" */
const char *ui_font_label(int i);                     /* what Settings shows, e.g. "Jersey 10" */
int ui_font_current(void);
int ui_set_font(int i);                               /* switch now and remember it; 0 = ok */

void ui_background(SDL_Surface *s);
void ui_title(SDL_Surface *s, const char *left, const char *right);
void ui_title_dot(SDL_Surface *s, const char *left, const char *right);   /* leaves room for a status light left of the right text */
void ui_title_bat(SDL_Surface *s, const char *left, const char *right);   /* + battery icon and % left of the right text */
/* spec: "A|Open;X|Add friend;Y|Settings;Menu|Exit" */
void ui_hints(SDL_Surface *s, const char *spec);
void ui_charge_tick(void);                                          /* the charging pop-up and icon: call it all the time */
int ui_charge_close(void);
void ui_charge_draw(SDL_Surface *s);
/* labels like "Quick reply|Quick" (the short form is used when the full one does not fit); tags[i] = small badge text or NULL; sel -1 = bar not focused */
void ui_actionbar(SDL_Surface *s, const char *const *labels, const char *const *tags, int n, int sel);
void ui_list_frame(SDL_Surface *s, int x, int y, int w, int h);
void ui_badge(SDL_Surface *s, int right_x, int y, const char *text);
void ui_marquee(SDL_Surface *s, const Font *f, int x, int y, int w, const char *text, uint32_t color);   /* text that scrolls sideways if it is wider than w (selected rows) */
void ui_fit(const Font *f, const char *in, int max_w, char *out, int cap);   /* shorten with .. to fit */
void ui_text_fit(SDL_Surface *s, const Font *f, int x, int y, int max_w, const char *t, uint32_t c);   /* squeezes the letters before it cuts */
int ui_tick(SDL_Surface *s, int x, int y, int dbl, uint32_t rgb);
void ui_arrow(SDL_Surface *s, int cx, int cy, int up, int on);      /* scroll arrow */
void ui_avatar(SDL_Surface *s, int x, int y, int size, int icon, int bg, const char *name);   /* a profile picture in a dark frame (sizes 30, 54, 78 and 102 show the 24 pixel pictures without uneven pixels); icon 0 shows the first letter of name */
int ui_avatar_count(void);
const char *ui_avatar_name(int i);                    /* 1-20: "Handheld", "Cartridge", ... */
void ui_dot(SDL_Surface *s, int x, int y, int state);          /* round status light, 20x20: 0 offline red, 1 online green, 2 idle yellow */

void ui_sound(const char *name, int start, int secs, const char *key);          /* snd.c: plays NAME.wav from second start on if the setting key is on, returns at once */
int ui_sound_busy(void);                                         /* 1 = one of them is still playing */
#endif
