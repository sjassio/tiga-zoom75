/* The keyboard around the screen firmware, for the browser emulator.
 *
 * Everything in firmware/app, firmware/src and firmware/fonts is compiled to
 * WebAssembly as it is. This file replaces what the display's chip and its
 * stock firmware provide (clock, memory, LCD). The page (page.html) plays the
 * keyboard: it sends the same UART packets, which go through the firmware's own
 * parser. */

#include "../firmware/sdk/src/kbd_event.c"      /* parse_byte() */
#include "../firmware/app/load_guard.c"         /* guard_handler() */
#include "stats.h"
#include "text_log.h"
#include "firmware.h"

#define EXPORT(name) __attribute__((export_name(#name)))
#define IMPORT(name) __attribute__((import_module("host"), import_name(#name)))

IMPORT(draw)  void host_draw(const u8 *fb);
IMPORT(power) void host_power(int on);

void app_setup(void);
void app_loop(void);

u16 emu_fb[320 * 172];

/* ---- C library ---- */

void *memcpy(void *d, const void *s, u32 n) { return __builtin_memcpy(d, s, n); }
void *memset(void *d, int c, u32 n)         { return __builtin_memset(d, c, n); }

int memcmp(const void *a, const void *b, u32 n)
{
    const u8 *p = a, *q = b;
    for (; n--; p++, q++) if (*p != *q) return *p - *q;
    return 0;
}

static u32 s_seed = 1;
void srand(u32 seed) { s_seed = seed ? seed : 1u; }
int  rand(void)
{
    s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5;
    return (int)(s_seed & 0x7FFFFFFFu);
}

/* Widgets are allocated once at start-up and never freed. */
static u8  s_heap[0x40000] __attribute__((aligned(8)));
static u32 s_heap_used;
void *ke_malloc(u32 size, u8 type)
{
    (void)type;
    size = (size + 7u) & ~7u;
    if (size > sizeof s_heap - s_heap_used) __builtin_trap();
    void *p = s_heap + s_heap_used;
    s_heap_used += size;
    return p;
}
void ke_free(void *p) { (void)p; }

/* ---- clock: the page sets it before every tick ---- */

static u32 s_ms;
static lcd_rtc_live_t s_time;

u32  fr_millis(void) { return s_ms; }
u32  fr_micros(void) { return s_ms * 1000u; }
void lcd_rtc_get_live(lcd_rtc_live_t *out) { *out = s_time; }
u32  fw_rtc_set(u32 packed) { return packed; }

/* ---- LCD and the rest of the stock firmware ---- */

void m_draw_frame(const u8 *fb) { host_draw(fb); }
int  lcd_is_idle(void)          { return 1; }
void lcd_te_sync_disable(void)  { }
void lcd_sleep(void)            { host_power(0); }
void lcd_wake(void)             { host_power(1); }
void gui_pause(void)            { }

static int s_override;
void sdk_set_fw_override(int on) { s_override = on; }
int  sdk_get_fw_override(void)   { return s_override; }

irq_handler_t install_uart_isr(irq_handler_t h) { return h; }

/* ---- what the page calls ---- */

EXPORT(emu_setup) void emu_setup(void) { app_setup(); }

EXPORT(emu_time) void emu_time(u32 ms, int y, int mo, int d, int h, int mi, int s)
{
    s_ms = ms;
    s_time = (lcd_rtc_live_t){ (u16)y, (u8)mo, (u8)d, (u8)h, (u8)mi, (u8)s };
}

EXPORT(emu_tick) void emu_tick(void) { app_loop(); }

/* One byte from the keyboard's UART. */
EXPORT(emu_uart) void emu_uart(int b) { parse_byte((u8)b); }

EXPORT(emu_redraw) void emu_redraw(void) { GfxForceFullRedraw(); }

EXPORT(emu_stats_size) u32 emu_stats_size(void) { return sizeof(stats_t); }

/* A key's legends in the chosen layout: 0 = first, 1 = second (Latin-1). */
EXPORT(emu_legend) int emu_legend(int code, int second)
{
    return (u8)(second ? text_log_char_alt((u8)code) : text_log_char((u8)code));
}

/* A Mac on Bluetooth: ask = 1 wants to load a screen, 0 = it disconnects.
 * Returns the answer's state (ST_*). */
static u32 stock_handler(gatt_msg_t *m) { (void)m; return 0; }

EXPORT(emu_ble) int emu_ble(int ask)
{
    u8 cmd[4] = { CMD_ACCESS, 1, 0, 1 }, reply[REPLY_MAX] = { 0 };
    s_stock = stock_handler;
    gatt_msg_t m = { .type = MSG_LINK_LOST, .data = cmd, .len = sizeof cmd };
    if (!ask) return (int)guard_handler(&m);
    m.type = MSG_WRITE; m.att = ATT_RX;
    guard_handler(&m);
    m.type = MSG_READ; m.att = ATT_TX; m.data = reply;
    return guard_handler(&m) == 5u ? reply[4] : -1;
}
EXPORT(emu_ble_state) int emu_ble_state(void) { return s_state; }
