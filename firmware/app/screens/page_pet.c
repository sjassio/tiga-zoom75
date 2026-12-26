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

static void pet_typed(u32 t_ms) { s_last_ms = t_ms; s_typed = 1; }

static void heart(GfxFb *fb, int x, int y, int s, GfxColor c)
{
    static const u8 ROW[6] = { 0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08 };
    for (int r = 0; r < 6; r++)
        for (int b = 0; b < 7; b++)
            if (ROW[r] >> b & 1) GfxFillRect(fb, x + b * s, y + r * s, s, s, c);
}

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
    if (!full) GfxFillRect(fb, 60, BOX_Y, 200, GROUND_Y - BOX_Y, bg);

    int pet = g_pet < PET_COUNT ? g_pet : ANIMAL_DOG;
    int scale = pet == ANIMAL_PENGUIN ? 4 : 5;        /* it stands upright */
    int pose = POSE_SIT, up = 0;
    if (s_mode == M_RUN)   pose = s_step & 1 ? POSE_RUN2 : POSE_RUN1;
    if (s_mode == M_NAP)   pose = POSE_SLEEP;
    if (s_mode == M_PARTY) { pose = POSE_RUN1; up = GfxSinQ12((s_step % 12) * 15) * 18 >> 12; }
    int w = animal_width(pet, pose) * scale, h = animal_height(pet, pose) * scale;
    animal_draw(fb, pet, pose, (LCD_W - w) / 2, GROUND_Y - h - up, scale, ink, bg);
    if (s_mode == M_PARTY) {
        heart(fb, 66, 76 - up / 2, 3, ink);
        heart(fb, 236, 62 - up / 2, 3, ink);
    }
    if (s_mode == M_NAP)                  /* z, zz, zzz */
        for (int i = 0; i <= s_step % 3; i++)
            GfxDrawText(fb, &font_montserrat_14, (LCD_W + w) / 2 - 4 + i * 12, GROUND_Y - h - 8 - i * 11, "z", dim);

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
    if (mode != s_mode) { s_mode = mode; s_step = 0; s_step_ms = now; return 1; }

    u32 step;
    if (mode == M_RUN) {
        u32 wpm = wpm_current();
        if (wpm > 120u) wpm = 120u;
        step = 240u - wpm * 3u / 2u;      /* 240 ms a stride down to 60 */
    } else if (mode == M_PARTY) step = 60u;
    else if (mode == M_NAP) step = 1000u;
    else return again;
    if (now - s_step_ms < step) return again;
    s_step_ms = now;
    s_step++;
    if (mode == M_RUN) s_scroll = (s_scroll + 14) % 80;
    return 1;
}

const ExtraPage page_pet = { .draw = pet_draw, .tick = pet_tick, .typed = pet_typed };
