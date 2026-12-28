#include "color_pick.h"
#include "common.h"
#include "extras.h"
#include "gfx_shapes.h"

#define COLS 13             /* twelve hues, 30 degrees apart, and greys */
#define ROWS 6              /* light to dark */
#define HUE_STEP 5
#define PCT_STEP 5
/* Text reads when it is lighter or darker than its background, or failing
 * that, when the colours are very different (blue on black). */
#define MIN_LUMA_DIFF 50    /* of 255 */
#define MIN_DISTANCE  250   /* summed R+G+B difference, of 765 */

static const u8 ROW_SAT[ROWS]  = {  25,  55, 100, 100, 100, 80 };
static const u8 ROW_VAL[ROWS]  = { 100, 100, 100,  65,  40, 15 };
static const u8 ROW_GREY[ROWS] = { 100,  80,  55,  35,  15,  0 };

static u8  s_background;    /* editing the background instead of the text */
static u8  s_bars;          /* 0 = grid, 1 = fine-tuning bars */
static u8  s_col, s_row;    /* grid position */
static u8  s_bar;           /* selected bar: 0 hue, 1 strength, 2 light */
static int s_h, s_s, s_v;   /* 0..359, 0..100, 0..100 */
static GfxColor s_value;    /* the colour being edited */
static GfxColor s_other;    /* the one it is seen with */

static GfxColor hsv(int h, int s, int v)
{
    int f = h % 60, m = v * 255 / 100;
    int p = m * (100 - s) / 100;
    int q = m * (6000 - s * f) / 6000;
    int t = m * (6000 - s * (60 - f)) / 6000;
    switch (h / 60) {
    case 0:  return GfxRgb(m, t, p);
    case 1:  return GfxRgb(q, m, p);
    case 2:  return GfxRgb(p, m, t);
    case 3:  return GfxRgb(p, q, m);
    case 4:  return GfxRgb(t, p, m);
    default: return GfxRgb(m, p, q);
    }
}

static void split(GfxColor c, int *r, int *g, int *b)
{
    *r = ((c >> 11) & 0x1F) * 255 / 31;
    *g = ((c >> 5) & 0x3F) * 255 / 63;
    *b = (c & 0x1F) * 255 / 31;
}

static int distance(GfxColor a, GfxColor b)
{
    int ar, ag, ab, br, bg, bb;
    split(a, &ar, &ag, &ab);
    split(b, &br, &bg, &bb);
    int dr = ar - br, dg = ag - bg, db = ab - bb;
    return (dr < 0 ? -dr : dr) + (dg < 0 ? -dg : dg) + (db < 0 ? -db : db);
}

static int luma(GfxColor c)
{
    int r, g, b;
    split(c, &r, &g, &b);
    return (r * 30 + g * 59 + b * 11) / 100;
}

static void hsv_from(GfxColor c)
{
    int r, g, b;
    split(c, &r, &g, &b);
    int hi = r > g ? r : g, lo = r < g ? r : g;
    if (b > hi) hi = b;
    if (b < lo) lo = b;
    int d = hi - lo, h = 0;
    if (d) {
        if (hi == r)      h = (g - b) * 60 / d;
        else if (hi == g) h = 120 + (b - r) * 60 / d;
        else              h = 240 + (r - g) * 60 / d;
        if (h < 0) h += 360;
    }
    s_h = h;
    s_s = hi ? d * 100 / hi : 0;
    s_v = hi * 100 / 255;
}

static void cell_hsv(int col, int row, int *h, int *s, int *v)
{
    int grey = col == COLS - 1;
    *h = grey ? 0 : col * 30;
    *s = grey ? 0 : ROW_SAT[row];
    *v = grey ? ROW_GREY[row] : ROW_VAL[row];
}

static GfxColor cell_color(int col, int row)
{
    int h, s, v;
    cell_hsv(col, row, &h, &s, &v);
    return hsv(h, s, v);
}

/* Put the grid cursor on the cell closest to the current colour. */
static void find_cell(void)
{
    int best = 0x7FFFFFFF;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            int d = distance(cell_color(c, r), s_value);
            if (d < best) { best = d; s_col = (u8)c; s_row = (u8)r; }
        }
}

void color_pick_open(int background, GfxColor fg, GfxColor bg)
{
    s_background = background ? 1u : 0u;
    s_value = background ? bg : fg;
    s_other = background ? fg : bg;
    s_bars = 0;
    s_bar = 0;
    hsv_from(s_value);
    find_cell();
}

/* The next multiple of step in direction dir, so a colour that is not on a
 * step (one set from the Mac) lands on one. */
static int step_to(int v, int step, int dir)
{
    return dir > 0 ? (v / step + 1) * step : (v + step - 1) / step * step - step;
}

static int step_pct(int v, int dir)
{
    v = step_to(v, PCT_STEP, dir);
    return v < 0 ? 0 : (v > 100 ? 100 : v);
}

void color_pick_move(int dx, int dy)
{
    if (!s_bars) {
        s_col = (u8)((s_col + COLS + dx) % COLS);
        s_row = (u8)((s_row + ROWS + dy) % ROWS);
        cell_hsv(s_col, s_row, &s_h, &s_s, &s_v);
        s_value = hsv(s_h, s_s, s_v);
        return;
    }
    s_bar = (u8)((s_bar + 3 + dy) % 3);
    if (!dx) return;
    if (s_bar == 0)      s_h = (step_to(s_h, HUE_STEP, dx) + 360) % 360;
    else if (s_bar == 1) s_s = step_pct(s_s, dx);
    else                 s_v = step_pct(s_v, dx);
    s_value = hsv(s_h, s_s, s_v);
}

/* Fn+PgUp / Fn+PgDn: up and down only, so in the grid they carry on into the
 * next column and reach every colour without the arrow keys. */
void color_pick_step(int dir)
{
    int turn = !s_bars && s_row == (dir > 0 ? ROWS - 1 : 0);
    color_pick_move(turn ? dir : 0, dir);
}

static int readable(void)
{
    int d = luma(s_value) - luma(s_other);
    return (d < 0 ? -d : d) >= MIN_LUMA_DIFF || distance(s_value, s_other) >= MIN_DISTANCE;
}

int color_pick_enter(void)
{
    if (!s_bars) { s_bars = 1; s_bar = 0; return 0; }
    return readable();              /* never save text nobody can read */
}

int color_pick_back(void)
{
    if (!s_bars) return 1;
    s_bars = 0;
    find_cell();
    return 0;
}

int      color_pick_is_background(void) { return s_background; }
GfxColor color_pick_value(void)         { return s_value; }

static void draw_grid(GfxFb *fb, int x0, int y0, int W)
{
    const int cw = 22, ch = 17;
    int gx = x0 + (W - COLS * cw) / 2, gy = y0 + 38;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            GfxFillRect(fb, gx + c * cw + 1, gy + r * ch + 1, cw - 2, ch - 2, cell_color(c, r));
    /* the cursor: larger than its cell, black and white so it shows anywhere */
    int x = gx + s_col * cw, y = gy + s_row * ch;
    GfxFillRect(fb, x - 4, y - 4, cw + 8, ch + 8, GFX_BLACK);
    GfxFillRect(fb, x - 3, y - 3, cw + 6, ch + 6, GFX_WHITE);
    GfxFillRect(fb, x - 1, y - 1, cw + 2, ch + 2, GFX_BLACK);
    GfxFillRect(fb, x, y, cw, ch, cell_color(s_col, s_row));
}

static void draw_bars(GfxFb *fb, int x0, int y0, GfxColor ui, GfxColor bg)
{
    static const char *const NAME[3] = { "Colour", "Strength", "Light" };
    const GfxFont *f = &font_montserrat_14;
    const int seg = 72, bw = seg * 3, bx = x0 + 92;
    for (int r = 0; r < 3; r++) {
        int y = y0 + 72 + r * 25, sel = r == s_bar;
        if (sel) GfxFillRect(fb, x0 + 6, y - 2, 80, 20, ui);
        GfxDrawText(fb, f, x0 + 12, y + 8 - f->line_height / 2, NAME[r], sel ? bg : ui);
        for (int i = 0; i < seg; i++) {
            int pct = i * 100 / (seg - 1);
            GfxColor c = r == 0 ? hsv(i * 360 / seg, 100, 100)
                       : r == 1 ? hsv(s_h, pct, s_v) : hsv(s_h, s_s, pct);
            GfxFillRect(fb, bx + i * 3, y, 3, 16, c);
        }
        int k = r == 0 ? s_h * bw / 360 : (r == 1 ? s_s : s_v) * bw / 100;
        if (k > bw - 4) k = bw - 4;
        GfxFillRect(fb, bx + k - 4, y - 3, 10, 22, GFX_BLACK);
        GfxFillRect(fb, bx + k - 3, y - 2, 8, 20, GFX_WHITE);
    }
}

/* Above the bars: the colour itself, and the clock as it will look with it. */
static void draw_preview(GfxFb *fb, int x0, int y0, int W, const char *sample,
                         GfxColor fg, GfxColor ui)
{
    const GfxFont *sf = &font_montserrat_14, *bf = &font_montserrat_64_bold;
    GfxDrawText(fb, sf, x0 + 12, y0 + 8, s_background ? "Background" : "Text colour", ui);
    GfxFillRect(fb, x0 + 11, y0 + 29, 76, 30, ui);
    GfxFillRect(fb, x0 + 12, y0 + 30, 74, 28, s_value);
    GfxDrawText(fb, bf, x0 + W - 10 - GfxTextWidth(bf, sample),
                y0 + 60 - bf->baseline, sample, fg);
}

/* sample is drawn in the colours being chosen; the page's own words switch to
 * black or white when those are too close together to read. */
void color_pick_draw(GfxFb *fb, int x0, int y0, int W, int H, const char *sample)
{
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    GfxColor fg = s_background ? s_other : s_value;
    GfxColor bg = s_background ? s_value : s_other;
    int ok = readable();
    GfxColor ui = fg;
    if (!ok) ui = luma(bg) > 127 ? GFX_BLACK : GFX_WHITE;

    GfxFillRect(fb, x0, y0, W, H, bg);
    if (s_bars) {
        draw_preview(fb, x0, y0, W, sample, fg, ui);
        draw_bars(fb, x0, y0, ui, bg);
    } else {
        GfxDrawText(fb, mf, x0 + 12, y0 + 6, s_background ? "Background" : "Text colour", ui);
        GfxDrawText(fb, mf, x0 + W - 12 - GfxTextWidth(mf, sample), y0 + 6, sample, fg);
        draw_grid(fb, x0, y0, W);
    }

    const char *hint = !s_bars ? HINT_LEFT HINT_UPDOWN HINT_RIGHT " choose    Space  next    Esc  back"
                     : ok      ? HINT_UPDOWN " choose    " HINT_SIDES " change    Space  save"
                               : "Too close to read      Esc  back";
    draw_hint(fb, x0, W, y0 + H - sf->line_height - 6, hint, ui);
}
