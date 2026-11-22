#include "gpio_pad.h"

#if defined(__arm__) && !defined(HOST_TEST)
#include "../platform/mailbox.h"
#include "../platform/timer.h"
#endif

namespace Platform {

bool GPIOPadDriver::decode_ps1_packet(const u8* rx, u32 len, PS1::PS1Pad& pad) {
    if (!rx || len < 5u || rx[2] != 0x5Au) {
        pad.set_connected(false);
        pad.set_raw_buttons(0xFFFFu);
        pad.set_analog_left(0x80u, 0x80u);
        pad.set_analog_right(0x80u, 0x80u);
        return false;
    }

    u8 id = rx[1];
    u16 buttons = static_cast<u16>(rx[3]) | (static_cast<u16>(rx[4]) << 8);

    if (id == 0x41u) {
        pad.set_connected(true);
        pad.set_analog_mode(false);
        pad.set_raw_buttons(buttons);
        pad.set_analog_left(0x80u, 0x80u);
        pad.set_analog_right(0x80u, 0x80u);
        return true;
    }

    if (id == 0x73u && len >= 9u) {
        pad.set_connected(true);
        pad.set_analog_mode(true);
        pad.set_raw_buttons(buttons);
        pad.set_analog_right(rx[5], rx[6]);
        pad.set_analog_left(rx[7], rx[8]);
        return true;
    }

    pad.set_connected(false);
    pad.set_raw_buttons(0xFFFFu);
    pad.set_analog_left(0x80u, 0x80u);
    pad.set_analog_right(0x80u, 0x80u);
    return false;
}

void GPIOPadDriver::poll(PS1::PS1Pad& pad1) {
    poll_port(0u, pad1);
}

void GPIOPadDriver::poll_dual(PS1::PS1Pad& pad1, PS1::PS1Pad& pad2) {
    poll_port(0u, pad1);
    poll_port(1u, pad2);
}

#if defined(__arm__) && !defined(HOST_TEST)

namespace {

constexpr u32 GPIO_BASE     = BCM2837_MMIO_BASE + 0x200000u;
constexpr u32 GPIO_GPFSEL0  = GPIO_BASE + 0x00u;
constexpr u32 GPIO_GPFSEL1  = GPIO_BASE + 0x04u;
constexpr u32 GPIO_GPFSEL2  = GPIO_BASE + 0x08u;
constexpr u32 GPIO_GPSET0   = GPIO_BASE + 0x1Cu;
constexpr u32 GPIO_GPCLR0   = GPIO_BASE + 0x28u;
constexpr u32 GPIO_GPLEV0   = GPIO_BASE + 0x34u;
constexpr u32 GPIO_GPPUD    = GPIO_BASE + 0x94u;
constexpr u32 GPIO_GPPUDCLK0 = GPIO_BASE + 0x98u;

constexpr u32 PIN_P2_ATT    = 7u;
constexpr u32 PIN_P1_ATT    = 8u;
constexpr u32 PIN_CMD       = 9u;
constexpr u32 PIN_DATA      = 10u;
constexpr u32 PIN_CLK       = 11u;
constexpr u32 PIN_P2_ACK    = 24u;
constexpr u32 PIN_P1_ACK    = 25u;

constexpr u32 MASK_DATA     = 1u << PIN_DATA;
constexpr u32 MASK_CMD      = 1u << PIN_CMD;
constexpr u32 MASK_CLK      = 1u << PIN_CLK;
constexpr u32 MASK_P1_ATT   = 1u << PIN_P1_ATT;
constexpr u32 MASK_P2_ATT   = 1u << PIN_P2_ATT;
constexpr u32 MASK_P1_ACK   = 1u << PIN_P1_ACK;
constexpr u32 MASK_P2_ACK   = 1u << PIN_P2_ACK;

static bool s_gpio_pad_initialized = false;

static void gpio_set_func(u32 reg_addr, u32 pin_in_reg, u32 func) {
    u32 shift = pin_in_reg * 3u;
    u32 val = mmio_read32(reg_addr);
    val &= ~(7u << shift);
    val |= (func & 7u) << shift;
    mmio_write32(reg_addr, val);
}

static u8 spi_xfer_byte(u8 tx) {
    u8 rx = 0;
    for (u32 bit = 0; bit < 8u; ++bit) {
        if ((tx >> bit) & 1u) {
            mmio_write32(GPIO_GPSET0, MASK_CMD);
        } else {
            mmio_write32(GPIO_GPCLR0, MASK_CMD);
        }
        mmio_write32(GPIO_GPCLR0, MASK_CLK);
        timer_wait_us(2u);

        mmio_write32(GPIO_GPSET0, MASK_CLK);
        if ((mmio_read32(GPIO_GPLEV0) & MASK_DATA) != 0u) {
            rx |= static_cast<u8>(1u << bit);
        }
        timer_wait_us(2u);
    }
    return rx;
}

static bool wait_ack_pulse(u32 ack_mask) {
    u64 start = timer_get_ticks_us();
    while ((mmio_read32(GPIO_GPLEV0) & ack_mask) != 0u) {
        if ((timer_get_ticks_us() - start) >= 80u) {
            return false;
        }
    }
    start = timer_get_ticks_us();
    while ((mmio_read32(GPIO_GPLEV0) & ack_mask) == 0u) {
        if ((timer_get_ticks_us() - start) >= 40u) {
            break;
        }
    }
    timer_wait_us(8u);
    return true;
}

} // namespace

void GPIOPadDriver::init() {
    // Outputs: GPIO 7 (P2 ATT), 8 (P1 ATT), 9 (CMD), 11 (CLK)
    gpio_set_func(GPIO_GPFSEL0, 7u, 1u);
    gpio_set_func(GPIO_GPFSEL0, 8u, 1u);
    gpio_set_func(GPIO_GPFSEL0, 9u, 1u);
    gpio_set_func(GPIO_GPFSEL1, 1u, 1u); // GPIO 11

    // Inputs: GPIO 10 (DATA), 24 (P2 ACK), 25 (P1 ACK)
    gpio_set_func(GPIO_GPFSEL1, 0u, 0u); // GPIO 10
    gpio_set_func(GPIO_GPFSEL2, 4u, 0u); // GPIO 24
    gpio_set_func(GPIO_GPFSEL2, 5u, 0u); // GPIO 25

    // Enable internal pull-ups on DATA + ACK lines
    mmio_write32(GPIO_GPPUD, 2u);
    timer_wait_us(5u);
    mmio_write32(GPIO_GPPUDCLK0, MASK_DATA | MASK_P1_ACK | MASK_P2_ACK);
    timer_wait_us(5u);
    mmio_write32(GPIO_GPPUD, 0u);
    mmio_write32(GPIO_GPPUDCLK0, 0u);

    // Idle HIGH on ATT, CMD, CLK
    mmio_write32(GPIO_GPSET0, MASK_P1_ATT | MASK_P2_ATT | MASK_CMD | MASK_CLK);
    s_gpio_pad_initialized = true;
}

void GPIOPadDriver::poll_port(u32 port, PS1::PS1Pad& pad) {
    if (port > 1u) return;
    if (!s_gpio_pad_initialized) {
        init();
    }

    u32 att_mask = (port == 0u) ? MASK_P1_ATT : MASK_P2_ATT;
    u32 ack_mask = (port == 0u) ? MASK_P1_ACK : MASK_P2_ACK;

    u8 rx[9];
    for (u32 i = 0; i < 9u; ++i) {
        rx[i] = 0xFFu;
    }

    mmio_write32(GPIO_GPCLR0, att_mask);
    timer_wait_us(15u);

    rx[0] = spi_xfer_byte(0x01u);
    if (!wait_ack_pulse(ack_mask)) {
        // Allow checking byte 1 briefly in case a third-party adapter skips ACK on byte 0
        timer_wait_us(12u);
    }

    rx[1] = spi_xfer_byte(0x42u);
    if (rx[1] == 0xFFu) {
        mmio_write32(GPIO_GPSET0, att_mask);
        timer_wait_us(10u);
        decode_ps1_packet(rx, 2u, pad);
        return;
    }
    wait_ack_pulse(ack_mask);

    rx[2] = spi_xfer_byte(0x00u);
    if (rx[2] != 0x5Au) {
        mmio_write32(GPIO_GPSET0, att_mask);
        timer_wait_us(10u);
        decode_ps1_packet(rx, 3u, pad);
        return;
    }

    u32 total_bytes = (rx[1] == 0x73u) ? 9u : 5u;
    for (u32 i = 3u; i < total_bytes; ++i) {
        wait_ack_pulse(ack_mask);
        rx[i] = spi_xfer_byte(0x00u);
    }

    timer_wait_us(10u);
    mmio_write32(GPIO_GPSET0, att_mask);
    timer_wait_us(10u);

    decode_ps1_packet(rx, total_bytes, pad);
}

#else

void GPIOPadDriver::init() {}
void GPIOPadDriver::poll_port(u32 /*port*/, PS1::PS1Pad& /*pad*/) {}

#endif

} // namespace Platform
