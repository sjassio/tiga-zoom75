#include "extras.h"
#include "stats.h"

/* Combo: every typing key adds one, a pause of 2 seconds ends it. The count
 * fills the screen and jumps on every key, and every key turns the light rays
 * behind it a little, brighter as the combo grows. At 25, 50, 100 and every 100
 * after that a word takes over the screen. */

#define COMBO_GAP_MS 2000u
#define FRAME_MS     33u
#define WOW_MS       900u
#define BAR_H        6
#define BAR_Y        (LCD_H - BAR_H - 6)
#define BAR_X        PAGE_SIDE
#define BAR_W        (LCD_W - 2 * PAGE_SIDE)

static const GfxColor PARTY[6] = { 0xF9A6, 0xFC80, 0xFEA0, 0x4F0A, 0x3DFF, 0xC39F };

static u32 s_count, s_last, s_last_ms;    /* s_last = length of the last combo */
static u32 s_shown = 0xFFFFFFFFu, s_frame_ms;
static u32 s_wow_ms, s_wow_at;            /* s_wow_at = the milestone; 0 = none */
static int s_hop;                         /* px the number is off its place */

static void combo_expire(u32 now)
{
    if (s_count && now - s_last_ms >= COMBO_GAP_MS) { s_last = s_count; s_count = 0; s_wow_at = 0; }
}

static int milestone(u32 n) { return n == 25u || n == 50u || (n && n % 100u == 0u); }

static void combo_typed(u32 t_ms)
{
    combo_expire(t_ms);
    s_last_ms = t_ms;
    s_count++;
    u32 b = s_count > 0xFFFFu ? 0xFFFFu : s_count;
    if (b > g_stats.combo_best) g_stats.combo_best = (u16)b;
    s_hop = s_count >= 100u ? 18 : s_count >= 25u ? 14 : 8;
    if (milestone(s_count)) { s_wow_at = s_count; s_wow_ms = t_ms; }
}

static int far_from(GfxColor a, GfxColor b)       /* readable on top of each other? */
{
    int r = (a >> 11) - (b >> 11), g = ((a >> 5 & 63) - (b >> 5 & 63)) / 2, l = (a & 31) - (b & 31);
    return r * r + g * g + l * l > 200;
}

static GfxColor heat(u32 n, GfxColor ink, GfxColor bg)
{
    GfxColor c = ink;
    if (n >= 100u)      c = PARTY[n / 5u % 6u];   /* all of them */
    else if (n >= 50u)  c = PARTY[0];
    else if (n >= 25u)  c = PARTY[1];
    else if (n >= 10u)  c = PARTY[2];
    return far_from(c, bg) ? c : ink;
}

static void number(GfxFb *fb, u32 v, int up, GfxColor c, GfxColor bg)
{
    char t[12];
    if (v > 9999u) {                              /* too wide for the big letters */
        int w = big_num((GfxFb *)0, 0, 0, v, c);
        big_num(fb, (LCD_W - w) / 2, (LCD_H - font_montserrat_64_bold.line_height) / 2 - up, v, c);
        return;
    }
    t[u2s(t, v)] = 0;
    GfxFb moved = *fb;                            /* the same picture, "up" rows higher */
    moved.pixels -= (up + 6) * LCD_W;
    if (v > 999u) draw_big_thousands(&moved, v, c, bg);
    else          draw_big_text(&moved, t, c, bg);
}

/* A sunburst from the middle, turned by "turn" degrees. */
static void rays(GfxFb *fb, int turn, GfxColor c)
{
    for (int a = 0; a < 360; a += 36) {
        int p = (a + turn) % 360, q = (a + turn + 18) % 360;
        GfxDrawTriangle(fb, &(GfxTriangle){
            .x0 = LCD_W / 2, .y0 = LCD_H / 2,
            .x1 = LCD_W / 2 + (GfxCosQ12(p) * 200 >> 12), .y1 = LCD_H / 2 + (GfxSinQ12(p) * 200 >> 12),
            .x2 = LCD_W / 2 + (GfxCosQ12(q) * 200 >> 12), .y2 = LCD_H / 2 + (GfxSinQ12(q) * 200 >> 12),
            .fill = 1, .color = c });
    }
}

/* Milestone: a word on a bright sunburst in this milestone's colour. */
static void wow(GfxFb *fb, u32 el)
{
    static const char *const WORD[] = { "NICE", "SUPER", "WOW", "MEGA", "EPIC", "HYPER" };
    u32 k = s_wow_at < 50u ? 0u : s_wow_at < 100u ? 1u : 1u + s_wow_at / 100u;
    GfxColor c = PARTY[k % 6u];
    if (k > 5u) k = 2u + (k - 2u) % 4u;
    GfxFillRect(fb, 0, 0, LCD_W, LCD_H, c);        /* clipped: a thin edge stays free */
    rays(fb, (int)(el / 25u), blend565(0, c, 1, 4));
    draw_word(fb, WORD[k], 0x0000, c);
}

static void combo_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    const GfxFont *sf = &font_montserrat_14;
    static u8 was_wow;
    static int hop_shown;
    u32 now = fr_millis();

    if (s_count && s_wow_at) {
        u32 el = now - s_wow_ms;
        if (el < WOW_MS) { wow(fb, el); was_wow = 1; return; }
        s_wow_at = 0;
    }
    if (was_wow) { was_wow = 0; full = 1; }

    if (!s_count) {
        char t[24]; int n = 0;
        s_shown = 0;
        GfxFbClear(fb, bg);
        GfxDrawText(fb, sf, PAGE_SIDE, 6, "COMBO", ink);
        for (const char *p = "Best "; *p; ) t[n++] = *p++;
        fmt_num(t + n, g_stats.combo_best);
        GfxDrawText(fb, sf, LCD_W - PAGE_SIDE - GfxTextWidth(sf, t), 6, t, ink);
        number(fb, s_last, 0, ink, bg);
        text_center(fb, sf, 0, LCD_W, LCD_H - sf->line_height - 4,
                    s_last ? "last combo" : "keep typing", blend565(ink, bg, 1, 2));
        return;
    }

    GfxColor c = heat(s_count, ink, bg);
    if (s_shown == 0u) full = 1;                  /* the first key after a pause */
    if (full || s_count != s_shown || s_hop != hop_shown) {
        s_shown = s_count; hop_shown = s_hop;
        GfxFbClear(fb, bg);
        int glow = s_count >= 100u ? 4 : s_count >= 50u ? 3 : s_count >= 25u ? 2 : s_count >= 10u ? 1 : 0;
        if (glow) rays(fb, (int)(s_count * 6u % 360u), blend565(c, bg, glow, 12));
        number(fb, s_count, s_hop, c, bg);
    }

    /* time left before the combo ends */
    u32 el = now - s_last_ms;
    int w = el >= COMBO_GAP_MS ? 0 : (int)((COMBO_GAP_MS - el) * BAR_W / COMBO_GAP_MS);
    GfxFillRect(fb, BAR_X, BAR_Y, w, BAR_H, c);
    GfxFillRect(fb, BAR_X + w, BAR_Y, BAR_W - w, BAR_H, bg);
}

static int combo_tick(u32 now)
{
    combo_expire(now);
    if (!s_count) return s_shown != 0u;
    if (now - s_frame_ms < FRAME_MS) return 0;
    s_frame_ms = now;
    if (s_count == s_shown) s_hop /= 3;       /* fall back into place */
    return 1;
}

const ExtraPage page_combo = { .name = "Combo", .draw = combo_draw, .tick = combo_tick, .typed = combo_typed };
