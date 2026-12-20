#ifndef APP_STATS_H
#define APP_STATS_H

#include "fr_types.h"

/* Typing statistics: how many keys were pressed, never which ones.
 *
 * Counts per hour of the current day, today's and yesterday's totals, the
 * keys of the last 60 minutes, and two records: the best 60 minutes and the
 * best day. Everything lives in RAM; the Mac app reads
 * the whole struct before a reload and writes it back afterwards
 * (tools/stats.py), so the numbers survive reloads. The layout is shared with
 * that tool: change both together. */

#define STATS_MAGIC          0x53544154u   /* 'STAT' */
#define STATS_HOUR_MIN_REC   200u          /* best 60 minutes must beat this before it is celebrated */
#define STATS_DAY_MIN_REC    2000u         /* same for the best day */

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
} stats_t;

extern volatile stats_t g_stats;

#define STATS_REC_HOUR 1u
#define STATS_REC_DAY  2u

void stats_key(void);          /* one key press */
void stats_tick(void);         /* once per loop: day rollover */
u8   stats_take_record(void);  /* STATS_REC_* bits set since the last call */
int  stats_hour_now(void);     /* current hour 0..23, -1 if the clock is not set */
u32  stats_last60(void);       /* keys in the last 60 minutes */

#endif
