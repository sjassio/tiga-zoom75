#include "extras.h"
#include "stats.h"

/* Combo: every typing key adds one, a pause of 3 seconds ends it. The count
 * fills the screen, jumps on every key and throws confetti; at 25, 50, 100 and
 * every 100 after that a word takes over in front of a turning sunburst. */

#define COMBO_GAP_MS 3000u
#define FRAME_MS     33u
#define WOW_MS       900u
#define BAR_H        6
#define BAR_Y        (LCD_H - BAR_H - 6)
#define BAR_X        PAGE_SIDE
#define BAR_W        (LCD_W - 2 * PAGE_SIDE)
#define NUM_Y        18              /* the band the number moves in */
#define NUM_H        124
#define BITS         48              /* pieces of confetti */

static const GfxColor PARTY[6] = { 0xF9A6, 0xFC80, 0xFEA0, 0x4F0A, 0x3DFF, 0xC39F };

static u32 s_count, s_last, s_last_ms;    /* s_last = length of the last combo */
static u32 s_shown = 0xFFFFFFFFu, s_frame_ms;
static u32 s_wow_ms, s_wow_at;            /* s_wow_at = the milestone; 0 = none */
static int s_hop;                         /* px the number is off its place */
typedef struct { s16 x, y, vx, vy; u8 size, life; GfxColor c; } Bit;   /* 1/8 px */
static Bit s_bits[BITS];
static struct { s16 x, y; u8 size; } s_was[BITS];

static int rnd(int n) { return (rand() & 0x7FFF) % n; }

static void combo_expire(u32 now)
{
    if (s_count && now - s_last_ms >= COMBO_GAP_MS) { s_last = s_count; s_count = 0; s_wow_at = 0; }
}

static void burst(int n)
{
    for (int i = 0; i < BITS && n; i++) {
        Bit *b = &s_bits[i];
        if (b->life) continue;
        b->x = (s16)((40 + rnd(LCD_W - 80)) * 8);
        b->y = (s16)((60 + rnd(50)) * 8);
        b->vx = (s16)(rnd(81) - 40);
        b->vy = (s16)(-30 - rnd(40));
        b->size = (u8)(3 + rnd(5));
        b->life = 40;
        b->c = PARTY[rnd(6)];
        n--;
    }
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
    burst(s_count >= 100u ? 7 : s_count >= 50u ? 5 : s_count >= 25u ? 3 : s_count >= 10u ? 1 : 0);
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
    draw_type_rle(&moved, t, c, bg);
}

/* Milestone: a sunburst and a word, both in this milestone's colour. */
static void wow(GfxFb *fb, u32 el)
{
    static const char *const WORD[] = { "NICE", "SUPER", "WOW", "MEGA", "INSANE", "UNREAL" };
    u32 k = s_wow_at < 50u ? 0u : s_wow_at < 100u ? 1u : 1u + s_wow_at / 100u;
    GfxColor c = PARTY[k % 6u], rays = blend565(0, c, 1, 4);
    if (k > 5u) k = 2u + (k - 2u) % 4u;
    GfxFillRect(fb, 0, 0, LCD_W, LCD_H, c);        /* clipped: a thin edge stays free */
    int turn = (int)(el / 25u);
    for (int a = 0; a < 360; a += 36) {
        int p = (a + turn) % 360, q = (a + turn + 18) % 360;
        GfxDrawTriangle(fb, &(GfxTriangle){
            .x0 = LCD_W / 2, .y0 = LCD_H / 2,
            .x1 = LCD_W / 2 + (GfxCosQ12(p) * 200 >> 12), .y1 = LCD_H / 2 + (GfxSinQ12(p) * 200 >> 12),
            .x2 = LCD_W / 2 + (GfxCosQ12(q) * 200 >> 12), .y2 = LCD_H / 2 + (GfxSinQ12(q) * 200 >> 12),
            .fill = 1, .color = rays });
    }
    draw_type_rle(fb, WORD[k], 0x0000, c);
    char t[8]; t[u2s(t, s_wow_at)] = 0;
    text_center(fb, &font_montserrat_24, 0, LCD_W, LCD_H - 32, t, 0x0000);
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
    if (full) {
        GfxFbClear(fb, bg);
    } else {
        for (int i = 0; i < BITS; i++)
            if (s_was[i].size) GfxFillRect(fb, s_was[i].x, s_was[i].y, s_was[i].size, s_was[i].size, bg);
        if (s_count != s_shown || s_hop != hop_shown) GfxFillRect(fb, 0, NUM_Y, LCD_W, NUM_H, bg);
    }
    s_shown = s_count; hop_shown = s_hop;

    GfxClip saved = GfxFbPushClip(fb, (GfxBoundingBox){
        PAGE_EDGE, PAGE_EDGE, LCD_W - 2 * PAGE_EDGE, BAR_Y - PAGE_EDGE });
    for (int i = 0; i < BITS; i++) {
        Bit *b = &s_bits[i];
        s_was[i].size = b->life ? b->size : 0;
        if (!b->life) continue;
        s_was[i].x = (s16)(b->x / 8); s_was[i].y = (s16)(b->y / 8);
        GfxFillRect(fb, s_was[i].x, s_was[i].y, b->size, b->size, b->c);
    }
    GfxFbPopClip(fb, saved);
    number(fb, s_count, s_hop, c, bg);            /* in front, so it stays readable */

    /* time left before the combo ends */
    u32 el = now - s_last_ms;
    int w = el >= COMBO_GAP_MS ? 0 : (int)((COMBO_GAP_MS - el) * BAR_W / COMBO_GAP_MS);
    GfxFillRect(fb, BAR_X, BAR_Y, w, BAR_H, c);
    GfxFillRect(fb, BAR_X + w, BAR_Y, BAR_W - w, BAR_H, bg);
}

static int combo_tick(u32 now)
{
    combo_expire(now);
    if (!s_count) {
        for (int i = 0; i < BITS; i++) s_bits[i].life = 0;
        return s_shown != 0u;
    }
    if (now - s_frame_ms < FRAME_MS) return 0;
    s_frame_ms = now;
    if (s_count == s_shown) s_hop = s_hop * 2 / 3;       /* fall back into place */
    for (int i = 0; i < BITS; i++) {
        Bit *b = &s_bits[i];
        if (!b->life) continue;
        b->x = (s16)(b->x + b->vx); b->y = (s16)(b->y + b->vy);
        b->vy = (s16)(b->vy + 5);
        b->life--;
        if (b->y > LCD_H * 8 || b->x < 0 || b->x > LCD_W * 8) b->life = 0;
    }
    return 1;
}

const ExtraPage page_combo = { .draw = combo_draw, .tick = combo_tick, .typed = combo_typed };
