#include "fr8000.h"
#include "fr_types.h"
#include "timer.h"
#include "entry.h"

u32 fr_micros(void)
{
    fr_time_t t;
    rwip_time_get(&t);
    return (u32)(((u64)t.hs * 625u + t.hus) / 2u);
}

void fr_delay_us(u32 us)
{
    u32 start = fr_micros();
    while ((u32)(fr_micros() - start) < us)
        fr_yield();
}

/* hs is 312.5 us = 5/16 ms. It starts again at 0 after 2^28 (23.3 hours, the
 * usual width of this BLE core's clock) or 2^32 (15.5 days); which of the two
 * this ROM does is not known, so both are handled. s_hs_base adds the lost
 * part back, so the result only wraps at 2^32 ms and "now - then" always holds.
 * Must be called at least once per wrap; the main loop does. Interrupts are
 * off because the UART ISR calls this too. */
static u32 s_hs_last;
static u64 s_hs_base;

u32 fr_millis(void)
{
    fr_time_t t;
    u32 primask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(primask) :: "memory");
    rwip_time_get(&t);
    if (t.hs < s_hs_last && s_hs_last - t.hs > (1u << 27))
        s_hs_base += s_hs_last < (1u << 28) ? (u64)1 << 28 : (u64)1 << 32;
    s_hs_last = t.hs;
    u64 hs = s_hs_base + t.hs;
    __asm__ volatile("msr primask, %0" :: "r"(primask) : "memory");
    return (u32)(hs * 5 / 16);
}

void fr_delay_ms(u32 ms)
{
    u32 start = fr_millis();
    while ((u32)(fr_millis() - start) < ms)
        fr_yield();
}

void fr_sleep_us(u32 us)
{
    u32 start = fr_micros();
    while ((u32)(fr_micros() - start) < us) {}
}

void fr_sleep_ms(u32 ms)
{
    u32 start = fr_millis();
    while ((u32)(fr_millis() - start) < ms) {}
}
