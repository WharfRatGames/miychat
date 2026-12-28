/* small animation helpers shared by the trade scene and the bank scenes */
#ifndef ANIM_H
#define ANIM_H
#include "gfx.h"
typedef float F32;
static inline F32 an_cl(F32 v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static inline F32 an_lerp(F32 a, F32 b, F32 t) { return a + (b - a) * t; }
static inline F32 an_ease(F32 t) { return t < .5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t); }
static inline F32 an_sin(F32 x) {                                              /* no libm: a parabola good enough for wobbles */
    const F32 pi = 3.14159265f; while (x > pi) x -= 2 * pi; while (x < -pi) x += 2 * pi;
    F32 y = 1.27323954f * x - 0.405284735f * x * (x < 0 ? -x : x); return .225f * (y * (y < 0 ? -y : y) - y) + y;
}
static inline F32 an_rnd(int n) { unsigned v = (unsigned)n * 2654435761u + 40503u; v ^= v >> 15; v *= 2246822519u; v ^= v >> 13; return (v & 0xffff) / 65536.f; }
static inline void an_sparkle(SDL_Surface *s, int x, int y, int r, uint32_t c) { gfx_rect(s, x - r, y - 1, 2 * r + 2, 2, c); gfx_rect(s, x - 1, y - r, 2, 2 * r + 2, c); }
static inline int an_isqrt(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
static inline void an_disc(SDL_Surface *s, int cx, int cy, int r, uint32_t c, int alpha) {
    for (int dy = -r; dy <= r; dy += 4) { int hw = an_isqrt(r * r - dy * dy) / 4 * 4; if (hw > 0) gfx_rect_alpha(s, cx - hw, cy + dy, hw * 2, 4, c, alpha); }
}
#endif
