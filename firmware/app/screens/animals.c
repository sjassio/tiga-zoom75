#include "animal_art.h"

/* The animals and the scenery around them, all facing right. The drawings are
 * made beforehand by tools/gen_animals.py; here they are only copied. */

static void put(GfxFb *fb, int x, int y, int n, GfxColor c)
{
    if (x < fb->clip.x0) { n -= fb->clip.x0 - x; x = fb->clip.x0; }
    if (x + n > fb->clip.x1) n = fb->clip.x1 - x;
    if (n > 0) GfxFillSpan(&fb->pixels[y * LCD_W + x], n, c);
}

static Box draw(GfxFb *fb, int animal, int pose, int frame, int x, int ground,
                const GfxColor *one, GfxColor bg)
{
    const AnimalPose *p = &ANIMAL_POSES[animal][pose];
    const u16 *pal = ANIMAL_PALETTE[animal];
    Box b = { x + p->left, ground - p->h, p->w, p->h };
    if (!p->frames) return b;
    const u8 *d = ANIMAL_DATA + ANIMAL_FRAMES[p->first + frame % p->frames];
    for (int y = b.y; y < ground; y++) {
        int seen = y >= fb->clip.y0 && y < fb->clip.y1;
        int px = b.x;
        for (u32 op; (op = *d++) != 0u; ) {
            int n = (int)(op & 0x3Fu);
            if (op < 0x40u) { px += n; continue; }
            GfxColor c;
            if (op < 0x80u)      c = pal[*d++];
            else if (op < 0xC0u) { c = pal[n]; n = 1; }
            else {                                  /* a soft edge */
                c = blend565(one ? *one : pal[*d], bg, n, 64);
                d++;
                if (seen) put(fb, px, y, 1, c);
                px++;
                continue;
            }
            if (seen) put(fb, px, y, n, one ? *one : c);
            px += n;
        }
    }
    return b;
}

int animal_has(int animal, int pose) { return ANIMAL_POSES[animal][pose].frames != 0; }

Box animal_draw(GfxFb *fb, int animal, int pose, int frame, int x, int ground, GfxColor bg)
{
    return draw(fb, animal, pose, frame, x, ground, (const GfxColor *)0, bg);
}

Box animal_draw_plain(GfxFb *fb, int animal, int pose, int frame, int x, int ground,
                      GfxColor c, GfxColor bg)
{
    return draw(fb, animal, pose, frame, x, ground, &c, bg);
}
