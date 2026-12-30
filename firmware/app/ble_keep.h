#ifndef APP_BLE_KEEP_H
#define APP_BLE_KEEP_H

#include "fr_types.h"

/* Keeps the display findable over Bluetooth.
 *
 * The original firmware switches its Bluetooth off and on together with the
 * screen (Fn+Del), and that is the only thing that brings it back once it has
 * stopped, or once a device keeps a connection open: a connected display does
 * not show up in a search. This screen handles Fn+Del itself, so it has to do
 * that too, and it checks now and then on its own as well.
 *
 * A connection in use is never closed: see guard_link_quiet_ms(). */

#define BLE_DOWN_MS    3000u      /* not connected and not findable for this long: start it */
#define BLE_RETRY_MS   60000u     /* that did not help: wait at most this long to try again */
#define BLE_IDLE_MS    600000u    /* close a connection that did nothing for this long */
#define BLE_QUIET_MS   30000u     /* the same, when Fn+Del is pressed */

enum { BLE_NOT_FOUND = 0, BLE_WATCHING = 1 };
enum { BLE_FIX_NONE = 0, BLE_FIX_STARTED = 1, BLE_FIX_CLOSED = 2 };

/* What it had to do, for the Mac tools (tools/live.py). */
typedef struct {
    u8  state;          /* BLE_NOT_FOUND: unknown stock firmware, nothing is done */
    u8  last_fix;       /* BLE_FIX_* */
    u16 started;        /* times it had stopped by itself and was started again */
    u16 closed;         /* idle connections closed */
    u16 resets;         /* Fn+Del */
    u32 fix_min;        /* the last fix, in minutes after this screen was loaded */
    u32 now_min;        /* minutes since this screen was loaded */
} ble_info_t;

extern volatile ble_info_t g_ble_info;

void ble_keep_install(void);    /* once, at start-up */
void ble_keep_tick(void);       /* once per loop */
void ble_keep_reset(void);      /* the screen was switched off or on with Fn+Del */

#endif
