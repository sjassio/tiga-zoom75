#include "extras.h"
#include "stats.h"

/* The daily goal is reached: a burning flame takes the screen for a minute, with
 * how far past the goal you are and the streak next to it. Both keep counting.
 * screen_neon.c decides when it is up. */

#define FRAME_MS 33u
#define GROW_MS  700u
#define RGB(r, g, b) (GfxColor)((r) >> 3 << 11 | (g) >> 2 << 5 | (b) >> 3)

#define FLAME_X  14                     /* the box that is repainted every frame */
#define FLAME_Y  6
#define FLAME_W  136
#define FLAME_H  (LCD_H - 2 * FLAME_Y)
#define TEXT_X   155

/* The fire is worked out on a grid of 2 x 2 pixels and smoothed on the way to
 * the screen. Every place has a heat, 0 to 255: how far it is inside the shape of a
 * flame, pushed about by noise that streams upwards. The heat picks the colour. */
#define GW (FLAME_W / 2 + 1)
#define GH (FLAME_H / 2 + 1)
#define FOOT (GH - 5)                   /* the row of the foot of the flame */
#define TALL 72                         /* rows from the foot to the tip */

/* Half the width of the flame in 1/255 of its widest, 0 (foot) to 32 (tip). */
static const u8 SHAPE[34] = {
    128, 171, 200, 221, 236, 247, 253, 255, 254, 251, 248, 243, 239, 234, 228, 222, 216,
    209, 202, 194, 186, 178, 170, 161, 152, 143, 133, 124, 114, 103, 93, 82, 71, 71 };

static u8       s_noise[64][64];        /* smooth, repeats in both directions */
static GfxColor s_color[256];           /* heat -> colour, over the background */

static void make_noise(void)
{
    static u8 dot[8][8];
    u32 r = 0x2545F491u;
    for (int i = 0; i < 64; i++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; dot[i >> 3][i & 7] = (u8)(r >> 8); }
    for (int y = 0; y < 64; y++) {
        int j = y >> 3, v = y & 7;
        v = v * v * (24 - 2 * v);                                /* 0..512, eased */
        for (int x = 0; x < 64; x++) {
            int i = x >> 3, u = x & 7;
            u = u * u * (24 - 2 * u);
            int a = dot[j][i] * (512 - u) + dot[j][(i + 1) & 7] * u;
            int b = dot[(j + 1) & 7][i] * (512 - u) + dot[(j + 1) & 7][(i + 1) & 7] * u;
            s_noise[y][x] = (u8)(((a >> 9) * (512 - v) + (b >> 9) * v) >> 9);
        }
    }
}

static int noise(u32 x, u32 y)                                  /* in 1/256; -128..127 */
{
    u32 i = x >> 8 & 63u, j = y >> 8 & 63u, u = x & 255u, v = y & 255u;
    const u8 *a = s_noise[j], *b = s_noise[(j + 1u) & 63u];
    u32 k = (i + 1u) & 63u;
    u32 p = a[i] * (256u - u) + a[k] * u, q = b[i] * (256u - u) + b[k] * u;
    return (int)((p * (256u - v) + q * v) >> 16) - 128;
}

static void make_colors(GfxColor bg)
{
    static const struct { u8 at, r, g, b; } STOP[] = {
        { 0, 0, 0, 0 }, { 26, 150, 14, 20 }, { 70, 226, 44, 16 }, { 120, 255, 112, 8 },
        { 172, 255, 184, 28 }, { 220, 255, 232, 120 }, { 255, 255, 250, 224 } };
    int k = 1;
    for (int h = 0; h < 256; h++) {
        while (h > STOP[k].at) k++;
        int n = h - STOP[k - 1].at, d = STOP[k].at - STOP[k - 1].at;
        if (k == 1) { s_color[h] = blend565(RGB(STOP[1].r, STOP[1].g, STOP[1].b), bg, n, d); continue; }
        int r = STOP[k - 1].r + (STOP[k].r - STOP[k - 1].r) * n / d;
        int g = STOP[k - 1].g + (STOP[k].g - STOP[k - 1].g) * n / d;
        int b = STOP[k - 1].b + (STOP[k].b - STOP[k - 1].b) * n / d;
        s_color[h] = RGB(r, g, b);
    }
}

/* One row of the grid: hot in the middle and low down, and the higher up, the
 * more the noise eats away, which leaves separate licking tongues. */
static void heat_row(u8 *out, int gy, u32 ms, int grown)
{
    int up = FOOT - gy;                                         /* rows above the foot */
    int t = up * 32 * 256 / TALL * 256 / (grown + 1);           /* height, 0..32 in 1/256 */
    int z = t < 0 ? 0 : t >> 4;                                 /* the same, 0..512 */
    for (int gx = 0; gx < GW; gx++) out[gx] = 0;
    if (t < -640 || t >= 32 * 256) return;
    int i = t < 0 ? 0 : t >> 8, f = t < 0 ? 0 : t & 255;
    int w = SHAPE[i] * (256 - f) + SHAPE[i + 1] * f;            /* 0..255 * 256 */
    if (t < 0) w = w / 256 * (256 - t * t / 1700);              /* round at the foot */
    int half = (w >> 8) * 30 * (128 + grown / 2) / 256;         /* in 1/255 column */
    if (half < 60) return;
    int sway = GfxSinQ12((int)(ms / 7u % 360u) - up * 3) * z / 512 * z / 1440;
    int eat = 60 + z * 3 / 8 + z * z / 682;                     /* 60..636 */
    int tip = z > 288 ? (z - 288) * (z - 288) / 146 : 0;        /* nothing reaches the top of the box */
    for (int gx = 0; gx < GW; gx++) {
        int slow = noise((u32)(gx * 70 + 4096), (u32)(gy * 40) + ms * 5u);
        int x = (gx - GW / 2) * 255 + sway + slow * (z + 128) / 48;
        if (x < 0) x = -x;
        if (x >= half) continue;
        int fast = noise((u32)(gx * 210 + slow * 2 + 9000), (u32)(gy * 50) + ms * 8u);
        int q = x * 256 / half, in = 256 - q * q / 256;         /* 0 at the edge, 256 in the middle */
        int n = 110 - slow - fast * 3 / 2;                      /* about 0..256: what is eaten */
        int h = in * (280 - z / 8) / 256 - (n < 0 ? 0 : n) * eat / 256 - tip;
        out[gx] = (u8)(h < 0 ? 0 : h > 255 ? 255 : h);
    }
}

/* Sparks that come off the top and fade on the way up. */
#define SPARKS 6
static void sparks(GfxColor *row, int y, u32 ms, GfxColor bg)
{
    for (int i = 0; i < SPARKS; i++) {
        u32 life = 1500u + (u32)i * 190u, at = (ms + (u32)i * 611u) % life, turn = (ms + (u32)i * 611u) / life;
        int p = (int)(at * 256u / life);                        /* 0..255 of its way */
        int sy = 100 - i * 6 - p * (94 - i * 6) / 256;
        if (y != sy && y != sy + 1) continue;
        int side = (int)((turn * 53u + (u32)i * 29u) % 76u) - 38;
        int sx = FLAME_W / 2 + side + GfxSinQ12((int)(ms / 5u % 360u) + i * 77) / 900;
        GfxColor c = blend565(RGB(255, 176, 48), bg, 256 - p, 256);
        for (int x = sx; x < sx + 2; x++) if (x >= 0 && x < FLAME_W && row[x] == bg) row[x] = c;
    }
}

static void flame(GfxFb *fb, u32 ms, int grown, GfxColor bg)
{
    static u8 heat[2][GW];
    static GfxColor row[FLAME_W];
    static const u8 GRAIN[2][2] = { { 0, 4 }, { 6, 2 } };       /* hides the steps between colours */
    heat_row(heat[0], 0, ms, grown);
    for (int gy = 0; gy < GH - 1; gy++) {
        const u8 *a = heat[gy & 1], *b = heat[(gy + 1) & 1];
        heat_row(heat[(gy + 1) & 1], gy + 1, ms, grown);
        for (int half = 0; half < 2; half++) {
            int y = gy * 2 + half;
            for (int gx = 0; gx < GW - 1; gx++) {
                int l = half ? (a[gx] + b[gx]) / 2 : a[gx];
                int r = half ? (a[gx + 1] + b[gx + 1]) / 2 : a[gx + 1];
                int m = (l + r) / 2;
                if (l > 8) l += GRAIN[half][0];
                if (m > 8) m += GRAIN[half][1];
                row[gx * 2]     = s_color[l > 255 ? 255 : l];
                row[gx * 2 + 1] = s_color[m > 255 ? 255 : m];
            }
            if (grown > 200) sparks(row, y, ms, bg);
            GfxBlitImage(fb, FLAME_X, FLAME_Y + y, FLAME_W, 1, row);   /* whole rows: no flicker */
        }
    }
}

static u32 s_start_ms, s_frame_ms;

void party_start(void) { s_start_ms = fr_millis(); make_noise(); }

int party_tick(u32 now)
{
    if (now - s_frame_ms < FRAME_MS) return 0;
    s_frame_ms = now;
    return 1;
}

int party_over(u32 now) { return now - s_start_ms >= GOAL_SHOW_MS; }

void party_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static u32 s_today;
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24, *bf = &font_montserrat_64_bold;
    GfxColor dim = blend565(ink, bg, 1, 2);
    u32 el = fr_millis() - s_start_ms, today = g_stats.today;
    char t[32]; int n;

    if (full) {
        make_colors(bg);
        GfxDrawText(fb, sf, TEXT_X, 22, "GOAL REACHED", ink);
        n = u2s(t, stats_streak());
        for (const char *p = " day streak"; *p; ) t[n++] = *p++;
        t[n] = 0;
        GfxDrawText(fb, sf, TEXT_X, 136, t, dim);
    }
    if (full || today != s_today) {
        s_today = today;
        GfxFillRect(fb, TEXT_X - 2, 44, LCD_W - PAGE_EDGE - TEXT_X + 2, 88, bg);
        t[u2s(t, goal_pct(today))] = 0;
        int y = 46 - (bf->baseline - 50);
        GfxDrawText(fb, bf, TEXT_X - 2, y, t, ink);
        int px = TEXT_X + GfxTextWidth(bf, t);
        const GfxFont *pf = px + GfxTextWidth(mf, "%") > LCD_W - PAGE_EDGE ? sf : mf;   /* 444, 888 */
        GfxDrawText(fb, pf, px, y + bf->baseline - pf->baseline, "%", ink);
        fmt_num(t, today);
        GfxDrawText(fb, mf, TEXT_X, 103, t, ink);
        GfxDrawText(fb, sf, TEXT_X + GfxTextWidth(mf, t) + 6, 103 + mf->baseline - sf->baseline, "keys", dim);
    }

    u32 left = el < GOAL_SHOW_MS ? GOAL_SHOW_MS - el : 0u;
    u32 g = el < GROW_MS ? el : left < GROW_MS ? left : GROW_MS;
    g = GROW_MS - g;                                            /* fast, then slower */
    flame(fb, el, 256 - (int)(g * g / (GROW_MS * GROW_MS / 256u)), bg);
}
