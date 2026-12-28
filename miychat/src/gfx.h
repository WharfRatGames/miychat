/* Miychat renderer: software drawing on an SDL 1.2 surface, 640x480, 0xRRGGBB colours. */
#ifndef GFX_H
#define GFX_H
#include <SDL.h>
#include <stdint.h>

#define SCR_W 640
#define SCR_H 480

typedef struct Font Font;

void fonts_reset(void);
int  fonts_load(const char *path);                    /* fonts.dat from tools/genfonts.py; 0 = ok */
Font *font_get(int size, int weight);                 /* NULL if that size/weight isn't in the file */
int  font_height(const Font *f);
int  text_width(const Font *f, const char *utf8);
void text_draw(SDL_Surface *s, const Font *f, int x, int y, const char *utf8, uint32_t rgb);   /* y = top of the line */
void gfx_selband(int y0, int y1);                    /* text drawn with its top in [y0,y1) is recoloured for a dark blue selected row; (0,0) = off */
void text_draw_shadow(SDL_Surface *s, const Font *f, int x, int y, const char *utf8, uint32_t rgb, uint32_t shadow);
const char *app_screen_name(void);
void text_check(const char *what, const char *text);
int  text_wrap(const Font *f, const char *text, int max_w, char lines[][256], int max_lines);   /* returns line count */

void gfx_rect(SDL_Surface *s, int x, int y, int w, int h, uint32_t rgb);
void gfx_rect_alpha(SDL_Surface *s, int x, int y, int w, int h, uint32_t rgb, int alpha255);
/* chunky pixel box: border px thick, optional hard drop shadow */
void gfx_box(SDL_Surface *s, int x, int y, int w, int h, int border, uint32_t border_rgb, uint32_t fill_rgb, int shadow);
void gfx_present(SDL_Surface *screen, SDL_Surface *back, int rotate180);
int  gfx_save_bmp(SDL_Surface *s, const char *path);
#endif
