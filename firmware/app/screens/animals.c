#include "animal_art.h"

/* The animals and the scenery around them, all facing right. The drawings are
 * made beforehand by tools/gen_animals.py; here they are only copied. */

Box animal_box(int animal, int pose, int x, int ground)
{
    const AnimalPose *p = &ANIMAL_POSES[animal][pose];
    return (Box){ x + p->left, ground - p->h, p->w, p->h };
}

static void put(GfxFb *fb, int x, int y, int n, GfxColor c)
{
    if (x < fb->clip.x0) { n -= fb->clip.x0 - x; x = fb->clip.x0; }
    if (x + n > fb->clip.x1) n = fb->clip.x1 - x;
    if (n > 0) GfxFillSpan(&fb->pixels[y * LCD_W + x], n, c);
}

static Box draw(GfxFb *fb, int animal, int pose, int frame, int x, int ground,
                const GfxColor *one)
{
    const AnimalPose *p = &ANIMAL_POSES[animal][pose];
    const u16 *pal = ANIMAL_PALETTE[animal];
    Box b = animal_box(animal, pose, x, ground);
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
            else {                                  /* a soft edge, over what is there */
                c = one ? *one : pal[*d];
                d++;
                if (seen && px >= fb->clip.x0 && px < fb->clip.x1) {
                    u16 *under = &fb->pixels[y * LCD_W + px];
                    *under = blend565(c, *under, n, 64);
                }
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

Box animal_draw(GfxFb *fb, int animal, int pose, int frame, int x, int ground)
{
    return draw(fb, animal, pose, frame, x, ground, (const GfxColor *)0);
}

Box animal_draw_plain(GfxFb *fb, int animal, int pose, int frame, int x, int ground,
                      GfxColor c)
{
    return draw(fb, animal, pose, frame, x, ground, &c);
}
