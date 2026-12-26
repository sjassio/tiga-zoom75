#include "extras.h"
#include "stats.h"

/* Dino jump: Fn+Enter starts and jumps, everything else goes by itself. Only
 * Fn+Enter is used, because ordinary keys would also type on the computer. */

#define SCALE     2
#define GROUND_Y  140
#define DINO_X    30
#define DINO_W    (28 * SCALE)
#define DINO_H    (14 * SCALE)
#define JUMP_V    400             /* px/s: about 60 px high, 0.6 s in the air */
#define GRAVITY   1333            /* px/s^2 */
#define N_OBS     3

enum { G_READY, G_RUN, G_OVER };
typedef struct { int x16, w, h; } Obstacle;      /* x in 1/16 px */
static u8  s_state;
static Obstacle s_obs[N_OBS];
static int s_y16, s_v;            /* height above the ground (1/16 px), speed (px/s) */
static u32 s_ms, s_last_ms, s_over_ms;
static u32 s_score;
static u8  s_repaint;

static int rnd(int n) { return (rand() & 0x7FFF) % n; }
static int speed(void)            /* px/s: 140, up to 260 after 60 s */
{
    u32 v = 140u + s_ms / 500u;
    return (int)(v > 260u ? 260u : v);
}

static void place(Obstacle *o, int after16)
{
    /* always at least 0.95 s between two, so every one can be jumped */
    int gap = speed() * (95 + rnd(90)) / 100;
    o->x16 = after16 + gap * 16;
    o->w = 11 + rnd(8);
    o->h = 14 + rnd(13);
}

static void game_enter(void)
{
    u32 now = fr_millis();
    if (s_state == G_RUN) {
        if (s_y16 == 0) { s_v = JUMP_V; s_y16 = 1; }
        return;
    }
    if (s_state == G_OVER && now - s_over_ms < 500u) return;    /* a late jump */
    s_state = G_RUN; s_ms = 0; s_score = 0; s_y16 = 0; s_v = 0; s_last_ms = now;
    int x = 200 * 16;
    for (int i = 0; i < N_OBS; i++) { place(&s_obs[i], x); x = s_obs[i].x16; }
    s_repaint = 1;
}

static int hit(void)
{
    int bottom = s_y16 / 16;
    for (int i = 0; i < N_OBS; i++) {
        int x = s_obs[i].x16 / 16;
        /* a little forgiving: the tail and the nose do not count */
        if (x < DINO_X + DINO_W - 14 && x + s_obs[i].w > DINO_X + 14 && bottom < s_obs[i].h - 3)
            return 1;
    }
    return 0;
}

static void step(int ms)
{
    s_ms += (u32)ms;
    s_score = s_ms / 100u;
    u32 sc = s_score > 0xFFFFu ? 0xFFFFu : s_score;
    if (sc > g_stats.game_best) g_stats.game_best = (u16)sc;   /* counts even if you walk away */
    if (s_y16 > 0) {
        s_y16 += s_v * ms * 16 / 1000;
        s_v -= GRAVITY * ms / 1000;
        if (s_y16 <= 0) { s_y16 = 0; s_v = 0; }
    }
    int far = 0;
    for (int i = 0; i < N_OBS; i++) {
        s_obs[i].x16 -= speed() * ms * 16 / 1000;
        if (s_obs[i].x16 > far) far = s_obs[i].x16;
    }
    for (int i = 0; i < N_OBS; i++)
        if (s_obs[i].x16 < -20 * 16) place(&s_obs[i], far > LCD_W * 16 ? far : LCD_W * 16);
}

static int game_tick(u32 now)
{
    if (s_state != G_RUN) return s_repaint;
    u32 dt = now - s_last_ms;
    if (dt > 500u) { s_state = G_READY; s_repaint = 1; return 1; }   /* was on another page */
    if (dt < 25u) return s_repaint;
    s_last_ms = now;
    while (dt && s_state == G_RUN) {             /* small steps: nothing is skipped */
        int d = dt > 10u ? 10 : (int)dt;
        step(d);
        dt -= (u32)d;
        if (hit()) {
            s_state = G_OVER; s_over_ms = now; s_repaint = 1;
        }
    }
    return 1;
}

/* A boulder: narrower towards the top. */
static void rock(GfxFb *fb, int x, int w, int h, GfxColor c)
{
    int y = GROUND_Y - h;
    GfxFillRect(fb, x + w / 3, y, w - 2 * (w / 3), 3, c);
    GfxFillRect(fb, x + 2, y + 3, w - 4, h / 2 - 3, c);
    GfxFillRect(fb, x, y + h / 2, w, h - h / 2, c);
}

static void game_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    GfxColor dim = blend565(ink, bg, 1, 2);
    static u32 score_shown;
    static int dino_y;                            /* where things were drawn last */
    static int ox[N_OBS], ow[N_OBS], oh[N_OBS];
    char t[24]; int n;

    if (s_repaint) { s_repaint = 0; full = 1; }
    if (full) {
        GfxFbClear(fb, bg);
        GfxFillRect(fb, 0, GROUND_Y, LCD_W, 2, dim);
        GfxDrawText(fb, sf, PAGE_SIDE, 6, "DINO JUMP", ink);
        score_shown = 0xFFFFFFFFu;
    } else {
        GfxFillRect(fb, DINO_X, dino_y, DINO_W, DINO_H, bg);
        for (int i = 0; i < N_OBS; i++)
            GfxFillRect(fb, ox[i], GROUND_Y - oh[i], ow[i], oh[i], bg);
    }

    int pose = s_state == G_READY ? POSE_SIT
             : s_y16 > 0 || (s_ms / 90u & 1u) ? POSE_RUN1 : POSE_RUN2;
    dino_y = GROUND_Y - DINO_H - s_y16 / 16;
    if (s_state == G_READY) dino_y = GROUND_Y - DINO_H;
    animal_draw(fb, ANIMAL_DINO, pose, DINO_X, dino_y, SCALE, ink, bg);
    for (int i = 0; i < N_OBS; i++) {
        ox[i] = s_obs[i].x16 / 16; ow[i] = s_obs[i].w; oh[i] = s_obs[i].h;
        if (s_state != G_READY) rock(fb, ox[i], ow[i], oh[i], ink);
    }

    u32 sc = s_state == G_READY ? g_stats.game_best : s_score;
    if (sc != score_shown) {
        score_shown = sc;
        n = 0;
        if (s_state == G_READY) for (const char *p = "Best "; *p; ) t[n++] = *p++;
        fmt_num(t + n, sc);
        GfxFillRect(fb, 200, 6, LCD_W - 200, sf->line_height, bg);
        GfxDrawText(fb, sf, LCD_W - PAGE_SIDE - GfxTextWidth(sf, t), 6, t, ink);
    }
    if (!full || s_state == G_RUN) return;
    if (s_state == G_OVER) {
        n = 0;
        for (const char *p = "Best "; *p; ) t[n++] = *p++;
        fmt_num(t + n, g_stats.game_best);
        text_center(fb, mf, 0, LCD_W, 28, t, ink);
    }
    text_center(fb, sf, 0, LCD_W, LCD_H - sf->line_height - 4,
                s_state == G_OVER ? "Fn+Enter  again" : "Fn+Enter  start, then jump", dim);
}

const ExtraPage page_game = { .draw = game_draw, .tick = game_tick, .enter = game_enter };
