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
#define PACE_EASE_MS  350u        /* how quickly the pace follows, so it does not twitch */
static u32 s_wpm16;               /* eased typing speed, in 1/16 WPM */
static u32 s_phase;               /* place in the stride, in 1/1024 frame */
static u32 s_run_ms;
static u8  s_gallop;              /* the dogs stretch out at high speed */
#define GALLOP_ON     65u         /* WPM */
#define GALLOP_OFF    55u

static int pet(void) { return g_pet < PET_COUNT ? g_pet : ANIMAL_DOG; }

/* Advance the run to now. 1 when there is something new to draw. */
static int run_step(u32 now)
{
    u32 dt = now - s_run_ms;
    if (dt == 0u) return 0;
    if (dt > 100u) dt = 100u;
    s_run_ms = now;
    u32 want = wpm_current();
    if (want > PACE_MAX_WPM) want = PACE_MAX_WPM;
    s_wpm16 = (s_wpm16 * (PACE_EASE_MS - dt) + want * 16u * dt) / PACE_EASE_MS;

    /* frames a second: 4 at a crawl, 25 at 60 WPM, 46 at 120 (6 make a stride) */
    u32 wpm = s_wpm16 / 16u, milli_fps = 4000u + s_wpm16 * 350u / 16u;
    s_gallop = animal_has(pet(), POSE_GALLOP) && wpm >= (s_gallop ? GALLOP_OFF : GALLOP_ON);
    /* fewer, much longer strides: otherwise the legs are a blur */
    if (s_gallop) milli_fps = milli_fps * 7u / 10u;
    u32 was = s_phase >> 10;
    s_phase += milli_fps * dt * 1024u / 1000000u;
    u32 frames = (s_phase >> 10) - was;
    if (!frames) return 0;
    s_phase %= RUN_FRAMES << 10;
    s_step = (u8)(s_phase >> 10);
    /* longer strides at speed: 9 pixels a frame up to 15, in a gallop 16 up to 23 */
    u32 px = s_gallop ? 10u + wpm / 9u : 9u + wpm / 20u;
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
    if (s_mode == M_RUN)   { pose = s_gallop ? POSE_GALLOP : POSE_RUN; frame = s_step; }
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
        s_wpm16 = s_phase = 0; s_gallop = 0;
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
