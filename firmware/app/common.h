#ifndef COMMON_H
#define COMMON_H

#include "entry.h"
#include "firmware.h"
#include "kbd_event.h"
#include "timer.h"
#include "fr8000.h"
#include "gfx.h"

#define LCD_W   320
#define LCD_H   172
/* Keys the screens use themselves (USB HID usage codes). */
#define HID_ENTER    0x28u
#define HID_ESC      0x29u
#define HID_SPACE    0x2Cu
#define HID_RIGHT    0x4Fu
#define HID_LEFT     0x50u
#define HID_DOWN     0x51u
#define HID_UP       0x52u
#define HID_KP_ENTER 0x58u
static inline int hid_is_ok(u8 c)   { return c == HID_SPACE || c == HID_ENTER || c == HID_KP_ENTER; }
static inline int hid_is_text(u8 c) { return c >= 0x04u && c <= 0x27u; }   /* letters and digits */

#ifndef LCD_FB                      /* the browser emulator has its own */
#define LCD_FB  ((u16 *)0x22000000u)
#endif

#define BODY_INSET_X  14
#define BODY_TOP_Y    42
#define BODY_H        (LCD_H - 78)

#define HEADER_BC_X     14
#define HEADER_BC_W     212
#define HEADER_BATT_X   232
#define HEADER_BATT_W   74


// We use these for Wireframe and Bounce to get less padding
#define EXPANDED_BODY_TOP_Y 30
#define EXPANDED_BODY_H     104

extern const GfxFont font_montserrat_14;
extern const GfxFont font_montserrat_24;
extern const GfxFont font_montserrat_regular_24;
extern const GfxFont font_montserrat_64;
extern const GfxFont font_montserrat_64_bold;   /* clock digits, thickened (tools/gen_clock_bold.py) */
extern const GfxFont font_lora_14;
extern const GfxFont font_lora_24;
extern const GfxFont font_fira_mono_14;
extern const GfxFont font_fira_mono_24;
extern const GfxFont font_barlow_condensed_14;
extern const GfxFont font_barlow_condensed_24;

#endif
