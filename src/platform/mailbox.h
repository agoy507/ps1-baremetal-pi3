#ifndef MAILBOX_H
#define MAILBOX_H

#include "../types.h"

#define BCM2837_MMIO_BASE   0x3F000000
#define MAILBOX_BASE        (BCM2837_MMIO_BASE + 0xB880)

#define MAILBOX_READ        (MAILBOX_BASE + 0x00)
#define MAILBOX_STATUS      (MAILBOX_BASE + 0x18)
#define MAILBOX_WRITE       (MAILBOX_BASE + 0x20)

#define MAILBOX_EMPTY       0x40000000
#define MAILBOX_FULL        0x80000000
#define MAILBOX_CHANNEL_PROP 8

// Mailbox buffer must be 64-byte aligned (one full Cortex-A53 cache line)
extern volatile u32 mailbox_buffer[64] __attribute__((aligned(64)));

bool mailbox_call(u8 channel);

#endif // MAILBOX_H
