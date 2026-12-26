#include "extras.h"
#include "stats.h"

/* Daily goal: a ring that fills up to the number of keys you aim for, and the
 * number of days in a row it was reached (stats.c). Left / Right change it. */

#define RING_X  84
#define RING_Y  96
#define RING_R  60           /* outer radius */
#define RING_IN 49           /* inner radius */

/* Clockwise from the top, pct of the way round in ink, the rest dim. */
static void ring(GfxFb *fb, u32 pct, GfxColor ink, GfxColor dim, GfxColor bg)
{
    int deg = (int)(pct * 360u / 100u);
    int ex = GfxSinQ12(deg), ey = -GfxCosQ12(deg);       /* end of the filled part */
    for (int dy = -RING_R; dy <= RING_R; dy++) {
        for (int dx = -RING_R; dx <= RING_R; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 >= RING_R * RING_R || d2 <= (RING_IN - 1) * (RING_IN - 1)) continue;
            int past_end = dx * ey - dy * ex;            /* < 0: beyond the end, going round */
            int in;
            if (deg >= 360) in = 1;
            else if (deg <= 180) in = deg > 0 && dx >= 0 && past_end >= 0;
            else in = dx >= 0 || past_end >= 0;
            if (deg > 0 && deg <= 180 && dx < 0) in = 0;
            /* soften both edges: distance to the edge in quarters of a pixel */
            int q = 4, a = (RING_R * RING_R - d2) * 2 / RING_R;
            int b = (d2 - (RING_IN - 1) * (RING_IN - 1)) * 2 / RING_IN;
            if (a < q) q = a;
            if (b < q) q = b;
            GfxPixel(fb, RING_X + dx, RING_Y + dy, blend565(in ? ink : dim, bg, q, 4));
        }
    }
}

static void goal_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    (void)full;
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    GfxColor dim = blend565(ink, bg, 1, 2);
    u32 goal = stats_goal(), today = g_stats.today;
    u32 pct = today >= goal ? 100u : today / (goal / 100u);
    char t[32]; int n;

    GfxFbClear(fb, bg);
    GfxDrawText(fb, sf, PAGE_SIDE, 6, "DAILY GOAL", ink);
    static const char HINT[] = "< >  change";
    GfxDrawText(fb, sf, LCD_W - PAGE_SIDE - GfxTextWidth(sf, HINT), 6, HINT, dim);

    ring(fb, pct, ink, blend565(ink, bg, 1, 5), bg);
    n = u2s(t, pct); t[n++] = '%'; t[n] = 0;
    text_center(fb, mf, RING_X - RING_R, 2 * RING_R, RING_Y - mf->line_height / 2, t, ink);

    const int x = 172;
    fmt_num(t, today);
    GfxDrawText(fb, mf, x, 46, t, ink);
    t[0] = 'o'; t[1] = 'f'; t[2] = ' ';
    n = 3 + fmt_num(t + 3, goal);
    for (const char *p = " keys"; *p; ) t[n++] = *p++;
    t[n] = 0;
    GfxDrawText(fb, sf, x, 74, t, dim);

    u32 streak = stats_streak();
    n = u2s(t, streak);
    for (const char *p = streak == 1u ? " day" : " days"; *p; ) t[n++] = *p++;
    t[n] = 0;
    GfxDrawText(fb, mf, x, 104, t, ink);
    GfxDrawText(fb, sf, x, 132, "in a row", dim);
}

static int goal_tick(u32 now)
{
    static u32 shown, last_ms;
    if (now - last_ms < 250u) return 0;              /* a burst of keys: one redraw */
    u32 k = g_stats.today * 31u + stats_goal() * 7u + stats_streak() * 65537u;
    if (k == shown) return 0;
    shown = k; last_ms = now;
    return 1;
}

static void goal_key(u8 code)
{
    if (code == 0x50) stats_goal_step(-1);           /* Left */
    else if (code == 0x4F) stats_goal_step(+1);      /* Right */
}

const ExtraPage page_goal = { .draw = goal_draw, .tick = goal_tick, .key = goal_key };
