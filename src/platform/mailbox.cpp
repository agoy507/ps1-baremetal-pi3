#include "mailbox.h"
#include "mmu.h"

volatile u32 mailbox_buffer[64] __attribute__((aligned(64)));

bool mailbox_call(u8 channel)
{
    // Flush ARM L1/L2 D-cache for mailbox_buffer so VideoCore sees updated request tags
    dcache_clean_range(const_cast<const u32*>(&mailbox_buffer[0]), sizeof(mailbox_buffer));

    // Combine 28-bit VideoCore uncached bus address (0xC0000000 | phys) with 4-bit channel
    u32 phys = static_cast<u32>(reinterpret_cast<uintptr_t>(&mailbox_buffer[0]));
    u32 message = (((phys | 0xC0000000u) & ~0xFu) | (channel & 0xFu));

    // Wait until Mailbox is ready to receive
    while (mmio_read32(MAILBOX_STATUS) & MAILBOX_FULL) {
        memory_barrier();
    }

    // Write message into Mailbox Write register
    mmio_write32(MAILBOX_WRITE, message);

    // Wait for matching response
    while (1) {
        while (mmio_read32(MAILBOX_STATUS) & MAILBOX_EMPTY) {
            memory_barrier();
        }

        u32 response = mmio_read32(MAILBOX_READ);
        if (response == message) {
            // Invalidate ARM cache before reading VideoCore's reply from RAM
            dcache_invalidate_range(const_cast<u32*>(&mailbox_buffer[0]), sizeof(mailbox_buffer));
            return (mailbox_buffer[1] == 0x80000000u);
        }
    }

    return false;
}
