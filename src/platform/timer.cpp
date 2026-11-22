#include "timer.h"
#include "mailbox.h"

u64 timer_get_ticks_us()
{
    u32 hi = mmio_read32(TIMER_CHI);
    u32 lo = mmio_read32(TIMER_CLO);
    // Double read to prevent rollover race condition
    if (hi != mmio_read32(TIMER_CHI)) {
        hi = mmio_read32(TIMER_CHI);
        lo = mmio_read32(TIMER_CLO);
    }
    return ((u64)hi << 32) | lo;
}

void timer_wait_us(u32 microseconds)
{
    u64 start = timer_get_ticks_us();
    while ((timer_get_ticks_us() - start) < microseconds) {
        memory_barrier();
    }
}

void timer_wait_ms(u32 milliseconds)
{
    timer_wait_us(milliseconds * 1000);
}
