#include "extras.h"
#include "stats.h"

/* The daily goal is reached: a burning flame takes the screen until Esc, with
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

/* The flame is drawn, not simulated: three layers, each made of tongues that sway on
 * their own. Every row is put together in memory first, with soft edges, and
 * then sent to the screen in one go, so nothing flickers. */
#define BASE (FLAME_H - 4)              /* the row of the foot */
#define BOWL 34                         /* the lowest rows stay inside a round bottom */

/* Half the width of a tongue in 1/255 of its widest, 0 (foot) to 32 (tip). */
static const u8 SHAPE[33] = {
    0, 113, 156, 185, 207, 224, 236, 245, 251, 255, 252, 245, 236, 227, 217, 207, 195,
    184, 172, 159, 147, 134, 121, 108, 94, 81, 68, 55, 43, 31, 19, 9, 0 };

typedef struct {
    s16 x, half, tall;                  /* off the middle, half its width, height: pixels */
    s16 sway, speed, phase;             /* pixels at the tip, degrees a second, degrees */
} Tongue;

#define LAYERS  3
#define TONGUES 3
static const struct { GfxColor foot, tip; Tongue t[TONGUES]; } LAYER[LAYERS] = {
    { RGB(255, 104, 10), RGB(214, 24, 34), {
        { 0, 53, 150, 26, 150, 0 }, { -28, 25, 88, 14, 170, 80 }, { 30, 23, 102, 16, 160, 190 } } },
    { RGB(255, 186, 30), RGB(255, 96, 8), {
        { 0, 36, 104, 20, 170, 330 }, { 16, 17, 68, 10, 190, 150 }, { 0 } } },
    { RGB(255, 250, 220), RGB(255, 206, 60), {
        { 0, 20, 58, 11, 190, 300 }, { 0 }, { 0 } } },
};

/* Colour a run of the row, x in 1/16 pixel, with soft ends. */
static void run(GfxColor *row, int x0, int x1, GfxColor c)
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

/* Sparks that come off the top and fade on the way up. */
#define SPARKS 6
static void sparks(GfxColor *row, int y, u32 ms, GfxColor bg)
{
    for (int i = 0; i < SPARKS; i++) {
        u32 life = 1300u + (u32)i * 170u, t = ms + (u32)i * 611u;
        int p = (int)(t % life * 256u / life);                  /* 0..255 of its way */
        int r = p < 110 ? 2 : 1, dy = y - (BASE - 70 - i * 5 - p * (80 - i * 5) / 256);
        if (dy < -r || dy > r) continue;
        int side = (int)((t / life * 53u + (u32)i * 29u) % 84u) - 42;
        int x = FLAME_W / 2 + side + GfxSinQ12((int)(ms / 5u % 360u) + i * 77) / 1024;
        int in = r > 1 && (dy == r || dy == -r) ? r - 1 : r;
        run(row, (x - in) * 16, (x + in + 1) * 16,
            blend565(i & 1 ? RGB(255, 190, 32) : RGB(255, 120, 16), bg, 256 - p, 256));
    }
}

/* grown: 0 (nothing) to 256 (full size). */
static void flame(GfxFb *fb, u32 ms, int grown, GfxColor bg)
{
    static GfxColor row[FLAME_W];
    int tall[LAYERS][TONGUES], turn[LAYERS][TONGUES];           /* the same for every row */
    u32 loop = ms % 360000u;            /* every sway fits in this a whole number of times */
    for (int l = 0; l < LAYERS; l++)
        for (int k = 0; k < TONGUES; k++) {
            const Tongue *t = &LAYER[l].t[k];
            int breath = GfxSinQ12((int)(loop * (u32)(t->speed * 2 + 37) / 1000u % 360u) + t->phase);
            tall[l][k] = t->tall * (4096 + breath / 16) / 4096 * grown / 256;
            turn[l][k] = (int)(loop * (u32)t->speed / 1000u % 360u) + t->phase;
        }

    for (int y = 0; y < FLAME_H; y++) {
        for (int x = 0; x < FLAME_W; x++) row[x] = bg;
        if (grown > 200) sparks(row, y, ms, bg);
        int up = BASE - y;                                      /* rows above the foot */
        int bowl = FLAME_W * 8;
        if (up < BOWL) {
            int d = (BOWL - up) * 9 / BOWL;                     /* SHAPE starts with a quarter round */
            int f = (BOWL - up) * 9 * 256 / BOWL - d * 256;
            bowl = d < 9 ? ((SHAPE[9 - d] * (256 - f) + SHAPE[8 - d] * f) >> 8) * 58 * 16 / 255 : 0;
        }
        for (int l = 0; up >= 0 && l < LAYERS; l++) {
            if (up >= tall[l][0] && up >= tall[l][1] && up >= tall[l][2]) continue;
            int m = up * 256 / LAYER[l].t[0].tall;
            GfxColor c = blend565(LAYER[l].tip, LAYER[l].foot, m > 256 ? 256 : m, 256);
            for (int k = 0; k < TONGUES; k++) {
                const Tongue *t = &LAYER[l].t[k];
                if (tall[l][k] < 8 || up >= tall[l][k]) continue;
                int h = up * 32 * 256 / tall[l][k], i = h >> 8, f = h & 255;
                int w = (SHAPE[i] * (256 - f) + SHAPE[i + 1] * f) >> 8;
                int half = w * t->half * 16 / 255 * (128 + grown / 2) / 256;
                /* the tip swings most, and a wave runs up the flame */
                int lean = GfxSinQ12(turn[l][k] - up * 3 / 2) * t->sway / 256 * i / 32 * i / 32;
                int x0 = t->x * 16 + lean - half, x1 = t->x * 16 + lean + half;
                if (x0 < -bowl) x0 = -bowl;
                if (x1 > bowl)  x1 = bowl;
                run(row, FLAME_W * 8 + x0, FLAME_W * 8 + x1, c);
            }
        }
        GfxBlitImage(fb, FLAME_X, FLAME_Y + y, FLAME_W, 1, row);
    }
}

static u32 s_start_ms, s_frame_ms;
static u32 s_keys, s_pct, s_streak;     /* what it shows; kept when a new day starts at 0 */

static u8 s_fixed;                      /* a goal you chose has a streak, your average has none */

void party_start(void)
{
    s_start_ms = fr_millis();
    s_fixed = (u8)stats_goal_fixed();
}

int party_tick(u32 now)
{
    if (now - s_frame_ms < FRAME_MS) return 0;
    s_frame_ms = now;
    return 1;
}

void party_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24, *bf = &font_montserrat_64_bold;
    GfxColor dim = blend565(ink, bg, 1, 2);
    u32 el = fr_millis() - s_start_ms, was = s_keys, was_pct = s_pct, was_streak = s_streak;
    if (g_stats.today >= stats_goal()) {
        s_keys = g_stats.today;
        s_pct = goal_pct(s_keys);
        s_streak = stats_streak();
    }
    char t[32]; int n;
    const int dy = s_fixed ? 0 : 11;                            /* centred without the last line */

    if (full) GfxDrawText(fb, sf, TEXT_X, 22 + dy, "GOAL REACHED", ink);
    if (s_fixed && (full || s_streak != was_streak)) {
        GfxFillRect(fb, TEXT_X, 136, LCD_W - PAGE_EDGE - TEXT_X, LCD_H - PAGE_EDGE - 136, bg);
        n = u2s(t, s_streak);
        for (const char *p = " day streak"; *p; ) t[n++] = *p++;
        t[n] = 0;
        GfxDrawText(fb, sf, TEXT_X, 136, t, dim);
    }
    if (full || s_keys != was || s_pct != was_pct) {
        GfxFillRect(fb, TEXT_X - 2, 44 + dy, LCD_W - PAGE_EDGE - TEXT_X + 2, 88, bg);
        t[u2s(t, s_pct)] = 0;
        int y = 46 + dy - (bf->baseline - 50);
        GfxDrawText(fb, bf, TEXT_X - 2, y, t, ink);
        int px = TEXT_X + GfxTextWidth(bf, t);
        const GfxFont *pf = px + GfxTextWidth(mf, "%") > LCD_W - PAGE_EDGE ? sf : mf;   /* 444, 888 */
        GfxDrawText(fb, pf, px, y + bf->baseline - pf->baseline, "%", ink);
        fmt_num(t, s_keys);
        GfxDrawText(fb, mf, TEXT_X, 103 + dy, t, ink);
        GfxDrawText(fb, sf, TEXT_X + GfxTextWidth(mf, t) + 6, 103 + dy + mf->baseline - sf->baseline, "keys", dim);
    }

    u32 g = el < GROW_MS ? GROW_MS - el : 0u;                   /* fast, then slower */
    flame(fb, el, 256 - (int)(g * g / (GROW_MS * GROW_MS / 256u)), bg);
}
