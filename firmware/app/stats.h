#ifndef APP_STATS_H
#define APP_STATS_H

#include "fr_types.h"

/* Typing statistics: how many keys were pressed, never which ones.
 *
 * Counts per hour of the current day, today's and yesterday's totals, the
 * keys of the last 60 minutes, and two records: the best 60 minutes and the
 * best day. Everything lives in RAM; stats_save.c keeps a copy in the
 * display's flash, and the Mac tools read the whole struct before a reload and
 * write it back afterwards (tools/get_vars.py, tools/set_stats.py).
 * Those tools take the block's size from the ELF, so fields may be added at
 * the end; never move or resize the existing ones.
 *
 * Average WPM: only "typing keys" count (letters, digits, punctuation, space,
 * Enter, Tab, Backspace, Delete, keypad; not Esc, F-keys, arrows, Home/End,
 * PgUp/PgDn, Caps Lock or modifiers), and only the time spent typing: a gap
 * of more than STATS_WPM_GAP_MS between two typing keys is a pause and is
 * left out. A burst of N keys therefore counts N-1 keys over N-1 gaps, and
 * only once it has lasted STATS_WPM_BURST_MS: a few quick keys (a search, a
 * password, a shortcut) do not count at all. */

#define STATS_MAGIC          0x53544154u   /* 'STAT' */
#define STATS_HOUR_MIN_REC   200u          /* best 60 minutes must beat this before it is celebrated */
#define STATS_DAY_MIN_REC    2000u         /* same for the best day */
#define STATS_WPM_GAP_MS     3000u         /* longer between two keys = a pause */
#define STATS_WPM_BURST_MS   15000u        /* a burst must last this long to count */
#define STATS_WPM_MIN_MS     30000u        /* typing time needed before an average shows */
#define STATS_WPM_NONE       0xFFFFFFFFu   /* stats_wpm_avg(): not enough typing yet */

#define STATS_DAYS           7u            /* days the average goal looks back */

typedef struct {
    u32 magic;
    u16 year;            /* date the hourly counts belong to; 0 = not started */
    u8  month;
    u8  day;
    u16 hours[24];       /* key presses per hour of that day */
    u32 today;
    u32 yesterday;
    u32 best_day;
    u16 best_hour;       /* best 60 minutes in a row */
    u16 _pad;
    /* added for the average WPM; a 72-byte block from an older build leaves
     * these at 0, which reads as "no data" */
    u32 wslot;           /* hour number (days since 1970 * 24 + hour) of the
                          * newest slot below; 0 = empty */
    u16 wkeys[24];       /* typing keys per hour, a ring indexed by wslot % 24 */
    u16 wtime[24];       /* typing time of those keys, in units of 100 ms */
    /* added for the extra pages; 0 = no data */
    u32 goal_day;        /* day (since 1970) the daily goal was last reached */
    u16 goal;            /* keys per day to aim for; 0 = your average */
    u16 streak;          /* days the goal was reached without a miss in between */
    u16 combo_best;
    u16 game_best;
    u16 days[STATS_DAYS];/* keys on the last days with typing, newest first */
    u16 streak_rule;     /* 0 = streak from an older build; STATS_RULE_* = it follows
                          * the rule at stats_streak() */
    u16 streak_best;     /* the longest streak ever; 0 = from before it was kept */
    u16 _pad2;
} stats_t;

extern volatile stats_t g_stats;

#define STATS_GOAL_DEFAULT 5000u         /* until there is a day to average */
#define STATS_DAY_MIN      500u          /* a day with fewer keys is a day off */
#define STATS_STREAK_MIN   200u          /* fewer keys on a day never break the streak */
#define STATS_GOAL_STEP    1000u
#define STATS_GOAL_MAX     30000u

#define STATS_RULE_NOW  1u
#define STATS_RULE_OPEN 2u               /* and goal_day was reached with the average as the
                                          * goal: a number chosen later that day still counts */

#define STATS_REC_HOUR 1u
#define STATS_REC_DAY  2u

void stats_key(void);          /* one key press */
void stats_tick(void);         /* once per loop: day rollover */
u8   stats_take_record(void);  /* STATS_REC_* bits set since the last call */
u8   stats_take_goal(void);    /* 1 once a day: the daily goal was reached */
int  stats_hour_now(void);     /* current hour 0..23, -1 if the clock is not set */
u32  stats_last60(void);       /* keys in the last 60 minutes */
void stats_type_key(u32 t_ms); /* one typing key (see above), for the average WPM */
u32  stats_wpm_avg(int hours); /* average WPM over the last 1 or 24 hours of
                                * typing time, or STATS_WPM_NONE */

u32  stats_goal(void);         /* the daily goal, in keys */
int  stats_goal_fixed(void);   /* 1 = a number you chose, 0 = your average */
void stats_goal_step(int dir); /* one step up or down, round through "average" */
u32  stats_streak(void);       /* days the goal was reached. A day breaks it with
                                * STATS_STREAK_MIN keys or more but not the goal;
                                * a Saturday or Sunday never does. With your
                                * average as the goal it stands still, and is not
                                * shown: about half of all days are below average */
u32  stats_streak_best(void);  /* the longest streak ever, the one now included */

#endif
