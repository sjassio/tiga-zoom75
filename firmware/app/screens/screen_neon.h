#ifndef SCREENS_NEON_H
#define SCREENS_NEON_H

#include "common.h"
#include "chrome.h"

extern GfxScreen s_neon_scr;

void build_neon(void);

/* Reminder page (second page of the clock screen). */
int  neon_on_reminder_page(void);
void neon_page_step(int dir);        /* clock -> focus -> reminder -> settings -> stats */

/* Focus timer page. */
int  neon_on_focus_page(void);
int  neon_on_clock_page(void);
void neon_focus_press(void);         /* Fn+Enter: start / pause / resume / dismiss */
void neon_focus_reset(void);         /* Esc */
void neon_focus_adjust(int dir);     /* Left / Right: length, while idle */
int  neon_focus_poll(void);          /* 1 once, when the time is up */

/* Typing statistics page. */
int  neon_on_stats_page(void);

/* Hidden screen. */
int  neon_egg_active(void);
void neon_egg_show(void);
void neon_egg_hide(void);

/* Settings page (third page). */
int  neon_on_settings_page(void);
int  neon_settings_active(void);
void neon_settings_enter(void);
void neon_settings_leave(void);
void neon_settings_move(int dir);
void neon_settings_change(int dir);   /* +1 next choice, -1 previous */
void neon_reminder_dismiss(void);
int  neon_reminder_poll(void);      /* 1 once, when the reminder goes off */

/* A reminder or finished focus timer woke a screen that was switched off with
 * Fn+Del: the keyboard sends no keys then, so the hint says Fn+Del instead. */
void neon_alert_fndel(int on);
void neon_alert_ack(void);          /* dismiss a reminder alert / finished timer */

#endif /* SCREENS_NEON_H */
