#include "extras.h"

/* Screensaver: after a minute without a key the clock page makes way for a
 * penguin in the snow. It waddles in, stops to look around, hops, then slides
 * off on its belly. Any key brings the clock back. */

volatile u8 g_saver __attribute__((used)) = SAVER_PENGUIN;

#define SCALE   4
#define ICE_Y   150
#define FLAKES  26
#define STOP_X  116
#define FRAME_MS 50u

enum { S_WALK, S_LOOK, S_HOP, S_SLIDE, S_AWAY };
static u8  s_act;
static u32 s_t;                          /* frames in this act */
static int s_x;
static u32 s_ms;
static struct { s16 x, y; u8 size, speed; } s_snow[FLAKES];

static int rnd(int n) { return (rand() & 0x7FFF) % n; }
static void act(int a) { s_act = (u8)a; s_t = 0; }

void saver_start(void)
{
    s_x = -18 * SCALE;
    act(S_WALK);
    s_ms = fr_millis();
    for (int i = 0; i < FLAKES; i++) {
        s_snow[i].x = (s16)rnd(LCD_W);
        s_snow[i].y = (s16)rnd(ICE_Y - 4);
        s_snow[i].size = (u8)(2 + rnd(2));
        s_snow[i].speed = (u8)(1 + rnd(2));
    }
}

int saver_tick(void)
{
    u32 now = fr_millis();
    if (now - s_ms < FRAME_MS) return 0;
    s_ms = now;
    s_t++;
    switch (s_act) {
    case S_WALK:  s_x += 1; if (s_x >= STOP_X) act(S_LOOK); break;
    case S_LOOK:  if (s_t >= 60u) act(S_HOP); break;
    case S_HOP:   if (s_t >= 24u) act(S_SLIDE); break;
    case S_SLIDE: s_x += 3 + (int)(s_t / 6u); if (s_x > LCD_W) act(S_AWAY); break;
    default:      if (s_t >= 80u) { s_x = -18 * SCALE; act(S_WALK); } break;
    }
    return 1;
}

void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static int px, py, pw, ph;           /* where the penguin was drawn */
    static struct { s16 x, y; u8 size; } was[FLAKES];
    GfxColor snow = blend565(ink, bg, 1, 2);
    if (full) {
        GfxFbClear(fb, bg);
        GfxFillRect(fb, 0, ICE_Y, LCD_W, 2, snow);
    } else {
        GfxFillRect(fb, px, py, pw, ph, bg);
        for (int i = 0; i < FLAKES; i++)
            GfxFillRect(fb, was[i].x, was[i].y, was[i].size, was[i].size, bg);
    }

    static u32 moved;                    /* the snow falls once per frame, not per draw */
    int fall = moved != s_ms;
    moved = s_ms;
    for (int i = 0; i < FLAKES; i++) {
        if (fall) {
            s_snow[i].y = (s16)(s_snow[i].y + s_snow[i].speed);
            if (s_snow[i].y + s_snow[i].size > ICE_Y) {
                s_snow[i].y = 0; s_snow[i].x = (s16)rnd(LCD_W - 3);
            }
        }
        was[i].x = s_snow[i].x; was[i].y = s_snow[i].y; was[i].size = s_snow[i].size;
        GfxFillRect(fb, was[i].x, was[i].y, was[i].size, was[i].size, snow);
    }

    int pose = POSE_SIT, up = 0;
    if (s_act == S_WALK)  { pose = s_t / 7u & 1u ? POSE_RUN2 : POSE_RUN1; up = s_t / 7u & 1u ? 2 : 0; }
    if (s_act == S_HOP)   { up = GfxSinQ12((int)(s_t % 12u) * 15) * 16 >> 12; pose = up > 4 ? POSE_RUN2 : POSE_SIT; }
    if (s_act == S_SLIDE) pose = POSE_SLIDE;
    pw = animal_width(ANIMAL_PENGUIN, pose) * SCALE;
    ph = animal_height(ANIMAL_PENGUIN, pose) * SCALE;
    px = s_x; py = ICE_Y - ph - up;
    if (s_act == S_AWAY) { pw = 0; return; }
    animal_draw(fb, ANIMAL_PENGUIN, pose, px, py, SCALE, ink, bg);
}
