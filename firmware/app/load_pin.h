#ifndef APP_LOAD_PIN_H
#define APP_LOAD_PIN_H

#include "gfx.h"

/* Optional PIN for the "Load a new screen?" question (load_guard.c): 4 digits typed
 * on the keyboard instead of Fn+Enter. Off until one is chosen on the settings page.
 * stats_save.c keeps it in the display's flash. It must never go in stats_t or in
 * RULES of load_guard.c: the Mac tools can read and set those without asking. */

#define PIN_DIGITS     4
#define PIN_TRIES      3
#define PIN_LOCK_MS    60000u       /* after PIN_TRIES wrong ones in the settings */

/* 0 = no PIN, else the PIN + 1. */
u16  lpin_raw(void);
void lpin_set_raw(u16 raw);         /* anything out of range = no PIN */
static inline int lpin_on(void) { return lpin_raw() != 0u; }
/* Once, after the saved data is read: drops the PIN when the loader asked for that
 * (`--forget-pin`), which it only can when it was allowed to load. */
void lpin_start(void);

/* Digits being typed. */
typedef struct { u8 d[PIN_DIGITS]; u8 n; } pin_entry_t;
void lpin_clear(pin_entry_t *e);
int  lpin_type(pin_entry_t *e, u8 code);   /* a digit or Backspace; 1 = something changed */
int  lpin_matches(const pin_entry_t *e);
void lpin_draw_boxes(GfxFb *fb, const pin_entry_t *e, int show, GfxColor ink, GfxColor bg);

/* The page behind "Load PIN" in the settings. */
void lpin_page_enter(void);
void lpin_page_close(void);
int  lpin_page_open(void);
int  lpin_page_key(u8 code);        /* 0 = a letter: whoever typed it is back at work */
void lpin_page_draw(GfxFb *fb, GfxColor ink, GfxColor bg);

#endif
