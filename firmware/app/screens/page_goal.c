#include "extras.h"
#include "stats.h"

/* Daily goal: a ring that fills up to the number of keys you aim for, and the
 * number of days in a row it was reached (stats.c). The goal is your own daily average, or
 * the number chosen on the settings page. */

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

/* Fn+Enter lets the arrows change the target, until Space, Esc, a letter, 20
 * seconds without a key, or another page. Not without it: this page stays up
 * while you work, and then the arrows belong to the computer. */
#define EDIT_IDLE_MS 20000u
static u8  s_edit;
static u32 s_edit_ms, s_tick_ms;

static int editing(void)
{
    u32 now = fr_millis();
    if (now - s_edit_ms >= EDIT_IDLE_MS || now - s_tick_ms > 500u) s_edit = 0;
    return s_edit;
}

static void goal_enter(void)
{
    s_edit = !editing();
    s_edit_ms = s_tick_ms = fr_millis();
}

static void goal_arrow(u8 code)
{
    if (!editing()) return;
    if (code == HID_UP || code == HID_RIGHT)       stats_goal_step(+1);
    else if (code == HID_DOWN || code == HID_LEFT) stats_goal_step(-1);
    else return;
    s_edit_ms = fr_millis();
}

static void goal_key(u8 code)
{
    if (code == HID_ESC || hid_is_ok(code) || hid_is_text(code)) s_edit = 0;
    else goal_arrow(code);
}

/* The right half while the target is being changed. */
static void draw_edit(GfxFb *fb, int x, GfxColor ink, GfxColor bg, GfxColor dim)
{
    const GfxFont *sf = &font_montserrat_14, *f = &font_montserrat_regular_24;
    const int w = LCD_W - PAGE_SIDE - x, y = 66, h = 34;
    char t[32]; int n = 0;
    int automatic = g_stats.goal == 0u;

    GfxDrawText(fb, sf, x, y - 22, "Keys a day", dim);
    GfxFillRect(fb, x, y, w, h, ink);
    draw_arrow(fb, x + 4, y + h / 2 - 4, HINT_LEFT[0], bg);
    draw_arrow(fb, x + w - 13, y + h / 2 - 4, HINT_RIGHT[0], bg);
    if (automatic) for (const char *p = "Auto"; *p; ) t[n++] = *p++;
    else n = fmt_num(t, stats_goal());
    t[n] = 0;
    text_center(fb, f, x, w, y + (h - f->line_height) / 2, t, bg);
    if (automatic) {
        n = 0;
        for (const char *p = "average "; *p; ) t[n++] = *p++;
        fmt_num(t + n, stats_goal());
        GfxDrawText(fb, sf, x, y + h + 6, t, dim);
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
    const char *hint = s_edit ? HINT_SIDES " change   Space  done" : "Fn+Enter  change";
    int hw = hint_width(hint);
    draw_hint(fb, LCD_W - PAGE_SIDE - hw, hw, 6, hint, dim);

    ring(fb, pct, ink, blend565(ink, bg, 1, 5), bg);
    n = u2s(t, pct); t[n++] = '%'; t[n] = 0;
    text_center(fb, mf, RING_X - RING_R, 2 * RING_R, RING_Y - mf->line_height / 2, t, ink);

    const int x = 172;
    if (s_edit) { draw_edit(fb, x, ink, bg, dim); return; }
    fmt_num(t, today);
    GfxDrawText(fb, mf, x, 46, t, ink);
    t[0] = 'o'; t[1] = 'f'; t[2] = ' ';
    n = 3 + fmt_num(t + 3, goal);
    for (const char *p = " target"; *p; ) t[n++] = *p++;
    t[n] = 0;
    GfxDrawText(fb, sf, x, 74, t, dim);

    u32 streak = stats_streak();
    n = u2s(t, streak);
    for (const char *p = " day"; *p; ) t[n++] = *p++;
    t[n] = 0;
    GfxDrawText(fb, mf, x, 104, t, ink);
    GfxDrawText(fb, sf, x, 132, "streak", dim);
}

static int goal_tick(u32 now)
{
    static u32 shown, last_ms;
    static u8 was;
    editing();                                       /* closes it when it is time */
    s_tick_ms = now;
    if (!s_edit && !was && now - last_ms < 250u) return 0;   /* a burst of keys: one redraw */
    u32 k = g_stats.today * 31u + stats_goal() * 7u + (g_stats.goal == 0u) + stats_streak() * 65537u;
    if (k == shown && s_edit == was) return 0;
    shown = k; was = s_edit; last_ms = now;
    return 1;
}

const ExtraPage page_goal = { .name = "Daily goal", .draw = goal_draw, .tick = goal_tick,
                              .key = goal_key, .held = goal_arrow, .enter = goal_enter };
