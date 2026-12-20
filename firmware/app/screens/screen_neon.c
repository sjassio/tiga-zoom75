#include "screen_neon.h"
#include "screen_type.h"   /* g_type_char, g_type_flash, TYPE_FLASH_TICKS */
#include "firmware.h"      /* lcd_rtc_get_live, lcd_rtc_live_t */
#include "kbd_event.h"     /* kbd_battery_get, kbd_battery_t   */
#include "gfx_shapes.h"
#include "type_rle.h"

/* Clock screen (landing screen).
 *
 * Clean and legible: a dark background, the date top-left, a battery icon +
 * percentage top-right, and a big solid-white clock in the centre. Typing
 * replaces the time with the key you pressed, which flashes and fades back to
 * the clock — the same local typing echo as the Type screen. No grid, no status
 * icons: just white text. Colours are fixed here for now. */

/* ---- palette (RGB565 via GfxRgb) ------------------------------------- */
#define CLK_BG   GfxRgb(8, 10, 16)       /* near-black background  */
#define CLK_INK  GfxRgb(255, 255, 255)   /* solid white text/icon  */
#define CLK_SIDE 12   /* gap between the screen's side edges and date / battery */

/* Optional message line under the clock. Empty = no line. The host app writes
 * this buffer over BLE (set_text.py) and forces a redraw, so text sent from the
 * Mac shows up on the landing screen straight away. */
char g_clock_msg[64] __attribute__((used)) = "";

/* 0 = 24-hour clock, 1 = 12-hour with AM/PM. Host-pokeable over BLE. */
volatile u8 g_clock_12h __attribute__((used)) = 0;

typedef struct {
    u32 redraw_key;   /* changes when minute/day/battery change */
} NeonState;

/* --- tiny unsigned itoa, returns chars written --- */
static int u2s(char *b, u32 v)
{
    char t[12]; int n = 0, m = 0;
    if (v == 0) { b[0] = '0'; return 1; }
    while (v) { t[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) b[m++] = t[--n];
    return m;
}

/* blend fg->bg: num/den of the way to fg (num=den => full fg) */
static u16 blend565(u16 fg, u16 bg, int num, int den)
{
    int inv = den - num;
    int fr = (fg >> 11) & 0x1F, fg5 = (fg >> 5) & 0x3F, fb = fg & 0x1F;
    int br = (bg >> 11) & 0x1F, bg5 = (bg >> 5) & 0x3F, bb = bg & 0x1F;
    int r = (fr * num + br * inv) / den;
    int g = (fg5 * num + bg5 * inv) / den;
    int b = (fb * num + bb * inv) / den;
    return (u16)((r << 11) | (g << 5) | b);
}


/* ---- typing echo: pre-rendered RLE glyphs ------------------------------
 * meletricks runs from slow external RAM, so nothing is scaled or unpacked on
 * the device. Every key and label is rendered at its final size on the Mac
 * (tools/gen_type_rle.py) and stored as run-length rows; drawing is a copy.
 * The generator guarantees every string fits on screen, so no clipping here. */

static inline const TypeRleGlyph *rle_glyph(const TypeRleSet *set, char ch)
{
    u8 c = (u8)ch;
    if (c < 0x20) return (const TypeRleGlyph *)0;      /* table covers 0x20..0xFF */
    const TypeRleGlyph *g = &set->glyphs[c - 0x20];
    return g->w ? g : (const TypeRleGlyph *)0;
}

/* Ink extent of s in this set: *lo = left edge, returns width; -1 if a glyph
 * is missing from the set. */
static int rle_extent(const TypeRleSet *set, const char *s, int *lo)
{
    int pen = 0, l = 32767, r = -32768;
    for (; *s; s++) {
        const TypeRleGlyph *g = rle_glyph(set, *s);
        if (!g) return -1;
        int a = pen + g->xo, b = a + g->w;
        if (a < l) l = a;
        if (b > r) r = b;
        pen += g->adv;
    }
    if (r <= l) return -1;
    *lo = l;
    return r - l;
}

#define TYPE_PAIR_GAP 44        /* px between a symbol key's two legends */

static void draw_type_rle(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg)
{
    if ((int)fb->width != LCD_W || (int)fb->height < LCD_H) return;

    /* one key = big set; any label (2+ chars) = label set, so every label is
     * the same height. "a b" is a symbol key's two legends: both from the big
     * set, a fixed gap apart. */
    int pair = (s[1] == ' ' && s[2] && !s[3]);
    const TypeRleSet *set = (s[1] && !pair) ? &type_rle_small : &type_rle_big;
    int lo = 0, wd, pair_step = 0;
    char pbuf[3];
    if (pair) {
        const TypeRleGlyph *a = rle_glyph(set, s[0]), *b = rle_glyph(set, s[2]);
        if (!a || !b) return;
        lo = a->xo;
        pair_step = a->xo + a->w + TYPE_PAIR_GAP - b->xo;   /* pen advance a -> b */
        wd = a->w + TYPE_PAIR_GAP + b->w;
        pbuf[0] = s[0]; pbuf[1] = s[2]; pbuf[2] = 0;
        s = pbuf;
    } else {
        wd = rle_extent(set, s, &lo);
    }
    if (wd < 0 || wd > LCD_W) return;

    /* 64-step ramp bg -> fg, shifts only (no divisions) */
    u16 pal[64];
    {
        int fr = (fg >> 11) & 0x1F, fgn = (fg >> 5) & 0x3F, fbl = fg & 0x1F;
        int br = (bg >> 11) & 0x1F, bgn = (bg >> 5) & 0x3F, bbl = bg & 0x1F;
        for (int i = 1; i < 64; i++) {
            int r = br  + (((fr  - br)  * i) >> 6);
            int g = bgn + (((fgn - bgn) * i) >> 6);
            int b = bbl + (((fbl - bbl) * i) >> 6);
            pal[i] = (u16)((r << 11) | (g << 5) | b);
        }
    }

    int base = (LCD_H + set->cap) / 2;               /* baseline y */
    int pen  = (LCD_W - wd) / 2 - lo;
    for (; *s; s++) {
        const TypeRleGlyph *g = rle_glyph(set, *s);
        const u8 *d = set->data + g->off;
        u16 *row = &fb->pixels[(base + g->yo) * LCD_W + pen + g->xo];
        for (int y = g->h; y; y--) {
            u16 *p = row;
            for (;;) {
                u32 op = *d++;
                u32 n = op & 0x3F;
                if (op < 0x40) {                     /* skip / end of row */
                    if (!n) break;
                    p += n;
                } else if (op < 0x80) {              /* solid run */
                    if (n >= 12) { GfxFillSpan(p, (int)n, fg); p += n; }
                    else do { *p++ = (u16)fg; } while (--n);
                } else if (op < 0xC0) {              /* one blended pixel */
                    *p++ = pal[n];
                } else {                             /* blended run */
                    u16 c = pal[*d++ & 0x3F];
                    do { *p++ = c; } while (--n);
                }
            }
            row += LCD_W;
        }
        pen += pair ? pair_step : g->adv;
    }
}

/* ---- reminder page ------------------------------------------------------
 * A second page next to the clock (Fn+PgUp / Fn+PgDn flips between them). It
 * shows one word, which the Mac app renders at full size and uploads as RLE
 * rows (tools/set_reminder.py) together with a time of day. When the
 * display's own clock reaches that time the screen jumps to this page and the
 * word pulses until Esc is pressed. The alarm runs on the keyboard itself, so
 * it fires even when the Mac is asleep or out of range.
 * All of these are written by the host over BLE. */
#define REMIND_RLE_MAX 12288
u8  g_remind_rle[REMIND_RLE_MAX] __attribute__((used));
volatile u16 g_remind_w     __attribute__((used));   /* size of the rendered word; */
volatile u16 g_remind_h     __attribute__((used));   /* 0 = no reminder set        */
volatile u8  g_remind_hour  __attribute__((used));
volatile u8  g_remind_min   __attribute__((used));
volatile u8  g_remind_armed __attribute__((used));   /* 1 = waiting for its time   */
volatile u8  g_remind_now   __attribute__((used));   /* host: show it right away   */

static u8  s_page;            /* 0 = clock, 1 = reminder, 2 = settings */
static u8  s_set_active;      /* settings list has the Fn keys */
static u8  s_set_sel;         /* selected row */
static u8  s_alerting;        /* reminder went off and is not dismissed yet */
static u8  s_pulse;           /* current pulse phase, for redraw-on-change */

int neon_on_reminder_page(void) { return s_page == 1; }

/* ---- easter egg ---------------------------------------------------------
 * Hidden screen: Up Up Down Down Left Right Left Right on the arrow keys
 * (matched in meletricks.c) shows this word full screen until Esc. */
static const char EGG_TEXT[] = "CHICA";      /* letters must exist in the label set */
static u8 s_egg;
static u8 s_egg_phase;

int  neon_egg_active(void) { return s_egg; }
void neon_egg_show(void)   { s_egg = 1; g_type_flash = 0; GfxForceFullRedraw(); }
void neon_egg_hide(void)   { s_egg = 0; g_type_flash = 0; GfxForceFullRedraw(); }

/* dir > 0: next page, dir < 0: previous. clock -> reminder -> settings. */
void neon_page_step(int dir)
{
    s_page = (u8)((s_page + (dir > 0 ? 1 : 2)) % 3u);
    s_set_active = 0;
    g_type_flash = 0;
    GfxForceFullRedraw();
}

/* ---- settings page -----------------------------------------------------
 * Third page. Fn+Enter steps into the list, Fn+PgUp/PgDn move the selection,
 * Fn+Enter on a row advances it to its next choice, Fn+Esc steps out again.
 * It edits the same variables the Mac app writes over BLE, so the app can read
 * them back (tools/get_vars.py) and keep its own copy in step. */
extern volatile u8 g_kbd_layout;
extern volatile u8 g_sleep_idx;
extern volatile u16 g_type_hold_ms, g_type_fade_ms;   /* defined further down */

#define SET_ROWS 7          /* six settings + "Done" */
typedef struct { const char *name; u16 rgb; } SetColor;
static const SetColor SET_FG[] = {      /* same presets as the app */
    { "White", 0xFFFF }, { "Cyan", 0x2D13 }, { "Green", 0x84C0 },
    { "Orange", 0xCA42 }, { "Violet", 0x6B98 }, { "Red", 0xD985 },
};
static const SetColor SET_BG[] = {
    { "Dark", 0x0842 }, { "Black", 0x0000 }, { "Slate", 0x01A8 },
    { "Navy", 0x0008 }, { "Forest", 0x0280 }, { "Plum", 0x2805 },
};
static const u16 SET_HOLD[] = { 150, 350, 600 };
static const u16 SET_FADE[] = { 250, 450, 700 };

static int set_color_idx(const SetColor *t, int n, u16 rgb)
{
    for (int i = 0; i < n; i++) if (t[i].rgb == rgb) return i;
    return -1;
}

static int set_duration_idx(void)
{
    for (int i = 0; i < 3; i++) if (g_type_hold_ms == SET_HOLD[i]) return i;
    return -1;
}

static const char *set_value(int row)
{
    static const char *const LAYOUT[] = {
        "QWERTY US", "QWERTY UK", "QWERTZ DE", "AZERTY BE", "AZERTY FR",
    };
    static const char *const DUR[]    = { "Short", "Normal", "Long" };
    static const char *const SLEEP[]  = { "Off", "1 min", "2 min", "5 min", "10 min" };
    int i;
    switch (row) {
    case 0: i = set_color_idx(SET_FG, 6, (u16)g_clock_fg); return i < 0 ? "Custom" : SET_FG[i].name;
    case 1: i = set_color_idx(SET_BG, 6, (u16)g_clock_bg); return i < 0 ? "Custom" : SET_BG[i].name;
    case 2: return g_clock_12h ? "12-hour" : "24-hour";
    case 3: return LAYOUT[g_kbd_layout < 5 ? g_kbd_layout : 0];
    case 4: i = set_duration_idx(); return i < 0 ? "Custom" : DUR[i];
    case 5: return SLEEP[g_sleep_idx < 5 ? g_sleep_idx : 3];
    default: return "";
    }
}

int  neon_on_settings_page(void) { return s_page == 2; }
int  neon_settings_active(void)  { return s_page == 2 && s_set_active; }
void neon_settings_enter(void)   { s_set_active = 1; s_set_sel = 0; GfxForceFullRedraw(); }
void neon_settings_leave(void)   { s_set_active = 0; GfxForceFullRedraw(); }

void neon_settings_move(int dir)
{
    s_set_sel = (u8)((s_set_sel + (dir > 0 ? 1 : SET_ROWS - 1)) % SET_ROWS);
    GfxForceFullRedraw();
}

/* Advance the selected row to its next choice. */
void neon_settings_change(void)
{
    int i;
    switch (s_set_sel) {
    case 0:
        i = set_color_idx(SET_FG, 6, (u16)g_clock_fg);
        do { i = (i + 1) % 6; } while (SET_FG[i].rgb == (u16)g_clock_bg);
        g_clock_fg = SET_FG[i].rgb;
        break;
    case 1:
        i = set_color_idx(SET_BG, 6, (u16)g_clock_bg);
        do { i = (i + 1) % 6; } while (SET_BG[i].rgb == (u16)g_clock_fg);
        g_clock_bg = SET_BG[i].rgb;
        break;
    case 2: g_clock_12h = g_clock_12h ? 0 : 1; break;
    case 3: g_kbd_layout = (u8)((g_kbd_layout + 1u) % 5u); break;
    case 4:
        i = (set_duration_idx() + 1) % 3;
        g_type_hold_ms = SET_HOLD[i];
        g_type_fade_ms = SET_FADE[i];
        break;
    case 5: g_sleep_idx = (u8)((g_sleep_idx + 1u) % 5u); break;
    default: s_set_active = 0; break;    /* "Done": step out of the list */
    }
    GfxForceFullRedraw();
}

/* Esc on the reminder page: stop the alert, drop the reminder, back to clock. */
void neon_reminder_dismiss(void)
{
    if (s_alerting) { g_remind_w = 0; g_remind_h = 0; g_remind_armed = 0; }
    s_alerting = 0;
    s_page = 0;
    g_type_flash = 0;
    GfxForceFullRedraw();
}

/* Called every loop, also while the screen sleeps. Returns 1 once when the
 * reminder goes off; the caller wakes the screen and brings this screen up. */
int neon_reminder_poll(void)
{
    int fire = 0;
    if (g_remind_now) { g_remind_now = 0; fire = 1; }
    if (g_remind_armed && g_remind_w) {
        lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
        if (rt.hour == g_remind_hour && rt.minute == g_remind_min) fire = 1;
    }
    if (!fire) return 0;
    g_remind_armed = 0;
    s_alerting = 1;
    s_page = 1;
    g_type_flash = 0;
    GfxForceFullRedraw();
    return 1;
}

/* Draw host-supplied RLE rows. Unlike the built-in glyphs this data comes over
 * BLE, so every run is clipped to the row and the stream to the buffer. */
static void draw_rle_checked(GfxFb *fb, const u8 *d, const u8 *end, int w, int h,
                             int x, int y, GfxColor fg, GfxColor bg)
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0) return;
    if (x + w > (int)fb->width || y + h > (int)fb->height) return;
    u16 pal[64];
    {
        int fr = (fg >> 11) & 0x1F, fgn = (fg >> 5) & 0x3F, fbl = fg & 0x1F;
        int br = (bg >> 11) & 0x1F, bgn = (bg >> 5) & 0x3F, bbl = bg & 0x1F;
        for (int i = 1; i < 64; i++) {
            int r = br  + (((fr  - br)  * i) >> 6);
            int g = bgn + (((fgn - bgn) * i) >> 6);
            int b = bbl + (((fbl - bbl) * i) >> 6);
            pal[i] = (u16)((r << 11) | (g << 5) | b);
        }
    }
    for (int row = 0; row < h; row++) {
        u16 *p = &fb->pixels[(y + row) * fb->width + x];
        int left = w;
        for (;;) {
            if (d >= end) return;
            u32 op = *d++;
            u32 n = op & 0x3F;
            if (op < 0x40) {
                if (!n) break;
                if ((int)n > left) n = (u32)left;
                p += n; left -= (int)n;
            } else if (op < 0x80) {
                if ((int)n > left) n = (u32)left;
                left -= (int)n;
                while (n--) *p++ = (u16)fg;
            } else if (op < 0xC0) {
                if (left > 0) { *p++ = pal[n]; left--; }
            } else {
                if (d >= end) return;
                u16 c = pal[*d++ & 0x3F];
                if ((int)n > left) n = (u32)left;
                left -= (int)n;
                while (n--) *p++ = c;
            }
        }
    }
}

static void draw_reminder_page(GfxFb *fb, int x0, int y0, int W, int H,
                               GfxColor ink, GfxColor bg)
{
    int w = g_remind_w, h = g_remind_h;
    if (!w || !h) {
        const char *t = "No reminder";
        const GfxFont *f = &font_montserrat_24;
        GfxDrawText(fb, f, x0 + (W - GfxTextWidth(f, t)) / 2,
                    y0 + (H - f->line_height) / 2, t, ink);
        return;
    }
    /* top-left: when it is due */
    {
        char ts[8];
        ts[0] = (char)('0' + (g_remind_hour / 10u) % 10u);
        ts[1] = (char)('0' + g_remind_hour % 10u);
        ts[2] = ':';
        ts[3] = (char)('0' + (g_remind_min / 10u) % 10u);
        ts[4] = (char)('0' + g_remind_min % 10u);
        ts[5] = 0;
        GfxDrawText(fb, &font_montserrat_14, x0 + CLK_SIDE, y0 + 6, ts, ink);
    }
    /* the word, pulsing between full and dim while the alert is on */
    GfxColor col = (s_alerting && s_pulse) ? blend565(ink, bg, 1, 3) : ink;
    draw_rle_checked(fb, g_remind_rle, g_remind_rle + REMIND_RLE_MAX, w, h,
                     x0 + (W - w) / 2, y0 + (H - h) / 2 + 4, col, bg);
    if (s_alerting) {
        const char *t = "Esc to dismiss";
        const GfxFont *f = &font_montserrat_14;
        GfxDrawText(fb, f, x0 + (W - GfxTextWidth(f, t)) / 2,
                    y0 + H - f->line_height - 4, t, ink);
    }
}

static void draw_settings_page(GfxFb *fb, int x0, int y0, int W, int H,
                               GfxColor ink, GfxColor bg)
{
    static const char *const NAME[SET_ROWS] = {
        "Text", "Background", "Time", "Layout", "Fade Effect", "Sleep", "Done",
    };
    const GfxFont *f = &font_montserrat_24;
    const int rh = 24;
    int top = y0 + (H - SET_ROWS * rh) / 2;
    if (s_set_active)                    /* bar first, so it cannot cut text */
        GfxFillRect(fb, x0 + 4, top + s_set_sel * rh, W - 8, rh, ink);
    for (int r = 0; r < SET_ROWS; r++) {
        int y = top + r * rh;
        int sel = s_set_active && r == s_set_sel;
        GfxColor tc = ink;
        if (sel) tc = bg;                /* selected row: inverted */
        const char *v = set_value(r);
        int ty = y + (rh - f->line_height) / 2;
        GfxDrawText(fb, f, x0 + CLK_SIDE, ty, NAME[r], tc);
        int vx = x0 + W - CLK_SIDE - GfxTextWidth(f, v);
        GfxDrawText(fb, f, vx, ty, v, tc);
        if (r < 2) {                     /* colour rows: a swatch of the value */
            GfxColor c = (r == 0) ? ink : bg;
            GfxFillRect(fb, vx - 24, y + 4, 16, 16, tc);
            GfxFillRect(fb, vx - 22, y + 6, 12, 12, c);
        }
    }
}

/* draw a battery outline with a fill proportional to pct (0..100) */
static void draw_batt(GfxFb *fb, int x, int y, int h, u8 pct, GfxColor c)
{
    int w = h * 2;                        /* body aspect ~2:1 */
    GfxLine(fb, x,     y,     x + w, y,     c);
    GfxLine(fb, x,     y + h, x + w, y + h, c);
    GfxLine(fb, x,     y,     x,     y + h, c);
    GfxLine(fb, x + w, y,     x + w, y + h, c);
    GfxFillRect(fb, x + w + 1, y + h / 3, 2, h - 2 * (h / 3) + 1, c);  /* nub */
    if (pct != 0xFF) {
        int inner = w - 4;
        int fillw = (inner * (int)pct) / 100;
        if (fillw > 0) GfxFillRect(fb, x + 2, y + 2, fillw, h - 3, c);
    }
}

/* Typing flash timing; host-pokeable over BLE to tune without a reload. */
volatile u16 g_type_hold_ms __attribute__((used)) = 350;   /* full brightness */
volatile u16 g_type_fade_ms __attribute__((used)) = 450;   /* then fade out   */
#define FLASH_STEPS 16
static u32 s_flash_t0;
static u8  s_flash_new, s_flash_level;

/* 13:37 ("leet"): for that one minute every page swaps text and background. */
#ifndef LEET_HOUR
#define LEET_HOUR 13u
#define LEET_MIN  37u
#endif
static u8 s_leet;
static u8 leet_now(void)
{
    lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
    return (u8)(rt.hour == LEET_HOUR && rt.minute == LEET_MIN);
}

static void neon_draw(GfxRenderingTile *tile, void *data)
{
    (void)data;
    GfxFb *fb = tile->fb;
    GfxBoundingBox b = tile->box;
    int x0 = b.x, y0 = b.y, W = b.w, H = b.h;
    GfxColor ink = clock_fg_color();   /* user-settable; default White */
    GfxColor bg  = clock_bg_color();   /* user-settable; default Near Black */
    if (s_leet) { GfxColor t = ink; ink = bg; bg = t; }

    if (s_egg) {                         /* hidden screen wins over every page */
        GfxFillTile(tile, bg);
        draw_type_rle(fb, EGG_TEXT, s_egg_phase ? blend565(ink, bg, 2, 3) : ink, bg);
        return;
    }
    if (s_page == 1) {
        GfxFillTile(tile, bg);
        draw_reminder_page(fb, x0, y0, W, H, ink, bg);
        return;
    }
    if (s_page == 2) {
        GfxFillTile(tile, bg);
        draw_settings_page(fb, x0, y0, W, H, ink, bg);
        return;
    }

    /* While typing, the pressed key takes over the whole screen: no date, no
     * battery, just the big fading letter. The framebuffer persists between
     * frames, so only the first frame of a key press clears the screen; the
     * fade frames just repaint the letter's pixels in the next colour. */
    static u8 s_flash_clean;             /* fb holds only bg + the cached letter */
    if (g_type_flash) {
        GfxColor col = blend565(ink, bg, s_flash_level, FLASH_STEPS);
        /* a new key press clears the screen first; fade frames just recolour */
        if (!s_flash_clean || s_flash_new) GfxFillTile(tile, bg);
        s_flash_new = 0;
        draw_type_rle(fb, g_type_char, col, bg);
        s_flash_clean = 1;
        return;
    }
    s_flash_clean = 0;

    /* 1. background */
    GfxFillTile(tile, bg);

    lcd_rtc_live_t rt;
    lcd_rtc_get_live(&rt);

    /* 2. date, top-left:  YYYY-M-D  */
    {
        char ds[20]; int n = 0;
        n += u2s(ds + n, rt.year ? rt.year : 2024);
        ds[n++] = '-';
        n += u2s(ds + n, rt.month ? rt.month : 1);
        ds[n++] = '-';
        n += u2s(ds + n, rt.day ? rt.day : 1);
        ds[n] = 0;
        GfxDrawText(fb, &font_montserrat_14, x0 + CLK_SIDE, y0 + 6, ds, ink);
    }

    /* 3. battery icon + percentage, top-right */
    kbd_battery_t bat;
    kbd_battery_get(&bat);
    {
        char ps[8]; int n = 0;
        if (bat.battery_pct == 0xFF) { ps[n++] = '-'; ps[n++] = '-'; }
        else n += u2s(ps + n, bat.battery_pct);
        ps[n++] = '%'; ps[n] = 0;
        int tw = GfxTextWidth(&font_montserrat_14, ps);
        /* Icon exactly as tall as the digits beside it, on the same top and
         * bottom pixel rows (taken from the font's own '0' glyph). */
        const GfxGlyph *dg = GfxFontLookup(&font_montserrat_14, (u8)'0');
        int dtop = y0 + 6 + font_montserrat_14.baseline + (dg ? dg->y_off : -10);
        int bh = (dg ? dg->height : 10) - 1;         /* draw_batt spans bh+1 rows */
        int bw = bh * 2 + 3;
        int px = x0 + W - CLK_SIDE - tw;
        int ix = px - bw - 6;
        draw_batt(fb, ix, dtop, bh, bat.battery_pct, ink);
        GfxDrawText(fb, &font_montserrat_14, px, y0 + 6, ps, ink);
    }

    /* 4. centre: the clock HH:MM (montserrat_64), solid, centred, a touch low. */
    {
        const GfxFont *f = &font_montserrat_64_bold;
        char buf[6]; int n = 0;
        GfxColor col = ink;
        u32 hour = rt.hour % 24u;
        const char *ampm = (const char *)0;
        if (g_clock_12h) {                   /* 12-hour: 12:05 AM ... 11:59 PM */
            ampm = hour >= 12u ? "PM" : "AM";
            hour %= 12u;
            if (hour == 0u) hour = 12u;
            if (hour >= 10u) buf[n++] = '1';  /* no leading zero */
        } else {
            buf[n++] = (char)('0' + hour / 10u);
        }
        buf[n++] = (char)('0' + hour % 10u);
        buf[n++] = ':';
        buf[n++] = (char)('0' + (rt.minute / 10u) % 10u);
        buf[n++] = (char)('0' + (rt.minute % 10u));
        buf[n] = 0;
        const GfxFont *af = &font_montserrat_24;
        int aw = ampm ? GfxTextWidth(af, ampm) + 6 : 0;
        int tw = GfxTextWidth(f, buf);
        int tx = x0 + (W - tw - aw) / 2;
        int has_msg = g_clock_msg[0] != 0;
        /* centred and a touch low; with a message line the clock moves up */
        int ty = y0 + (H - f->line_height) / 2
               + (has_msg ? -(H * 5) / 100 : (H * 6) / 100);
        GfxDrawText(fb, f, tx, ty, buf, col);
        if (ampm)                            /* small, sitting on the digits' baseline */
            GfxDrawText(fb, af, tx + tw + 6, ty + f->baseline - af->baseline, ampm, col);

        if (has_msg) {
            g_clock_msg[sizeof(g_clock_msg) - 1] = 0;
            const GfxFont *mf = &font_montserrat_24;
            if (GfxTextWidth(mf, g_clock_msg) > W - 12) mf = &font_montserrat_14;
            int mw = GfxTextWidth(mf, g_clock_msg);
            int mx = x0 + (W - mw) / 2;
            if (mx < x0 + 2) mx = x0 + 2;
            int my = y0 + H - mf->line_height - 10;
            GfxDrawText(fb, mf, mx, my, g_clock_msg, ink);
        }
    }
}

static int neon_tick(void *data)
{
    NeonState *s = (NeonState *)data;
    u8 leet = leet_now();
    if (leet != s_leet) { s_leet = leet; GfxForceFullRedraw(); return 1; }
    if (s_egg) {
        g_type_flash = 0;
        u8 ph = (u8)((fr_millis() / 600u) & 1u);
        if (ph != s_egg_phase) { s_egg_phase = ph; return 1; }
        return 0;
    }
    if (s_page == 2) { g_type_flash = 0; return 0; }
    if (s_page == 1) {
        g_type_flash = 0;
        u8 phase = s_alerting ? (u8)((fr_millis() / 500u) & 1u) : 0u;
        if (phase != s_pulse) { s_pulse = phase; return 1; }
        return 0;
    }

    /* Typing flash, timed in milliseconds (not ticks) so it looks the same
     * however fast the renderer runs: hold at full, then fade out. A key press
     * sets g_type_flash to TYPE_FLASH_TICKS; we note the time and park it one
     * below so the next press is recognisable. Redraw only when the fade
     * level actually changes. */
    if (g_type_flash) {
        u32 now = fr_millis();
        if (g_type_flash >= TYPE_FLASH_TICKS) {
            g_type_flash = TYPE_FLASH_TICKS - 1;
            s_flash_t0 = now; s_flash_new = 1; s_flash_level = FLASH_STEPS;
            return 1;
        }
        u32 el = now - s_flash_t0;
        u32 hold = g_type_hold_ms, fade = g_type_fade_ms ? g_type_fade_ms : 1;
        int level = FLASH_STEPS;
        if (el >= hold + fade) level = 0;
        else if (el > hold) level = (int)((hold + fade - el) * FLASH_STEPS / fade);
        if (level <= 0) { g_type_flash = 0; return 1; }
        if (level != s_flash_level) { s_flash_level = (u8)level; return 1; }
        return 0;
    }

    lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
    kbd_battery_t bat; kbd_battery_get(&bat);
    u32 key = ((u32)rt.day << 24) | ((u32)rt.hour << 16)
            | ((u32)rt.minute << 8) | (u32)bat.battery_pct;
    if (key != s->redraw_key) { s->redraw_key = key; return 1; }
    return 0;
}

GfxScreen  s_neon_scr;
static GfxWidget     *s_neon_widget;
static GfxWidgetSlot  s_neon_slots[2];

void build_neon(void)
{
    s_neon_widget = GfxNewWidget(sizeof(NeonState),
                                 &(NeonState){ .redraw_key = 0xFFFFFFFFu },
                                 GFX_DRAW_FN(neon_draw),
                                 GFX_TICK_FN(neon_tick));

    s_neon_slots[0] = (GfxWidgetSlot){ s_neon_widget, { 0, 0, LCD_W, LCD_H } };
    s_neon_slots[1] = (GfxWidgetSlot){ make_border(),  BORDER_SLOT };

    s_neon_scr = (GfxScreen){
        .name = "Home",
        .slots = s_neon_slots, .slot_count = 2,
        .clear_color = clock_bg_color(),
    };
    settings_register_screen(&s_neon_scr);
}
