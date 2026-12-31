#ifndef APP_LOAD_GUARD_H
#define APP_LOAD_GUARD_H

#include "load_pin.h"

/* Loading another screen over this one has to be confirmed on the keyboard.
 *
 * While this screen runs it stands in front of the display's Bluetooth load
 * service. The Mac tools can always read and set the plain settings, the
 * typing stats and the clock; everything else needs a "yes" (Fn+Enter, or the PIN
 * when one is set: load_pin.h) to the
 * question on the screen, and that yes only counts for the connection that
 * asked, for GUARD_OPEN_MS at most.
 *
 * It lives in RAM like the rest: after a power-off the original firmware is
 * back, and that loads without asking. */

#define GUARD_ASK_MS      120000u    /* no answer = no; tools/TweakLoader/access.py waits longer */
#define GUARD_OPEN_MS     300000u    /* a yes lasts this long at most */
#define GUARD_REFUSED_MS  60000u     /* after a no, do not ask again for this long */
#define GUARD_SETTLE_MS   700u       /* the question must be up this long before a yes
                                      * counts, so an Fn+Enter meant for a page is not one */

void guard_install(void);       /* once, at start-up */

#define GUARD_BLOCKED_MS  4000u      /* how long "Not loaded" is up after wrong PINs */

/* Main loop. */
int  guard_poll(void);          /* 1 once, when the question must come up */
int  guard_asking(void);        /* the question is up */
u32  guard_seconds_left(void);
u32  guard_link_quiet_ms(void); /* how long nothing came in over the connection. 0 while
                                 * a load is asked for or allowed, and when we cannot tell */
void guard_key(u8 code);         /* a key while the question is up: Esc = no, or the PIN */
void guard_enter(void);         /* Fn+Enter: yes, unless there is a PIN */
const pin_entry_t *guard_typed(void);
int  guard_tries_left(void);
int  guard_blocked(void);       /* wrong PINs just ended the question: say so */
void guard_answer(int yes);     /* the answer itself; a yes has been checked already */
void guard_screen_off(void);    /* cannot ask: the keyboard sends no keys now */

#endif
