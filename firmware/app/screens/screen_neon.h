#ifndef SCREENS_NEON_H
#define SCREENS_NEON_H

#include "common.h"
#include "chrome.h"

extern GfxScreen s_neon_scr;

void build_neon(void);

/* Pages of the clock screen. */
void neon_page_step(int dir);        /* clock -> focus -> settings -> stats -> extra pages */

/* Focus timer page. */
int  neon_on_focus_page(void);
int  neon_on_clock_page(void);
void neon_focus_press(void);         /* Fn+Enter: start / pause / resume / dismiss */
void neon_focus_reset(void);         /* Esc */
void neon_focus_adjust(int dir);     /* Left / Right: length, while idle */
int  neon_focus_poll(void);          /* 1 once, when the time is up */

/* Typing statistics page. */
int  neon_on_stats_page(void);

/* Extra pages (extras.c). */
int  neon_on_extra_page(void);
void neon_extra_key(u8 code);
void neon_extra_held(u8 code);       /* a key held down, again and again */
void neon_extra_enter(void);         /* Fn+Enter */

/* Milliseconds since the last key (meletricks.c). */
u32  input_idle_ms(void);

/* Hidden screen. */
int  neon_party_active(void);        /* the daily goal is being celebrated */
void neon_party_stop(void);
int  neon_egg_active(void);
void neon_egg_show(void);
void neon_egg_hide(void);

/* Settings page (third page). */
int  neon_on_settings_page(void);
int  neon_settings_active(void);
void neon_settings_enter(void);
void neon_settings_leave(void);       /* one step back */
void neon_settings_close(void);
void neon_settings_held(u8 code);     /* an arrow held down, again and again */
void neon_settings_move(int dir);
void neon_settings_change(int dir);   /* +1 next choice, -1 previous */
void neon_settings_press(void);       /* Space: open or change the row, or drive the picker */

/* The load PIN, open on top of the settings list (load_pin.c). */
int  neon_pin_up(void);
void neon_pin_key(u8 code);
void neon_question_key(void);         /* a key for "Load a new screen?": draw it again */

/* Colour picker, open on top of the settings list. */
int  neon_picking(void);
void neon_pick_step(int dir);
void neon_pick_move(int dx, int dy);
void neon_pick_back(void);            /* Esc: bars -> grid -> list */

/* A finished focus timer woke a screen that was switched off with
 * Fn+Del: the keyboard sends no keys then, so the hint says Fn+Del instead. */
void neon_alert_fndel(int on);
void neon_alert_ack(void);          /* dismiss a finished timer */

#endif /* SCREENS_NEON_H */
