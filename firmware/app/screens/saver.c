#include "extras.h"

/* Screensaver: after a minute without a key the clock page makes way for a
 * penguin. It waddles in, stops to look around, hops, then slides
 * off on its belly. Any key brings the clock back. */

volatile u8 g_saver __attribute__((used)) = SAVER_PENGUIN;

#define ICE_Y   150
#define STOP_X  (LCD_W / 2)       /* s_x is the middle of the penguin */
#define OUT     70                /* this far off the screen it is gone */
#define FRAME_MS 50u

enum { S_WALK, S_LOOK, S_HOP, S_SLIDE, S_AWAY };
static u8  s_act;
static u32 s_t;                          /* frames in this act */
static int s_x;
static u32 s_ms;

static void act(int a) { s_act = (u8)a; s_t = 0; }

void saver_start(void)
{
    s_x = -OUT;
    act(S_WALK);
    s_ms = fr_millis();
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
    case S_SLIDE: s_x += 3 + (int)(s_t / 6u); if (s_x > LCD_W + OUT) act(S_AWAY); break;
    default:      if (s_t >= 80u) { s_x = -OUT; act(S_WALK); } break;
    }
    return 1;
}

void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static Box b;                        /* where the penguin was drawn */
    if (full) {
        GfxFbClear(fb, bg);
        GfxFillRect(fb, 0, ICE_Y, LCD_W, 2, blend565(ink, bg, 1, 2));
    } else {
        GfxFillRect(fb, b.x, b.y, b.w, b.h, bg);
    }

    int pose = POSE_SIT, frame = SIT_STILL, up = 0;
    if (s_act == S_WALK)  { pose = POSE_RUN; frame = (s_x + 200) * RUN_FRAMES / 20; }   /* 20 px a stride */
    if (s_act == S_LOOK)  frame = s_t >= 14u && s_t < 38u ? SIT_LOOK : s_t % 20u < 3u ? SIT_BLINK : SIT_STILL;
    if (s_act == S_HOP)   up = GfxSinQ12((int)(s_t % 12u) * 15) * 16 >> 12;
    if (s_act == S_SLIDE) pose = POSE_SLIDE;
    if (s_act == S_AWAY) { b.w = 0; return; }
    b = animal_draw(fb, ANIMAL_PENGUIN, pose, frame, s_x, ICE_Y - up, bg);
}
