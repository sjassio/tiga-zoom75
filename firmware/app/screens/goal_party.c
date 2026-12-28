#include "extras.h"
#include "stats.h"

/* The daily goal is reached: a burning flame takes the screen for a minute, with
 * how far past the goal you are and the streak next to it. Both keep counting.
 * screen_neon.c decides when it is up. */

#define FRAME_MS 33u
#define GROW_MS  700u
#define FLAME_X  14                     /* the box that is repainted every frame */
#define FLAME_Y  6
#define FLAME_W  136
#define FLAME_H  (LCD_H - 2 * FLAME_Y)
#define BASE     (FLAME_H - 4)          /* the foot of the flame, in the box */
#define TEXT_X   158

/* Half the width of a tongue, 0 (foot) to 32 (tip), in 1/255 of its widest. */
static const u8 SHAPE[33] = { 0, 113, 156, 185, 207, 224, 236, 245, 251, 255, 252, 245, 236, 227, 217, 207, 195, 184, 172, 159, 147, 134, 121, 108, 94, 81, 68, 55, 43, 31, 19, 9, 0 };

typedef struct {
    s16 x, half, tall;                  /* off the middle, half its width, height in pixels */
    s16 sway, speed, phase;             /* pixels at the tip, degrees per second, degrees */
} Tongue;

/* From the outside in. The colours differ enough on any background. */
#define RED    GFX_RGB_(226, 52, 24)
#define ORANGE GFX_RGB_(255, 120, 16)
#define YELLOW GFX_RGB_(255, 190, 32)
#define PALE   GFX_RGB_(255, 240, 176)
#define GFX_RGB_(r, g, b) (GfxColor)(((r) >> 3) << 11 | ((g) >> 2) << 5 | (b) >> 3)

static const struct { GfxColor c; Tongue t[3]; } LAYER[] = {
    { RED,    { {   0, 54, 146, 13, 210,   0 }, { -29, 25,  98,  9, 270,  80 }, {  30, 24, 112, 10, 240, 200 } } },
    { ORANGE, { {   0, 43, 116, 11, 230,  30 }, { -21, 19,  76,  8, 290, 130 }, {  22, 18,  86,  8, 260, 250 } } },
    { YELLOW, { {   0, 30,  82,  8, 260,  70 }, {  12, 13,  58,  6, 310, 300 }, {   0,  0,   0,  0,   0,   0 } } },
    { PALE,   { {   0, 17,  46,  5, 300, 110 }, {   0,  0,   0,  0,   0,   0 }, {   0,  0,   0,  0,   0,   0 } } },
};

static int wave(u32 ms, int speed, int phase)      /* -4096..4096 */
{
    return GfxSinQ12((int)((ms % 360000u) * (u32)speed / 1000u % 360u) + phase % 360);
}

/* Colour a run of the row, x in 1/16 pixel, with soft ends. */
static void run(u16 *row, int x0, int x1, GfxColor c)
{
    if (x0 < 0) x0 = 0;
    if (x1 > FLAME_W * 16 - 1) x1 = FLAME_W * 16 - 1;
    if (x1 <= x0) return;
    int a = x0 >> 4, b = x1 >> 4;
    if (a == b) { row[a] = blend565(c, row[a], x1 - x0, 16); return; }
    row[a] = blend565(c, row[a], 16 - (x0 & 15), 16);
    for (int x = a + 1; x < b; x++) row[x] = c;
    row[b] = blend565(c, row[b], x1 & 15, 16);
}

static void tongue(u16 *row, int up, const Tongue *k, u32 ms, int grown, GfxColor c)
{
    if (!k->half) return;
    int tall = k->tall * (4096 + wave(ms, k->speed * 2 + 37, k->phase) / 16) / 4096 * grown / 256;
    if (tall < 8 || up >= tall) return;
    int t = up * 32 * 256 / tall, i = t >> 8, f = t & 255;      /* 0..32, 8 bits after the point */
    int w = (SHAPE[i] * (256 - f) + SHAPE[i + 1] * f) >> 8;
    int half = w * k->half * 16 / 255 * (128 + grown / 2) / 256;
    /* the tip swings most, and a wave runs up the flame */
    int lean = wave(ms, k->speed, k->phase - up * 2) * k->sway / 256 * i / 32 * i / 32;
    int x = (FLAME_W / 2 + k->x) * 16 + lean;
    run(row, x - half, x + half, c);
}

/* Sparks that come off the top and fade on the way up. */
#define SPARKS 7
static void sparks(u16 *row, int y, u32 ms, GfxColor bg)
{
    for (int i = 0; i < SPARKS; i++) {
        u32 life = 1300u + (u32)i * 170u, at = (ms + (u32)i * 611u) % life;
        u32 turn = (ms + (u32)i * 611u) / life;
        int p = (int)(at * 256u / life);                        /* 0..255 of its way */
        int sy = BASE - 70 - i * 5 - p * (80 - i * 5) / 256, r = p < 110 ? 2 : 1;
        if (y < sy - r || y > sy + r) continue;
        int side = (int)((turn * 53u + (u32)i * 29u) % 84u) - 42;
        int sx = FLAME_W / 2 + side + wave(ms, 200, i * 77) / 1024;
        GfxColor c = blend565(i & 1 ? YELLOW : ORANGE, bg, 256 - p, 256);
        int in = (y == sy - r || y == sy + r) && r > 1 ? r - 1 : r;
        run(row, (sx - in) * 16, (sx + in + 1) * 16, c);
    }
}

static void flame(GfxFb *fb, u32 ms, int grown, GfxColor bg)
{
    static u16 row[FLAME_W];
    for (int y = 0; y < FLAME_H; y++) {
        for (int x = 0; x < FLAME_W; x++) row[x] = bg;
        if (grown > 200) sparks(row, y, ms, bg);
        int up = BASE - y;
        if (up >= 0)
            for (u32 l = 0; l < sizeof LAYER / sizeof LAYER[0]; l++)
                for (int k = 0; k < 3; k++) tongue(row, up, &LAYER[l].t[k], ms, grown, LAYER[l].c);
        GfxBlitImage(fb, FLAME_X, FLAME_Y + y, FLAME_W, 1, row);   /* whole rows: no flicker */
    }
}

static u32 s_start_ms, s_frame_ms;

void party_start(void) { s_start_ms = fr_millis(); }

int party_tick(u32 now)
{
    if (now - s_frame_ms < FRAME_MS) return 0;
    s_frame_ms = now;
    return 1;
}

int party_over(u32 now) { return now - s_start_ms >= PARTY_MS; }

void party_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static u32 s_today;
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24, *bf = &font_montserrat_64_bold;
    GfxColor dim = blend565(ink, bg, 1, 2);
    u32 el = fr_millis() - s_start_ms, today = g_stats.today;
    char t[32]; int n;

    if (full) {
        GfxDrawText(fb, sf, TEXT_X, 22, "GOAL REACHED", ink);
        n = u2s(t, stats_streak());
        for (const char *p = " day streak"; *p; ) t[n++] = *p++;
        t[n] = 0;
        GfxDrawText(fb, sf, TEXT_X, 136, t, dim);
    }
    if (full || today != s_today) {
        s_today = today;
        GfxFillRect(fb, TEXT_X, 44, LCD_W - PAGE_EDGE - TEXT_X, 88, bg);
        t[u2s(t, goal_pct(today))] = 0;
        int y = 46 - (bf->baseline - 50);
        GfxDrawText(fb, bf, TEXT_X - 2, y, t, ink);
        GfxDrawText(fb, mf, TEXT_X + GfxTextWidth(bf, t), y + bf->baseline - mf->baseline, "%", ink);
        fmt_num(t, today);
        GfxDrawText(fb, mf, TEXT_X, 103, t, ink);
        GfxDrawText(fb, sf, TEXT_X + GfxTextWidth(mf, t) + 6, 103 + mf->baseline - sf->baseline, "keys", dim);
    }

    u32 left = el < PARTY_MS ? PARTY_MS - el : 0u;
    u32 g = el < GROW_MS ? el : left < GROW_MS ? left : GROW_MS;
    g = GROW_MS - g;                                            /* fast, then slower */
    flame(fb, el, 256 - (int)(g * g / (GROW_MS * GROW_MS / 256u)), bg);
}
