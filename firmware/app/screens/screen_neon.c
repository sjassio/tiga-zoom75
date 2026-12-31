#include "screen_neon.h"
#include "screen_type.h"   /* g_type_char, g_type_flash, TYPE_FLASH_TICKS */
#include "firmware.h"      /* lcd_rtc_get_live, lcd_rtc_live_t */
#include "kbd_event.h"     /* kbd_battery_get, kbd_battery_t   */
#include "gfx_shapes.h"
#include "type_rle.h"
#include "stats.h"         /* typing statistics */
#include "wpm.h"           /* wpm_current */
#include "timer.h"         /* fr_millis */
#include "color_pick.h"
#include "load_guard.h"
#include "extras.h"         /* the extra pages, one file each */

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

static GfxWidget *s_neon_widget;

/* Draw this screen again. It paints every pixel itself, so the library's
 * GfxForceFullRedraw (clear the whole screen first) would be wasted work. */
static void neon_redraw(void) { GfxMarkDirty(s_neon_widget); }

/* 0 = 24-hour clock, 1 = 12-hour with AM/PM. Host-pokeable over BLE. */
volatile u8 g_clock_12h __attribute__((used)) = 0;

typedef struct {
    u32 redraw_key;   /* changes when minute/day/battery change */
} NeonState;

/* --- tiny unsigned itoa, returns chars written --- */
int u2s(char *b, u32 v)
{
    char t[12]; int n = 0, m = 0;
    if (v == 0) { b[0] = '0'; return 1; }
    while (v) { t[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) b[m++] = t[--n];
    return m;
}

/* blend fg->bg: num/den of the way to fg (num=den => full fg) */
u16 blend565(u16 fg, u16 bg, int num, int den)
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

static void draw_rle(GfxFb *fb, const TypeRleSet *set, const char *s, int pair,
                     GfxColor fg, GfxColor bg)
{
    if ((int)fb->width != LCD_W || (int)fb->height < LCD_H) return;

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

static void draw_type_rle(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg)
{
    /* one key = big set; any label (2+ chars) = label set, so every label is
     * the same height. "a b" is a symbol key's two legends: both from the big
     * set, a fixed gap apart. */
    int pair = (s[1] == ' ' && s[2] && !s[3]);
    draw_rle(fb, (s[1] && !pair) ? &type_rle_small : &type_rle_big, s, pair, fg, bg);
}

void draw_big_text(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg)
{
    draw_rle(fb, &type_rle_big, s, 0, fg, bg);
}

void draw_word(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg)
{
    draw_rle(fb, &type_rle_word, s, 0, fg, bg);
}

/* 1.000 to 9.999, as tall as draw_big_text: four of its digits and a dot do
 * not fit next to each other, so in the narrower label letters. */
void draw_big_thousands(GfxFb *fb, u32 v, GfxColor fg, GfxColor bg)
{
    const TypeRleSet *set = &type_rle_small;
    const int digit = rle_glyph(set, '0')->adv, dot = 16, gap = 5;
    int x = (LCD_W - 4 * digit - dot - 2 * gap) / 2;
    char t[8]; u2s(t, v); t[4] = 0;
    char first[2] = { t[0], 0 };
    /* draw_rle centres its text: move the picture sideways instead */
    GfxFb moved = *fb;
    moved.pixels = fb->pixels + x + digit / 2 - LCD_W / 2;
    draw_rle(&moved, set, first, 0, fg, bg);
    x += digit + gap;
    GfxFillRect(fb, x, (LCD_H + set->cap) / 2 - dot, dot, dot, fg);
    x += dot + gap;
    moved.pixels = fb->pixels + x + 3 * digit / 2 - LCD_W / 2;
    draw_rle(&moved, set, t + 1, 0, fg, bg);
}

/* Pages of the clock screen, in Fn+PgUp order. The extra pages (extras.c) come
 * after these. */
enum { PAGE_CLOCK, PAGE_FOCUS, PAGE_SET, PAGE_STATS, PAGE_EXTRA };
#define PAGE_COUNT ((u32)(PAGE_EXTRA + EXTRA_COUNT))
/* PAGE_*. The Mac reads it before it loads a new version and sets it again after
 * that (tools/restore.py), so any number can turn up here. */
volatile u8 g_page __attribute__((used));
static u8  s_page_seen;       /* the page we went to ourselves; differs = set from the Mac */
static u32 s_page_ms;         /* when the page was last changed */
static u8  s_set_active;      /* settings list has the Fn keys */
static u8  s_set_sel;         /* selected row */
static u8  s_picking;         /* colour picker open on top of the list */
static u8  s_pulse;           /* current pulse phase, for redraw-on-change */
static u8  s_alert_fndel;     /* hint "Fn+Del" instead of Esc / Fn+Enter */

int neon_on_focus_page(void)    { return g_page == PAGE_FOCUS; }
int neon_on_clock_page(void)    { return g_page == PAGE_CLOCK; }
int neon_on_stats_page(void)    { return g_page == PAGE_STATS; }

/* The extra page that is up, or NULL. */
static const ExtraPage *extra(void)
{
    u32 page = g_page;
    return page >= PAGE_EXTRA && page < PAGE_COUNT ? EXTRA_PAGES[page - PAGE_EXTRA]
                                                   : (const ExtraPage *)0;
}
int  neon_on_extra_page(void)   { return g_page >= PAGE_EXTRA; }
void neon_extra_key(u8 code)
{
    const ExtraPage *p = extra();
    if (p && p->key) p->key(code);
}
void neon_extra_held(u8 code)
{
    const ExtraPage *p = extra();
    if (p && p->held) p->held(code);
}
static u8 s_saver;               /* the screensaver covers the page */
void neon_extra_enter(void)
{
    if (s_saver) return;             /* this key only wakes the page */
    const ExtraPage *p = extra();
    if (p && p->enter) p->enter();
}

/* ---- easter egg ---------------------------------------------------------
 * Hidden screen: Up Up Down Down Left Right Left Right on the arrow keys
 * (matched in meletricks.c) shows this word full screen until Esc. */
static const char EGG_TEXT[] = "CHICA";      /* letters must exist in the label set */
static u8 s_egg;
static u8 s_egg_phase;

int  neon_egg_active(void) { return s_egg; }
void neon_egg_show(void)   { s_egg = 1; g_type_flash = 0; neon_redraw(); }
void neon_egg_hide(void)   { s_egg = 0; g_type_flash = 0; neon_redraw(); }

/* Pages that can be switched off in the settings: all but the clock and the
 * settings themselves. */
volatile u8 g_pages_off __attribute__((used)) = 0;
#define TOGGLE_COUNT (PAGE_BIT_EXTRA + EXTRA_COUNT)

static int page_hidden(u32 page)
{
    if (page == PAGE_CLOCK || page == PAGE_SET) return 0;
    u32 bit = page == PAGE_FOCUS ? 0u : page == PAGE_STATS ? 1u : page - PAGE_EXTRA + PAGE_BIT_EXTRA;
    return (g_pages_off >> bit) & 1u;
}

/* dir > 0: next page, dir < 0: previous. clock -> focus -> settings -> stats
 * -> the extra pages, without the ones that are switched off. */
void neon_page_step(int dir)
{
    do {
        g_page = (u8)((g_page + (dir > 0 ? 1u : PAGE_COUNT - 1u)) % PAGE_COUNT);
    } while (page_hidden(g_page));
    s_page_seen = g_page;
    s_set_active = 0;
    g_type_flash = 0;
    s_page_ms = fr_millis();
    neon_redraw();
}

/* A line of small text, centred, with drawn arrows for the HINT_ codes: the
 * font has none. */
#define ARROW_W 11
void draw_arrow(GfxFb *fb, int x, int y, char dir, GfxColor c)   /* in a 9 x 9 box */
{
    for (int i = 0; i < 5; i++) {
        int w = 2 * i + 1;
        switch (dir) {
        case '\1': GfxFillRect(fb, x + 4 - i, y + 2 + i, w, 1, c); break;
        case '\2': GfxFillRect(fb, x + 4 - i, y + 6 - i, w, 1, c); break;
        case '\3': GfxFillRect(fb, x + 2 + i, y + 4 - i, 1, w, c); break;
        default:           GfxFillRect(fb, x + 6 - i, y + 4 - i, 1, w, c); break;
        }
    }
}

/* Returns the width; draws only when fb is set. */
static int hint_run(GfxFb *fb, int x, int y, const char *t, GfxColor c)
{
    const GfxFont *f = &font_montserrat_14;
    int x1 = x;
    for (; *t; t++) {
        char one[2] = { *t, 0 };
        if (*t >= '\1' && *t <= '\4') {
            if (fb) draw_arrow(fb, x1 + 1, y + f->line_height / 2 - 4, *t, c);
            x1 += ARROW_W;
        } else {
            if (fb) GfxDrawText(fb, f, x1, y, one, c);
            x1 += GfxTextWidth(f, one);
        }
    }
    return x1 - x;
}
int hint_width(const char *t) { return hint_run((GfxFb *)0, 0, 0, t, 0); }
void draw_hint(GfxFb *fb, int x0, int W, int y, const char *t, GfxColor c)
{
    hint_run(fb, x0 + (W - hint_width(t)) / 2, y, t, c);
}

/* ---- settings page -----------------------------------------------------
 * Third page. Fn+Enter (or Down / Right) opens the list. In every open list
 * the keys are the same: Up/Down (or Fn+PgUp/PgDn) choose a row, Left/Right
 * change it, Space (or Enter, Fn+Enter) opens it or takes the next choice, Esc
 * goes one step back. The line at the bottom says what works on the row.
 * Space on a colour row opens the colour picker (color_pick.c), on "Pages" a
 * second list, to switch pages on and off, on "Keyboard status" what the
 * keyboard says about itself (kbd_status.c), on "Load PIN" that (load_pin.c).
 * It edits the same variables the Mac app writes over BLE, so the app can read
 * them back (tools/get_vars.py) and keep its own copy in step. */
extern volatile u8 g_kbd_layout;
extern volatile u8 g_sleep_idx;
extern volatile u16 g_type_hold_ms, g_type_fade_ms;   /* defined further down */
/* Type screen: show each typed letter big. 0 = off, 1 = on the clock page
 * only, 2 = on every page (except while a page uses the key itself). */
volatile u8 g_type_echo __attribute__((used)) = 1;   /* host-pokeable */
/* Average WPM on the stats page: over the last 1 or 24 hours. Host-pokeable. */
volatile u8 g_wpm_avg_hours __attribute__((used)) = 1;

/* The rows, in the order of the list: how it looks, typing, the pages, and
 * the screen when nobody types. */
enum {
    ROW_TEXT, ROW_BACK, ROW_CLOCK,
    ROW_LAYOUT, ROW_ECHO, ROW_FADE, ROW_WPM,
    ROW_PAGES, ROW_GOAL, ROW_PET,
    ROW_SAVER, ROW_SLEEP,
    ROW_PIN, ROW_STATUS, ROW_DONE, SET_ROWS
};
#define SET_VISIBLE 5       /* rows that fit above the hint; the list scrolls */
typedef struct { const char *name; u16 rgb; } SetColor;
static const SetColor SET_FG[] = {      /* same presets as the app */
    { "White", 0xFFFF }, { "Cyan", 0x2D13 }, { "Green", 0x84C0 },
    { "Orange", 0xCA42 }, { "Violet", 0x6B98 }, { "Red", 0xD985 },
};
static const SetColor SET_BG[] = {
    { "Dark", 0x0842 }, { "Black", 0x0000 }, { "Slate", 0x01A8 },
    { "Navy", 0x0008 }, { "Forest", 0x0280 }, { "Plum", 0x2805 },
};
/* Key fade: Fast, Normal, Slow, None. None still shows the letter, but it
 * goes away at once (Show keys turns the letters off). The hold times must
 * differ: the hold time alone tells which choice is active. */
static const u16 SET_HOLD[] = { 150, 350, 600, 400 };
static const u16 SET_FADE[] = { 250, 450, 700, 0 };
#define SET_FADES 4

/* ---- focus timer -------------------------------------------------------
 * Its own page, second after the clock. Everything is done right there:
 *   idle     Left / Right   choose the length (5 .. 90 minutes)
 *            Fn+Enter       start
 *   running  Fn+Enter       pause / resume
 *            Esc            stop and reset
 *   done     Fn+Enter / Esc dismiss
 * When the time is up the screen wakes, jumps to this page and pulses. Runs on
 * the keyboard's own timer, so it needs no Mac. */
volatile u8 g_focus_min __attribute__((used)) = 25;   /* length; host-pokeable, minutes */
static const u8 FOCUS_MIN[] = { 5, 10, 15, 20, 25, 30, 45, 60, 90 };
#define FOCUS_STEPS ((int)(sizeof FOCUS_MIN / sizeof FOCUS_MIN[0]))
enum { FOCUS_IDLE, FOCUS_RUN, FOCUS_PAUSE, FOCUS_DONE };
static u8  s_focus;
static u32 s_focus_end, s_focus_left;

static u32 focus_total_ms(void)
{
    u32 m = g_focus_min;
    if (m == 0u || m > 120u) m = 25u;
    return m * 60000u;
}

static u32 focus_left_ms(void)
{
    switch (s_focus) {
    case FOCUS_RUN: {
        s32 d = (s32)(s_focus_end - fr_millis());
        return d > 0 ? (u32)d : 0u;
    }
    case FOCUS_PAUSE: return s_focus_left;
    case FOCUS_DONE:  return 0u;
    default:          return focus_total_ms();
    }
}

/* Fn+Enter on the focus page. */
void neon_focus_press(void)
{
    u32 now = fr_millis();
    s_alert_fndel = 0;
    switch (s_focus) {
    case FOCUS_IDLE:  s_focus = FOCUS_RUN;   s_focus_end = now + focus_total_ms(); break;
    case FOCUS_RUN:   s_focus_left = focus_left_ms(); s_focus = FOCUS_PAUSE;      break;
    case FOCUS_PAUSE: s_focus = FOCUS_RUN;   s_focus_end = now + s_focus_left;    break;
    default:          s_focus = FOCUS_IDLE;                                       break;
    }
    neon_redraw();
}

/* Esc on the focus page. */
void neon_focus_reset(void)
{
    s_focus = FOCUS_IDLE;
    neon_redraw();
}

/* Left / Right on the focus page, while it is not running: change the length. */
void neon_focus_adjust(int dir)
{
    if (s_focus != FOCUS_IDLE) return;
    int i = 0;
    while (i < FOCUS_STEPS - 1 && FOCUS_MIN[i] < g_focus_min) i++;
    i += dir > 0 ? 1 : -1;
    if (i < 0) i = 0;
    if (i >= FOCUS_STEPS) i = FOCUS_STEPS - 1;
    g_focus_min = FOCUS_MIN[i];
    neon_redraw();
}

/* Called every loop, also while the screen sleeps. Returns 1 once when the
 * time is up; the caller wakes the screen and brings this screen up. */
int neon_focus_poll(void)
{
    if (s_focus != FOCUS_RUN || focus_left_ms() != 0u) return 0;
    s_focus = FOCUS_DONE;
    g_page = s_page_seen = PAGE_FOCUS;
    s_set_active = 0;
    s_egg = 0;                           /* it would hide the alert */
    g_type_flash = 0;
    neon_redraw();
    return 1;
}

static int set_color_idx(const SetColor *t, int n, u16 rgb)
{
    for (int i = 0; i < n; i++) if (t[i].rgb == rgb) return i;
    return -1;
}

static int set_duration_idx(void)
{
    for (int i = 0; i < SET_FADES; i++) if (g_type_hold_ms == SET_HOLD[i]) return i;
    return -1;
}

static const char *set_value(int row)
{
    static const char *const LAYOUT[] = {
        "QWERTY US", "QWERTY UK", "QWERTZ DE", "AZERTY BE", "AZERTY FR",
    };
    static const char *const DUR[]    = { "Fast", "Normal", "Slow", "None" };
    static const char *const SLEEP[]  = { "Never", "After 1 min", "After 2 min", "After 5 min", "After 10 min" };
    static const char *const PET[]    = { "Dog", "Cat", "Penguin", "Maltese" };
    static char goal[16];
    int i;
    switch (row) {
    case ROW_TEXT: i = set_color_idx(SET_FG, 6, (u16)g_clock_fg); return i < 0 ? "Custom" : SET_FG[i].name;
    case ROW_BACK: i = set_color_idx(SET_BG, 6, (u16)g_clock_bg); return i < 0 ? "Custom" : SET_BG[i].name;
    case ROW_CLOCK: return g_clock_12h ? "12-hour" : "24-hour";
    case ROW_LAYOUT: return LAYOUT[g_kbd_layout < 5 ? g_kbd_layout : 0];
    case ROW_ECHO: return g_type_echo == 2u ? "Everywhere" : (g_type_echo ? "On clock" : "Never");
    case ROW_FADE: i = set_duration_idx(); return i < 0 ? "Custom" : DUR[i];
    case ROW_SLEEP: return SLEEP[g_sleep_idx < 5 ? g_sleep_idx : 3];
    case ROW_WPM: return g_wpm_avg_hours > 1u ? "Last 24 h" : "Last hour";
    case ROW_GOAL:
        if (g_stats.goal == 0u) return "Auto";
        i = fmt_num(goal, stats_goal());
        for (const char *k = " keys"; *k; k++) goal[i++] = *k;
        goal[i] = 0;
        return goal;
    case ROW_PET: return PET[g_pet < PET_COUNT ? g_pet : 0];
    case ROW_SAVER:
#ifdef CUSTOM_SAVER
        if (g_saver == SAVER_CUSTOM) return custom_saver.name;
#endif
        return g_saver == SAVER_OFF ? "Off" : "Penguin";
    case ROW_PIN: return lpin_on() ? "On" : "Off";
    case ROW_PAGES: {
        int on = 0;
        for (int b = 0; b < TOGGLE_COUNT; b++) on += !((g_pages_off >> b) & 1u);
        if (on == TOGGLE_COUNT) return "All";
        int n = u2s(goal, (u32)on);
        for (const char *of = " of "; *of; of++) goal[n++] = *of;
        n += u2s(goal + n, (u32)TOGGLE_COUNT);
        goal[n] = 0;
        return goal;
    }
    default: return "";
    }
}

/* ---- the list of pages, on top of the settings list ---- */
static u8 s_pages_open, s_pages_sel;
static u8 s_status_open;          /* the keyboard status, in the same place */

static const char *pages_name(int row)
{
    if (row == 0) return "Focus";
    if (row == 1) return "Stats";
    return row < TOGGLE_COUNT ? EXTRA_PAGES[row - PAGE_BIT_EXTRA]->name : "Done";
}
static const char *pages_value(int row)
{
    if (row >= TOGGLE_COUNT) return "";
    return (g_pages_off >> row) & 1u ? "Off" : "On";
}
static void pages_change(int dir)
{
    (void)dir;
    if (s_pages_sel >= TOGGLE_COUNT) return;         /* "Done" */
    g_pages_off ^= (u8)(1u << s_pages_sel);
    /* without its page a running timer could not be stopped */
    if (s_pages_sel == 0 && page_hidden(PAGE_FOCUS)) s_focus = FOCUS_IDLE;
}

int  neon_on_settings_page(void) { return g_page == PAGE_SET; }
int  neon_settings_active(void)  { return g_page == PAGE_SET && s_set_active; }
static int status_up(void)       { return neon_settings_active() && s_status_open; }
/* The list closes by itself after this long without a key, so it is never
 * left "holding" the arrow keys. */
#define SET_IDLE_MS 20000u
#define PICK_IDLE_MS 60000u       /* longer: time to look at a colour, or to try keys */
static u32 s_set_last_ms;
void neon_settings_enter(void)
{
    s_set_active = 1; s_set_sel = 0; s_picking = 0; s_pages_open = s_status_open = 0; s_set_last_ms = fr_millis();
    lpin_page_close();
    g_type_flash = 0;
    neon_redraw();
}
int neon_pin_up(void) { return neon_settings_active() && lpin_page_open(); }
void neon_pin_key(u8 code)
{
    s_set_last_ms = fr_millis();
    if (!lpin_page_key(code)) s_set_active = 0;
    neon_redraw();
}
void neon_question_key(void) { neon_redraw(); }

/* Letters typed: back to work, so the list must not catch the spaces. */
void neon_settings_close(void)
{
    /* the status stays: Cmd with a letter is just what you try there */
    if (s_status_open && !s_picking) { s_set_last_ms = fr_millis(); return; }
    s_set_active = 0;
    neon_redraw();
}
void neon_settings_leave(void)            /* one list back */
{
    s_set_last_ms = fr_millis();
    if (s_status_open) s_status_open = 0;
    else if (s_pages_open) s_pages_open = 0;
    else s_set_active = 0;
    neon_redraw();
}

/* The picker lives inside the open list, so whatever closes the list (idle
 * time-out, a page change, the focus timer) drops it without saving. */
int neon_picking(void) { return neon_settings_active() && s_picking; }

void neon_pick_move(int dx, int dy)
{
    s_set_last_ms = fr_millis();
    color_pick_move(dx, dy);
    neon_redraw();
}

void neon_pick_step(int dir)
{
    s_set_last_ms = fr_millis();
    color_pick_step(dir);
    neon_redraw();
}

void neon_pick_back(void)
{
    s_set_last_ms = fr_millis();
    if (color_pick_back()) s_picking = 0;
    neon_redraw();
}

/* Space, Enter or Fn+Enter in a list or the picker. */
void neon_settings_press(void)
{
    if (neon_picking()) {
        s_set_last_ms = fr_millis();
        if (color_pick_enter()) {
            if (color_pick_is_background()) g_clock_bg = color_pick_value();
            else                            g_clock_fg = color_pick_value();
            s_picking = 0;
        }
        neon_redraw();
    } else if (s_status_open || (s_pages_open ? s_pages_sel >= TOGGLE_COUNT : s_set_sel == ROW_DONE)) {
        neon_settings_leave();
    } else if (!s_pages_open && s_set_sel <= ROW_BACK) {
        s_set_last_ms = fr_millis();
        color_pick_open(s_set_sel == ROW_BACK, g_clock_fg, g_clock_bg);
        s_picking = 1;
        neon_redraw();
    } else {
        neon_settings_change(+1);
    }
}

void neon_settings_move(int dir)
{
    s_set_last_ms = fr_millis();
    if (s_status_open || lpin_page_open()) return;
    u8 *sel = s_pages_open ? &s_pages_sel : &s_set_sel;
    int rows = s_pages_open ? TOGGLE_COUNT + 1 : SET_ROWS;
    *sel = (u8)((*sel + (dir > 0 ? 1 : rows - 1)) % rows);
    neon_redraw();
}

/* Step i through 0..n-1, wrapping, in direction dir (+1 / -1). */
static int set_step(int i, int n, int dir) { return (i + (dir > 0 ? 1 : n - 1)) % n; }

/* Change the selected row: dir +1 = next choice (Right arrow, Space),
 * -1 = previous choice (Left arrow). */
void neon_settings_change(int dir)
{
    int i;
    s_set_last_ms = fr_millis();
    if (s_status_open) return;
    if (s_pages_open) { pages_change(dir); neon_redraw(); return; }
    switch (s_set_sel) {
    case ROW_TEXT:
        i = set_color_idx(SET_FG, 6, (u16)g_clock_fg);
        if (i < 0) i = 0;
        do { i = set_step(i, 6, dir); } while (SET_FG[i].rgb == (u16)g_clock_bg);
        g_clock_fg = SET_FG[i].rgb;
        break;
    case ROW_BACK:
        i = set_color_idx(SET_BG, 6, (u16)g_clock_bg);
        if (i < 0) i = 0;
        do { i = set_step(i, 6, dir); } while (SET_BG[i].rgb == (u16)g_clock_fg);
        g_clock_bg = SET_BG[i].rgb;
        break;
    case ROW_CLOCK: g_clock_12h = g_clock_12h ? 0 : 1; break;
    case ROW_LAYOUT: g_kbd_layout = (u8)set_step(g_kbd_layout < 5 ? g_kbd_layout : 0, 5, dir); break;
    case ROW_ECHO: {
        /* shown in the order On clock, Everywhere, Never */
        static const u8 ORDER[3] = { 1, 2, 0 };
        int k = g_type_echo == 2u ? 1 : (g_type_echo ? 0 : 2);
        g_type_echo = ORDER[set_step(k, 3, dir)];
        break;
    }
    case ROW_FADE:
        i = set_duration_idx();
        if (i < 0) i = 1;
        i = set_step(i, SET_FADES, dir);
        g_type_hold_ms = SET_HOLD[i];
        g_type_fade_ms = SET_FADE[i];
        break;
    case ROW_SLEEP: g_sleep_idx = (u8)set_step(g_sleep_idx < 5 ? g_sleep_idx : 3, 5, dir); break;
    case ROW_WPM: g_wpm_avg_hours = g_wpm_avg_hours > 1u ? 1u : 24u; break;
    case ROW_GOAL: stats_goal_step(dir); break;
    case ROW_PET: g_pet = (u8)set_step(g_pet < PET_COUNT ? g_pet : 0, PET_COUNT, dir); break;
    case ROW_SAVER: {
#ifdef CUSTOM_SAVER
        static const u8 ORDER[SAVER_COUNT] = { SAVER_PENGUIN, SAVER_CUSTOM, SAVER_OFF };
        int k = g_saver == SAVER_CUSTOM ? 1 : g_saver == SAVER_OFF ? 2 : 0;
        g_saver = ORDER[set_step(k, SAVER_COUNT, dir)];
#else
        g_saver = g_saver == SAVER_OFF ? SAVER_PENGUIN : SAVER_OFF;
#endif
        break;
    }
    case ROW_PAGES: if (dir > 0) { s_pages_open = 1; s_pages_sel = 0; } break;
    case ROW_PIN: if (dir > 0) lpin_page_enter(); break;
    case ROW_STATUS: if (dir > 0) s_status_open = 1; break;
    default: break;
    }
    neon_redraw();
}

/* An arrow held down in a list: run through the rows, or through the goal,
 * the one setting with many choices. */
void neon_settings_held(u8 code)
{
    if (code == HID_UP)        neon_settings_move(-1);
    else if (code == HID_DOWN) neon_settings_move(+1);
    else if (!s_pages_open && s_set_sel == ROW_GOAL) {
        if (code == HID_LEFT)       neon_settings_change(-1);
        else if (code == HID_RIGHT) neon_settings_change(+1);
    }
}

void neon_alert_fndel(int on) { s_alert_fndel = on ? 1u : 0u; neon_redraw(); }

/* Dismiss a finished timer. */
void neon_alert_ack(void)
{
    if (s_focus == FOCUS_DONE) { s_focus = FOCUS_IDLE; neon_redraw(); }
}

/* The settings list in a lighter cut than the rest: Montserrat at 24 px
 * looks heavy in a full list on this small screen. */
#ifndef SET_FONT
#define SET_FONT font_montserrat_regular_24
#endif

/* What the keys do on the selected row. */
static const char *set_hint(void)
{
    if (!s_set_active) return "Fn+Enter  open";
    if (s_pages_open)
        return s_pages_sel < TOGGLE_COUNT ? HINT_UPDOWN " choose    " HINT_SIDES " on / off    Esc  back"
                                          : HINT_UPDOWN " choose    Space  back";
    switch (s_set_sel) {
    case ROW_TEXT:
    case ROW_BACK:  return HINT_UPDOWN " choose    " HINT_SIDES " change    Space  more";
    case ROW_PAGES:
    case ROW_PIN:
    case ROW_STATUS: return HINT_UPDOWN " choose    Space  open    Esc  back";
    case ROW_DONE:  return HINT_UPDOWN " choose    Space  close";
    default:        return HINT_UPDOWN " choose    " HINT_SIDES " change    Esc  back";
    }
}

static void draw_settings_page(GfxFb *fb, int x0, int y0, int W, int H,
                               GfxColor ink, GfxColor bg)
{
    static const char *const NAME[SET_ROWS] = {
        [ROW_TEXT] = "Text colour", [ROW_BACK] = "Background", [ROW_CLOCK] = "Clock",
        [ROW_LAYOUT] = "Keyboard", [ROW_ECHO] = "Show keys", [ROW_FADE] = "Key fade",
        [ROW_WPM] = "WPM average",
        [ROW_PAGES] = "Pages", [ROW_GOAL] = "Daily goal", [ROW_PET] = "Pet",
        [ROW_SAVER] = "Screensaver", [ROW_SLEEP] = "Screen off",
        [ROW_PIN] = "Load PIN",
        [ROW_STATUS] = "Keyboard status", [ROW_DONE] = "Done",
    };
    const GfxFont *f = &SET_FONT;
    const int rh = 27;                   /* leaves a few pixels free at the edges */
    int pages = s_set_active && s_pages_open;
    int cur = pages ? s_pages_sel : s_set_sel, rows = pages ? TOGGLE_COUNT + 1 : SET_ROWS;
    int first = (s_set_active && cur >= SET_VISIBLE) ? cur - SET_VISIBLE + 1 : 0;
    int top = y0 + 6;
    if (s_set_active)                    /* bar first, so it cannot cut text */
        GfxFillRect(fb, x0 + 4, top + (cur - first) * rh, W - 8, rh, ink);
    for (int r = first; r < first + SET_VISIBLE && r < rows; r++) {
        int y = top + (r - first) * rh;
        int sel = s_set_active && r == cur;
        GfxColor tc = ink;
        if (sel) tc = bg;                /* selected row: inverted */
        const char *v = pages ? pages_value(r) : set_value(r);
        int ty = y + (rh - f->line_height) / 2;
        GfxDrawText(fb, f, x0 + CLK_SIDE, ty, pages ? pages_name(r) : NAME[r], tc);
        int vx = x0 + W - CLK_SIDE - GfxTextWidth(f, v);
        GfxDrawText(fb, f, vx, ty, v, tc);
        if (r <= ROW_BACK && !pages) {   /* colour rows: a swatch of the value */
            GfxColor c = (r == ROW_TEXT) ? ink : bg;
            GfxFillRect(fb, vx - 24, y + 4, 16, 16, tc);
            GfxFillRect(fb, vx - 22, y + 6, 12, 12, c);
        }
    }
    draw_hint(fb, x0, W, y0 + H - font_montserrat_14.line_height - 5, set_hint(),
              blend565(ink, bg, 2, 3));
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
volatile u16 g_type_fade_ms __attribute__((used)) = 450;   /* then fade out, 0 = no fade */
#define FLASH_STEPS 16
#define FLASH_BLINK_MS 50u           /* gap that sets a repeated key apart */
static u32  s_flash_t0;
static u8   s_flash_new, s_flash_level;
static u8   s_flash_clean;           /* fb holds only bg + the letter shown */
static u8   s_flash_blink;           /* same key again: blank for a moment */
static char s_flash_text[8];         /* the letter or label shown */

/* 13:37 ("leet"): for that one minute the time on the clock page flickers now and
 * then, like a neon tube with a bad contact. */
#ifndef LEET_HOUR
#define LEET_HOUR 13u
#define LEET_MIN  37u
#endif
#define LEET_FULL 8                      /* brightness: 0 = off, 8 = normal */
static int leet_level(const lcd_rtc_live_t *rt, u32 now)
{
    static const struct { u16 ms; u8 level; } STEP[] = {
        { 1600, 8 }, { 70, 0 }, { 90, 8 }, { 70, 2 }, { 260, 8 }, { 120, 0 }, { 60, 4 },
        { 2600, 8 }, { 80, 2 }, { 120, 8 }, { 90, 0 }, { 1400, 8 } };
    enum { STEPS = sizeof STEP / sizeof STEP[0], LOOP_MS = 6560 };   /* all of them together */
    if (rt->hour != LEET_HOUR || rt->minute != LEET_MIN) return LEET_FULL;
    u32 t = now % LOOP_MS;
    int i = 0;
    while (i < STEPS - 1 && t >= STEP[i].ms) t -= STEP[i++].ms;
    return STEP[i].level;
}

/* ---- shared bits for the extra pages ----------------------------------- */

/* Number with a dot every three digits: 12.345. Returns length. */
int fmt_num(char *b, u32 v)
{
    char t[12]; int n = u2s(t, v), m = 0;
    for (int i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0) b[m++] = '.';
        b[m++] = t[i];
    }
    b[m] = 0;
    return m;
}

/* Big digits with a dot every three digits: 12.345. The clock font has only
 * 0-9 and ':', so the dot is drawn as a small square on the baseline.
 * Returns the width; draws only when fb is set. */
int big_num(GfxFb *fb, int x, int y, u32 v, GfxColor c)
{
    const GfxFont *f = &font_montserrat_64_bold;
    char t[12]; int n = u2s(t, v), w = 0;
    for (int i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0) {
            if (fb) GfxFillRect(fb, x + w + 3, y + f->baseline - 10, 10, 10, c);
            w += 16;
        }
        char one[2] = { t[i], 0 };
        if (fb) GfxDrawText(fb, f, x + w, y, one, c);
        w += GfxTextWidth(f, one);
    }
    return w;
}

void text_center(GfxFb *fb, const GfxFont *f, int x0, int W, int y,
                        const char *t, GfxColor c)
{
    GfxDrawText(fb, f, x0 + (W - GfxTextWidth(f, t)) / 2, y, t, c);
}

/* Caps Lock / Fn badges, bottom centre of the clock page (the connection is
 * bottom left, today's key count bottom right), and WIN LOCK top centre while the
 * Cmd / Win key is locked; at the bottom it would run into the count. The keyboard
 * reports all of them in its status message (about every 2 s, and on change);
 * layer 2 is the Fn layer. */
static u8 badge_state(void)
{
    kbd_status_t st;
    kbd_status_get(&st);
    u8 caps = st.caps_lock_active == 1u;
    u8 fn   = st.kbd_layer != 0xFFu && st.kbd_layer >= 2u;
    u8 conn = st.connection_type <= KBD_CONN_WIRED ? st.connection_type : 0u;
    u8 lock = st.win_lock == 1u;
    return (u8)(caps | (fn << 1) | (conn << 2) | (lock << 5));
}

/* Connection, bottom left of the clock page: Bluetooth 1-3, 2.4 GHz or
 * cable, as the keyboard reports it in its status message. */
static void draw_conn(GfxFb *fb, int x0, int y0, int H, GfxColor ink)
{
    kbd_status_t st;
    kbd_status_get(&st);
    u8 c = st.connection_type;
    if (c < KBD_CONN_BT_1 || c > KBD_CONN_WIRED) return;
    const GfxFont *f = &font_montserrat_14;
    int x = x0 + CLK_SIDE, y = y0 + H - f->line_height - 6;   /* icon top, 16 tall */
    const char *lab;
    if (c <= KBD_CONN_BT_3) {
        /* Bluetooth rune, two pixels wide */
        for (int d = 0; d < 2; d++) {
            int cx = x + 4 + d;
            GfxLine(fb, cx, y, cx, y + 16, ink);
            GfxLine(fb, cx, y, cx + 5, y + 4, ink);
            GfxLine(fb, cx + 5, y + 4, x + d, y + 12, ink);
            GfxLine(fb, cx, y + 16, cx + 5, y + 12, ink);
            GfxLine(fb, cx + 5, y + 12, x + d, y + 4, ink);
        }
        static const char *const BT[] = { "1", "2", "3" };
        lab = BT[c - KBD_CONN_BT_1];
        x += 13;
    } else if (c == KBD_CONN_2_4_GHZ) {
        /* signal bars */
        GfxFillRect(fb, x,     y + 10, 3, 6,  ink);
        GfxFillRect(fb, x + 5, y + 6,  3, 10, ink);
        GfxFillRect(fb, x + 10, y + 2, 3, 14, ink);
        lab = "2.4G";
        x += 17;
    } else {
        /* USB plug: two prongs, the plug body, the cable */
        GfxFillRect(fb, x + 2, y,      2, 4, ink);
        GfxFillRect(fb, x + 6, y,      2, 4, ink);
        GfxFillRect(fb, x,     y + 4, 10, 7, ink);
        GfxFillRect(fb, x + 4, y + 11, 2, 5, ink);
        lab = "USB";
        x += 14;
    }
    GfxDrawText(fb, f, x, y + 1, lab, ink);   /* caps centred on the icon */
}

static void draw_badges(GfxFb *fb, int x0, int y0, int W, int H, GfxColor ink, GfxColor bg)
{
    const GfxFont *f = &font_montserrat_14;
    u8 b = badge_state();
    if (b & 32u) {
        int w = GfxTextWidth(f, "WIN LOCK") + 10, x = x0 + (W - w) / 2;
        GfxFillRect(fb, x, y0 + 5, w, f->line_height + 2, ink);
        GfxDrawText(fb, f, x + 5, y0 + 6, "WIN LOCK", bg);
    }
    if (!(b & 3u)) return;
    const char *lab[2]; int n = 0;
    if (b & 1u) lab[n++] = "CAPS";
    if (b & 2u) lab[n++] = "FN";
    int pad = 5, gap = 6, total = 0;
    for (int i = 0; i < n; i++) total += GfxTextWidth(f, lab[i]) + 2 * pad + (i ? gap : 0);
    int x = x0 + (W - total) / 2;
    int y = y0 + H - f->line_height - 8;
    for (int i = 0; i < n; i++) {
        int w = GfxTextWidth(f, lab[i]) + 2 * pad;
        GfxFillRect(fb, x, y, w, f->line_height + 2, ink);
        GfxDrawText(fb, f, x + pad, y + 1, lab[i], bg);
        x += w + gap;
    }
}

/* ---- focus page --------------------------------------------------------- */
static void draw_focus_page(GfxFb *fb, int x0, int y0, int W, int H,
                            GfxColor ink, GfxColor bg)
{
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    const GfxFont *bf = &font_montserrat_64_bold;
    static const char *const ST[] = { "Ready", "Running", "Paused", "Done" };
    static const char *const HINT[] = {
        HINT_SIDES " length      Fn+Enter  start",
        "Fn+Enter  pause      Esc  stop",
        "Fn+Enter  resume      Esc  stop",
        "Fn+Enter  OK",
    };
    GfxDrawText(fb, sf, x0 + CLK_SIDE, y0 + 6, "FOCUS", ink);
    const char *st = ST[s_focus];
    GfxDrawText(fb, sf, x0 + W - CLK_SIDE - GfxTextWidth(sf, st), y0 + 6, st, ink);

    u32 sec = (focus_left_ms() + 999u) / 1000u;
    u32 mm = sec / 60u, ss = sec % 60u;
    char buf[8]; int n = u2s(buf, mm);
    buf[n++] = ':';
    buf[n++] = (char)('0' + ss / 10u);
    buf[n++] = (char)('0' + ss % 10u);
    buf[n] = 0;
    GfxColor col = ink;
    if (s_focus == FOCUS_DONE && s_pulse) col = blend565(ink, bg, 1, 3);
    if (s_focus == FOCUS_PAUSE) col = blend565(ink, bg, 2, 3);
    int ty = y0 + (H - bf->line_height) / 2 - 8;
    text_center(fb, bf, x0, W, ty, buf, col);

    GfxColor dimtext = blend565(ink, bg, 1, 2);
    const char *hint = (s_focus == FOCUS_DONE && s_alert_fndel) ? "Fn+Del  OK" : HINT[s_focus];
    draw_hint(fb, x0, W, y0 + H - sf->line_height - 4, hint, dimtext);
    if (s_focus == FOCUS_DONE) {
        text_center(fb, mf, x0, W, y0 + H - sf->line_height - mf->line_height - 6,
                    "Time for a break", ink);
        return;
    }
    /* progress bar: how much of the session has passed */
    int bx = x0 + CLK_SIDE + 8, bw = W - 2 * (CLK_SIDE + 8), by = y0 + H - 38, bh = 6;
    GfxColor dim = blend565(ink, bg, 1, 4);
    GfxFillRect(fb, bx, by, bw, bh, dim);
    u32 total = focus_total_ms(), left = focus_left_ms();
    int fw = (int)(((total - left) / 1000u) * (u32)bw / (total / 1000u));   /* no 64-bit divide here */
    if (fw > 0) GfxFillRect(fb, bx, by, fw, bh, ink);
}

/* ---- stats page ----------------------------------------------------------
 * Counts only: key presses per hour today, the day's total, yesterday, and
 * the best hour / best day ever. What was typed is never looked at. */
static void draw_stats_page(GfxFb *fb, int x0, int y0, int W, int H,
                            GfxColor ink, GfxColor bg)
{
    const GfxFont *sf = &font_montserrat_14, *bf = &font_montserrat_64_bold;
    char t[40]; int n;
    GfxColor dim = blend565(ink, bg, 1, 2);
    GfxColor faint = blend565(ink, bg, 1, 4);
    int hour = stats_hour_now();

    GfxDrawText(fb, sf, x0 + CLK_SIDE, y0 + 6, "KEYS TODAY", ink);
    /* top right: average WPM over typing time (1 or 24 h), then live WPM, dim */
    {
        u32 avg = stats_wpm_avg(g_wpm_avg_hours > 1u ? 24 : 1);
        const char *a2 = g_wpm_avg_hours > 1u ? "Avg 24h " : "Avg 1h ";
        n = 0;
        while (*a2) t[n++] = *a2++;
        if (avg == STATS_WPM_NONE) { t[n++] = '-'; t[n++] = '-'; }
        else n += u2s(t + n, avg);
        a2 = " WPM";
        while (*a2) t[n++] = *a2++;
        t[n] = 0;
        char lv[16]; int m = 0;
        const char *a3 = "Now ";
        while (*a3) lv[m++] = *a3++;
        m += u2s(lv + m, wpm_current()); lv[m] = 0;
        int lw = GfxTextWidth(sf, lv), aw = GfxTextWidth(sf, t);
        int rx = x0 + W - CLK_SIDE;
        GfxDrawText(fb, sf, rx - lw, y0 + 6, lv, dim);
        GfxDrawText(fb, sf, rx - lw - 12 - aw, y0 + 6, t, ink);
    }

    /* the day's total, big; the clock font's tall line box is trimmed */
    int ny = y0 + 25 - (bf->baseline - 50);
    big_num(fb, x0 + CLK_SIDE, ny, g_stats.today, ink);

    /* keys per hour of today, 0..23 (the current hour bright), hours marked
     * underneath; scaled to the best 60 minutes so a record shows as full */
    int cy0 = y0 + 80, ch = H - 80 - 60;
    u32 max = g_stats.best_hour;
    for (int i = 0; i < 24; i++) if (g_stats.hours[i] > max) max = g_stats.hours[i];
    if (max == 0u) max = 1u;
    int cw = W - 2 * CLK_SIDE, pitch = cw / 24, bw = pitch - 3;
    int bx0 = x0 + CLK_SIDE + (cw - pitch * 24) / 2;
    GfxFillRect(fb, bx0, cy0 + ch, pitch * 24 - 3, 1, faint);
    for (int i = 0; i < 24; i++) {
        int bh = (int)((u32)g_stats.hours[i] * (u32)ch / max);
        if (g_stats.hours[i] && bh < 2) bh = 2;
        if (bh) GfxFillRect(fb, bx0 + i * pitch, cy0 + ch - bh, bw, bh, i == hour ? ink : dim);
    }
    static const char *const HL[] = { "0h", "6h", "12h", "18h", "24h" };
    for (int k = 0; k <= 4; k++) {
        int hx = bx0 + k * 6 * pitch - (k == 4 ? 3 : 0);
        int lw = GfxTextWidth(sf, HL[k]);
        int lx = k == 0 ? hx : (k == 4 ? hx - lw : hx - lw / 2);
        GfxFillRect(fb, hx, cy0 + ch + 1, 1, 3, faint);
        GfxDrawText(fb, sf, lx, cy0 + ch + 3, HL[k], dim);
    }

    /* two lines of detail */
    int l1 = y0 + H - 38, l2 = y0 + H - 20;
    n = 0;
    const char *a = "Last 60 min ";
    while (*a) t[n++] = *a++;
    n += fmt_num(t + n, stats_last60()); t[n] = 0;
    GfxDrawText(fb, sf, x0 + CLK_SIDE, l1, t, ink);
    n = 0; a = "Best 60 min ";
    while (*a) t[n++] = *a++;
    n += fmt_num(t + n, g_stats.best_hour); t[n] = 0;
    GfxDrawText(fb, sf, x0 + W - CLK_SIDE - GfxTextWidth(sf, t), l1, t, ink);
    n = 0; a = "Yesterday ";
    while (*a) t[n++] = *a++;
    n += fmt_num(t + n, g_stats.yesterday); t[n] = 0;
    GfxDrawText(fb, sf, x0 + CLK_SIDE, l2, t, dim);
    n = 0; a = "Best day ";
    while (*a) t[n++] = *a++;
    n += fmt_num(t + n, g_stats.best_day); t[n] = 0;
    GfxDrawText(fb, sf, x0 + W - CLK_SIDE - GfxTextWidth(sf, t), l2, t, dim);
}

/* ---- new record ----------------------------------------------------------
 * When this hour (or today) beats the best ever, the clock page shows it for
 * a few seconds. */
#define RECORD_SHOW_MS 4000u
static u8  s_rec_kind;        /* 0 none, STATS_REC_HOUR or STATS_REC_DAY */
static u32 s_rec_until;

static void draw_record(GfxFb *fb, int x0, int y0, int W, int H, GfxColor ink, GfxColor bg)
{
    const GfxFont *mf = &font_montserrat_24, *sf = &font_montserrat_14;
    const GfxFont *bf = &font_montserrat_64_bold;
    (void)bg;
    text_center(fb, mf, x0, W, y0 + 8, "NEW RECORD", ink);
    u32 v = (s_rec_kind == STATS_REC_DAY) ? g_stats.today : g_stats.best_hour;
    int w = big_num((GfxFb *)0, 0, 0, v, ink);
    big_num(fb, x0 + (W - w) / 2, y0 + (H - bf->line_height) / 2 + 4, v, ink);
    text_center(fb, sf, x0, W, y0 + H - 26,
                s_rec_kind == STATS_REC_DAY ? "keys today" : "keys in 60 minutes", ink);
}

/* ---- daily goal reached --------------------------------------------------
 * The flame (goal_party.c) waits for one of these pages, so it never covers a
 * menu, the focus timer, the pet or a game. Only Esc puts it out: when a finished
 * focus timer brings up its own page, the flame is back on the next of these. */
static u8 s_party;

static int party_page(void)
{
    return g_page == PAGE_CLOCK || g_page == PAGE_STATS || extra() == &page_goal;
}
int  neon_party_active(void) { return s_party && party_page(); }
void neon_party_stop(void)
{
    if (s_rec_kind) return;              /* a record covers it: not seen yet */
    s_party = 0;
    g_type_flash = 0;
    (void)stats_take_goal();             /* a goal reached meanwhile was shown too */
    neon_redraw();
}

/* The pages that make way for the screensaver. */
static int saver_page(void)
{
    return g_page == PAGE_CLOCK || extra() == &page_goal;
}

/* ---- "load a new screen?" -------------------------------------------------
 * Covers every page while the question is open (load_guard.c). */
static void draw_load_question(GfxFb *fb, int x0, int y0, int W, int H, GfxColor ink, GfxColor bg)
{
    const GfxFont *mf = &font_montserrat_24, *sf = &font_montserrat_14;
    GfxColor dim = blend565(ink, bg, 1, 2);
    if (!guard_asking()) {               /* guard_blocked() */
        text_center(fb, mf, x0, W, y0 + 52, "Not loaded", ink);
        text_center(fb, sf, x0, W, y0 + 84, "3 wrong PINs. Try again in a minute.", dim);
        return;
    }
    int left = guard_tries_left();
    text_center(fb, mf, x0, W, y0 + 14, lpin_on() && left < PIN_TRIES ? "Wrong PIN" : "Load a new screen?", ink);
    if (lpin_on()) {
        text_center(fb, sf, x0, W, y0 + 46, left == PIN_TRIES ? "Type your PIN. Not you? Esc."
                    : left == 1 ? "1 try left. Not you? Esc." : "2 tries left. Not you? Esc.", dim);
        lpin_draw_boxes(fb, guard_typed(), 0, ink, bg);
    } else {
        text_center(fb, sf, x0, W, y0 + 48, "Asked over Bluetooth. Not you? Esc.", dim);
        text_center(fb, mf, x0, W, y0 + 82, "Fn+Enter  Yes", ink);
        text_center(fb, mf, x0, W, y0 + 112, "Esc  No", ink);
    }
    char t[24]; int n = 0;
    const char *a = "No in ";
    while (*a) t[n++] = *a++;
    n += u2s(t + n, guard_seconds_left());
    a = " s";
    while (*a) t[n++] = *a++;
    t[n] = 0;
    text_center(fb, sf, x0, W, y0 + H - sf->line_height - 4, t, dim);
}

/* The time as HH:MM in the chosen format, the picker's sample text. */
void sample_time(char *b)
{
    lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
    u32 hour = rt.hour % 24u;
    int n = 0;
    if (g_clock_12h) { hour %= 12u; if (hour == 0u) hour = 12u; }
    if (!g_clock_12h || hour >= 10u) b[n++] = (char)('0' + hour / 10u);
    b[n++] = (char)('0' + hour % 10u);
    b[n++] = ':';
    b[n++] = (char)('0' + (rt.minute / 10u) % 10u);
    b[n++] = (char)('0' + rt.minute % 10u);
    b[n] = 0;
}

/* Does a typed letter show on the page that is up now? */
static int echo_here(void)
{
    if (g_type_echo == 0u) return 0;
    if (g_page == PAGE_CLOCK) return 1;
    if (g_page >= PAGE_EXTRA) return 0;      /* they show something live */
    return g_type_echo == 2u && !(g_page == PAGE_SET && s_set_active);
}

static void neon_draw(GfxRenderingTile *tile, void *data)
{
    (void)data;
    GfxFb *fb = tile->fb;
    GfxBoundingBox b = tile->box;
    int x0 = b.x, y0 = b.y, W = b.w, H = b.h;
    GfxColor ink = clock_fg_color();   /* user-settable; default White */
    GfxColor bg  = clock_bg_color();   /* user-settable; default Near Black */

    /* The extra pages and the screensaver only paint what changed, unless
     * something else was on the screen since they last drew. */
    static u8 s_live_page;               /* what drew last; 0 = one of ours */
    enum { LIVE_PARTY = 0xFEu, LIVE_SAVER = 0xFFu };
    static GfxColor s_live_ink, s_live_bg;
    u8 live_was = s_live_page;
    s_live_page = 0;

    if (guard_asking() || guard_blocked()) {
        GfxFillTile(tile, bg);
        draw_load_question(fb, x0, y0, W, H, ink, bg);
        return;
    }
    if (s_egg) {                         /* hidden screen wins over every page */
        GfxFillTile(tile, bg);
        draw_type_rle(fb, EGG_TEXT, s_egg_phase ? blend565(ink, bg, 2, 3) : ink, bg);
        return;
    }
    if (s_rec_kind) {
        GfxFillTile(tile, bg);
        draw_record(fb, x0, y0, W, H, ink, bg);
        return;
    }

    if (neon_party_active()) {
        GfxClip saved = GfxFbPushClip(fb, (GfxBoundingBox){
            PAGE_EDGE, PAGE_EDGE, LCD_W - 2 * PAGE_EDGE, LCD_H - 2 * PAGE_EDGE });
        if (live_was != LIVE_PARTY || GfxIsScreenChangeFrame()) {
            GfxFillTile(tile, bg);
            party_draw(fb, ink, bg, 1);
        } else {
            party_draw(fb, ink, bg, 0);
        }
        s_live_page = LIVE_PARTY;
        GfxFbPopClip(fb, saved);
        return;
    }

    /* While typing, the pressed key takes over the whole screen: no date, no
     * battery, just the big fading letter. The framebuffer persists between
     * frames, so only the first frame of a key press clears the screen; the
     * fade frames just repaint the letter's pixels in the next colour. */
    if (g_type_flash && echo_here()) {
        GfxColor col = blend565(ink, bg, s_flash_level, FLASH_STEPS);
        /* a new key press clears the screen first; fade frames just recolour */
        if (!s_flash_clean || s_flash_new) GfxFillTile(tile, bg);
        s_flash_new = 0;
        if (!s_flash_blink) draw_type_rle(fb, g_type_char, col, bg);
        s_flash_clean = 1;
        return;
    }
    s_flash_clean = 0;

    if (neon_picking()) {
        char t[6];
        sample_time(t);
        color_pick_draw(fb, x0, y0, W, H, t);
        return;
    }
    const ExtraPage *ep = s_saver && saver_page() ? (const ExtraPage *)0 : extra();
    if (ep || s_saver) {
        s_live_page = ep ? g_page : LIVE_SAVER;
        int full = live_was != s_live_page || GfxIsScreenChangeFrame()
                || ink != s_live_ink || bg != s_live_bg;
        s_live_ink = ink; s_live_bg = bg;
        if (full) GfxFbClear(fb, ep ? bg : saver_back(bg));
        /* nothing on these pages touches the edge of the screen */
        GfxClip saved = GfxFbPushClip(fb, (GfxBoundingBox){
            PAGE_EDGE, PAGE_EDGE, LCD_W - 2 * PAGE_EDGE, LCD_H - 2 * PAGE_EDGE });
        if (ep) ep->draw(fb, ink, bg, full);
        else    saver_draw(fb, ink, bg, full);
        GfxFbPopClip(fb, saved);
        return;
    }
    if (g_page == PAGE_SET) {
        GfxFillTile(tile, bg);
        if (status_up()) kbd_status_draw(fb, ink, bg);
        else if (neon_pin_up()) lpin_page_draw(fb, ink, bg);
        else draw_settings_page(fb, x0, y0, W, H, ink, bg);
        return;
    }
    if (g_page == PAGE_FOCUS) {
        GfxFillTile(tile, bg);
        draw_focus_page(fb, x0, y0, W, H, ink, bg);
        return;
    }
    if (g_page == PAGE_STATS) {
        GfxFillTile(tile, bg);
        draw_stats_page(fb, x0, y0, W, H, ink, bg);
        return;
    }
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
        int level = leet_level(&rt, fr_millis());
        GfxColor col = blend565(ink, bg, level, LEET_FULL);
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
        /* a running or paused focus timer gets a line under the clock */
        char focus_line[24];
        int has_line = s_focus == FOCUS_RUN || s_focus == FOCUS_PAUSE;
        if (has_line) {
            int k = 0;
            const char *p = s_focus == FOCUS_RUN ? "Focus: " : "Focus paused: ";
            while (*p) focus_line[k++] = *p++;
            k += u2s(focus_line + k, (focus_left_ms() + 59999u) / 60000u);
            focus_line[k++] = ' '; focus_line[k++] = 'm'; focus_line[k++] = 'i';
            focus_line[k++] = 'n'; focus_line[k] = 0;
        }
        /* centred and a touch low; with the focus line the clock moves up */
        int ty = y0 + (H - f->line_height) / 2
               + (has_line ? -(H * 5) / 100 : (H * 2) / 100);
        if (level) GfxDrawText(fb, f, tx, ty, buf, col);
        if (ampm && level)                   /* small, sitting on the digits' baseline */
            GfxDrawText(fb, af, tx + tw + 6, ty + f->baseline - af->baseline, ampm, col);

        if (has_line) {
            const GfxFont *mf = &font_montserrat_24;
            int my = y0 + H - mf->line_height - 28;   /* above the bottom row */
            text_center(fb, mf, x0, W, my, focus_line, ink);
        }
    }
    draw_badges(fb, x0, y0, W, H, ink, bg);
    draw_conn(fb, x0, y0, H, ink);
    {   /* today's key count, bottom right */
        const GfxFont *f = &font_montserrat_14;
        char t[24]; int n = fmt_num(t, g_stats.today);
        const char *k = " keys";
        while (*k) t[n++] = *k++;
        t[n] = 0;
        GfxDrawText(fb, f, x0 + W - CLK_SIDE - GfxTextWidth(f, t),
                    y0 + H - f->line_height - 7, t, ink);
    }
}

static int neon_tick(void *data)
{
    NeonState *s = (NeonState *)data;
    if (g_page >= PAGE_COUNT || page_hidden(g_page)) g_page = PAGE_CLOCK;
    if (g_page != s_page_seen) {         /* set from the Mac: open it as Fn+PgUp would */
        s_page_seen = g_page;
        s_set_active = s_picking = 0;
        g_type_flash = 0;
        s_page_ms = fr_millis();
        neon_redraw();
        return 1;
    }
    enum { ASK_BLOCKED = 1000 };
    static u32 s_ask_shown;              /* seconds left on screen, 0 = no question */
    u32 ask = guard_asking() ? guard_seconds_left() : guard_blocked() ? ASK_BLOCKED : 0u;
    if (ask != s_ask_shown) {
        s_ask_shown = ask;
        g_type_flash = 0; s_flash_clean = 0;
        neon_redraw();
        return 1;
    }
    if (ask) return 0;
    if (s_egg) {
        g_type_flash = 0;
        u8 ph = (u8)((fr_millis() / 600u) & 1u);
        if (ph != s_egg_phase) { s_egg_phase = ph; return 1; }
        return 0;
    }
    u32 now = fr_millis();
    /* A record waits until the clock page is up, so it is never lost on
     * another page. */
    u8 rec = g_page == PAGE_CLOCK ? stats_take_record() : 0u;
    if (rec) {
        s_rec_kind = (rec & STATS_REC_DAY) ? STATS_REC_DAY : STATS_REC_HOUR;
        s_rec_until = now + RECORD_SHOW_MS;
        g_type_flash = 0;
        neon_redraw();
        return 1;
    }
    if (s_rec_kind) {
        g_type_flash = 0;
        if (g_page != PAGE_CLOCK || (s32)(now - s_rec_until) >= 0) {
            s_rec_kind = 0;
            neon_redraw();
            return 1;
        }
        return 0;
    }

    /* not on a page that is only passed on the way to another */
    if (!s_party && party_page() && now - s_page_ms >= 1000u && stats_take_goal()) {
        s_party = 1;
        party_start();
        neon_redraw();
        return 1;
    }
    if (neon_party_active()) {
        g_type_flash = 0;                    /* the count shows the typing goes on */
        return party_tick(now);
    }

    if (s_set_active && g_page == PAGE_SET && now - s_set_last_ms >= (s_picking || s_status_open ? PICK_IDLE_MS : SET_IDLE_MS)) {
        s_set_active = 0;
        neon_redraw();
        return 1;
    }

    if (status_up() && kbd_status_changed()) {
        s_set_last_ms = now;                 /* someone is trying keys */
        return 1;
    }

    /* Typing flash, timed in milliseconds (not ticks) so it looks the same
     * however fast the renderer runs: hold at full, then fade out. A key press
     * sets g_type_flash to TYPE_FLASH_TICKS; we note the time and park it one
     * below so the next press is recognisable. Redraw only when the fade
     * level actually changes. When it ends, the page underneath is redrawn.
     * The same key again while it is still up would change nothing on screen,
     * so the letter is taken away for FLASH_BLINK_MS first. */
    if (g_type_flash && echo_here()) {
        if (g_type_flash >= TYPE_FLASH_TICKS) {
            g_type_flash = TYPE_FLASH_TICKS - 1;
            int same = s_flash_clean;
            for (int i = 0; i < (int)sizeof s_flash_text; i++) {
                if (s_flash_text[i] != g_type_char[i]) same = 0;
                s_flash_text[i] = g_type_char[i];
                if (!g_type_char[i]) break;
            }
            if (same && s_flash_blink) return 0;     /* already blinking */
            s_flash_blink = (u8)same;
            s_flash_t0 = now; s_flash_new = 1; s_flash_level = FLASH_STEPS;
            return 1;
        }
        if (s_flash_blink) {
            if (now - s_flash_t0 < FLASH_BLINK_MS) return 0;
            s_flash_blink = 0; s_flash_t0 = now;
            return 1;
        }
        u32 el = now - s_flash_t0;
        u32 hold = g_type_hold_ms, fade = g_type_fade_ms;
        int level = FLASH_STEPS;
        if (el >= hold + fade) level = 0;
        else if (el > hold) level = (int)((hold + fade - el) * FLASH_STEPS / fade);
        if (level <= 0) { g_type_flash = 0; neon_redraw(); return 1; }
        if (level != s_flash_level) { s_flash_level = (u8)level; return 1; }
        return 0;
    }
    g_type_flash = 0;
    if (!saver_page()) s_saver = 0;

    if (neon_picking()) {                    /* keep the sample time right */
        static u8 s_pick_min = 0xFFu;
        lcd_rtc_live_t now_rt; lcd_rtc_get_live(&now_rt);
        if (now_rt.minute != s_pick_min) { s_pick_min = now_rt.minute; return 1; }
        return 0;
    }
    if (g_page == PAGE_SET) return 0;

    /* Screensaver: only over an idle clock or daily goal, never while a focus timer
     * is on. */
    u8 idle = saver_page() && saver_on() && s_focus == FOCUS_IDLE
           && input_idle_ms() >= SAVER_IDLE_MS;
    if (idle != s_saver) {
        s_saver = idle;
        if (idle) saver_start();
        neon_redraw();
        return 1;
    }
    if (s_saver) return saver_tick();
    if (extra()) return extra()->tick(now);

    static u8 s_badges = 0xFFu;
    u8 bs = badge_state();
    if (bs != s_badges && g_page == PAGE_CLOCK && !g_type_flash) {
        s_badges = bs; neon_redraw(); return 1;
    }

    if (g_page == PAGE_FOCUS) {
        static u32 s_shown_sec = 0xFFFFFFFFu;
        u32 sec = (focus_left_ms() + 999u) / 1000u;
        u8 phase = (s_focus == FOCUS_DONE) ? (u8)((now / 500u) & 1u) : 0u;
        if (sec != s_shown_sec || phase != s_pulse) {
            s_shown_sec = sec; s_pulse = phase;
            return 1;
        }
        return 0;
    }
    if (g_page == PAGE_STATS) {
        static u32 s_stats_key = 0xFFFFFFFFu;
        u32 k = g_stats.today * 31u + wpm_current() * 7u + (u32)stats_hour_now() + stats_last60() * 131u
              + stats_wpm_avg(g_wpm_avg_hours > 1u ? 24 : 1) * 977u + g_wpm_avg_hours;
        if (k != s_stats_key) { s_stats_key = k; return 1; }
        return 0;
    }

    lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
    static int s_leet;
    int leet = leet_level(&rt, now);
    if (leet != s_leet) { s_leet = leet; return 1; }
    kbd_battery_t bat; kbd_battery_get(&bat);
    u32 key = ((u32)rt.day << 24) | ((u32)rt.hour << 16)
            | ((u32)rt.minute << 8) | (u32)bat.battery_pct;
    key ^= (s_focus == FOCUS_RUN || s_focus == FOCUS_PAUSE)
           ? ((focus_left_ms() + 59999u) / 60000u + 1u) * 2654435761u : 0u;
    if (key != s->redraw_key) { s->redraw_key = key; return 1; }
    /* Today's key count, bottom right. With the type screen on the clock
     * page, the letter covers the page while typing and the page is redrawn
     * (with the new count) when the last letter has faded, so nothing else is
     * needed (a once-a-second catch-up covers keys that show no letter). With
     * it off, the count follows every key; presses within 100 ms are taken
     * together so a fast burst does not queue up frames. */
    static u32 s_count_shown, s_count_ms;
    u32 gap = g_type_echo == 0u ? 100u : 1000u;
    if (g_stats.today != s_count_shown && now - s_count_ms >= gap) {
        s_count_shown = g_stats.today; s_count_ms = now;
        return 1;
    }
    return 0;
}

GfxScreen  s_neon_scr;
static GfxWidgetSlot  s_neon_slots[1];

void build_neon(void)
{
    s_neon_widget = GfxNewWidget(sizeof(NeonState),
                                 &(NeonState){ .redraw_key = 0xFFFFFFFFu },
                                 GFX_DRAW_FN(neon_draw),
                                 GFX_TICK_FN(neon_tick));

    /* No border: the page covers the whole screen, so a frame would only show
     * until the next redraw. */
    s_neon_slots[0] = (GfxWidgetSlot){ s_neon_widget, { 0, 0, LCD_W, LCD_H } };

    s_neon_scr = (GfxScreen){
        .name = "Home",
        .slots = s_neon_slots, .slot_count = 1,
        .clear_color = clock_bg_color(),
    };
    settings_register_screen(&s_neon_scr);
}
