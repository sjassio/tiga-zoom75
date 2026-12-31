#include "stats_save.h"
#include "stats.h"
#include "timer.h"          /* fr_millis */
#include "load_pin.h"
#include "screens/extras.h" /* g_page */
#include "screens/screen_neon.h"

volatile save_info_t g_save_info __attribute__((used));
volatile u8 g_page_loaded __attribute__((used));

#ifndef SDK_EMU_BUILD       /* the emulator has no flash; see tools/emu/savetest.py */

#include "firmware.h"       /* wd_refresh */
#include "fr8000.h"         /* flash_* */
#include "mem.h"

#define SAVE_MAGIC   0x56415354u       /* 'TSAV' */
#define SLOTS        (SAVE_SECTORS * SAVE_SECTOR / SAVE_PAGE)
#define PER_SECTOR   (SAVE_SECTOR / SAVE_PAGE)
#define MAX_FAILS    3u

typedef struct {
    u32 magic;
    u32 seq;                /* 1, 2, 3...: the highest is the newest */
    u32 len;                /* bytes of stats_t; fields are only added at its end */
    u32 crc;                /* over seq, len and data */
    u8  data[SAVE_PAGE - 20u];
    u16 load_pin;           /* lpin_raw(); 0 = none, or from a build that had none */
    u8  _free;              /* 0 */
    u8  screen_page;        /* g_page + 1; 0 = from a build that did not keep it */
} record_t;

_Static_assert(sizeof(record_t) == SAVE_PAGE, "a record is one flash page");
_Static_assert(sizeof(stats_t) <= sizeof(((record_t *)0)->data), "stats_t no longer fits a record");

/* ROM: raises the interrupt mask to a priority, and puts it back. */
extern u32  CPU_SR_Save(u32 prio);
extern void CPU_SR_Restore(u32 sr);
#define FLASH_PRIO 0x20u    /* what the stock firmware uses around its own flash calls */

static record_t s_rec, s_check;
static u32 s_slot;          /* where the next record goes */
static u32 s_newest = SLOTS;   /* where the newest record is; SLOTS = there is none */
static u32 s_last_ms;       /* last save while typing, or the end of the last pause */
static u32 s_idle_key;      /* the last key before the pause that was already handled */
static u32 s_fails;
static u8  s_saved[sizeof(stats_t)];     /* what the newest record holds */
static u16 s_saved_pin;
static u8  s_saved_page;    /* and its page; the clock when there is none */

/* ---- the only three places that touch flash ------------------------------ */

static void page_read(u32 slot, record_t *out)
{
    u32 sr = CPU_SR_Save(FLASH_PRIO);
    flash_read(SAVE_BASE + slot * SAVE_PAGE, SAVE_PAGE, out);
    CPU_SR_Restore(sr);
}

static void page_write(u32 slot, const record_t *r)
{
    if (slot >= SLOTS) return;
    u32 sr = CPU_SR_Save(FLASH_PRIO);
    flash_write(SAVE_BASE + slot * SAVE_PAGE, SAVE_PAGE, r);
    CPU_SR_Restore(sr);
}

static void sector_erase(u32 sector)
{
    if (sector >= SAVE_SECTORS || sector == s_newest / PER_SECTOR) return;
    wd_refresh();
    u32 sr = CPU_SR_Save(FLASH_PRIO);
    flash_erase(SAVE_BASE + sector * SAVE_SECTOR, SAVE_SECTOR);
    CPU_SR_Restore(sr);
    wd_refresh();
}

/* ---- records -------------------------------------------------------------- */

static u32 crc_of(const record_t *r)
{
    const u8 *p = (const u8 *)&r->seq;
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < SAVE_PAGE - 4u; i++) {
        if (i == 8u) i += 4u;                      /* the crc itself */
        crc ^= p[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static int is_valid(const record_t *r)
{
    return r->magic == SAVE_MAGIC && r->seq && r->seq != 0xFFFFFFFFu
        && r->len >= 4u && r->len <= sizeof r->data && r->crc == crc_of(r);
}

static int is_blank(const record_t *r)
{
    const u32 *w = (const u32 *)r;
    for (u32 i = 0; i < SAVE_PAGE / 4u; i++) if (w[i] != 0xFFFFFFFFu) return 0;
    return 1;
}

enum { SECTOR_BLANK, SECTOR_OURS, SECTOR_FOREIGN };

/* A sector is ours when every page in it is empty or starts with our mark (a
 * record cut off by a power-off still does). */
static int sector_kind(u32 sector)
{
    int blank = 1;
    for (u32 i = 0; i < PER_SECTOR; i++) {
        page_read(sector * PER_SECTOR + i, &s_check);
        if (is_blank(&s_check)) continue;
        blank = 0;
        if (s_check.magic != SAVE_MAGIC) return SECTOR_FOREIGN;
    }
    return blank ? SECTOR_BLANK : SECTOR_OURS;
}

static void stats_copy(u8 *out)
{
    const volatile u8 *p = (const volatile u8 *)&g_stats;
    for (u32 i = 0; i < sizeof(stats_t); i++) out[i] = p[i];
}

static int differs(const void *a, const void *b, u32 n)
{
    const u8 *x = a, *y = b;
    while (n--) if (*x++ != *y++) return 1;
    return 0;
}

/* The page to start on next time. The settings are only visited: then it stays
 * the page that was saved before. */
static u8 page_to_keep(void)
{
    return neon_on_settings_page() ? s_saved_page : g_page;
}

void stats_save_load(void)
{
    u32 best = 0, best_slot = 0;
    s_last_ms = fr_millis();
    stats_copy(s_saved);
    for (u32 i = 0; i < SLOTS; i++) {
        page_read(i, &s_check);
        if (is_valid(&s_check) && s_check.seq > best) {
            best = s_check.seq;
            best_slot = i;
            memcpy(&s_rec, &s_check, sizeof s_rec);
        }
    }
    g_save_info.state = SAVE_READY;
    if (!best) {
        for (u32 s = 0; s < SAVE_SECTORS; s++)
            if (sector_kind(s) == SECTOR_FOREIGN) g_save_info.state = SAVE_FOREIGN;
        return;                                     /* s_slot = 0 */
    }
    s_newest = best_slot;
    s_slot = (best_slot + 1u) % SLOTS;
    g_save_info.saves = best;
    lpin_set_raw(s_rec.load_pin);
    s_saved_pin = s_rec.load_pin;
    if (s_rec.screen_page) {                        /* the clock screen checks the number */
        g_page = s_saved_page = (u8)(s_rec.screen_page - 1u);
        g_page_loaded = 1;
    }

    stats_t st;
    memset(&st, 0, sizeof st);                      /* fields the record does not have yet */
    memcpy(&st, s_rec.data, s_rec.len < sizeof st ? s_rec.len : sizeof st);
    if (st.magic != STATS_MAGIC) return;
    g_stats = st;
    stats_copy(s_saved);
    g_save_info.year  = st.year;
    g_save_info.month = st.month;
    g_save_info.day   = st.day;
    g_save_info.today = st.today;
}

/* Make s_slot an empty page, erasing its sector when that is due. Returns the
 * new state: SAVE_READY when there is one. */
static int find_page(void)
{
    for (u32 tries = 0; tries < PER_SECTOR; tries++) {
        if (s_slot % PER_SECTOR == 0u) {            /* the newest record is in the other one */
            int kind = sector_kind(s_slot / PER_SECTOR);
            if (kind == SECTOR_FOREIGN) return SAVE_FOREIGN;
            if (kind == SECTOR_OURS) sector_erase(s_slot / PER_SECTOR);
        }
        page_read(s_slot, &s_check);
        if (is_blank(&s_check)) return SAVE_READY;
        if (s_check.magic != SAVE_MAGIC) return SAVE_FOREIGN;
        s_slot = (s_slot + 1u) % SLOTS;             /* a record that was cut off */
    }
    return SAVE_FAILED;                             /* the erase did not work */
}

int stats_save_has_pin(void) { return s_saved_pin == lpin_raw(); }

void stats_save_now(void)
{
    if (g_save_info.state != SAVE_READY || g_stats.magic != STATS_MAGIC) return;

    memset(&s_rec, 0, sizeof s_rec);
    stats_copy(s_rec.data);
    u8 page = page_to_keep();
    if (!differs(s_rec.data, s_saved, sizeof s_saved) && page == s_saved_page
        && stats_save_has_pin()) return;            /* nothing new */
    u32 state = (u32)find_page();
    if (state != SAVE_READY) { g_save_info.state = state; return; }

    s_rec.magic = SAVE_MAGIC;
    s_rec.seq   = g_save_info.saves + 1u;
    s_rec.len   = sizeof(stats_t);
    s_rec.screen_page = (u8)(page + 1u);
    s_rec.load_pin = lpin_raw();
    s_rec.crc   = crc_of(&s_rec);
    page_write(s_slot, &s_rec);
    page_read(s_slot, &s_check);
    if (differs(&s_check, &s_rec, sizeof s_rec)) {
        if (++s_fails >= MAX_FAILS) g_save_info.state = SAVE_FAILED;
        return;                                     /* next time, in the next free page */
    }
    s_fails = 0;
    s_newest = s_slot;
    s_slot = (s_slot + 1u) % SLOTS;
    g_save_info.saves = s_rec.seq;
    memcpy(s_saved, s_rec.data, sizeof s_saved);
    s_saved_page = page;
    s_saved_pin = s_rec.load_pin;
}

void stats_save_tick(u32 last_key_ms)
{
    u32 now = fr_millis(), quiet = now - last_key_ms;
    if (quiet >= SAVE_IDLE_MS) {
        s_last_ms = now;
        if (last_key_ms == s_idle_key) return;      /* once per pause */
        s_idle_key = last_key_ms;
    } else if (quiet >= SAVE_PAGE_MS && page_to_keep() != s_saved_page) {
        s_last_ms = now;                            /* on another page, and staying there */
    } else {
        if (now - s_last_ms < SAVE_EVERY_MS || quiet < SAVE_QUIET_MS) return;
        s_last_ms = now;
    }
    stats_save_now();
}

#else
void stats_save_load(void) { }
int  stats_save_has_pin(void) { return 1; }
void stats_save_now(void) { }
void stats_save_tick(u32 last_key_ms) { (void)last_key_ms; }
#endif
