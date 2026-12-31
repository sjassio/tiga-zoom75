#include "common.h"
#include "settings.h"
#include "wpm.h"
#include "stats.h"
#include "stats_save.h"
#include "load_guard.h"
#include "ble_keep.h"
#include "firmware.h"
#include "widget_life.h"
#include "widget_statusbar.h"
#include "widget_battery.h"
#include "widget_navbar.h"
#include "text_log.h"
#include "screens/screen_bounce.h"
#include "screens/screen_wireframe.h"
#include "screens/screen_life.h"
#include "screens/screen_clock.h"
#include "screens/screen_graph.h"
#include "screens/screen_settings.h"
#include "screens/screen_text.h"
#include "screens/screen_hello.h"
#include "screens/screen_type.h"
#include "screens/screen_neon.h"
#include "screens/screen_main.h"
#include "screens/extras.h"

static GfxFb s_fb;

// s_overlay_bg is the background widget for Bounce and Wireframe
#define OVERLAY_BG_W  (LCD_W - 2 * BODY_INSET_X)
#define OVERLAY_BG_H  (EXPANDED_BODY_H)
static GfxFb           s_overlay_bg;
static u16             s_overlay_bg_pixels[OVERLAY_BG_W * OVERLAY_BG_H];
static GfxWidget      *s_overlay_bg_widget;
GfxRenderTarget        s_overlay_bg_target;


GfxWidget *s_navbar;
GfxWidget *s_statusbar;

/* -- Chrome factories ------------------------------------------- */

GfxWidget *make_border(void)
{
    GfxWidget *w = NewGfxBorder(
        .radius = GFX_CORNER_RADIUS, .thickness = 2,
        .Color = frame_color_value(),
    );
    settings_register_border(w);
    return w;
}

static GfxWidget *make_breadcrumb(void)
{
    GfxWidget *w = NewGfxBreadcrumb(
        .Font = &font_montserrat_14,
        .Color = accent_color(), .BgColor = bg_color_value(),
        .fade_width = 24, .separator = " > ",
    );
    settings_register_breadcrumb(w);
    settings_register_bg(w, GFX_APPLIER_FN(GfxBreadcrumb, BgColor));
    return w;
}

GfxWidget *make_placeholder(const char *text)
{
    GfxWidget *w = NewGfxTextbox(
        .Font   = &font_montserrat_24,
        .Color  = GFX_GREY,
        .BgColor = bg_color_value(),
        .text   = text,
        .halign = GFX_ALIGN_CENTER,
        .valign = GFX_VALIGN_MIDDLE,
    );
    settings_register_bg(w, GFX_APPLIER_FN(GfxTextbox, BgColor));
    return w;
}

/* Menu fills the body area down to ~y=170 — settings screens don't
 * carry the statusbar so we get the extra ~28 px to use. Tight item
 * spacing (4 px gutter, 24 px per row) lets the longer Settings list
 * fit 6 rows visible instead of 5 with the room we have. */
GfxWidget *make_menu(const GfxMenuItem *items, int n, GfxMenuIndicatorAlign align)
{
    /* Menu uses the full no-statusbar area, not BODY_TOP_Y — the
     * body shift that gives demos visual breathing space would just
     * eat rows the menu wants for items. */
    GfxWidget *w = NewGfxMenuList(
        .Font = &font_montserrat_14,
        .ColorNormal             = GFX_GREY,
        .ColorSelected           = GFX_WHITE,
        .ColorIndicator          = accent_color(),
        .ColorIndicatorInactive = GFX_GREY,
        .BgColor                 = bg_color_value(),
        .items = items, .item_count = n,
        .item_spacing  = 4,
        .indicator_pad = 28,
        .indicator_align = align,
    );
    return w;
}

/* -- Input dispatch --------------------------------------------- */

#define HID_REPRESS_MS  80u

static int  s_asleep = 0;
static u32  s_last_activity_ms = 0;
static int  s_input_inverted = 1;
int  input_inverted_get(void)  { return s_input_inverted; }
void input_inverted_set(int v) { s_input_inverted = v ? 1 : 0; }

static GfxWidget *current_menu_widget(void)
{
    const GfxScreen *top = GfxCurrentScreen();
    if (top == &s_settings_scr)           return s_settings_menu;
    if (top == &s_debug_scr)              return s_debug_menu;
    if (top == &s_bounce_settings_scr)    return s_bounce_settings_menu;
    if (top == &s_life_settings_scr)      return s_life_settings_menu;
    if (top == &s_wireframe_settings_scr) return s_wireframe_settings_menu;
    if (top == &s_graph_settings_scr)     return s_graph_settings_menu;
    return NULL;
}

/* -- Fn+Del: screen off / on -------------------------------------
 * The keyboard MCU reports Fn+Del to the display as UART opcode 0x32, which
 * the stock firmware uses to switch the screen. We do the same: each press
 * toggles the screen. While it is switched off this way, typing does NOT wake
 * it (unlike the idle-timeout sleep); only Fn+Del does. The packet arrives in
 * IRQ context, so it only raises a request that the main loop acts on. */
static volatile u8 s_screen_req;            /* 0 none, else value+1 of the packet */
static u8  s_forced_off;
static u32 s_toggle_ms;
static u8  s_woke_while_off;               /* an alert woke a Fn+Del-off screen */

extern volatile u8 g_type_echo;         /* screen_neon.c; 0 = typing letters off */

/* Set the display's clock without a reload: the host writes the packed time
 * here (same packing as tweakloader's _pack_rtc) and the loop applies it. */
volatile u32 g_rtc_set_req __attribute__((used));

static void raw_packet_cb(u8 opcode, u16 len, const u8 *payload, u8 csum_ok)
{
    if (opcode != 0x32u || !csum_ok) return;
    u8 val = (len >= 2u) ? payload[1] : 0u;
    s_screen_req = (u8)(val + 1u);
}

static void screen_off(u32 now)
{
    s_toggle_ms = now;
    s_forced_off = 1;
    if (!s_asleep) { s_asleep = 1; lcd_sleep(); }
}

static void screen_on(u32 now)
{
    s_toggle_ms = now;
    s_forced_off = 0;
    s_last_activity_ms = now;
    if (s_asleep) { s_asleep = 0; lcd_wake(); GfxForceFullRedraw(); }
}

/* The packet's value is a state, not a toggle: 2 = screen off, 1 = screen on,
 * and a value that matches the current state does nothing. Measured on the
 * keyboard: each Fn+Del press sends the packet twice (0.2-0.6 s apart) with the
 * same value, alternating 2,2 / 1,1 per press, and the keyboard only forwards
 * key and Fn-navigation events while its own state is "on" (after a 1). */
static void screen_toggle_tick(void)
{
    u8 req = s_screen_req;
    if (!req) return;
    s_screen_req = 0;
    u8 val = (u8)(req - 1u);
    u32 now = fr_millis();
    if (val == 2u) {
        s_woke_while_off = 0;
        if (!(s_asleep && s_forced_off)) { screen_off(now); ble_keep_reset(); }
    } else if (val == 1u) {
        if (s_asleep) { screen_on(now); ble_keep_reset(); }
        /* The focus timer woke the screen while it was switched
         * off with Fn+Del. The keyboard still thinks the screen is off and
         * sends no keys, so Esc cannot reach us: this Fn+Del ("on") is the
         * only key that can, and it dismisses the alert. */
        if (s_woke_while_off) { s_woke_while_off = 0; neon_alert_fndel(0); neon_alert_ack(); }
    }
}

/* Keys that count for WPM: what you type with. Navigation and control keys
 * (Esc, F1-F12, Print/Scroll/Pause, Insert, Home, End, PgUp, PgDn, arrows,
 * Caps Lock, Num Lock, modifiers) are left out: using them is not typing
 * fast, and they would drag the average around. "Keys today" still counts
 * every key. */
static int is_typing_key(u8 code)
{
    if (code >= 0x04u && code <= 0x28u) return 1;   /* a-z, 1-0, Enter */
    if (code >= 0x2Au && code <= 0x38u) return 1;   /* Backspace, Tab, Space, punctuation */
    if (code == 0x4Cu) return 1;                    /* Delete */
    if (code >= 0x54u && code <= 0x64u) return 1;   /* keypad, ISO key next to left Shift */
    if (code >= 0x87u && code <= 0x89u) return 1;   /* international keys */
    return 0;
}

static void count_key(u8 code, u32 t_ms)
{
    stats_key();
    if (!is_typing_key(code)) return;
    wpm_record(t_ms);
    stats_type_key(t_ms);
    extras_typed(t_ms);
}

u32 input_idle_ms(void) { return fr_millis() - s_last_activity_ms; }

/* Put what is printed on a key into g_type_char. 0 = nothing to show. */
static int label_key(u8 code)
{
    const char *lab = text_log_label(code);
    if (lab) {
        int i = 0;
        while (lab[i] && i < (int)sizeof(g_type_char) - 1) {
            g_type_char[i] = lab[i]; i++;
        }
        g_type_char[i] = 0;
        return 1;
    }
    /* A symbol key shows both of its legends ("," and "<" as ", <"): the
     * screen cannot tell whether Shift is held, so it shows what is printed
     * on the key. */
    char c  = text_log_char(code);
    char c2 = text_log_char_alt(code);
    int alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (c >= 'a' && c <= 'z') c -= 32;   /* caps */
    if (!c) { c = c2; c2 = 0; }
    if (alnum || c == ' ') c2 = 0;
    if (!c) return 0;
    g_type_char[0] = c;
    g_type_char[1] = 0;
    if (c2 && c2 != c) {
        g_type_char[1] = ' ';
        g_type_char[2] = c2;
        g_type_char[3] = 0;
    }
    return 1;
}

/* Arrow keys in the colour picker. */
static void pick_arrow(u8 code)
{
    if (code == 0x52)      neon_pick_move(0, -1);   /* Up */
    else if (code == 0x51) neon_pick_move(0, +1);   /* Down */
    else if (code == 0x50) neon_pick_move(-1, 0);   /* Left */
    else if (code == 0x4F) neon_pick_move(+1, 0);   /* Right */
}

/* A held arrow keeps moving in the colour picker. */
#define PICK_HOLD_MS   400u
#define PICK_REPEAT_MS 60u
#define LIST_REPEAT_MS 130u          /* rows and the goal: slow enough to stop in time */

static void handle_input(void)
{
    static u8  last_hid;
    static u32 last_hid_ms;
    static u32 press_ms, repeat_ms;

    kbd_event_t ev;
    while (kbd_event_pop(&ev)) {
        int meaningful = (ev.type == KBD_EV_LCD) ||
                         (ev.type == KBD_EV_KEY && ev.code != 0);
        if (meaningful) {
            s_last_activity_ms = ev.time_ms;
            if (s_asleep) {
                if (s_forced_off) continue;      /* switched off with Fn+Del */
                s_asleep = 0;
                lcd_wake();
                GfxForceFullRedraw();
                if (ev.type == KBD_EV_KEY) {     /* the waking key still counts */
                    last_hid = ev.code; last_hid_ms = ev.time_ms;
                    count_key(ev.code, ev.time_ms);
                }
                continue;
            }
        }

        const GfxScreen *top = GfxCurrentScreen();

        if (ev.type == KBD_EV_KEY) {
            /* All keys released: a following press of the same key is a new
             * press (a double letter), not the key being held. */
            if (ev.code == 0) { last_hid = 0; continue; }
            /* Debounce repeats so a held key doesn't spam WPM/life. */
            int fresh = (ev.code != last_hid
                      || (ev.time_ms - last_hid_ms) >= HID_REPRESS_MS);
            last_hid    = ev.code;
            last_hid_ms = ev.time_ms;
            if (!fresh) {
                if (top == &s_neon_scr && !guard_asking() && !neon_egg_active() && !neon_party_active()
                    && ev.time_ms - press_ms >= PICK_HOLD_MS
                    && ev.time_ms - repeat_ms >= (neon_picking() ? PICK_REPEAT_MS : LIST_REPEAT_MS)) {
                    repeat_ms = ev.time_ms;
                    if (neon_picking())              pick_arrow(ev.code);
                    else if (neon_settings_active()) neon_settings_held(ev.code);
                    else                             neon_extra_held(ev.code);
                }
                continue;
            }
            press_ms = ev.time_ms;
            count_key(ev.code, ev.time_ms);   /* counts only, never the key */

            if (guard_asking()) {             /* the question covers the screen */
                guard_key(ev.code);
                neon_question_key();
                continue;
            }

            /* Seed Life only while it's the active screen; typing on
             * other screens shouldn't quietly fill the grid. 1/N drops
             * a preset, otherwise a single-cell nudge. */
            if (s_life_widget && top == &s_life_scr) {
                LifeDemo *l = s_life_widget->data;
                if (life_spawn_get() > 0
                    && ((rand() & 0x7FFF) % life_spawn_get()) == 0) {
                    LifeDemoAddRandomPattern(l);
                } else {
                    int c = (rand() & 0x7FFF) % l->cols;
                    int r = (rand() & 0x7FFF) % l->rows;
                    l->grid[r * l->cols + c] = 1;
                }
                GfxMarkDirty(s_life_widget);
            }

            if (top == &s_text_scr) {
                text_log_hid(ev.code);
                GfxMarkDirty(s_text_widget);
            }
            if (top == &s_neon_scr && neon_pin_up()) {
                neon_pin_key(ev.code);
                continue;
            }
            if (top == &s_neon_scr && neon_picking()) {
                if (ev.code == HID_ESC) neon_pick_back();
                else if (hid_is_ok(ev.code)) neon_settings_press();
                else if (hid_is_text(ev.code)) neon_settings_close();
                else pick_arrow(ev.code);
                continue;
            }
            if (top == &s_neon_scr) {
                /* Hidden screen: Up Up Down Down Left Right Left Right. */
                static const u8 EGG_SEQ[8] = { 0x52, 0x52, 0x51, 0x51, 0x50, 0x4F, 0x50, 0x4F };
                static u8 egg_pos;
                if (neon_egg_active()) {
                    if (ev.code == 0x29) neon_egg_hide();       /* Esc */
                    egg_pos = 0;
                    continue;
                }
                if (neon_party_active()) {
                    if (ev.code == HID_ESC) neon_party_stop();
                    egg_pos = 0;
                    continue;
                }
                if (ev.code == EGG_SEQ[egg_pos]) egg_pos++;
                else if (egg_pos && ev.code == EGG_SEQ[egg_pos - 1]) { }   /* repeat: ignore */
                else egg_pos = (ev.code == EGG_SEQ[0]) ? 1 : 0;
                if (egg_pos == 8) { egg_pos = 0; neon_egg_show(); continue; }
            }
            /* Keys a page uses itself are never echoed. Everything else is
             * echoed on the clock page (Show keys "On clock") or on every
             * page ("Everywhere"). */
            if (top == &s_neon_scr && neon_on_focus_page()) {
                if (ev.code == HID_ESC) { neon_focus_reset(); continue; }
                if (ev.code == HID_LEFT  || ev.code == HID_DOWN) { neon_focus_adjust(-1); continue; }
                if (ev.code == HID_RIGHT || ev.code == HID_UP)   { neon_focus_adjust(+1); continue; }
            }
            if (top == &s_neon_scr && neon_settings_active()) {
                /* the open list: the same keys as in the picker */
                if (ev.code == HID_UP)         neon_settings_move(-1);
                else if (ev.code == HID_DOWN)  neon_settings_move(+1);
                else if (ev.code == HID_LEFT)  neon_settings_change(-1);
                else if (ev.code == HID_RIGHT) neon_settings_change(+1);
                else if (hid_is_ok(ev.code))   neon_settings_press();
                else if (ev.code == HID_ESC)   neon_settings_leave();
                else if (hid_is_text(ev.code)) neon_settings_close();
                continue;
            }
            if (top == &s_neon_scr && neon_on_settings_page()
                && (ev.code == HID_DOWN || ev.code == HID_RIGHT)) {
                neon_settings_enter();
                continue;
            }
            if (top == &s_neon_scr && neon_on_extra_page()) {
                neon_extra_key(ev.code);
                continue;
            }
            if (top == &s_neon_scr && g_type_echo == 0u) continue;   /* echo off */
            if (top == &s_neon_scr && g_type_echo == 1u && !neon_on_clock_page()) continue;
            if (top == &s_type_scr || top == &s_neon_scr) {
                if (label_key(ev.code)) g_type_flash = TYPE_FLASH_TICKS;   /* flash + fade */
            }
            continue;
        }
        if (ev.type != KBD_EV_LCD) continue;

        if (guard_asking()) {
            if (ev.code == KBD_LCD_ENTER)     guard_enter();
            else if (ev.code == KBD_LCD_BACK) guard_answer(0);
            continue;
        }

        u8 lcd_code = ev.code;
        if (s_input_inverted) {
            if (lcd_code == KBD_LCD_UP)   lcd_code = KBD_LCD_DOWN;
            else if (lcd_code == KBD_LCD_DOWN) lcd_code = KBD_LCD_UP;
        }


        /* The clock screen's pages: clock, focus, settings, stats, extras.
         * Fn+PgUp goes to the next page and Fn+PgDn to the previous one. On the
         * settings page Fn+Enter steps into the list; from then on Fn+PgUp
         * moves the selection down and Fn+PgDn up, Fn+Enter works
         * as Space: open or change the row, and "Done" steps back out. */
        if (top == &s_neon_scr) {
            if (neon_party_active()) continue;       /* only Esc puts the flame out */
            if (neon_pin_up()) {             /* the same as in the list */
                if (lcd_code == KBD_LCD_UP)         neon_pin_key(HID_DOWN);
                else if (lcd_code == KBD_LCD_DOWN)  neon_pin_key(HID_UP);
                else if (lcd_code == KBD_LCD_ENTER) neon_pin_key(HID_SPACE);
                else if (lcd_code == KBD_LCD_BACK)  neon_pin_key(HID_ESC);
                continue;
            }
            if (neon_picking()) {            /* Fn keys step through the colours */
                if (lcd_code == KBD_LCD_UP)         neon_pick_step(+1);
                else if (lcd_code == KBD_LCD_DOWN)  neon_pick_step(-1);
                else if (lcd_code == KBD_LCD_ENTER) neon_settings_press();
                else if (lcd_code == KBD_LCD_BACK)  neon_pick_back();
                continue;
            }
            if (neon_settings_active()) {
                if (lcd_code == KBD_LCD_UP)         neon_settings_move(+1);
                else if (lcd_code == KBD_LCD_DOWN)  neon_settings_move(-1);
                else if (lcd_code == KBD_LCD_ENTER) neon_settings_press();
                else if (lcd_code == KBD_LCD_BACK)  neon_settings_leave();
                continue;
            }
            if (lcd_code == KBD_LCD_UP)   { neon_page_step(+1); continue; }
            if (lcd_code == KBD_LCD_DOWN) { neon_page_step(-1); continue; }
            if (neon_on_settings_page()) {
                if (lcd_code == KBD_LCD_ENTER) neon_settings_enter();
                continue;
            }
            if (neon_on_focus_page()) {
                if (lcd_code == KBD_LCD_ENTER) neon_focus_press();
                continue;
            }
            if (neon_on_extra_page()) {
                if (lcd_code == KBD_LCD_ENTER) neon_extra_enter();
                continue;
            }
        }

        GfxWidget *menu = current_menu_widget();
        switch (lcd_code) {
        case KBD_LCD_UP:
            if (top == &s_main) {
                GfxCarouselPrev(s_main_carousel->data);
                GfxMarkDirty(s_main_carousel);
            } else if (menu) {
                GfxMenuListUp(menu->data);
                GfxMarkDirty(menu);
            }
            break;
        case KBD_LCD_DOWN:
            if (top == &s_main) {
                GfxCarouselNext(s_main_carousel->data);
                GfxMarkDirty(s_main_carousel);
            } else if (menu) {
                GfxMenuListDown(menu->data);
                GfxMarkDirty(menu);
            }
            break;
        case KBD_LCD_ENTER:
            if (top == &s_main) {
                GfxCarouselSelect(s_main_carousel->data);
            } else if (top == &s_bounce_scr) {
                GfxNavTo(&s_bounce_settings_scr);
            } else if (top == &s_life_scr) {
                GfxNavTo(&s_life_settings_scr);
            } else if (top == &s_wireframe_scr) {
                GfxNavTo(&s_wireframe_settings_scr);
            } else if (top == &s_graph_scr) {
                GfxNavTo(&s_graph_settings_scr);
            } else if (menu) {
                GfxMenuListEnter(menu);
            }
            break;
        case KBD_LCD_BACK:
            if (!GfxMenuListBack(menu)) GfxNavBack();
            break;
        default: break;
        }
    }
}

/* -- Sleep ------------------------------------------------------ */

void meletricks_sleep_now(void)
{
    s_asleep = 1;
    lcd_sleep();
}

static void sleep_tick(void)
{
    u32 now = fr_millis();
    if (s_last_activity_ms == 0) { s_last_activity_ms = now; return; }

    u32 timeout = sleep_timeout_ms();
    if (guard_asking()) return;              /* the question stays up until it is answered */
    if (!s_asleep && timeout != 0 && (now - s_last_activity_ms) >= timeout) {
        s_asleep = 1;
        lcd_sleep();
    }
}

/* -- Overlay bg ------------------------------------------------- */

static void build_overlay_bg(void)
{
    GfxFbInit(&s_overlay_bg, s_overlay_bg_pixels, OVERLAY_BG_W, OVERLAY_BG_H);
    GfxFbClear(&s_overlay_bg, bg_color_value());

    s_overlay_bg_widget = NewGfxClock(
        .Font = &font_montserrat_64,
        .Color = secondary_color(),
        .BgColor = bg_color_value(),
        .show_seconds = clock_seconds_get(),
        .halign = GFX_ALIGN_CENTER,
        .valign = GFX_VALIGN_MIDDLE,
    );
    settings_register_bg(s_overlay_bg_widget, GFX_APPLIER_FN(GfxClock, BgColor));
    settings_register_secondary(s_overlay_bg_widget, GFX_APPLIER_FN(GfxClock, Color));
    settings_register_clock(s_overlay_bg_widget);

    /* The target itself isn't registered globally — consumer widgets
     * pick it up via GfxAddWidgetDep, and the library walks visible
     * widgets' deps each tick. No consumer visible => bg doesn't tick. */
    s_overlay_bg_target = (GfxRenderTarget){
        .fb     = &s_overlay_bg,
        .source = s_overlay_bg_widget,
    };
}

static int s_fps_show;
int  fps_show_get(void)  { return s_fps_show; }
void fps_show_set(int v)
{
    int was = s_fps_show;
    s_fps_show = v ? 1 : 0;
    if (was && !s_fps_show) GfxForceFullRedraw();
}

static void fps_present_hook(GfxFb *fb)
{
    if (!s_fps_show) return;
    u32 v = GfxFps();
    if (v > 99u) v = 99u;
    char buf[3] = { '0' + (char)(v / 10u), '0' + (char)(v % 10u), 0 };
    int tw = GfxTextWidth(&font_montserrat_14, buf);
    int x  = LCD_W - tw - 4;
    int y  = 2;
    GfxFillRect(fb, x - 2, y, tw + 4, font_montserrat_14.line_height, GFX_BLACK);
    GfxDrawTextBg(fb, &font_montserrat_14, x, y, buf, GFX_WHITE, GFX_BLACK);
}

static void build_overlays(void)
{
    GfxWidget *s_battery_badge = NewBatteryBadge(
        .Font = &font_montserrat_14,
        .Color = accent_color(), .BgColor = bg_color_value(),
    );
    settings_register_accent(s_battery_badge, GFX_APPLIER_FN(BatteryBadge, Color));
    settings_register_bg(s_battery_badge, GFX_APPLIER_FN(BatteryBadge, BgColor));
    BatteryBadgeBindCallback(s_battery_badge);

    s_statusbar = NewStatusBar(
        .Font = &font_montserrat_14,
        .Color = accent_color(),
        .ColorDim = GFX_GREY,
        .BgColor = bg_color_value(),
    );
    StatusBarBindCallbacks(s_statusbar);
    settings_register_accent(s_statusbar, GFX_APPLIER_FN(StatusBar, Color));
    settings_register_bg(s_statusbar, GFX_APPLIER_FN(StatusBar, BgColor));

    GfxWidget *s_breadcrumb = make_breadcrumb();
    s_navbar = NewNavBar(
        .BgColor = bg_color_value(),
        .SeparatorColor = GFX_GREY,
    );
    NavBarAddChild(s_navbar, s_breadcrumb,
                   (GfxBoundingBox){ HEADER_BC_X, 6, HEADER_BC_W,
                                     font_montserrat_14.line_height });
    NavBarAddChild(s_navbar, s_battery_badge,
                   (GfxBoundingBox){ HEADER_BATT_X, 6, HEADER_BATT_W,
                                     font_montserrat_14.line_height });
    settings_register_bg(s_navbar, GFX_APPLIER_FN(NavBar, BgColor));
}

/* -- Setup ------------------------------------------------------ */

/* Each screen builds its widget array as: body widgets first, then
 * the shared header overlays, breadcrumb, and border last so the
 * outline always wins (paint order = list order). */

FR_SETUP void app_setup(void)
{
    gui_pause();
    lcd_te_sync_disable();
    srand(fr_micros());
    GfxFbInit(&s_fb, LCD_FB, LCD_W, LCD_H);

    build_overlay_bg();
    settings_bind_demo_clock_bg(&s_overlay_bg_target);
    build_overlays();
    build_bounce();
    build_wireframe();
    build_life();
    build_text();
    build_graph();
    build_clock();
    build_hello();
    build_type();
    build_neon();
    build_settings_screens();
    build_main();
    GfxInit(&s_fb);
    kbd_event_set_raw_callback(raw_packet_cb);
    GfxSetPresentHook(fps_present_hook);
    /* Land on the clock screen, with the meletricks menu underneath. */
    GfxNavTo(&s_main);
    GfxNavTo(&s_neon_scr);
    guard_install();
    ble_keep_install();
    stats_save_load();
    lpin_start();
}

FR_TASK(app_loop, 0x80000)
{
    screen_toggle_tick();
    stats_tick();
    if (g_rtc_set_req) {                     /* host asked to set the clock */
        u32 packed = g_rtc_set_req;
        g_rtc_set_req = 0;
        fw_rtc_set(packed);
        GfxForceFullRedraw();
    }
    if (neon_focus_poll()) {                 /* time is up: show it */
        if (s_asleep && s_forced_off) { s_woke_while_off = 1; neon_alert_fndel(1); }
        if (s_asleep) { s_asleep = 0; s_forced_off = 0; lcd_wake(); }
        s_last_activity_ms = fr_millis();
        if (GfxCurrentScreen() != &s_neon_scr) GfxNavTo(&s_neon_scr);
        GfxForceFullRedraw();
    }
    if (guard_poll()) {                      /* somebody wants to load a screen: ask */
        if (s_forced_off || s_woke_while_off) {
            guard_screen_off();              /* Fn+Del: the keyboard sends us no keys */
        } else {
            if (s_asleep) { s_asleep = 0; lcd_wake(); }
            s_last_activity_ms = fr_millis();
            if (GfxCurrentScreen() != &s_neon_scr) GfxNavTo(&s_neon_scr);
            GfxForceFullRedraw();
        }
    }
    handle_input();
    stats_save_tick(s_last_activity_ms);
    sleep_tick();
    ble_keep_tick();
    if (!s_asleep) {
        wpm_history_tick();
        GfxTick();
    }
}
