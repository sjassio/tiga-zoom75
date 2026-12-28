/* Stands in for firmware/sdk/include/entry.h in the browser emulator: there is
 * one task and no scheduler, so the setup and the task become plain functions
 * that shim.c calls. */
#ifndef ENTRY_H
#define ENTRY_H

#include "fr_types.h"

#define FR_SETUP
#define FR_TASK(name, stack_sz)  void name(void)

void sdk_set_fw_override(int enabled);
int  sdk_get_fw_override(void);

/* The display's framebuffer, at a fixed address on the keyboard. */
extern u16 emu_fb[];
#define LCD_FB emu_fb

#endif
