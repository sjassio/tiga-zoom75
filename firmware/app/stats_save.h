#ifndef APP_STATS_SAVE_H
#define APP_STATS_SAVE_H

#include "fr_types.h"

/* Keeps the typing stats, the page that is up and the load PIN in the display's flash, so they
 * survive switching the keyboard off. This is the only code of the screen that writes to flash.
 *
 * It uses two 4 KB sectors far above the stock firmware and its pictures and
 * writes nowhere else. They must be empty or hold our own records: anything else
 * there is left alone, and then nothing is saved.
 *
 * Every save is a new 256-byte record in the next free place; 32 fit. A sector is
 * only erased when the other one holds the newest record, so a power cut at any
 * moment loses at most the save that was going on, and each sector is erased once
 * per 32 saves. */

#define SAVE_BASE        0x00F00000u   /* offset in flash; shared with tools/check_layout.py */
#define SAVE_SECTOR      0x1000u
#define SAVE_SECTORS     2u
#define SAVE_PAGE        0x100u
#define SAVE_IDLE_MS     60000u        /* save once nobody has typed for this long, as long as
                                        * the screensaver waits */
#define SAVE_EVERY_MS    900000u       /* typing on without such a pause: every 15 minutes, */
#define SAVE_QUIET_MS    3000u         /* and only this long after the last key: the
                                        * display cannot take in keys during an erase */

#define SAVE_PAGE_MS     10000u        /* another page than the saved one: once nobody has
                                        * pressed a key for this long */

enum {
    SAVE_OFF = 0,       /* not started, or this build cannot save */
    SAVE_READY = 1,
    SAVE_FOREIGN = 2,   /* something that is not ours is in the way: not saving */
    SAVE_FAILED = 3,    /* what was written did not read back: not saving any more */
};

/* What was found at start-up, for the Mac tools (tools/live.py): they only put
 * their own copy back when it is newer than what came from flash. */
typedef struct {
    u32 state;          /* SAVE_* */
    u32 saves;          /* number of the newest record; 0 = none */
    u16 year;           /* date and keys of that day in the record that was loaded */
    u8  month;
    u8  day;
    u32 today;
} save_info_t;

extern volatile save_info_t g_save_info;
extern volatile u8 g_page_loaded;     /* 1 = the page came from flash too: the Mac leaves it */

void stats_save_load(void);           /* once, at start-up: newest record -> g_stats, g_page */
void stats_save_tick(u32 last_key_ms);   /* once per loop */
int  stats_save_has_pin(void);        /* the newest record holds the PIN as it is now */
void stats_save_now(void);            /* right away, if there is anything new: before
                                       * another screen is loaded over this one. Main
                                       * loop only */

#endif
