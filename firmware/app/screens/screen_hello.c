#include "screen_hello.h"

/* Our own screen: a single centered line of text, read from a RAM buffer.
 *
 * The text lives in g_hello_text, a plain global. After meletricks is loaded
 * once, the host app can overwrite g_hello_text over BLE (the same memory
 * service the loader uses) and set g_hello_dirty = 1; the screen then
 * redraws with the new text — no reload, no reset. The compiled-in text is a
 * neutral placeholder on purpose: personal text is written at runtime and
 * never lives in source. */

char       g_hello_text[64] __attribute__((used)) = "Hello!";
volatile u8 g_hello_dirty   __attribute__((used)) = 1;   /* 1 = redraw once */

GfxScreen  s_hello_scr;
GfxWidget *s_hello_widget;

static GfxWidgetSlot s_hello_slots[2];

/* Runs every tick. Redraw only when the host has flagged new text, so we
 * don't repaint the whole screen 60x a second for a static line. */
static int hello_tick(void *data)
{
    (void)data;
    if (g_hello_dirty) { g_hello_dirty = 0; return 1; }
    return 0;
}

void build_hello(void)
{
    s_hello_widget = NewGfxTextbox(
        .Font    = &font_montserrat_24,
        .Color   = GFX_WHITE,
        .BgColor = bg_color_value(),
        .text    = g_hello_text,
        .halign  = GFX_ALIGN_CENTER,
        .valign  = GFX_VALIGN_MIDDLE,
    );
    settings_register_bg(s_hello_widget, GFX_APPLIER_FN(GfxTextbox, BgColor));
    s_hello_widget->tick = GFX_TICK_FN(hello_tick);

    /* No navbar; textbox fills the whole frame so a two-line wrap still fits. */
    s_hello_slots[0] = (GfxWidgetSlot){ s_hello_widget,
                       { BODY_INSET_X, 12,
                         LCD_W - 2 * BODY_INSET_X, LCD_H - 24 } };
    s_hello_slots[1] = (GfxWidgetSlot){ make_border(),  BORDER_SLOT };

    s_hello_scr = (GfxScreen){
        .name = "Hello",
        .slots = s_hello_slots, .slot_count = 2,
        .clear_color = bg_color_value(),
    };
    settings_register_screen(&s_hello_scr);
}
