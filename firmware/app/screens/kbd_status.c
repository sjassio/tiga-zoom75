#include "extras.h"
#include "kbd_event.h"
#include "timer.h"

/* Keyboard status, opened from the settings: what the keyboard says about itself, in words, to find out why
 * a key does not do what you expect. It sends this about every 2 seconds and on
 * every change. What gets in the way of typing (Caps Lock, the locked Cmd / Win
 * key) stands out in a filled box. */

#define SILENT_MS 10000u     /* no status for this long: what is shown may be old */
#define ROW_Y     25
#define ROW_H     25

enum { ROW_CAPS, ROW_WINKEY, ROW_OS, ROW_LAYER, ROW_CONN, ROW_COUNT };
enum { HEAD_NONE, HEAD_UNLOCK, HEAD_SILENT };

static const char *const LABEL[ROW_COUNT] = {
    "Caps Lock", "Cmd / Win key", "Mode", "Layer", "Connection",
};

typedef struct { u8 v[ROW_COUNT], head; } Shown;

static Shown read_status(void)
{
    kbd_status_t st;
    kbd_status_get(&st);
    Shown s = { { st.caps_lock_active, st.win_lock, st.os_mode, st.kbd_layer,
                  st.connection_type }, HEAD_NONE };
    if (!st.last_update_ms || fr_millis() - st.last_update_ms >= SILENT_MS) s.head = HEAD_SILENT;
    else if (st.win_lock == 1u) s.head = HEAD_UNLOCK;
    return s;
}

/* The value in words; num = room for a number. */
static const char *value(int row, u8 v, char *num)
{
    static const char *const CONN[] = { "None", "Bluetooth 1", "Bluetooth 2", "Bluetooth 3",
                                        "2.4 GHz", "USB cable" };
    if (v == 0xFFu) return "-";                      /* not heard yet */
    switch (row) {
    case ROW_CAPS:   return v ? "On" : "Off";
    case ROW_WINKEY: return v ? "Locked" : "Unlocked";
    case ROW_OS:     if (v == KBD_OS_MAC) return "Mac";
                     if (v == KBD_OS_WIN) return "Windows";
                     break;
    case ROW_CONN:   if (v <= KBD_CONN_WIRED) return CONN[v];
                     break;
    }
    num[u2s(num, v)] = 0;
    return num;
}

static void draw_row(GfxFb *fb, int row, u8 v, GfxColor ink, GfxColor bg)
{
    const GfxFont *f = &font_montserrat_regular_24;
    char num[4];
    const char *t = value(row, v, num);
    int alert = v == 1u && (row == ROW_CAPS || row == ROW_WINKEY);
    int y = ROW_Y + row * ROW_H, w = GfxTextWidth(f, t), right = LCD_W - PAGE_SIDE;
    int ty = y + (ROW_H - f->line_height) / 2;

    GfxDrawText(fb, f, PAGE_SIDE, ty, LABEL[row], alert ? ink : blend565(ink, bg, 1, 2));
    if (alert) GfxFillRect(fb, right - w - 16, y + 1, w + 16, ROW_H - 2, ink);
    GfxDrawText(fb, f, alert ? right - w - 8 : right - w, ty, t, alert ? bg : ink);
}

static Shown s_drawn;

/* Paints the whole screen, but for the background. */
void kbd_status_draw(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    const GfxFont *sf = &font_montserrat_14;
    s_drawn = read_status();
    const char *t = s_drawn.head == HEAD_UNLOCK ? "Unlock: Fn + Cmd / Win"
                  : s_drawn.head == HEAD_SILENT ? "No status received" : "";
    GfxDrawText(fb, sf, PAGE_SIDE, 6, "KEYBOARD", ink);
    GfxDrawText(fb, sf, LCD_W - PAGE_SIDE - GfxTextWidth(sf, t), 6, t, ink);
    for (int i = 0; i < ROW_COUNT; i++) draw_row(fb, i, s_drawn.v[i], ink, bg);
    draw_hint(fb, 0, LCD_W, LCD_H - sf->line_height - 3, "Esc  back", blend565(ink, bg, 2, 3));
}

int kbd_status_changed(void)
{
    Shown s = read_status();
    if (s.head != s_drawn.head) return 1;
    for (int i = 0; i < ROW_COUNT; i++) if (s.v[i] != s_drawn.v[i]) return 1;
    return 0;
}
