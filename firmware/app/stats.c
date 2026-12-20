#include "stats.h"
#include "firmware.h"   /* lcd_rtc_get_live */
#include "timer.h"      /* fr_millis */

volatile stats_t g_stats __attribute__((used)) = { .magic = STATS_MAGIC };

static u8  s_record;            /* pending STATS_REC_* bits */
static u32 s_hour_rec_ms;       /* last 60-minute record shown (fr_millis); 0 = never */

/* Keys per minute for the last 60 minutes (a ring indexed by minute). Not
 * saved across reloads: it only feeds "last 60 min" and its record. */
static u16 s_min[60];
static u32 s_min_now;           /* minute number (fr_millis / 60000) of the newest slot */

static void min_advance(void)
{
    u32 m = fr_millis() / 60000u;
    if (m == s_min_now) return;
    u32 gap = m - s_min_now;
    if (gap > 60u) gap = 60u;
    for (u32 i = 1; i <= gap; i++) s_min[(s_min_now + i) % 60u] = 0;
    s_min_now = m;
}

u32 stats_last60(void)
{
    min_advance();
    u32 sum = 0;
    for (int i = 0; i < 60; i++) sum += s_min[i];
    return sum;
}
static u8  s_day_done;          /* today's record already celebrated */
static u32 s_last_check_ms;

/* Days since 1970-01-01 (proleptic Gregorian), for "was that yesterday?". */
static s32 days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Bring the counters to today's date. Returns the current hour, or -1 when
 * the display's clock has not been set yet (then nothing is counted). */
static int roll(void)
{
    lcd_rtc_live_t rt;
    lcd_rtc_get_live(&rt);
    if (!rt.year || !rt.month || !rt.day || rt.hour > 23u) return -1;

    if (g_stats.magic != STATS_MAGIC) {          /* host wrote junk: start over */
        g_stats.magic = STATS_MAGIC;
        g_stats.year = 0;
        g_stats.best_day = 0;
        g_stats.best_hour = 0;
        g_stats.yesterday = 0;
    }
    if (g_stats.year != rt.year || g_stats.month != rt.month || g_stats.day != rt.day) {
        u32 carried = 0;
        if (g_stats.year &&
            days_from_civil(rt.year, rt.month, rt.day)
              - days_from_civil(g_stats.year, g_stats.month, g_stats.day) == 1)
            carried = g_stats.today;
        g_stats.yesterday = carried;
        g_stats.today = 0;
        for (int i = 0; i < 24; i++) g_stats.hours[i] = 0;
        g_stats.year  = (u16)rt.year;
        g_stats.month = (u8)rt.month;
        g_stats.day   = (u8)rt.day;
        s_day_done = 0;
    }
    return (int)rt.hour;
}

int stats_hour_now(void) { return roll(); }

void stats_tick(void)
{
    u32 now = fr_millis();
    if (now - s_last_check_ms < 1000u) return;
    s_last_check_ms = now;
    (void)roll();
}

void stats_key(void)
{
    int h = roll();
    if (h < 0) return;

    if (g_stats.hours[h] < 0xFFFFu) g_stats.hours[h]++;
    g_stats.today++;

    min_advance();
    if (s_min[s_min_now % 60u] < 0xFFFFu) s_min[s_min_now % 60u]++;
    u32 l60 = stats_last60();
    if (l60 > g_stats.best_hour) {
        /* celebrate once, then not again for an hour while the record grows */
        u32 now = fr_millis();
        if (g_stats.best_hour >= STATS_HOUR_MIN_REC
            && (s_hour_rec_ms == 0u || now - s_hour_rec_ms >= 3600000u)) {
            s_record |= STATS_REC_HOUR;
            s_hour_rec_ms = now ? now : 1u;
        }
        g_stats.best_hour = (u16)(l60 > 0xFFFFu ? 0xFFFFu : l60);
    }
    if (g_stats.today > g_stats.best_day) {
        if (g_stats.best_day >= STATS_DAY_MIN_REC && !s_day_done) {
            s_record |= STATS_REC_DAY;
            s_day_done = 1;
        }
        g_stats.best_day = g_stats.today;
    }
}

u8 stats_take_record(void)
{
    u8 r = s_record;
    s_record = 0;
    return r;
}
