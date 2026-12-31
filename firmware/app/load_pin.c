#include "load_pin.h"
#include "common.h"
#include "stats_save.h"
#include "screens/extras.h"     /* text_center, draw_hint */

#define RAW_MAX 10000u

static u16 s_pin;

/* The loader overwrites this in the file it sends, before anything runs. In .data on
 * purpose: .bss is not part of the upload. */
#define PIN_KEEP 0x4B454550u        /* shared with tools/TweakLoader/tweakloader.py */
volatile u32 g_pin_keep __attribute__((used, section(".data"))) = PIN_KEEP;

u16  lpin_raw(void)          { return s_pin; }
void lpin_set_raw(u16 raw)   { s_pin = raw <= RAW_MAX ? raw : 0u; }

/* Set it and save it right away. 0 = it could not be saved. */
static int store(u16 raw)
{
    lpin_set_raw(raw);
    for (int i = 0; i < 2 && !stats_save_has_pin(); i++) stats_save_now();
    return stats_save_has_pin();
}

void lpin_start(void)
{
    if (g_pin_keep != PIN_KEEP && lpin_on()) store(0);
}

/* ---- typing digits -------------------------------------------------------- */

void lpin_clear(pin_entry_t *e) { *e = (pin_entry_t){ { 0 }, 0 }; }

/* By place on the keyboard, so on AZERTY the digits need no Shift. */
static int digit(u8 code)
{
    if (code >= 0x1Eu && code <= 0x27u) return (code - 0x1D) % 10;     /* 1..9, 0 */
    if (code >= 0x59u && code <= 0x62u) return (code - 0x58) % 10;     /* keypad */
    return -1;
}

int lpin_type(pin_entry_t *e, u8 code)
{
    int d = digit(code);
    if (code == HID_BACKSPACE && e->n) { e->d[--e->n] = 0; return 1; }
    if (d < 0 || e->n >= PIN_DIGITS) return 0;
    e->d[e->n++] = (u8)d;
    return 1;
}

static u16 entry_raw(const pin_entry_t *e)
{
    u32 v = 0;
    for (int i = 0; i < PIN_DIGITS; i++) v = v * 10u + e->d[i];
    return (u16)(v + 1u);
}

int lpin_matches(const pin_entry_t *e)
{
    return lpin_on() && e->n == PIN_DIGITS && entry_raw(e) == s_pin;
}

/* Four boxes; the one for the next digit is bright. */
void lpin_draw_boxes(GfxFb *fb, const pin_entry_t *e, int show, GfxColor ink, GfxColor bg)
{
    enum { BW = 40, BH = 42, GAP = 12, Y = 84 };
    const GfxFont *f = &font_montserrat_24;
    int x = (LCD_W - PIN_DIGITS * BW - (PIN_DIGITS - 1) * GAP) / 2;
    for (int i = 0; i < PIN_DIGITS; i++, x += BW + GAP) {
        GfxFillRect(fb, x, Y, BW, BH, i == e->n ? ink : blend565(ink, bg, 1, 3));
        GfxFillRect(fb, x + 2, Y + 2, BW - 4, BH - 4, bg);
        if (i >= e->n) continue;
        if (show) {
            char t[2] = { (char)('0' + e->d[i]), 0 };
            text_center(fb, f, x, BW, Y + (BH - f->line_height) / 2, t, ink);
        } else {
            GfxDrawCircle(fb, x + BW / 2, Y + BH / 2,
                          &(GfxCircle){ .radius = 6, .fill = 1, .color = ink });
        }
    }
}

/* ---- the page in the settings --------------------------------------------- */

enum { PG_CLOSED, PG_CHOOSE, PG_CHECK, PG_MENU, PG_LOCKED, PG_UNSAVED };
enum { MENU_CHANGE, MENU_OFF, MENU_BACK, MENU_ROWS };

static u8  s_pg, s_menu_sel, s_bad, s_locked;
static u32 s_locked_ms;
static pin_entry_t s_typed;

static void go(u8 page) { s_pg = page; s_menu_sel = 0; lpin_clear(&s_typed); }

int  lpin_page_open(void)  { return s_pg != PG_CLOSED; }
void lpin_page_close(void) { go(PG_CLOSED); }

void lpin_page_enter(void)
{
    if (s_locked && fr_millis() - s_locked_ms >= PIN_LOCK_MS) { s_locked = 0; s_bad = 0; }
    go(!lpin_on() ? PG_CHOOSE : s_locked ? PG_LOCKED : PG_CHECK);
}

int lpin_page_key(u8 code)
{
    if (hid_is_text(code) && digit(code) < 0) { lpin_page_close(); return 0; }
    if (code == HID_ESC) { lpin_page_close(); return 1; }
    switch (s_pg) {
    case PG_CHOOSE:
        if (hid_is_ok(code) && s_typed.n == PIN_DIGITS)
            go(store(entry_raw(&s_typed)) ? PG_CLOSED : PG_UNSAVED);
        else lpin_type(&s_typed, code);
        break;
    case PG_CHECK:
        if (!lpin_type(&s_typed, code) || s_typed.n < PIN_DIGITS) break;
        if (lpin_matches(&s_typed)) { s_bad = 0; go(PG_MENU); break; }
        if (++s_bad < PIN_TRIES) { go(PG_CHECK); break; }
        s_locked = 1;
        s_locked_ms = fr_millis();
        go(PG_LOCKED);
        break;
    case PG_MENU:
        if (code == HID_DOWN) s_menu_sel = (u8)((s_menu_sel + 1) % MENU_ROWS);
        else if (code == HID_UP) s_menu_sel = (u8)((s_menu_sel + MENU_ROWS - 1) % MENU_ROWS);
        else if (!hid_is_ok(code)) break;
        else if (s_menu_sel == MENU_CHANGE) go(PG_CHOOSE);
        else if (s_menu_sel == MENU_OFF) go(store(0) ? PG_CLOSED : PG_UNSAVED);
        else go(PG_CLOSED);
        break;
    default:
        if (hid_is_ok(code)) go(PG_CLOSED);
        break;
    }
    return 1;
}

static void draw_menu(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    static const char *const ROW[MENU_ROWS] = { "Change PIN", "Switch off", "Back" };
    const GfxFont *f = &font_montserrat_regular_24;
    const int top = 27, rh = 27;
    GfxDrawText(fb, &font_montserrat_14, PAGE_SIDE, 6, "LOAD PIN", ink);
    GfxFillRect(fb, 4, top + s_menu_sel * rh, LCD_W - 8, rh, ink);
    for (int i = 0; i < MENU_ROWS; i++)
        GfxDrawText(fb, f, PAGE_SIDE, top + i * rh + (rh - f->line_height) / 2, ROW[i],
                    i == s_menu_sel ? bg : ink);
}

/* Paints the whole screen, but for the background. */
void lpin_page_draw(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    const GfxFont *sf = &font_montserrat_14;
    const char *title = "", *sub = "", *hint = "Space  OK";
    int boxes = s_pg == PG_CHOOSE || s_pg == PG_CHECK, dy = boxes ? 0 : 38;
    switch (s_pg) {
    case PG_CHOOSE:
        title = "Choose a PIN";
        sub = "4 digits, to allow a new screen";
        hint = s_typed.n == PIN_DIGITS ? "Space  save    Esc  cancel"
                                       : "Backspace  clear    Esc  cancel";
        break;
    case PG_CHECK:
        title = s_bad ? "Wrong PIN" : "Type your PIN";
        sub = !s_bad ? "To change it or switch it off"
            : s_bad == PIN_TRIES - 1 ? "1 try left" : "2 tries left";
        hint = "Backspace  clear    Esc  back";
        break;
    case PG_LOCKED:
        title = "Wrong PIN";
        sub = "3 wrong PINs. Try again in a minute.";
        break;
    case PG_UNSAVED:
        title = "Not saved";
        sub = "This change is gone after the next load.";
        break;
    default:
        hint = HINT_UPDOWN " choose    Space  OK    Esc  back";
        break;
    }
    if (s_pg == PG_MENU) draw_menu(fb, ink, bg);
    else {
        text_center(fb, &font_montserrat_24, 0, LCD_W, 14 + dy, title, ink);
        text_center(fb, sf, 0, LCD_W, 46 + dy, sub, blend565(ink, bg, 1, 2));
        if (boxes) lpin_draw_boxes(fb, &s_typed, s_pg == PG_CHOOSE, ink, bg);
    }
    draw_hint(fb, 0, LCD_W, LCD_H - sf->line_height - 5, hint, blend565(ink, bg, 2, 3));
}
