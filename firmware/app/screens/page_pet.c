#include "extras.h"
#include "stats.h"
#include "wpm.h"

/* Typing pet: an animal that runs while you type, faster when you type faster,
 * sits down when you stop, falls asleep after a while and jumps for joy when
 * you beat a record. */

/* Which animal: ANIMAL_DOG, _CAT or _PENGUIN, chosen on the settings page. */
volatile u8 g_pet __attribute__((used)) = ANIMAL_DOG;

#define GROUND_Y  146
#define BOX_Y     42              /* the band the animal moves in */
#define SIT_MS    1500u
#define NAP_MS    20000u
#define PARTY_MS  4000u

enum { M_RUN, M_SIT, M_NAP, M_PARTY };
static u8  s_mode = M_NAP, s_step;
static u8  s_typed;               /* s_last_ms is valid */
static u32 s_last_ms, s_step_ms, s_party_ms;
static int s_scroll;

/* Running pace. It follows the typing speed and runs on the clock, so a slow
 * display skips frames instead of slowing the animal down. */
#define PACE_MAX_WPM  120u
#define PACE_EASE_MS  400         /* evens out the typing speed between keys */
#define PACE_UP       28          /* WPM a second: speeding up takes a while, so every */
#define PACE_DOWN     45          /* gait gets its turn */
static int s_want, s_pace;        /* evened out speed and the animal's own, in 1/1000 WPM */
static u32 s_phase;               /* place in the stride, in 1/1024 frame */
static u32 s_run_ms;

/* The dogs change gait as they speed up. The others trot at every speed. */
typedef struct { u8 pose, from, px0, px1; } Gait;   /* from = WPM; px a frame, slowest and fastest */
static const Gait GAITS[] = {
    { POSE_WALK,   0,  5,  7 },
    { POSE_RUN,    22, 8,  12 },                    /* a trot */
    { POSE_CANTER, 50, 13, 17 },
    { POSE_GALLOP, 78, 18, 23 },
    { 0, PACE_MAX_WPM, 0, 0 },
};
#define GAIT_COUNT ((int)(sizeof GAITS / sizeof GAITS[0]) - 1)
#define GAIT_BACK 5u                                /* WPM below "from" to fall back */
static const Gait TROT_ONLY[] = { { POSE_RUN, 0, 9, 15 }, { 0, PACE_MAX_WPM, 0, 0 } };
static int s_gait;

static int pet(void) { return g_pet < PET_COUNT ? g_pet : ANIMAL_DOG; }
static const Gait *gait(void) { return animal_has(pet(), POSE_WALK) ? &GAITS[s_gait] : TROT_ONLY; }

/* Advance the run to now. 1 when there is something new to draw. */
static int run_step(u32 now)
{
    u32 dt = now - s_run_ms;
    if (dt == 0u) return 0;
    if (dt > 100u) dt = 100u;
    s_run_ms = now;
    int want = (int)wpm_current(), ms = (int)dt;
    if (want > (int)PACE_MAX_WPM) want = (int)PACE_MAX_WPM;
    s_want += (want * 1000 - s_want) * ms / PACE_EASE_MS;
    int step = s_want - s_pace;
    if (step > PACE_UP * ms)    step = PACE_UP * ms;
    if (step < -PACE_DOWN * ms) step = -PACE_DOWN * ms;
    s_pace += step;

    u32 wpm = (u32)s_pace / 1000u;
    if (s_gait + 1 < GAIT_COUNT && wpm >= GAITS[s_gait + 1].from) s_gait++;
    else if (s_gait > 0 && wpm + GAIT_BACK < GAITS[s_gait].from) s_gait--;

    /* The ground: 30 px/s at a crawl, 300 at 60 WPM, 750 at 120. The legs keep up
     * with it: each gait takes longer strides than the one before, so they
     * never turn into a blur. */
    const Gait *g = gait();
    u32 from = g[0].from, span = g[1].from - from;
    u32 in = wpm < from ? 0u : wpm - from > span ? span : wpm - from;
    u32 px = g->px0 + (u32)(g->px1 - g->px0) * in / span;
    u32 speed = 30u + 3u * wpm + wpm * wpm / 40u;
    u32 was = s_phase >> 10;
    s_phase += speed * dt * 1024u / (px * 1000u);
    u32 frames = (s_phase >> 10) - was;
    if (!frames) return 0;
    s_phase %= RUN_FRAMES << 10;
    s_step = (u8)(s_phase >> 10);
    s_scroll = (int)(((u32)s_scroll + frames * px) % 80u);
    return 1;
}

static void pet_typed(u32 t_ms) { s_last_ms = t_ms; s_typed = 1; }

static void pet_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
    GfxColor dim = blend565(ink, bg, 1, 2);
    static u8 s_minute = 0xFFu, s_pet = 0xFFu;
    lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
    if (full || rt.minute != s_minute || g_pet != s_pet) {
        s_pet = g_pet;
        s_minute = rt.minute;
        full = 1;
        GfxFbClear(fb, bg);
        char t[6]; sample_time(t);
        text_center(fb, &font_montserrat_24, 0, LCD_W, 8, t, ink);
    }
    if (!full) GfxFillRect(fb, 56, BOX_Y, 208, GROUND_Y - BOX_Y, bg);

    int pose = POSE_SIT, frame = SIT_STILL, up = 0;
    if (s_mode == M_RUN)   { pose = gait()->pose; frame = s_step; }
    if (s_mode == M_SIT)   frame = s_step % 16u == 15u ? SIT_BLINK : SIT_STILL;
    if (s_mode == M_NAP)   { pose = POSE_SLEEP; frame = s_step & 1; }
    if (s_mode == M_PARTY) { pose = POSE_RUN; up = GfxSinQ12((s_step % 12) * 15) * 14 >> 12; }
    Box b = animal_draw(fb, pet(), pose, frame, LCD_W / 2, GROUND_Y - up, bg);
    if (s_mode == M_PARTY) {
        animal_draw(fb, ANIMAL_SCENE, POSE_HEART, 0, 74, 80 - up / 2, bg);
        animal_draw(fb, ANIMAL_SCENE, POSE_HEART, 0, 246, 70 - up / 2, bg);
    }
    if (s_mode == M_NAP)                  /* z, zz, zzz */
        for (int i = 0; i <= s_step % 3; i++)
            GfxDrawText(fb, &font_montserrat_14, b.x + b.w - 8 + i * 12, b.y - 6 - i * 8, "z", dim);

    /* the ground, with gaps that run past */
    GfxFillRect(fb, 0, GROUND_Y, LCD_W, 2, dim);
    for (int gx = 40 - s_scroll; gx < LCD_W; gx += 80) GfxFillRect(fb, gx, GROUND_Y, 14, 2, bg);
}

static int pet_tick(u32 now)
{
    static u8 s_min;
    lcd_rtc_live_t rt; lcd_rtc_get_live(&rt);
    int again = rt.minute != s_min;
    s_min = rt.minute;

    if (stats_take_record()) { s_party_ms = now; s_mode = M_PARTY; s_step = 0; again = 1; }
    u32 idle = now - s_last_ms;
    u8 mode = !s_typed || idle >= NAP_MS ? M_NAP : idle >= SIT_MS ? M_SIT : M_RUN;
    if (s_mode == M_PARTY && now - s_party_ms < PARTY_MS) mode = M_PARTY;
    if (mode != s_mode) {
        s_mode = mode; s_step = 0; s_step_ms = s_run_ms = now;
        s_want = s_pace = 0; s_phase = 0; s_gait = 0;
        return 1;
    }
    if (mode == M_RUN) return run_step(now) | again;

    u32 step;
    if (mode == M_PARTY) step = 60u;
    else if (mode == M_NAP) step = 1000u;
    else if (mode == M_SIT) step = 200u;
    else return again;
    if (now - s_step_ms < step) return again;
    s_step_ms = now;
    s_step++;
    return 1;
}

const ExtraPage page_pet = { .name = "Pet", .draw = pet_draw, .tick = pet_tick, .typed = pet_typed };
