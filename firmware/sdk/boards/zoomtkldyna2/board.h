#ifndef BOARD_H
#define BOARD_H

#include "fr_types.h"

/* Zoom TKL Dyna, second stock firmware. Its layout is that of the Zoom75 TIGA
 * (see ../zoom75tiga/board.h), not of the Dyna firmware in ../zoomtkldyna: the
 * data and SRAM addresses are the TIGA's, and the flash functions behind
 * 0x1001D96C sit 4 bytes further on. Taken from a memory read of a real Dyna
 * (tools/check_layout.py); FW_LCD_FULL_REINIT_ARMED is the only one that read
 * could not confirm, it is assumed to be the TIGA's like the data around it. */
#define FW_GUI_TASK_HANDLER      ((volatile u16 *)0x1100108Cu)

#define FW_LCD_TE_GATE           ((volatile u8  *)0x11003A2Du)
#define FW_LCD_IDLE_FLAG         ((volatile u8  *)0x11003A2Cu)

#define FW_RTC_YEAR              ((volatile u16 *)0x110039F4u)
#define FW_RTC_MONTH             ((volatile u8  *)0x110039F6u)
#define FW_RTC_DAY               ((volatile u8  *)0x110039F7u)
#define FW_RTC_SECOND            ((volatile u8  *)0x110039F8u)
#define FW_RTC_MINUTE            ((volatile u8  *)0x110039F9u)
#define FW_RTC_HOUR              ((volatile u8  *)0x110039FAu)

#define FW_DISPLAY_SLEEP_FN      ((void (*)(void))(0x1001DA5Cu | 1u))
#define FW_DISPLAY_WAKE_FN       ((void (*)(void))(0x1001DA78u | 1u))

#define FW_DRAW_FRAME_FN         ((void (*)(const u8 *))(0x10019E60u | 1u))
#define FW_WD_REFRESH_FN         ((void (*)(void))      (0x1001E270u | 1u))
#define FW_RTC_SET_FN            ((u32  (*)(u32))       (0x1001D970u | 1u))

#define FW_LCD_FULL_REINIT_ARMED ((volatile u8  *)0x11003940u)
#define FW_LCD_PREVENT_SLEEP_BIT 0x4000u

#define FW_TICK_HOOK             0x110014F4

#endif /* BOARD_H */
