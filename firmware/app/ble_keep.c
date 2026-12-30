#include "ble_keep.h"
#include "load_guard.h"
#include "timer.h"          /* fr_millis */

volatile ble_info_t g_ble_info __attribute__((used));
_Static_assert(sizeof(ble_info_t) == 16, "read in one go by tools/live.py");

/* ---- the stock firmware's own Bluetooth switch ----------------------------
 * Its addresses differ per firmware version. The function that switches it off
 * and on is recognisable by its instructions, and it holds everything needed:
 * the three calls and the address of its state. */
typedef void (*ble_fn_t)(u32);

static ble_fn_t s_start, s_stop, s_close;       /* s_start is NULL: not found */
static volatile const u8 *s_link;               /* 1 = connected */
static volatile const u8 *s_adv;                /* ADV_* */
#define ADV_STOPPED 2u          /* 3 = starting, 4 = findable, 5 = stopping */
#define ADV_ON      4u

static u32 s_begin_ms, s_check_ms;
static u32 s_down_ms;           /* since when it is stopped */
static u32 s_link_ms;           /* since when it is connected */
static u32 s_wait_ms;           /* how long to wait before starting it (again) */
static u32 s_close_ms;          /* last time we closed the connection */
static u8  s_is_down, s_is_linked, s_closing;
static u8  s_ours;              /* it stopped because we asked: not a fault */
static u8  s_reset;

#ifndef SDK_EMU_BUILD           /* the emulator has no stock firmware to look through */

#define CODE_START   0x10000000u
#define CODE_END     0x10030000u
#define SRAM_START   0x11000000u
#define SRAM_END     0x1100E000u

#define ANY 0u                  /* part of an address: differs per version */

/* if (on) { if (!enabled) { start(0); enabled = 1; } }
 * else if (connected) { close(0); enabled = 0; }
 * else if (enabled)   { stop();   enabled = 0; } */
static const u16 SWITCH[] = {
    0xB570, ANY,    0x7A61, 0xB138, 0x2900, 0xD104, 0x2000, ANY, ANY, 0x2001, 0x7260, 0xBD70,
    0x7A20, 0x2500, 0xB118, 0x2000, ANY, ANY, 0xE003, 0x2900, 0xD0F5, ANY, ANY, 0x7265, 0xBD70,
};
#define SWITCH_LEN   (sizeof SWITCH / sizeof SWITCH[0])
#define AT_STATE     1u
#define AT_START     7u
#define AT_CLOSE     16u
#define AT_STOP      21u
#define LINK_OFFSET  8u         /* "connected" in its state (0x7A20) */

static u16 half(u32 a) { return *(const volatile u16 *)a; }

static int in_code(u32 a) { return a >= CODE_START && a < CODE_END - 64u; }

/* Target of the BL or B.W at a; 0 when it is neither. */
static u32 jump_target(u32 a)
{
    u32 h = half(a), l = half(a + 2u);
    if ((h & 0xF800u) != 0xF000u || (l & 0x9000u) != 0x9000u) return 0;
    u32 s = (h >> 10) & 1u;
    u32 i1 = 1u ^ ((l >> 13) & 1u) ^ s, i2 = 1u ^ ((l >> 11) & 1u) ^ s;
    u32 off = (i1 << 23) | (i2 << 22) | ((h & 0x3FFu) << 12) | ((l & 0x7FFu) << 1);
    if (s) off |= 0xFF000000u;
    u32 to = a + 4u + off;
    return in_code(to) ? to : 0u;
}

/* The RAM address that the "ldr rX, [pc, #n]" at a loads; 0 when it is not one. */
static u32 loaded_address(u32 a)
{
    u32 h = half(a);
    if ((h & 0xF800u) != 0x4800u) return 0;
    u32 v = *(const volatile u32 *)(((a + 4u) & ~3u) + (h & 0xFFu) * 4u);
    return v >= SRAM_START && v < SRAM_END - 16u ? v : 0u;
}

static int is_switch(u32 a)
{
    for (u32 i = 0; i < SWITCH_LEN; i++)
        if (SWITCH[i] != ANY && half(a + 2u * i) != SWITCH[i]) return 0;
    return 1;
}

void ble_keep_install(void)
{
    u32 now = fr_millis(), at = 0;
    s_begin_ms = s_check_ms = s_link_ms = now;

    for (u32 a = CODE_START; a < CODE_END - 2u * SWITCH_LEN; a += 2u) {
        if (half(a) != SWITCH[0] || !is_switch(a)) continue;
        if (at) return;                             /* two of them: do not guess */
        at = a;
    }
    if (!at) return;
    u32 state = loaded_address(at + 2u * AT_STATE);
    u32 start = jump_target(at + 2u * AT_START);
    u32 close = jump_target(at + 2u * AT_CLOSE);
    u32 stop  = jump_target(at + 2u * AT_STOP);
    if (!state || !start || !close || !stop) return;

    /* stop(): r0 = 0 and on to the function that does it, which begins with
     * "if (adv->state == 4)": that is where the state is. */
    if (half(stop) != 0x2000u) return;
    u32 body = jump_target(stop + 2u);
    if (!body || half(body) != 0xB538u || half(body + 2u) != 0x4602u
        || half(body + 6u) != 0x1884u || half(body + 8u) != 0x7920u
        || half(body + 10u) != 0x2804u) return;
    u32 adv = loaded_address(body + 4u);
    /* start(0) sets r1 = 0, r0 = 0 and goes on. */
    if (!adv || half(start) != 0x4601u || half(start + 2u) != 0x2000u
        || !jump_target(start + 4u)) return;

    s_link  = (volatile const u8 *)(state + LINK_OFFSET);
    s_adv   = (volatile const u8 *)(adv + 4u);
    s_stop  = (ble_fn_t)(stop | 1u);
    s_close = (ble_fn_t)(close | 1u);
    s_start = (ble_fn_t)(start | 1u);
    s_wait_ms = BLE_DOWN_MS;
    g_ble_info.state = BLE_WATCHING;
}

#else
void ble_keep_install(void) { }
#endif

/* ---- main loop: the stock firmware also calls these from its main loop ---- */

void ble_keep_reset(void) { s_reset = 1; }

static void fixed(u8 what, volatile u16 *count, u32 now)
{
    g_ble_info.last_fix = what;
    g_ble_info.fix_min = (now - s_begin_ms) / 60000u;
    if (*count != 0xFFFFu) (*count)++;
}

/* Nothing came over this connection for `limit`, so it can go. */
static int link_unused(u32 now, u32 limit)
{
    return now - s_link_ms >= limit && guard_link_quiet_ms() >= limit;
}

static void close_link(u32 now)
{
    if (s_closing && now - s_close_ms < BLE_RETRY_MS) return;    /* give it time */
    s_closing = 1;
    s_close_ms = now;
    s_ours = 1;
    fixed(BLE_FIX_CLOSED, &g_ble_info.closed, now);
    s_close(0);
}

void ble_keep_tick(void)
{
    if (!s_start) return;
    u32 now = fr_millis();
    if (!s_reset && now - s_check_ms < 250u) return;
    s_check_ms = now;
    g_ble_info.now_min = (now - s_begin_ms) / 60000u;

    u8 reset = s_reset;
    s_reset = 0;
    if (reset && g_ble_info.resets != 0xFFFFu) g_ble_info.resets++;

    if (*s_link) {
        if (!s_is_linked) { s_is_linked = 1; s_link_ms = now; s_closing = 0; }
        s_is_down = 0;
        s_wait_ms = BLE_DOWN_MS;
        if (link_unused(now, reset ? BLE_QUIET_MS : BLE_IDLE_MS)) close_link(now);
        return;
    }
    s_is_linked = 0;
    s_closing = 0;

    u8 adv = *s_adv;
    if (adv == ADV_ON) {
        s_is_down = 0;
        s_wait_ms = BLE_DOWN_MS;
        s_ours = 0;
        if (reset) { s_ours = 1; s_stop(0); }       /* and below it is started again */
        return;
    }
    if (adv != ADV_STOPPED) { s_is_down = 0; return; }   /* busy: asking now does nothing */
    if (!s_is_down) { s_is_down = 1; s_down_ms = now; }
    if (now - s_down_ms < s_wait_ms) return;
    if (!s_ours) fixed(BLE_FIX_STARTED, &g_ble_info.started, now);
    s_ours = 0;
    s_is_down = 0;                                  /* wait again before the next try */
    s_wait_ms = s_wait_ms * 2u > BLE_RETRY_MS ? BLE_RETRY_MS : s_wait_ms * 2u;
    s_start(0);
}
