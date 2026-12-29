#include "stats.h"
#include "firmware.h"   /* lcd_rtc_get_live */
#include "timer.h"      /* fr_millis */

volatile stats_t g_stats __attribute__((used)) = { .magic = STATS_MAGIC };

static u8  s_record;            /* pending STATS_REC_* bits */
static u8  s_goal_hit;          /* the goal was reached, not celebrated yet */
static u32 s_hour_rec_ms;       /* last 60-minute record shown (fr_millis); 0 = never */

/* Keys per minute for the last 60 minutes (a ring indexed by minute). Not
 * saved across reloads: it only feeds "last 60 min" and its record. */
static u16 s_min[60];
static u32 s_min_now;           /* minute number (fr_millis / 60000) of the newest slot */
/* The same ring for the average WPM over the last hour: typing keys and
 * their typing time (ms) per minute. */
static u16 s_wmin_keys[60];
static u32 s_wmin_ms[60];          /* a burst added at once can pass 65 s */

static void min_advance(void)
{
    u32 m = fr_millis() / 60000u;
    if (m == s_min_now) return;
    u32 gap = m - s_min_now;
    if (gap > 60u) gap = 60u;
    for (u32 i = 1; i <= gap; i++) {
        u32 k = (s_min_now + i) % 60u;
        s_min[k] = 0; s_wmin_keys[k] = 0; s_wmin_ms[k] = 0;
    }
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
static u32 s_today_seen;        /* g_stats.today after our last key */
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

/* The day the counts belong to. */
static u32 stats_day(void)
{
    return (u32)days_from_civil(g_stats.year, g_stats.month, g_stats.day);
}

static int is_weekend(u32 day) { return (day + 3u) % 7u >= 5u; }   /* day 0 was a Thursday */

/* The day of the counts is over: did it break the streak? */
static void streak_end_day(void)
{
    u32 d = stats_day();
    if (stats_goal_fixed() && g_stats.today >= STATS_STREAK_MIN && g_stats.today < stats_goal()
        && g_stats.goal_day != d && !is_weekend(d))
        g_stats.streak = 0;
}

/* Older builds left a broken streak standing and looked at the dates instead: it
 * was over when a day from Monday to Friday had passed since goal_day. */
static void streak_from_older_build(void)
{
    if (g_stats.streak_rule) return;
    g_stats.streak_rule = STATS_RULE_NOW;
    if (!g_stats.year) return;
    u32 d = stats_day(), g = g_stats.goal_day;
    int alive = g != 0u && g <= d && d - g <= 3u;
    for (u32 i = g + 1u; alive && i < d; i++) alive = is_weekend(i);
    if (!alive) g_stats.streak = 0;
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
        g_stats.wslot = 0;
        g_stats.goal_day = 0;
        g_stats.goal = 0;
        g_stats.streak = 0;
        g_stats.streak_best = 0;
        g_stats.streak_rule = STATS_RULE_NOW;
        g_stats.combo_best = 0;
        g_stats.game_best = 0;
        for (u32 i = 0; i < STATS_DAYS; i++) g_stats.days[i] = 0;
    }
    streak_from_older_build();
    if (g_stats.streak > g_stats.streak_best) g_stats.streak_best = g_stats.streak;   /* before a new day can end it */
    if (g_stats.year != rt.year || g_stats.month != rt.month || g_stats.day != rt.day) {
        u32 carried = 0;
        if (g_stats.year) streak_end_day();
        if (g_stats.year && g_stats.today >= STATS_DAY_MIN) {
            for (u32 i = STATS_DAYS - 1u; i > 0u; i--) g_stats.days[i] = g_stats.days[i - 1u];
            g_stats.days[0] = (u16)(g_stats.today > 0xFFFFu ? 0xFFFFu : g_stats.today);
        }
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
        s_record = 0;            /* a record not shown yet belongs to yesterday */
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

/* ---- daily goal ------------------------------------------------------------ */

int stats_goal_fixed(void)
{
    return g_stats.goal >= STATS_GOAL_STEP && g_stats.goal <= STATS_GOAL_MAX;
}

/* The number chosen in the settings, or the average of the last days with
 * typing, today left out, rounded to 100: it stays the same all day. */
u32 stats_goal(void)
{
    if (stats_goal_fixed()) return g_stats.goal;
    u32 sum = 0, n = 0;
    for (u32 i = 0; i < STATS_DAYS; i++)
        if (g_stats.days[i]) { sum += g_stats.days[i]; n++; }
    return n ? (sum / n + 50u) / 100u * 100u : STATS_GOAL_DEFAULT;
}

u32 stats_streak(void)
{
    return roll() >= 0 ? g_stats.streak : 0u;
}

u32 stats_streak_best(void)
{
    return roll() >= 0 ? g_stats.streak_best : 0u;
}

static void goal_check(void)
{
    if (g_stats.today < stats_goal()) return;
    u32 d = stats_day();
    int fixed = stats_goal_fixed();
    if (g_stats.goal_day == d && !(fixed && g_stats.streak_rule == STATS_RULE_OPEN))
        return;                                  /* counted already */
    if (fixed)
        g_stats.streak = (u16)(g_stats.streak < 0xFFFFu ? g_stats.streak + 1u : 0xFFFFu);
    g_stats.streak_rule = fixed ? STATS_RULE_NOW : STATS_RULE_OPEN;
    g_stats.goal_day = d;
    s_goal_hit = 1;
}

void stats_goal_step(int dir)
{
    u32 g = g_stats.goal > STATS_GOAL_MAX ? 0u : g_stats.goal;
    if (g == 0u) {                               /* from the average to the round number next to it */
        u32 avg = stats_goal();
        g = (dir > 0 ? avg / STATS_GOAL_STEP + 1u : (avg - 1u) / STATS_GOAL_STEP) * STATS_GOAL_STEP;
        if (g < STATS_GOAL_STEP) g = STATS_GOAL_STEP;
        if (g > STATS_GOAL_MAX)  g = STATS_GOAL_MAX;
    } else if (dir > 0) {
        g = g + STATS_GOAL_STEP > STATS_GOAL_MAX ? 0u : g + STATS_GOAL_STEP;
    } else {
        g = g < STATS_GOAL_STEP ? 0u : g - STATS_GOAL_STEP;
    }
    g_stats.goal = (u16)g;
}

void stats_key(void)
{
    int h = roll();
    if (h < 0) return;

    /* The host put saved stats back (or a new day began): when today is already
     * the best day, its record was celebrated before the reload. */
    if (g_stats.today != s_today_seen)
        s_day_done = g_stats.today && g_stats.today >= g_stats.best_day;

    if (g_stats.hours[h] < 0xFFFFu) g_stats.hours[h]++;
    g_stats.today++;
    s_today_seen = g_stats.today;

    goal_check();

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

u8 stats_take_goal(void)
{
    u8 r = s_goal_hit && g_stats.today >= stats_goal();    /* not after midnight */
    s_goal_hit = 0;
    return r;
}

u8 stats_take_record(void)
{
    u8 r = s_record;
    s_record = 0;
    return r;
}

/* ---- average WPM ---------------------------------------------------------
 * Typing keys and typing time per hour, in g_stats so they survive a reload
 * (24-hour average), and per minute (average over the last hour). */

/* Hour number of now (days since 1970 * 24 + hour), or 0 when the display's
 * clock has not been set. Brings the hour ring up to it. */
static u32 wslot_now(void)
{
    lcd_rtc_live_t rt;
    lcd_rtc_get_live(&rt);
    if (!rt.year || !rt.month || !rt.day || rt.hour > 23u) return 0;
    s32 d = days_from_civil(rt.year, rt.month, rt.day);
    if (d <= 0) return 0;
    u32 slot = (u32)d * 24u + rt.hour;
    u32 last = g_stats.wslot;
    s32 ahead = (s32)(slot - last);
    if (last == 0u || ahead >= 24 || ahead <= -24) {
        /* empty, a day or more since the last key, or the clock moved far */
        for (int i = 0; i < 24; i++) { g_stats.wkeys[i] = 0; g_stats.wtime[i] = 0; }
    } else if (ahead > 0) {
        for (u32 h = last + 1u; h <= slot; h++) {
            g_stats.wkeys[h % 24u] = 0; g_stats.wtime[h % 24u] = 0;
        }
    }                                  /* a little back (clock set): keep */
    g_stats.wslot = slot;
    return slot;
}

static u32 s_type_prev_ms;
static u8  s_type_have_prev;
static u32 s_type_rem_ms;           /* typing time not yet in whole 100 ms */
/* The burst being typed now: held back until it has lasted
 * STATS_WPM_BURST_MS, so a few quick keys do not count. */
static u32 s_burst_keys, s_burst_ms;
static u8  s_burst_ok;

static void wpm_add(u32 keys, u32 ms)
{
    min_advance();
    u32 k = s_min_now % 60u;
    s_wmin_keys[k] = (u16)(s_wmin_keys[k] + keys > 0xFFFFu ? 0xFFFFu : s_wmin_keys[k] + keys);
    s_wmin_ms[k]  += ms;

    u32 slot = wslot_now();
    if (!slot) return;
    u32 h = slot % 24u;
    u32 t = s_type_rem_ms + ms;
    s_type_rem_ms = t % 100u;
    u32 nk = g_stats.wkeys[h] + keys, nt = g_stats.wtime[h] + t / 100u;
    g_stats.wkeys[h] = (u16)(nk > 0xFFFFu ? 0xFFFFu : nk);
    g_stats.wtime[h] = (u16)(nt > 0xFFFFu ? 0xFFFFu : nt);
}

void stats_type_key(u32 t_ms)
{
    u32 gap = t_ms - s_type_prev_ms;
    int counted = s_type_have_prev && gap <= STATS_WPM_GAP_MS;
    s_type_prev_ms = t_ms;
    s_type_have_prev = 1;
    if (!counted) {                    /* first key after a pause: a new burst */
        s_burst_keys = 0; s_burst_ms = 0; s_burst_ok = 0;
        return;
    }
    if (s_burst_ok) { wpm_add(1u, gap); return; }
    s_burst_keys++;
    s_burst_ms += gap;
    if (s_burst_ms < STATS_WPM_BURST_MS) return;   /* too short so far */
    s_burst_ok = 1;                    /* long enough: count all of it */
    wpm_add(s_burst_keys, s_burst_ms);
}

/* (keys / 5) per minute of typing time; avoids overflow and 64-bit divides */
static u32 wpm_of(u32 keys, u32 ms)
{
    if (ms < STATS_WPM_MIN_MS || keys == 0u) return STATS_WPM_NONE;
    if (keys < 300000u) return keys * 12000u / ms;
    return keys * 12u / (ms / 1000u);
}

u32 stats_wpm_avg(int hours)
{
    u32 keys = 0, ms = 0;
    if (hours <= 1) {
        min_advance();
        for (int i = 0; i < 60; i++) { keys += s_wmin_keys[i]; ms += s_wmin_ms[i]; }
    } else {
        if (!wslot_now()) return STATS_WPM_NONE;
        for (int i = 0; i < 24; i++) { keys += g_stats.wkeys[i]; ms += g_stats.wtime[i] * 100u; }
    }
    return wpm_of(keys, ms);
}
