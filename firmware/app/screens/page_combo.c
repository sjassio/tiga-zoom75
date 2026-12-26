#include "extras.h"
#include "screen_type.h"          /* g_type_char: the key as the type screen shows it */
#include "stats.h"

/* Combo: every typing key adds one, a pause of 3 seconds ends it. The key
 * shows big, in a hotter colour and with more sparks as the combo grows. */

#define COMBO_GAP_MS 3000u
#define BAR_Y        164

static u32 s_count, s_last, s_last_ms;    /* s_last = length of the last combo */
static u32 s_shown;
static int s_bar_shown;

static void combo_expire(u32 now)
{
    if (s_count && now - s_last_ms >= COMBO_GAP_MS) { s_last = s_count; s_count = 0; }
}

static void combo_typed(u32 t_ms)
{
    combo_expire(t_ms);
    s_last_ms = t_ms;
    s_count++;
    u32 b = s_count > 0xFFFFu ? 0xFFFFu : s_count;
    if (b > g_stats.combo_best) g_stats.combo_best = (u16)b;
}

static int far_from(GfxColor a, GfxColor b)       /* readable on top of each other? */
{
    int r = (a >> 11) - (b >> 11), g = ((a >> 5 & 63) - (b >> 5 & 63)) / 2, l = (a & 31) - (b & 31);
    return r * r + g * g + l * l > 200;
}

static GfxColor heat(u32 n, GfxColor ink, GfxColor bg)
{
    static const GfxColor RAINBOW[6] = { 0xF9A6, 0xFC80, 0xFEA0, 0x4F0A, 0x3DFF, 0xC39F };
    GfxColor c = ink;
    if (n >= 200u)      c = RAINBOW[n % 6u];
    else if (n >= 100u) c = 0xF9A6;               /* red */
    else if (n >= 50u)  c = 0xFC80;               /* orange */
    else if (n >= 25u)  c = 0xFEA0;               /* yellow */
    return far_from(c, bg) ? c : ink;
}

static void combo_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    GfxColor dim = blend565(ink, bg, 1, 2);
    char t[24]; int n;

    if (full || s_count != s_shown) {
        s_shown = s_count;
        s_bar_shown = -1;
        GfxFbClear(fb, bg);
        if (!s_count) {
            GfxDrawText(fb, sf, PAGE_SIDE, 6, "COMBO", ink);
            n = 0;
            for (const char *p = "Best "; *p; ) t[n++] = *p++;
            fmt_num(t + n, g_stats.combo_best);
            GfxDrawText(fb, sf, LCD_W - PAGE_SIDE - GfxTextWidth(sf, t), 6, t, ink);
            int w = big_num((GfxFb *)0, 0, 0, s_last, ink);
            big_num(fb, (LCD_W - w) / 2, (LCD_H - font_montserrat_64_bold.line_height) / 2,
                    s_last, ink);
            text_center(fb, sf, 0, LCD_W, LCD_H - sf->line_height - 4,
                        s_last ? "last combo" : "keep typing", dim);
            return;
        }
        GfxColor c = heat(s_count, ink, bg);
        int sparks = s_count < 25u ? 0 : s_count > 250u ? 50 : (int)(s_count / 5u);
        for (int i = 0; i < sparks; i++) {        /* behind the key, below the count */
            int sz = 2 + (rand() & 3);
            GfxFillRect(fb, (rand() & 0x7FFF) % (LCD_W - 6), 34 + (rand() & 0x7FFF) % 122, sz, sz, c);
        }
        draw_type_rle(fb, g_type_char, c, bg);
        t[0] = 'x'; n = 1 + u2s(t + 1, s_count); t[n] = 0;
        GfxDrawText(fb, mf, LCD_W - PAGE_SIDE - GfxTextWidth(mf, t), 4, t, c);
    }
    if (!s_count) return;
    /* time left before the combo ends */
    u32 el = fr_millis() - s_last_ms;
    int w = el >= COMBO_GAP_MS ? 0 : (int)((COMBO_GAP_MS - el) * LCD_W / COMBO_GAP_MS);
    if (w == s_bar_shown) return;
    s_bar_shown = w;
    GfxFillRect(fb, 0, BAR_Y, w, 4, ink);
    GfxFillRect(fb, w, BAR_Y, LCD_W - w, 4, bg);
}

static int combo_tick(u32 now)
{
    static u32 bar_ms;
    combo_expire(now);
    if (s_count != s_shown) return 1;
    if (s_count && now - bar_ms >= 100u) { bar_ms = now; return 1; }
    return 0;
}

const ExtraPage page_combo = { .draw = combo_draw, .tick = combo_tick, .typed = combo_typed };
