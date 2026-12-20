#ifndef TEXT_LOG_H
#define TEXT_LOG_H

#include "gfx.h"

#define TEXT_BUF_SIZE  2048u

extern char text_buf[TEXT_BUF_SIZE];

void text_log_hid(u8 hid_code);

/* Returns the printable ASCII for a HID scancode, or 0 if none. */
char text_log_char(u8 hid_code);

/* Returns a short label (e.g. "ENTER", "DEL", "SPC", "F5") for a non-printable
 * key, or NULL for a key that produces a normal character. */
/* The key's second legend (its Shift symbol), or 0 if it has none we can draw. */
char text_log_char_alt(u8 code);
const char *text_log_label(u8 hid_code);

#endif
