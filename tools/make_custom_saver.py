#!/usr/bin/env python3
"""Turn a logo (PNG) into a screensaver for `make CUSTOM_SAVER=folder`.

  python3 tools/make_custom_saver.py logo.png OUTPUT_FOLDER

install.sh runs this when there is a custom-saver folder with a logo.png in it. The
README says what the picture must look like ("Your own logo as screensaver").
Writes OUTPUT_FOLDER/logo.c. Needs Pillow.
"""
import sys
from pathlib import Path

from PIL import Image

LCD_W, LCD_H = 320, 172

CODE = r"""/* Made by tools/make_custom_saver.py: a logo that fades in, stays and fades out. */
#include "extras.h"
#include "gfx_shapes.h"

#define W %(w)d
#define H %(h)d
#define COLOURS %(n)d
#define HAS_BACK %(has_back)d     /* the logo brings its own background colour */
#define BACK 0x%(back)04X

static const u16 COLOUR[COLOURS] = {
%(colour)s
};
static const u8 ALPHA[COLOURS] = {
%(alpha)s
};
static const u8 PIXELS[W * H] = {
%(pixels)s
};

#define FRAME_MS 33u
#define FADE     30               /* frames */
#define STAY     300
#define GONE     20
#define END      (FADE + STAY + FADE + GONE)

static int s_t, s_level;          /* s_level: 0 (gone) .. FADE (all there) */
static u32 s_ms;

static int level(int t)
{
    if (t < FADE) return t;
    if (t < FADE + STAY) return FADE;
    t -= FADE + STAY;
    return t < FADE ? FADE - t : 0;
}

static GfxColor back(GfxColor bg) { return HAS_BACK ? BACK : bg; }

static void start(void) { s_t = 0; s_level = 0; s_ms = fr_millis(); }

static int tick(void)
{
    u32 now = fr_millis();
    if (now - s_ms < FRAME_MS) return 0;
    s_ms = now;
    int was = s_level;
    if (++s_t >= END) s_t = 0;
    s_level = level(s_t);
    return s_level != was;
}

static void draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static u16 mix[COLOURS];
    (void)ink; (void)full;                       /* it covers its own old picture */
    bg = back(bg);
    for (int i = 0; i < COLOURS; i++) mix[i] = blend565(COLOUR[i], bg, ALPHA[i] * s_level, 255 * FADE);
    int x = (LCD_W - W) / 2, y = (LCD_H - H) / 2, w = W, h = H, sx = 0, sy = 0;
    if (!GfxFbClipRectSrc(fb, &x, &y, &w, &h, &sx, &sy)) return;
    for (int r = 0; r < h; r++) {
        const u8 *src = PIXELS + (sy + r) * W + sx;
        u16 *dst = &fb->pixels[(y + r) * fb->width + x];
        for (int k = 0; k < w; k++) dst[k] = mix[src[k]];
    }
}

const CustomSaver custom_saver = { "Logo", back, start, tick, draw };
"""


def rgb565(r, g, b):
    return round(r * 31 / 255) << 11 | round(g * 63 / 255) << 5 | round(b * 31 / 255)


def rows(values, per_row=24):
    return "\n".join("    " + ",".join(map(str, values[i:i + per_row])) + ","
                     for i in range(0, len(values), per_row))


def main(source, out):
    try:
        image = Image.open(source, formats=["PNG"])
        image = image.convert("RGBA")
    except (OSError, ValueError, Image.DecompressionBombError) as e:
        sys.exit(f"{source} is not a PNG that can be read: {e}")
    if image.getchannel("A").getextrema()[1] == 0:
        sys.exit(f"{source} is completely transparent: there is nothing to show")
    before = image.size
    if image.width > LCD_W or image.height > LCD_H:
        k = min(LCD_W / image.width, LCD_H / image.height)
        # "RGBa": without this the hidden colour of transparent pixels shows at the edges
        image = image.convert("RGBa").resize(
            (max(1, round(image.width * k)), max(1, round(image.height * k))), Image.LANCZOS).convert("RGBA")
    w, h = image.size
    corners = {image.getpixel(p) for p in ((0, 0), (w - 1, 0), (0, h - 1), (w - 1, h - 1))}
    corner = corners.pop()
    has_back = not corners and corner[3] == 255

    small = image.quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    palette = small.getpalette("RGBA")
    pixels = list(small.tobytes())
    n = max(pixels) + 1
    colours = [tuple(palette[i * 4:i * 4 + 4]) for i in range(n)]
    if has_back:                     # exactly the colour around it, or its box would show
        i = pixels[0]
        colours[i] = corner
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "logo.c").write_text(CODE % {
        "w": w, "h": h, "n": n, "has_back": has_back, "back": rgb565(*corner[:3]) if has_back else 0,
        "colour": rows([rgb565(*c[:3]) for c in colours], 16), "alpha": rows([c[3] for c in colours]),
        "pixels": rows(pixels)})
    size = f"{w} x {h}" + (f", made smaller from {before[0]} x {before[1]}" if before != (w, h) else "")
    print(f"Logo: {size}, {'its own background colour' if has_back else 'on the background colour of the settings'}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
