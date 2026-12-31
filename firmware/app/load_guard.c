#include "load_guard.h"
#include "gfx_screen.h"     /* GfxForceFullRedraw */
#include "common.h"         /* HID_* */
#include "timer.h"          /* fr_millis */
#include "stats.h"
#include "stats_save.h"
#include "ble_keep.h"
#include "screens/extras.h"   /* g_saver, g_pet */
#include "board.h"

/* ---- the load service, as the stock firmware registers it ----------------
 * It is the chip vendor's standard service: a table of 11 attributes in flash
 * and one handler. The stock Bluetooth stack keeps { table, count, handler } in
 * RAM and calls the handler through it, so replacing that pointer puts us in
 * front. Where it is differs per firmware version; the table is recognisable
 * by its UUIDs, so it is looked up at start-up instead of listed per board. */
#define SRAM_START   0x11000000u
#define SRAM_END     0x1100E000u
#define FLASH_START  0x10000000u
#define FLASH_END    0x10080000u

#define ATT_COUNT  11u
#define ATT_SIZE   28u              /* one attribute; its UUID is at +1 */
#define ATT_VALUE  24u              /* offset of its value pointer */
#define ATT_TX     8u               /* read: the answer to the last command */
#define ATT_RX     10u              /* write: a command */

enum { MSG_READ = 0, MSG_WRITE = 1, MSG_LINK_CREATE = 7, MSG_LINK_LOST = 8 };

typedef struct {
    u8  type;                       /* MSG_* */
    u8  conn;
    u8  svc;
    u8  _pad;
    u16 att;                        /* index in the table */
    u16 handle;
    u16 len;
    u16 _pad2;
    u8 *data;
} gatt_msg_t;

_Static_assert(__builtin_offsetof(gatt_msg_t, att)  == 4,  "gatt_msg_t.att");
_Static_assert(__builtin_offsetof(gatt_msg_t, len)  == 8,  "gatt_msg_t.len");
_Static_assert(__builtin_offsetof(gatt_msg_t, data) == 12, "gatt_msg_t.data");

typedef u32 (*gatt_handler_t)(gatt_msg_t *);

/* Commands: opcode, u16 length, then for memory: u32 address, u16 count, data. */
#define CMD_WRITE_MEM  0x07u
#define CMD_READ_MEM   0x08u
#define CMD_ACCESS     0x54u        /* ours: { 0x54, 1, 0, ask }; the stock firmware does
                                     * not know it and leaves the answer empty */
#define MEM_HEADER     9u

/* Answer to CMD_ACCESS: "TGRD" and one of these. Shared with
 * tools/TweakLoader/access.py. */
enum { ST_CLOSED = 0, ST_ASKING = 1, ST_OPEN = 2, ST_SCREEN_OFF = 3 };

/* ---- what may be read and set without asking ----------------------------- */

extern volatile u8  g_kbd_layout, g_clock_12h, g_sleep_idx, g_focus_min, g_type_echo,
                    g_wpm_avg_hours;
extern volatile u16 g_type_hold_ms, g_type_fade_ms;
extern u16 g_clock_fg, g_clock_bg;
extern volatile u32 g_rtc_set_req, g_vars_magic;

enum { K_READ, K_VALUE, K_CLOCK, K_STATS };
typedef struct { const volatile void *at; u16 size; u8 kind; u16 max; } rule_t;

static const rule_t RULES[] = {
    { &g_kbd_layout,    1, K_VALUE, 4 },
    { &g_clock_12h,     1, K_VALUE, 1 },
    { &g_sleep_idx,     1, K_VALUE, 4 },
    { &g_focus_min,     1, K_VALUE, 90 },
    { &g_type_echo,     1, K_VALUE, 2 },
    { &g_wpm_avg_hours, 1, K_VALUE, 24 },
    { &g_saver,         1, K_VALUE, SAVER_COUNT - 1 },
    { &g_pet,           1, K_VALUE, PET_COUNT - 1 },
    { &g_pages_off,     1, K_VALUE, 0xFF },
    { &g_page,          1, K_VALUE, 0xFF },      /* the screen checks it */
    { &g_type_hold_ms,  2, K_VALUE, 5000 },
    { &g_type_fade_ms,  2, K_VALUE, 5000 },
    { &g_clock_fg,      2, K_VALUE, 0xFFFF },
    { &g_clock_bg,      2, K_VALUE, 0xFFFF },
    { &g_rtc_set_req,   4, K_CLOCK, 0 },
    { &g_stats, sizeof(stats_t), K_STATS, 0 },
    { &g_vars_magic,    4, K_READ, 0 },
    { &g_save_info, sizeof(save_info_t), K_READ, 0 },
    { &g_page_loaded,   1, K_READ, 0 },
    { &g_ble_info, sizeof(ble_info_t), K_READ, 0 },
#ifdef FW_TICK_HOOK
    { (const volatile void *)FW_TICK_HOOK, 16, K_READ, 0 },   /* "is it running?" */
#endif
};
#define RULE_COUNT (sizeof RULES / sizeof RULES[0])

static const rule_t *rule_for(u32 addr)
{
    for (u32 i = 0; i < RULE_COUNT; i++)
        if (addr - (u32)RULES[i].at < RULES[i].size) return &RULES[i];
    return NULL;
}

static int clock_ok(u32 v)          /* same packing as tweakloader's _pack_rtc */
{
    u32 month = (v >> 22) & 15u, day = (v >> 17) & 31u;
    return month >= 1u && month <= 12u && day >= 1u
        && ((v >> 12) & 31u) < 24u && ((v >> 6) & 63u) < 60u && (v & 63u) < 60u;
}

static int write_ok(const rule_t *r, u32 addr, const u8 *data, u32 n)
{
    u32 off = addr - (u32)r->at;
    if (n == 0u || n > r->size - off) return 0;
    if (r->kind == K_STATS) return 1;
    if (off != 0u || n != r->size) return 0;
    u32 v = 0;
    for (u32 i = 0; i < n; i++) v |= (u32)data[i] << (8u * i);
    if (r->kind == K_VALUE) return v <= r->max;
    return r->kind == K_CLOCK && clock_ok(v);
}

/* ---- state ----------------------------------------------------------------
 * The handler runs in the Bluetooth stack's context, the rest in the main
 * loop; they only share these single words. */

static gatt_handler_t s_stock;      /* the service's own handler; NULL = not found */
static volatile u8  s_state;        /* ST_* */
static volatile u8  s_conn;         /* the connection it is about */
static volatile u8  s_new;          /* the question still has to come up */
static volatile u32 s_since;        /* when s_state began */
static volatile u8  s_refused;      /* s_refused_ms is valid */
static volatile u32 s_refused_ms;
static volatile u32 s_heard_ms;     /* last message over the connection */

static pin_entry_t s_typed;         /* the PIN so far; main loop only, like these */
static u8  s_bad;                   /* wrong PINs for this question */
static u8  s_blocked;               /* s_blocked_ms is valid */
static u32 s_blocked_ms;

#define REPLY_MAX 64u
static u8  s_reply[REPLY_MAX];
static u32 s_reply_len;
static u8  s_reply_stock;           /* the last command went to the stock handler */

static void set_state(u8 st) { s_since = fr_millis(); s_state = st; }

static void refuse(u8 st)
{
    s_refused_ms = fr_millis();
    s_refused = 1;
    set_state(st);
}

static void expire(void)
{
    u32 age = fr_millis() - s_since;
    if (s_state == ST_ASKING && age >= GUARD_ASK_MS) refuse(ST_CLOSED);
    else if (s_state == ST_OPEN && age >= GUARD_OPEN_MS) set_state(ST_CLOSED);
}

static int open_for(u8 conn)
{
    expire();
    return s_state == ST_OPEN && s_conn == conn;
}

static void cmd_access(u8 conn, int ask)
{
    static const u8 TAG[4] = { 'T', 'G', 'R', 'D' };
    expire();
    if (s_refused && fr_millis() - s_refused_ms >= GUARD_REFUSED_MS) s_refused = 0;
    if (ask && !s_refused && (s_state == ST_CLOSED || s_state == ST_SCREEN_OFF)) {
        s_conn = conn;
        s_new = 1;
        set_state(ST_ASKING);
    }
    for (u32 i = 0; i < 4u; i++) s_reply[i] = TAG[i];
    /* somebody else's question or answer is not this connection's */
    s_reply[4] = (s_state == ST_ASKING || s_state == ST_OPEN) && s_conn != conn
               ? ST_CLOSED : s_state;
    s_reply_len = 5;
}

static u32 le(const u8 *p, u32 n)
{
    u32 v = 0;
    while (n--) v = (v << 8) | p[n];
    return v;
}

/* A command on a connection without a yes. Done here from start to end: the
 * stock handler never sees it. */
static void closed_command(const u8 *d, u32 len)
{
    if (len < MEM_HEADER) return;
    u32 addr = le(d + 3, 4), n = le(d + 7, 2);
    if (d[0] == CMD_READ_MEM && n <= REPLY_MAX) {
        for (u32 i = 0; i < n; i++)      /* what lies around a setting reads as 0 */
            s_reply[i] = rule_for(addr + i) ? *(const volatile u8 *)(addr + i) : 0u;
        s_reply_len = n;
    } else if (d[0] == CMD_WRITE_MEM && len == MEM_HEADER + n) {
        const rule_t *r = rule_for(addr);
        if (!r || !write_ok(r, addr, d + MEM_HEADER, n)) return;
        if (r->size == 2u) *(volatile u16 *)addr = (u16)le(d + MEM_HEADER, 2);
        else if (r->size == 4u) *(volatile u32 *)addr = le(d + MEM_HEADER, 4);
        else for (u32 i = 0; i < n; i++) ((volatile u8 *)addr)[i] = d[MEM_HEADER + i];
        GfxForceFullRedraw();
    }
}

__attribute__((used)) static u32 guard_handler(gatt_msg_t *m)
{
    s_heard_ms = fr_millis();
    if (m->type == MSG_LINK_CREATE || m->type == MSG_LINK_LOST) {
        if (m->conn == s_conn) {
            if (s_state == ST_ASKING) refuse(ST_CLOSED);     /* gone without an answer */
            else if (s_state != ST_CLOSED) set_state(ST_CLOSED);
        }
        s_reply_len = 0;
        s_reply_stock = 0;
    } else if (m->type == MSG_WRITE && m->att == ATT_RX) {
        s_reply_len = 0;
        s_reply_stock = 0;
        if (m->len >= 4u && m->data[0] == CMD_ACCESS) {
            cmd_access(m->conn, m->data[3] == 1u);
            return 0;
        }
        if (!open_for(m->conn)) {
            closed_command(m->data, m->len);
            return 0;
        }
        s_reply_stock = 1;
    } else if (m->type == MSG_READ && m->att == ATT_TX) {
        if (!(s_reply_stock && open_for(m->conn))) {
            u32 n = s_reply_len;
            for (u32 i = 0; i < n; i++) m->data[i] = s_reply[i];
            s_reply_len = 0;
            return n;
        }
    }
    return s_stock(m);
}

/* ---- finding it ----------------------------------------------------------- */

#ifndef SDK_EMU_BUILD               /* the emulator has no stock firmware to look through */

static int in_flash(u32 a) { return a >= FLASH_START && a < FLASH_END; }

/* 128-bit UUID 02f00000-0000-0000-0000-00000000<id>, least significant first. */
static int is_uuid(const u8 *p, u16 id)
{
    if (p[0] != (u8)id || p[1] != (u8)(id >> 8)) return 0;
    for (u32 i = 2; i < 14u; i++) if (p[i]) return 0;
    return p[14] == 0xF0u && p[15] == 0x02u;
}

static int is_load_service(u32 table)
{
    if ((table & 3u) || !in_flash(table) || !in_flash(table + ATT_COUNT * ATT_SIZE)) return 0;
    const u8 *t = (const u8 *)table;
    u32 id = le(t + ATT_VALUE, 4);
    return in_flash(id) && is_uuid((const u8 *)id, 0xFE00u)
        && is_uuid(t + ATT_TX * ATT_SIZE + 1u, 0xFF00u)
        && is_uuid(t + ATT_RX * ATT_SIZE + 1u, 0xFF01u);
}

void guard_install(void)
{
    /* A second copy can be left on the stack from the registration, so every
     * match is replaced; they must agree on the handler. */
    for (int pass = 0; pass < 2; pass++) {
        for (u32 a = SRAM_START; a <= SRAM_END - 12u; a += 4u) {
            volatile u32 *e = (volatile u32 *)a;
            u32 handler = e[2];
            if ((u8)e[1] != ATT_COUNT || !(handler & 1u) || !in_flash(handler)) continue;
            if (!is_load_service(e[0])) continue;
            if (pass == 1) { e[2] = (u32)guard_handler; continue; }
            if (s_stock && (u32)s_stock != handler) { s_stock = NULL; return; }
            s_stock = (gatt_handler_t)handler;
        }
        if (!s_stock) return;
    }
}

#else
void guard_install(void) { }
#endif

/* ---- main loop ------------------------------------------------------------ */

int guard_poll(void)
{
    expire();
    if (!s_new) return 0;
    s_new = 0;
    s_bad = s_blocked = 0;
    lpin_clear(&s_typed);
    return s_state == ST_ASKING;
}

int guard_asking(void) { return s_state == ST_ASKING; }

u32 guard_link_quiet_ms(void)
{
    expire();
    if (!s_stock || s_state == ST_ASKING || s_state == ST_OPEN) return 0;
    u32 heard = s_heard_ms;             /* before the clock: it can change in between */
    return fr_millis() - heard;
}

u32 guard_seconds_left(void)
{
    u32 age = fr_millis() - s_since;
    return age >= GUARD_ASK_MS ? 0u : (GUARD_ASK_MS - age + 999u) / 1000u;
}

void guard_answer(int yes)
{
    if (s_state != ST_ASKING) return;
    if (!yes) { refuse(ST_CLOSED); return; }
    if (fr_millis() - s_since < GUARD_SETTLE_MS) return;
    stats_save_now();               /* before the Mac hears "yes" and starts loading */
    /* The save takes a moment: whoever asked may be gone by now, and then the yes
     * must not go to the next connection. */
    if (s_state == ST_ASKING) set_state(ST_OPEN);
}

void guard_enter(void) { if (!lpin_on()) guard_answer(1); }

void guard_key(u8 code)
{
    if (s_state != ST_ASKING) return;
    if (code == HID_ESC) { guard_answer(0); return; }
    /* digits typed for something else when the question came up do not count */
    if (!lpin_on() || fr_millis() - s_since < GUARD_SETTLE_MS) return;
    if (!lpin_type(&s_typed, code) || s_typed.n < PIN_DIGITS) return;
    int ok = lpin_matches(&s_typed);
    lpin_clear(&s_typed);
    if (ok) guard_answer(1);
    else if (++s_bad >= PIN_TRIES) {
        guard_answer(0);
        s_blocked = 1;
        s_blocked_ms = fr_millis();
    }
}

const pin_entry_t *guard_typed(void) { return &s_typed; }
int guard_tries_left(void)           { return PIN_TRIES - s_bad; }

int guard_blocked(void)
{
    if (s_blocked && fr_millis() - s_blocked_ms >= GUARD_BLOCKED_MS) s_blocked = 0;
    return s_blocked;
}

void guard_screen_off(void) { if (s_state == ST_ASKING) set_state(ST_SCREEN_OFF); }
