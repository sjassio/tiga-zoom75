#ifndef SCREENS_SCREEN_TYPE_H
#define SCREENS_SCREEN_TYPE_H

#include "chrome.h"

extern GfxScreen  s_type_scr;
extern GfxWidget *s_type_widget;

/* Last typed character, shown big. Updated by the input loop while the Type
 * screen is active; setting g_type_flash makes it flash and fade out. */
extern char        g_type_char[8];
extern volatile u8 g_type_flash;

#define TYPE_FLASH_TICKS 8u   /* fade duration, in firmware ticks */

void build_type(void);

#endif /* SCREENS_SCREEN_TYPE_H */
