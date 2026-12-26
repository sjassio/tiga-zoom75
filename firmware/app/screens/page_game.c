#include "extras.h"
#include "stats.h"

/* Dino jump: an endless run through the desert, faster and faster. Fn+Enter
 * starts and jumps, everything else goes by itself. Only Fn+Enter is used, because ordinary keys would also type on the computer. */

#define SCALE     2
#define GROUND_Y  140
#define DINO_X    30
#define DINO_W    (24 * SCALE)
#define DINO_H    (20 * SCALE)
#define JUMP_V    400             /* px/s: about 60 px high, 0.6 s in the air */
#define GRAVITY   1333            /* px/s^2 */
#define N_OBS     3

enum { G_READY, G_RUN, G_OVER };
typedef struct { int x16, w, h, kind; } Obstacle; /* x in 1/16 px */
static u8  s_state;
static Obstacle s_obs[N_OBS];
static int s_y16, s_v;            /* height above the ground (1/16 px), speed (px/s) */
static u32 s_ms, s_last_ms, s_over_ms;
static u32 s_score;
static int s_way16;               /* distance run, for the ground (1/16 px) */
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
    static const u8 SIZE[3][2] = { { 14, 20 }, { 18, 28 }, { 27, 20 } };
    o->kind = rnd(3);                 /* small, tall, two small ones */
    o->w = SIZE[o->kind][0];
    o->h = SIZE[o->kind][1];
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
        if (x < DINO_X + DINO_W - 12 && x + s_obs[i].w > DINO_X + 12 && bottom < s_obs[i].h - 3)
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
    s_way16 = (s_way16 + speed() * ms * 16 / 1000) % (160 * 16);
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

/* One cactus: a stem with an arm on either side. */
static void cactus(GfxFb *fb, int x, int w, int h, GfxColor c)
{
    int y = GROUND_Y - h, m = x + w / 2;
    GfxFillRect(fb, m - 2, y, 4, 2, c);
    GfxFillRect(fb, m - 3, y + 2, 6, h - 2, c);
    GfxFillRect(fb, x, y + h / 3, 3, h / 3, c);                 /* left arm */
    GfxFillRect(fb, x, y + h * 2 / 3 - 3, w / 2, 3, c);
    GfxFillRect(fb, x + w - 3, y + h / 5, 3, h / 3, c);         /* right arm, higher */
    GfxFillRect(fb, m, y + h / 5 + h / 3 - 3, w / 2, 3, c);
}

static void obstacle(GfxFb *fb, const Obstacle *o, GfxColor c)
{
    int x = o->x16 / 16;
    if (o->kind < 2) { cactus(fb, x, o->w, o->h, c); return; }
    cactus(fb, x, 13, o->h, c);
    cactus(fb, x + 14, 13, o->h - 4, c);
}

#define CLOUDS 3
#define CLOUD_W 40
#define CLOUD_H 11
static int cloud_x(int i)             /* slowly to the left, round and round */
{
    int span = LCD_W + CLOUD_W + 20;
    return (int)((u32)(i * 127 + span * 64) - s_ms / 60u) % span - CLOUD_W;
}

static void cloud(GfxFb *fb, int x, int y, GfxColor c)
{
    GfxFillRect(fb, x, y + 8, CLOUD_W, 3, c);
    GfxFillRect(fb, x + 6, y + 4, 26, 4, c);
    GfxFillRect(fb, x + 12, y, 12, 4, c);
}

static int digits(char *b, u32 v)     /* 00054 */
{
    if (v > 99999u) v = 99999u;
    for (int i = 4; i >= 0; i--) { b[i] = (char)('0' + v % 10u); v /= 10u; }
    b[5] = 0;
    return 5;
}

static void game_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static const u8 CLOUD_Y[CLOUDS] = { 34, 58, 44 };
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    static u32 score_shown;
    static u8 night_shown;
    static int dino_y;                           /* where things were drawn last */
    static int ox[N_OBS], ow[N_OBS], oh[N_OBS], cx[CLOUDS];
    char t[24];

    /* day and night change places every 500 points */
    u8 night = s_state != G_READY && (s_score / 500u & 1u);
    if (night) { GfxColor c = ink; ink = bg; bg = c; }
    if (night != night_shown) { night_shown = night; full = 1; }
    GfxColor dim = blend565(ink, bg, 1, 2), faint = blend565(ink, bg, 1, 4);

    if (s_repaint) { s_repaint = 0; full = 1; }
    if (full) {
        GfxFbClear(fb, bg);
        score_shown = 0xFFFFFFFFu;
    } else {
        GfxFillRect(fb, DINO_X, dino_y, DINO_W, DINO_H, bg);
        for (int i = 0; i < N_OBS; i++)
            GfxFillRect(fb, ox[i], GROUND_Y - oh[i], ow[i], oh[i], bg);
        for (int i = 0; i < CLOUDS; i++)
            GfxFillRect(fb, cx[i], CLOUD_Y[i], CLOUD_W, CLOUD_H, bg);
        GfxFillRect(fb, 0, GROUND_Y, LCD_W, 9, bg);
    }

    for (int i = 0; i < CLOUDS; i++) { cx[i] = cloud_x(i); cloud(fb, cx[i], CLOUD_Y[i], faint); }

    /* the ground: a line, with stones and sand that run past */
    GfxFillRect(fb, 0, GROUND_Y, LCD_W, 2, dim);
    static const u8 SAND[8][3] = {               /* x, y, width in a 160 px stretch */
        { 4, 4, 5 }, { 25, 7, 3 }, { 47, 5, 8 }, { 70, 4, 2 },
        { 88, 7, 6 }, { 109, 5, 3 }, { 126, 4, 7 }, { 149, 7, 4 },
    };
    for (int i = 0; i < 8; i++)
        for (int x = SAND[i][0] - s_way16 / 16 % 160; x < LCD_W; x += 160)
            GfxFillRect(fb, x, GROUND_Y + SAND[i][1], SAND[i][2], 2, dim);

    for (int i = 0; i < N_OBS; i++) {
        ox[i] = s_obs[i].x16 / 16; ow[i] = s_obs[i].w; oh[i] = s_obs[i].h;
        if (s_state != G_READY) obstacle(fb, &s_obs[i], ink);
    }
    int pose = s_state == G_READY || s_y16 > 0 || (s_ms / 90u & 1u) ? POSE_RUN1 : POSE_RUN2;
    dino_y = GROUND_Y - DINO_H - (s_state == G_READY ? 0 : s_y16 / 16);
    animal_draw(fb, ANIMAL_DINO, pose, DINO_X, dino_y, SCALE, ink, bg);

    /* the score blinks for a moment at every 100 */
    int blink = s_state == G_RUN && s_score >= 100u && s_score % 100u < 8u && (s_score & 2u);
    u32 sc = s_state == G_READY ? 0u : s_score;
    if (blink) sc = 0xFFFFFFFEu;
    if (sc != score_shown) {
        score_shown = sc;
        int sx = LCD_W - PAGE_SIDE - GfxTextWidth(sf, "00000");
        GfxFillRect(fb, 160, 6, LCD_W - 160, sf->line_height, bg);
        t[0] = 'H'; t[1] = 'I'; t[2] = ' ';
        digits(t + 3, g_stats.game_best);
        GfxDrawText(fb, sf, sx - 14 - GfxTextWidth(sf, t), 6, t, dim);
        digits(t, sc);
        if (!blink) GfxDrawText(fb, sf, sx, 6, t, ink);
    }
    if (!full || s_state == G_RUN) return;
    if (s_state == G_OVER) text_center(fb, mf, 0, LCD_W, 54, "GAME OVER", ink);
    text_center(fb, sf, 0, LCD_W, LCD_H - sf->line_height - 4,
                s_state == G_OVER ? "Fn+Enter  again" : "Fn+Enter  start, then jump", dim);
}

const ExtraPage page_game = { .draw = game_draw, .tick = game_tick, .enter = game_enter };
