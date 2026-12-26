#include "extras.h"
#include "widget_life.h"
#include "widget_wireframe.h"
#include "widget_anim.h"

/* Screensaver: after a minute without a key the clock page makes way for one
 * of the meletricks animations. Any key brings the clock back. */

volatile u8 g_saver __attribute__((used)) = SAVER_MIX;

#define CELL 8
#define COLS (LCD_W / CELL)
#define ROWS (LCD_H / CELL)
#define SEED_MS 4000u            /* a new pattern now and then: it never dies out */

static u8 s_grid[COLS * ROWS], s_next[COLS * ROWS], s_drawn[COLS * ROWS];
static LifeDemo s_life = {
    .cell_px = CELL, .cols = COLS, .rows = ROWS, .step_interval_ms = 150,
    .grid = s_grid, .next = s_next, .prev_drawn = s_drawn,
};
static WireframeDemo s_shape = { .size_pct = 240 };
static AnimDemo s_bounce = { .w = LCD_W, .h = LCD_H };
static u8  s_kind = SAVER_BOUNCE;   /* the first of a mix is then Life */
static u32 s_seed_ms;

void saver_start(void)
{
    if (g_saver == SAVER_MIX) s_kind = s_kind >= SAVER_BOUNCE ? SAVER_LIFE : (u8)(s_kind + 1u);
    else s_kind = g_saver;
    if (s_kind == SAVER_LIFE) {
        for (int i = 0; i < COLS * ROWS; i++) s_grid[i] = 0;
        for (int i = 0; i < 14; i++) LifeDemoAddRandomPattern(&s_life);
        s_seed_ms = fr_millis();
    } else if (s_kind == SAVER_SHAPE) {
        WireframeDemoSetShape(&s_shape,
                              &WIREFRAME_SHAPES[(rand() & 0x7FFF) % WIREFRAME_SHAPE_COUNT]);
    }
}

int saver_tick(void)
{
    if (s_kind == SAVER_SHAPE)  return WireframeDemoTick(&s_shape);
    if (s_kind == SAVER_BOUNCE) return AnimDemoTick(&s_bounce);
    u32 now = fr_millis();
    if (now - s_seed_ms >= SEED_MS) { s_seed_ms = now; LifeDemoAddRandomPattern(&s_life); }
    return LifeDemoTick(&s_life);
}

void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    GfxRenderingTile tile = { fb, { 0, 0, LCD_W, LCD_H } };
    if (full) {
        GfxFbClear(fb, bg);
        for (int i = 0; i < COLS * ROWS; i++) s_drawn[i] = 0;
        s_shape.has_prev = 0;
        s_bounce.prev_count = 0;
    }
    s_life.color = s_shape.Color = s_bounce.Color = ink;
    s_life.bg_color = s_shape.BgColor = s_bounce.BgColor = bg;
    if (s_kind == SAVER_SHAPE)       WireframeDemoDraw(&tile, &s_shape);
    else if (s_kind == SAVER_BOUNCE) AnimDemoDraw(&tile, &s_bounce);
    else                             LifeDemoDraw(&tile, &s_life);
}
