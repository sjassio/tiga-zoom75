#include "extras.h"
#include "stats.h"

/* Daily goal: a ring that fills up to the number of keys you aim for, and the
 * number of days in a row it was reached (stats.c). Past the goal it goes round once
 * more in orange. The goal is your own daily average, or the number chosen on the
 * settings page; only that number has a streak. After a miss the longest streak so
 * far stands next to the new one, as the number to beat. */

#define RING_X  84
#define RING_Y  96
#define RING_R  60           /* outer radius */
#define RING_IN 49           /* inner radius */

/* Is this place in the ring in the filled part? Clockwise from the top; (ex, ey)
 * is the direction of its end, at deg degrees. */
static int filled(int dx, int dy, int deg, int ex, int ey)
{
    if (deg >= 360) return 1;
    if (deg <= 0) return 0;
    int past_end = dx * ey - dy * ex;                    /* < 0: beyond the end, going round */
    return deg <= 180 ? dx >= 0 && past_end >= 0 : dx >= 0 || past_end >= 0;
}

/* A second lap, over the full ring, for what is past the goal. */
#define LAP_COLOR 0xFBC2             /* orange, as the flame */

/* How far round, for one percentage; lap = the first one is full. */
typedef struct { int deg, ex, ey, lap; } Fill;
static Fill fill_of(int pct)
{
    Fill f = { .lap = pct > 100 };
    f.deg = (pct > 200 ? 100 : f.lap ? pct - 100 : pct) * 360 / 100;
    f.ex = GfxSinQ12(f.deg);
    f.ey = -GfxCosQ12(f.deg);
    return f;
}
static int zone(const Fill *f, int dx, int dy)           /* 0 empty, 1 filled, 2 second lap */
{
    return f->lap + filled(dx, dy, f->deg, f->ex, f->ey);
}

/* was = the pct that is on the screen: only the piece that differs is painted;
 * < 0 = paint all of it. */
static void ring(GfxFb *fb, int was, int pct, GfxColor ink, GfxColor dim, GfxColor bg)
{
    const Fill now = fill_of(pct), old = fill_of(was < 0 ? 0 : was);
    const GfxColor color[3] = { dim, ink, LAP_COLOR };
    for (int dy = -RING_R; dy <= RING_R; dy++) {
        for (int dx = -RING_R; dx <= RING_R; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 >= RING_R * RING_R || d2 <= (RING_IN - 1) * (RING_IN - 1)) continue;
            int in = zone(&now, dx, dy);
            if (was >= 0 && in == zone(&old, dx, dy)) continue;
            /* soften both edges: distance to the edge in quarters of a pixel */
            int q = 4, a = (RING_R * RING_R - d2) * 2 / RING_R;
            int b = (d2 - (RING_IN - 1) * (RING_IN - 1)) * 2 / RING_IN;
            if (a < q) q = a;
            if (b < q) q = b;
            GfxPixel(fb, RING_X + dx, RING_Y + dy, blend565(color[in], bg, q, 4));
        }
    }
}

u32 goal_pct(u32 keys)
{
    u32 pct = keys / (stats_goal() / 100u);
    return pct > 999u ? 999u : pct;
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

#define TEXT_X 172           /* the right half */
#define COUNT_Y (stats_goal_fixed() ? 46 : 70)   /* lower without a streak below it */
#define COUNT_H 28           /* up to the line below it */

static void draw_pct(GfxFb *fb, u32 pct, GfxColor ink)
{
    const GfxFont *mf = &font_montserrat_24;
    char t[8]; int n = u2s(t, pct);
    t[n++] = '%'; t[n] = 0;
    text_center(fb, mf, RING_X - RING_R, 2 * RING_R, RING_Y - mf->line_height / 2, t, ink);
}

static void draw_count(GfxFb *fb, u32 today, GfxColor ink)
{
    char t[16];
    fmt_num(t, today);
    GfxDrawText(fb, &font_montserrat_24, TEXT_X, COUNT_Y, t, ink);
}

/* Painting the whole page takes the display too long to do on every key, so a
 * key repaints the count only, and the ring and the percentage when they change. */
static void goal_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static u32 s_goal, s_streak, s_best, s_today;
    static int s_pct;
    static u8  s_was_edit, s_fixed;
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    GfxColor dim = blend565(ink, bg, 1, 2), track = blend565(ink, bg, 1, 5);
    u32 goal = stats_goal(), today = g_stats.today, streak = stats_streak(), best = stats_streak_best();
    int pct = (int)goal_pct(today), fixed = stats_goal_fixed();

    if (!full && !s_edit && !s_was_edit && goal == s_goal && streak == s_streak
        && best == s_best && fixed == s_fixed) {
        if (today != s_today) {
            GfxFillRect(fb, TEXT_X, COUNT_Y, LCD_W - PAGE_SIDE - TEXT_X, COUNT_H, bg);
            draw_count(fb, today, ink);
        }
        if (pct != s_pct) {
            ring(fb, s_pct, pct, ink, track, bg);
            GfxFillRect(fb, RING_X - 36, RING_Y - mf->line_height / 2, 72, mf->line_height, bg);
            draw_pct(fb, (u32)pct, ink);
        }
        s_today = today; s_pct = pct;
        return;
    }
    s_goal = goal; s_streak = streak; s_best = best; s_today = today; s_pct = pct; s_was_edit = s_edit;
    s_fixed = (u8)fixed;

    GfxFbClear(fb, bg);
    GfxDrawText(fb, sf, PAGE_SIDE, 6, "DAILY GOAL", ink);
    const char *hint = s_edit ? HINT_SIDES " change   Space  done" : "Fn+Enter  change";
    int hw = hint_width(hint);
    draw_hint(fb, LCD_W - PAGE_SIDE - hw, hw, 6, hint, dim);

    ring(fb, -1, pct, ink, track, bg);
    draw_pct(fb, (u32)pct, ink);

    if (s_edit) { draw_edit(fb, TEXT_X, ink, bg, dim); return; }
    draw_count(fb, today, ink);
    char t[32]; int n;
    t[0] = 'o'; t[1] = 'f'; t[2] = ' ';
    n = 3 + fmt_num(t + 3, goal);
    for (const char *p = fixed ? " target" : " average"; *p; ) t[n++] = *p++;
    t[n] = 0;
    GfxDrawText(fb, sf, TEXT_X, COUNT_Y + COUNT_H, t, dim);
    if (!fixed) return;

    n = u2s(t, streak);
    for (const char *p = " day"; *p; ) t[n++] = *p++;
    t[n] = 0;
    GfxDrawText(fb, mf, TEXT_X, 104, t, ink);
    GfxDrawText(fb, sf, TEXT_X, 132, "streak", dim);
    if (best <= streak) return;                      /* this one is the longest */
    n = 0;
    for (const char *p = "best "; *p; ) t[n++] = *p++;
    n += u2s(t + n, best);
    t[n] = 0;
    GfxDrawText(fb, sf, TEXT_X + GfxTextWidth(sf, "streak") + 14, 132, t, dim);
}

#define FRAME_MS 33u

static int goal_tick(u32 now)
{
    static u32 shown, last_ms;
    static u8 was;
    editing();                                       /* closes it when it is time */
    s_tick_ms = now;
    if (!s_edit && !was && now - last_ms < FRAME_MS) return 0;
    u32 k = g_stats.today * 31u + stats_goal() * 7u + (u32)stats_goal_fixed() + stats_streak() * 65537u
          + stats_streak_best() * 257u;
    if (k == shown && s_edit == was) return 0;
    shown = k; was = s_edit; last_ms = now;
    return 1;
}

const ExtraPage page_goal = { .name = "Daily goal", .draw = goal_draw, .tick = goal_tick,
                              .key = goal_key, .held = goal_arrow, .enter = goal_enter };
