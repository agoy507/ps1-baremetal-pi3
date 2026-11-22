#ifndef TIMER_H
#define TIMER_H

#include "../types.h"

#define SYSTEM_TIMER_BASE  (BCM2837_MMIO_BASE + 0x3000)
#define TIMER_CLO          (SYSTEM_TIMER_BASE + 0x04)
#define TIMER_CHI          (SYSTEM_TIMER_BASE + 0x08)

void timer_wait_us(u32 microseconds);
void timer_wait_ms(u32 milliseconds);
u64  timer_get_ticks_us();

#endif // TIMER_H
