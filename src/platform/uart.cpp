#include "uart.h"
#include "mailbox.h"

#define GPFSEL1         (BCM2837_MMIO_BASE + 0x200004)
#define GPPUD           (BCM2837_MMIO_BASE + 0x200094)
#define GPPUDCLK0       (BCM2837_MMIO_BASE + 0x200098)

#define AUX_ENABLES     (BCM2837_MMIO_BASE + 0x215004)
#define AUX_MU_IO_REG   (BCM2837_MMIO_BASE + 0x215040)
#define AUX_MU_IER_REG  (BCM2837_MMIO_BASE + 0x215044)
#define AUX_MU_IIR_REG  (BCM2837_MMIO_BASE + 0x215048)
#define AUX_MU_LCR_REG  (BCM2837_MMIO_BASE + 0x21504C)
#define AUX_MU_MCR_REG  (BCM2837_MMIO_BASE + 0x215050)
#define AUX_MU_LSR_REG  (BCM2837_MMIO_BASE + 0x215054)
#define AUX_MU_CNTL_REG (BCM2837_MMIO_BASE + 0x215060)
#define AUX_MU_BAUD_REG (BCM2837_MMIO_BASE + 0x215068)

void uart_init()
{
    // Enable Mini-UART
    mmio_write32(AUX_ENABLES, mmio_read32(AUX_ENABLES) | 1);
    mmio_write32(AUX_MU_CNTL_REG, 0);
    mmio_write32(AUX_MU_IER_REG, 0);
    mmio_write32(AUX_MU_LCR_REG, 3); // 8-bit mode
    mmio_write32(AUX_MU_MCR_REG, 0);
    mmio_write32(AUX_MU_IIR_REG, 0xC6); // Disable interrupts & clear FIFO
    // Baud rate calculation: (400,000,000 / (8 * 115200)) - 1 = 433 for core_freq=400MHz
    mmio_write32(AUX_MU_BAUD_REG, 433);

    // Configure GPIO 14 & 15 to Alt5 (Mini-UART TXD/RXD)
    u32 sel = mmio_read32(GPFSEL1);
    sel &= ~((7 << 12) | (7 << 15));
    sel |= (2 << 12) | (2 << 15);
    mmio_write32(GPFSEL1, sel);

    // Disable pull up/down
    mmio_write32(GPPUD, 0);
    for (volatile int i = 0; i < 150; i++) {}
    mmio_write32(GPPUDCLK0, (1 << 14) | (1 << 15));
    for (volatile int i = 0; i < 150; i++) {}
    mmio_write32(GPPUDCLK0, 0);

    mmio_write32(AUX_MU_CNTL_REG, 3); // Enable TX and RX
}

void uart_putc(char c)
{
    if (c == '\n') uart_putc('\r');
    while (!(mmio_read32(AUX_MU_LSR_REG) & 0x20)) {
        memory_barrier();
    }
    mmio_write32(AUX_MU_IO_REG, (u32)c);
}

void uart_puts(const char* str)
{
    while (*str) {
        uart_putc(*str++);
    }
}

void uart_print_hex32(u32 val)
{
    const char hex_chars[] = "0123456789ABCDEF";
    uart_puts("0x");
    for (int i = 28; i >= 0; i -= 4) {
        uart_putc(hex_chars[(val >> i) & 0xF]);
    }
}
