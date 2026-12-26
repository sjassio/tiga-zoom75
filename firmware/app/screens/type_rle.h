#ifndef TYPE_RLE_H
#define TYPE_RLE_H

#include "fr_types.h"

/* Typing-screen glyphs, pre-rendered at final size and run-length encoded by
 * tools/gen_type_rle.py. See that script for the row encoding. */
typedef struct {
    u32 off;        /* offset of the glyph's first row in the set's data */
    u8  w, h;       /* size in pixels; w == 0 means "not in this set"   */
    s8  xo, yo;     /* left edge from the pen, top edge from the baseline */
    u8  adv;        /* pen advance */
} TypeRleGlyph;

typedef struct {
    const TypeRleGlyph *glyphs;   /* indexed by codepoint - 0x20, 0x20..0x60 */
    const u8           *data;
    u8                  cap;      /* cap height in pixels */
} TypeRleSet;

extern const TypeRleSet type_rle_big;
extern const TypeRleSet type_rle_small;
extern const TypeRleSet type_rle_word;    /* tools/gen_word_rle.py */

#endif
