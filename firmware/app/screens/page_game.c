#include "extras.h"
#include "stats.h"

/* Dino jump: an endless run through the desert, faster and faster. Space (or
 * Fn+Enter) starts and jumps, everything else goes by itself. The keyboard also
 * sends Space to the computer; Fn+Enter it does not. */

#define GROUND_Y  140
#define DINO_X    48              /* its middle; the tail and the head do not count for a hit */
#define DINO_HALF 11
#define DINO_TALL 40              /* a little less than the drawing */
#define JUMP_V    400             /* px/s: about 60 px high, 0.6 s in the air */
#define GRAVITY   1333            /* px/s^2 */
#define N_OBS     3
#define GROUND_LOOP 160           /* px, one stretch of sand */
#define STRIDE    36              /* px, one step of the dino */
#define LEGS_MAX  220             /* px/s; faster legs than this only flicker */
#define FLYERS_FROM 250u          /* score at which the first flying reptile may come */

enum { G_READY, G_RUN, G_OVER };
/* Cactuses: small, tall, two small ones. Flying: low, to jump over, and high, to
 * run under without a jump. */
enum { O_SMALL, O_TALL, O_TWO, O_LOW, O_HIGH };
typedef struct { int x16, w, h, kind; } Obstacle; /* x in 1/16 px, h = its top above the ground */
#define FLY_LOW   2               /* how high the drawing hangs */
#define FLY_HIGH  46
static u8  s_state;
static Obstacle s_obs[N_OBS];
static int s_y16, s_v;            /* height above the ground (1/16 px), speed (px/s) */
static u32 s_ms, s_last_ms, s_over_ms;
static u32 s_score;
static int s_way16, s_legs16;     /* distance run, for the ground and the legs (1/16 px) */
static u8  s_repaint;

static int rnd(int n) { return (rand() & 0x7FFF) % n; }
/* px/s: from 150 it never stops growing, but slower and slower: 315 after half
 * a minute, 400 after one, 470 at 1000 points, 595 at 3000, never quite 700. A
 * jump takes 0.6 s and two obstacles are 0.95 s apart at any speed, so what gets
 * harder is seeing them in time. */
static int speed(void)
{
    u32 t = s_ms / 100u;
    return (int)(150u + 550u * t / (t + 700u));
}

static void place(Obstacle *o, int after16)
{
    /* always at least 0.95 s between two, so every one can be jumped */
    int spare = s_score < 1125u ? 90 - (int)(s_score / 25u) : 45;    /* closer together later on */
    int gap = speed() * (95 + rnd(spare)) / 100;
    o->x16 = after16 + gap * 16;
    static const u8 SIZE[5][2] = { { 14, 20 }, { 18, 28 }, { 27, 20 }, { 24, 26 }, { 24, 70 } };
    o->kind = rnd(s_score >= FLYERS_FROM ? 5 : 3);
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

static void game_key(u8 code) { if (code == HID_SPACE) game_enter(); }

static int hit(void)
{
    int bottom = s_y16 / 16;
    for (int i = 0; i < N_OBS; i++) {
        int x = s_obs[i].x16 / 16;
        if (x < DINO_X + DINO_HALF && x + s_obs[i].w > DINO_X - DINO_HALF && bottom < s_obs[i].h - 3
            && (s_obs[i].kind != O_HIGH || bottom + DINO_TALL > FLY_HIGH + 8))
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
    s_way16 = (s_way16 + speed() * ms * 16 / 1000) % (GROUND_LOOP * 16);
    int legs = speed() < LEGS_MAX ? speed() : LEGS_MAX;
    s_legs16 = (s_legs16 + legs * ms * 16 / 1000) % (STRIDE * 16);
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

#define CLOUDS 3
#define CLOUD_W 44
#define CLOUD_H 16
static int cloud_x(int i)             /* slowly to the left, round and round */
{
    int span = LCD_W + CLOUD_W + 20;
    return (int)((u32)(i * 127 + span * 64) - s_ms / 60u) % span - CLOUD_W;
}

static void clear(GfxFb *fb, const Box *b, GfxColor bg) { GfxFillRect(fb, b->x, b->y, b->w, b->h, bg); }

static void game_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    static const u8 CLOUD_Y[CLOUDS] = { 34, 58, 44 };
    const GfxFont *sf = &font_montserrat_14, *mf = &font_montserrat_24;
    static u32 score_shown;
    static u8 night_shown;
    static Box dino, obs[N_OBS], sky[CLOUDS];    /* where things were drawn last */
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
        clear(fb, &dino, bg);
        for (int i = 0; i < N_OBS; i++) clear(fb, &obs[i], bg);
        for (int i = 0; i < CLOUDS; i++) clear(fb, &sky[i], bg);
        GfxFillRect(fb, 0, GROUND_Y, LCD_W, 9, bg);
    }

    for (int i = 0; i < CLOUDS; i++) 
        sky[i] = animal_draw_plain(fb, ANIMAL_SCENE, POSE_CLOUD, 0, cloud_x(i) + CLOUD_W / 2,
                                   CLOUD_Y[i] + CLOUD_H, faint, bg);

    /* the ground: a line, with stones and sand that run past */
    GfxFillRect(fb, 0, GROUND_Y, LCD_W, 2, dim);
    static const u8 SAND[8][3] = {               /* x, y, width in a 160 px stretch */
        { 4, 4, 5 }, { 25, 7, 3 }, { 47, 5, 8 }, { 70, 4, 2 },
        { 88, 7, 6 }, { 109, 5, 3 }, { 126, 4, 7 }, { 149, 7, 4 },
    };
    for (int i = 0; i < 8; i++)
        for (int x = SAND[i][0] - s_way16 / 16 % 160; x < LCD_W; x += 160)
            GfxFillRect(fb, x, GROUND_Y + SAND[i][1], SAND[i][2], 2, dim);

    for (int i = 0; i < N_OBS && s_state != G_READY; i++) {
        const Obstacle *o = &s_obs[i];
        int fly = o->kind >= O_LOW;
        obs[i] = animal_draw(fb, ANIMAL_SCENE, fly ? POSE_FLYER : POSE_CACTUS, fly ? (int)(s_ms / 70u) : o->kind,
                             o->x16 / 16 + o->w / 2,
                             GROUND_Y - (o->kind == O_HIGH ? FLY_HIGH : fly ? FLY_LOW : 0), bg);
    }
    int still = s_state != G_RUN || s_y16 > 0;
    dino = animal_draw(fb, ANIMAL_DINO, still ? POSE_SIT : POSE_RUN,
                       s_state == G_OVER ? DINO_HIT : s_state == G_READY ? DINO_STILL
                           : still ? DINO_ROAR : s_legs16 / 16 / 6,
                       DINO_X, GROUND_Y - (s_state == G_READY ? 0 : s_y16 / 16), bg);

    /* the score blinks for a moment at every 100 */
    int blink = s_state == G_RUN && s_score >= 100u && s_score % 100u < 8u && (s_score & 2u);
    u32 sc = s_state == G_READY ? 0u : s_score;
    if (blink) sc = 0xFFFFFFFEu;
    if (sc != score_shown) {
        score_shown = sc;
        int right = LCD_W - PAGE_SIDE, hi = right - GfxTextWidth(sf, "00.000") - 14;
        GfxFillRect(fb, 160, 6, LCD_W - 160, sf->line_height, bg);
        int n = 0;
        for (const char *p = "Best "; *p; ) t[n++] = *p++;
        fmt_num(t + n, g_stats.game_best);
        GfxDrawText(fb, sf, hi - GfxTextWidth(sf, t), 6, t, dim);
        fmt_num(t, sc);
        if (!blink) GfxDrawText(fb, sf, right - GfxTextWidth(sf, t), 6, t, ink);
    }
    if (!full || s_state == G_RUN) return;
    if (s_state == G_OVER) text_center(fb, mf, 0, LCD_W, 26, "GAME OVER", ink);
    text_center(fb, sf, 0, LCD_W, LCD_H - sf->line_height - 4,
                s_state == G_OVER ? "Space  again" : "Space  start, then jump", dim);
}

const ExtraPage page_game = { .name = "Dino jump", .draw = game_draw, .tick = game_tick, .key = game_key, .enter = game_enter };
