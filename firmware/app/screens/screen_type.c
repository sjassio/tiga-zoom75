#include "screen_type.h"

/* Live typing screen: the key you press flashes large and centered, then
 * fades back into the background — mirrors the stock firmware's typing flash.
 * Purely local: it only displays the keystrokes meletricks already receives;
 * nothing is sent anywhere. The scancode is converted to an uppercase char in
 * the input loop (handle_input); here we render g_type_char and fade its colour
 * from violet to the purple background over TYPE_FLASH_TICKS ticks. */

char        g_type_char[8] __attribute__((used)) = "?";
volatile u8 g_type_flash   __attribute__((used)) = 0;   /* fade ticks left */

GfxScreen  s_type_scr;
GfxWidget *s_type_widget;

static GfxWidgetSlot s_type_slots[2];

#define FG  GfxRgb(201, 168, 255)   /* violet letter   */
#define BG  GfxRgb(26, 16, 48)      /* deep purple back */

static u16 blend565(u16 fg, u16 bg, int num, int den)
{
    int inv = den - num;
    int fr = (fg >> 11) & 0x1F, fg5 = (fg >> 5) & 0x3F, fb = fg & 0x1F;
    int br = (bg >> 11) & 0x1F, bg5 = (bg >> 5) & 0x3F, bb = bg & 0x1F;
    int r = (fr * num + br * inv) / den;
    int g = (fg5 * num + bg5 * inv) / den;
    int b = (fb * num + bb * inv) / den;
    return (u16)((r << 11) | (g << 5) | b);
}

/* Fade one step per tick: full violet at TYPE_FLASH_TICKS, gone at 0. */
static int type_tick(void *data)
{
    GfxTextbox *tb = data;
    if (g_type_flash == 0) return 0;              /* resting — nothing to draw */
    g_type_flash--;
    tb->Color = blend565(FG, BG, g_type_flash, TYPE_FLASH_TICKS);
    return 1;
}

void build_type(void)
{
    s_type_widget = NewGfxTextbox(
        .Font    = &font_montserrat_24,
        .Color   = FG,
        .BgColor = BG,
        .text    = g_type_char,
        .halign  = GFX_ALIGN_CENTER,
        .valign  = GFX_VALIGN_MIDDLE,
    );
    s_type_widget->tick = GFX_TICK_FN(type_tick);

    s_type_slots[0] = (GfxWidgetSlot){ s_type_widget,
                       { BODY_INSET_X, 12,
                         LCD_W - 2 * BODY_INSET_X, LCD_H - 24 } };
    s_type_slots[1] = (GfxWidgetSlot){ make_border(),  BORDER_SLOT };

    s_type_scr = (GfxScreen){
        .name = "Type",
        .slots = s_type_slots, .slot_count = 2,
        .clear_color = BG,
    };
    settings_register_screen(&s_type_scr);
}
