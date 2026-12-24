#ifndef COLOR_PICK_H
#define COLOR_PICK_H

#include "gfx.h"

/* Colour picker for the settings page, in two steps: a grid of 78 colours,
 * then three bars (colour, strength, light) to fine-tune the one chosen.
 * It works on its own copy of the colours, so nothing changes until the
 * second Fn+Enter and closing it any other way leaves everything as it was. */

void     color_pick_open(int background, GfxColor fg, GfxColor bg);
void     color_pick_move(int dx, int dy);   /* +1 / -1; dy > 0 is down */
void     color_pick_step(int dir);          /* Fn keys: +1 down, -1 up, on into the next column */
int      color_pick_enter(void);            /* 1 = chosen: read it with _value */
int      color_pick_back(void);             /* 1 = close, 0 = went back to the grid */
int      color_pick_is_background(void);
GfxColor color_pick_value(void);
void     color_pick_draw(GfxFb *fb, int x0, int y0, int W, int H, const char *sample);

#endif /* COLOR_PICK_H */
