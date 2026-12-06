#include "sd_driver.h"

#if defined(__arm__) && !defined(HOST_TEST)
#include "../platform/mailbox.h"
#include "../platform/timer.h"
#endif

namespace Platform {

namespace {

static SDDriver::ReadSectorFn  s_mock_read  = nullptr;
static SDDriver::WriteSectorFn s_mock_write = nullptr;
static void*                   s_mock_ctx   = nullptr;

static bool s_ready = false;
static bool s_sdhc  = false;

#if defined(__arm__) && !defined(HOST_TEST)

constexpr u32 GPIO_BASE      = BCM2837_MMIO_BASE + 0x200000u;
constexpr u32 GPIO_GPFSEL3   = GPIO_BASE + 0x0Cu;
constexpr u32 GPIO_GPFSEL4   = GPIO_BASE + 0x10u;
constexpr u32 GPIO_GPFSEL5   = GPIO_BASE + 0x14u;
constexpr u32 GPIO_GPPUD     = GPIO_BASE + 0x94u;
constexpr u32 GPIO_GPPUDCLK1 = GPIO_BASE + 0x9Cu;

constexpr u32 EMMC_BASE        = BCM2837_MMIO_BASE + 0x300000u;
constexpr u32 EMMC_ARG2        = EMMC_BASE + 0x00u;
constexpr u32 EMMC_BLKSIZECNT  = EMMC_BASE + 0x04u;
constexpr u32 EMMC_ARG1        = EMMC_BASE + 0x08u;
constexpr u32 EMMC_CMDTM       = EMMC_BASE + 0x0Cu;
constexpr u32 EMMC_RESP0       = EMMC_BASE + 0x10u;
constexpr u32 EMMC_DATA        = EMMC_BASE + 0x20u;
constexpr u32 EMMC_STATUS      = EMMC_BASE + 0x24u;
constexpr u32 EMMC_CONTROL0    = EMMC_BASE + 0x28u;
constexpr u32 EMMC_CONTROL1    = EMMC_BASE + 0x2Cu;
constexpr u32 EMMC_INTERRUPT   = EMMC_BASE + 0x30u;
constexpr u32 EMMC_IRPT_MASK   = EMMC_BASE + 0x34u;
constexpr u32 EMMC_IRPT_EN     = EMMC_BASE + 0x38u;
constexpr u32 EMMC_SLOTISR_VER = EMMC_BASE + 0xFCu;

constexpr u32 SR_CMD_INHIBIT   = 1u << 0;
constexpr u32 SR_DAT_INHIBIT   = 1u << 1;

constexpr u32 C0_HCTL_DWIDTH   = 1u << 1;

constexpr u32 C1_CLK_INTLEN    = 1u << 0;
constexpr u32 C1_CLK_STABLE    = 1u << 1;
constexpr u32 C1_CLK_EN        = 1u << 2;
constexpr u32 C1_SRST_HC       = 1u << 24;
constexpr u32 C1_SRST_CMD      = 1u << 25;
constexpr u32 C1_SRST_DAT      = 1u << 26;
constexpr u32 C1_DATA_TO_SHIFT = 16u;

constexpr u32 INT_CMD_DONE     = 1u << 0;
constexpr u32 INT_DATA_DONE    = 1u << 1;
constexpr u32 INT_WRITE_RDY    = 1u << 4;
constexpr u32 INT_READ_RDY     = 1u << 5;
constexpr u32 INT_ERR_MASK     = 0xFFFF8000u;

constexpr u32 CMD_RSP_NONE     = 0u << 16;
constexpr u32 CMD_RSP_136      = 1u << 16;
constexpr u32 CMD_RSP_48       = 2u << 16;
constexpr u32 CMD_RSP_48B      = 3u << 16;
constexpr u32 CMD_CRCCHK_EN    = 1u << 19;
constexpr u32 CMD_IXCHK_EN     = 1u << 20;
constexpr u32 CMD_ISDATA       = 1u << 21;
constexpr u32 TM_DAT_READ      = 1u << 4;

static u32 s_rca = 0;

static void sd_set_gpio_alt3() {
    // Route GPIO 34..39 (Wi-Fi SDIO) back to inputs so they do not contend with EMMC
    u32 sel3 = mmio_read32(GPIO_GPFSEL3);
    sel3 &= ~((7u << 12) | (7u << 15) | (7u << 18) | (7u << 21) | (7u << 24) | (7u << 27));
    mmio_write32(GPIO_GPFSEL3, sel3);

    // Map GPIO 48..49 to Alt3 (7)
    u32 sel4 = mmio_read32(GPIO_GPFSEL4);
    sel4 &= ~((7u << 24) | (7u << 27));
    sel4 |= (7u << 24) | (7u << 27);
    mmio_write32(GPIO_GPFSEL4, sel4);

    // Map GPIO 50..53 to Alt3 (7)
    u32 sel5 = mmio_read32(GPIO_GPFSEL5);
    sel5 &= ~((7u << 0) | (7u << 3) | (7u << 6) | (7u << 9));
    sel5 |= (7u << 0) | (7u << 3) | (7u << 6) | (7u << 9);
    mmio_write32(GPIO_GPFSEL5, sel5);

    // Pull-up on GPIO 49 (CMD) and GPIO 50..53 (DAT0..DAT3)
    mmio_write32(GPIO_GPPUD, 2u);
    timer_wait_us(5u);
    mmio_write32(GPIO_GPPUDCLK1, (1u << 17) | (1u << 18) | (1u << 19) | (1u << 20) | (1u << 21));
    timer_wait_us(5u);
    mmio_write32(GPIO_GPPUD, 0u);
    mmio_write32(GPIO_GPPUDCLK1, 0u);
}

static u32 query_emmc_clock_hz() {
    mailbox_buffer[0] = 8u * 4u;
    mailbox_buffer[1] = 0u;
    mailbox_buffer[2] = 0x00030002u; // Get clock rate
    mailbox_buffer[3] = 8u;
    mailbox_buffer[4] = 4u;
    mailbox_buffer[5] = 1u;          // Clock ID 1 = EMMC
    mailbox_buffer[6] = 0u;
    mailbox_buffer[7] = 0u;

    if (mailbox_call(MAILBOX_CHANNEL_PROP) &&
        mailbox_buffer[1] == 0x80000000u &&
        mailbox_buffer[6] > 0u) {
        return mailbox_buffer[6];
    }
    return 200000000u; // BCM2837 default fallback
}

static bool wait_reg_mask_clear(u32 reg, u32 mask, u32 timeout_us) {
    u64 start = timer_get_ticks_us();
    while ((mmio_read32(reg) & mask) != 0u) {
        if (static_cast<u32>(timer_get_ticks_us() - start) >= timeout_us) {
            return false;
        }
        memory_barrier();
    }
    return true;
}

static bool wait_interrupt_flag(u32 flag, u32 timeout_us) {
    u64 start = timer_get_ticks_us();
    for (;;) {
        u32 irpt = mmio_read32(EMMC_INTERRUPT);
        if ((irpt & flag) != 0u) {
            return (irpt & INT_ERR_MASK) == 0u;
        }
        if ((irpt & INT_ERR_MASK) != 0u) {
            return false;
        }
        if (static_cast<u32>(timer_get_ticks_us() - start) >= timeout_us) {
            return false;
        }
        memory_barrier();
    }
}

static bool set_sd_clock(u32 base_clk_hz, u32 target_hz) {
    if (!wait_reg_mask_clear(EMMC_STATUS, SR_CMD_INHIBIT | SR_DAT_INHIBIT, 100000u)) {
        return false;
    }

    u32 c1 = mmio_read32(EMMC_CONTROL1);
    c1 &= ~C1_CLK_EN;
    mmio_write32(EMMC_CONTROL1, c1);
    timer_wait_us(10u);

    u32 hci_ver = (mmio_read32(EMMC_SLOTISR_VER) >> 16) & 0xFFu;
    u32 freq_bits = 0;

    if (hci_ver >= 2u) {
        // SDv3 10-bit divided clock: actual = base / (2 * div) for div >= 1
        u32 div = base_clk_hz / (2u * target_hz);
        if (div == 0u) div = 1u;
        while (div < 0x3FFu && (base_clk_hz / (2u * div)) > target_hz) {
            ++div;
        }
        freq_bits = ((div & 0xFFu) << 8) | (((div >> 8) & 0x3u) << 6);
    } else {
        // SDv2 power-of-2 divider
        u32 div = 1u;
        while (div < 128u && (base_clk_hz / (2u * div)) > target_hz) {
            div <<= 1;
        }
        freq_bits = (div & 0xFFu) << 8;
    }

    c1 &= ~0xFFE0u;
    c1 |= freq_bits | C1_CLK_INTLEN;
    mmio_write32(EMMC_CONTROL1, c1);
    timer_wait_us(10u);

    u64 start = timer_get_ticks_us();
    while ((mmio_read32(EMMC_CONTROL1) & C1_CLK_STABLE) == 0u) {
        if (static_cast<u32>(timer_get_ticks_us() - start) >= 100000u) {
            return false;
        }
        memory_barrier();
    }

    mmio_write32(EMMC_CONTROL1, c1 | C1_CLK_EN);
    timer_wait_us(10u);
    return true;
}

static bool send_command(u32 cmd_idx, u32 flags, u32 arg, u32* out_resp0 = nullptr) {
    u32 inhibit_mask = SR_CMD_INHIBIT;
    bool has_r1b = (flags & CMD_RSP_48B) == CMD_RSP_48B;
    if ((flags & CMD_ISDATA) != 0u || has_r1b) {
        inhibit_mask |= SR_DAT_INHIBIT;
    }
    if (!wait_reg_mask_clear(EMMC_STATUS, inhibit_mask, 100000u)) {
        return false;
    }

    mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
    mmio_write32(EMMC_ARG1, arg);
    mmio_write32(EMMC_CMDTM, ((cmd_idx & 0x3Fu) << 24) | flags);

    if (!wait_interrupt_flag(INT_CMD_DONE, 200000u)) {
        mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
        mmio_write32(EMMC_CONTROL1, mmio_read32(EMMC_CONTROL1) | C1_SRST_CMD);
        wait_reg_mask_clear(EMMC_CONTROL1, C1_SRST_CMD, 50000u);
        return false;
    }

    u32 resp0 = mmio_read32(EMMC_RESP0);
    mmio_write32(EMMC_INTERRUPT, INT_CMD_DONE);

    if (has_r1b && (flags & CMD_ISDATA) == 0u) {
        if (!wait_interrupt_flag(INT_DATA_DONE, 200000u)) {
            mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
            mmio_write32(EMMC_CONTROL1, mmio_read32(EMMC_CONTROL1) | C1_SRST_DAT);
            wait_reg_mask_clear(EMMC_CONTROL1, C1_SRST_DAT, 50000u);
            return false;
        }
        mmio_write32(EMMC_INTERRUPT, INT_DATA_DONE);
    }

    if (out_resp0) {
        *out_resp0 = resp0;
    }
    return true;
}

static bool send_app_command(u32 acmd_idx, u32 flags, u32 arg, u32* out_resp0 = nullptr) {
    if (!send_command(55u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN, s_rca << 16)) {
        return false;
    }
    return send_command(acmd_idx, flags, arg, out_resp0);
}

static bool hw_init() {
    s_ready = false;
    s_sdhc = false;
    s_rca = 0;

    sd_set_gpio_alt3();
    u32 base_clk = query_emmc_clock_hz();

    mmio_write32(EMMC_CONTROL0, 0u);
    mmio_write32(EMMC_CONTROL1, C1_SRST_HC);
    if (!wait_reg_mask_clear(EMMC_CONTROL1, C1_SRST_HC, 100000u)) {
        return false;
    }

    mmio_write32(EMMC_CONTROL1, C1_CLK_INTLEN | (0xEu << C1_DATA_TO_SHIFT));
    timer_wait_us(10u);

    if (!set_sd_clock(base_clk, 400000u)) {
        return false;
    }

    mmio_write32(EMMC_IRPT_EN, 0u);
    mmio_write32(EMMC_IRPT_MASK, 0xFFFFFFFFu);
    mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);

    // CMD0: Go Idle
    if (!send_command(0u, CMD_RSP_NONE, 0u)) {
        return false;
    }

    // CMD8: Check SD v2.0 voltage range (ignore failure for v1.x cards)
    u32 cmd8_resp = 0;
    bool is_v2 = send_command(8u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN, 0x1AAu, &cmd8_resp) &&
                 ((cmd8_resp & 0xFFFu) == 0x1AAu);

    // ACMD41: Poll until card powers up (up to 1 second)
    u32 ocr = 0;
    u32 acmd41_arg = 0x00FF8000u | (is_v2 ? (1u << 30) : 0u);
    bool powered = false;
    for (u32 retry = 0; retry < 100u; ++retry) {
        if (!send_app_command(41u, CMD_RSP_48, acmd41_arg, &ocr)) {
            timer_wait_ms(10u);
            continue;
        }
        if ((ocr & (1u << 31)) != 0u) {
            powered = true;
            break;
        }
        timer_wait_ms(10u);
    }
    if (!powered) {
        return false;
    }
    s_sdhc = (ocr & (1u << 30)) != 0u;

    // CMD2: ALL_SEND_CID (R2 136-bit response, no IXCHK)
    if (!send_command(2u, CMD_RSP_136 | CMD_CRCCHK_EN, 0u)) {
        return false;
    }

    // CMD3: SEND_RELATIVE_ADDR
    u32 rca_resp = 0;
    if (!send_command(3u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN, 0u, &rca_resp)) {
        return false;
    }
    s_rca = (rca_resp >> 16) & 0xFFFFu;
    if (s_rca == 0u) {
        return false;
    }

    // Switch to 25 MHz Default Speed for data transfers
    set_sd_clock(base_clk, 25000000u);

    // CMD7: Select card
    if (!send_command(7u, CMD_RSP_48B | CMD_CRCCHK_EN | CMD_IXCHK_EN, s_rca << 16)) {
        return false;
    }

    if (!s_sdhc) {
        if (!send_command(16u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN, 512u)) {
            return false;
        }
    }

    // Attempt 4-bit bus width (ACMD6 = 2)
    if (send_app_command(6u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN, 2u)) {
        mmio_write32(EMMC_CONTROL0, mmio_read32(EMMC_CONTROL0) | C0_HCTL_DWIDTH);
    }

    s_ready = true;
    return true;
}

static bool hw_read_sector(u32 lba, u8* buffer) {
    if (!s_ready || !buffer) return false;
    if (!s_sdhc && lba >= 0x00800000u) return false;

    u32 addr = s_sdhc ? lba : (lba << 9);
    mmio_write32(EMMC_BLKSIZECNT, (1u << 16) | 512u);

    if (!send_command(17u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN | CMD_ISDATA | TM_DAT_READ, addr)) {
        return false;
    }

    if (!wait_interrupt_flag(INT_READ_RDY, 200000u)) {
        mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
        return false;
    }
    mmio_write32(EMMC_INTERRUPT, INT_READ_RDY);

    for (u32 i = 0; i < 128u; ++i) {
        u32 word = mmio_read32(EMMC_DATA);
        __builtin_memcpy(&buffer[i * 4u], &word, 4u);
    }

    if (!wait_interrupt_flag(INT_DATA_DONE, 200000u)) {
        mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
        return false;
    }
    mmio_write32(EMMC_INTERRUPT, INT_DATA_DONE);
    return true;
}

static bool hw_write_sector(u32 lba, const u8* buffer) {
    if (!s_ready || !buffer) return false;
    if (!s_sdhc && lba >= 0x00800000u) return false;

    u32 addr = s_sdhc ? lba : (lba << 9);
    mmio_write32(EMMC_BLKSIZECNT, (1u << 16) | 512u);

    if (!send_command(24u, CMD_RSP_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN | CMD_ISDATA, addr)) {
        return false;
    }

    if (!wait_interrupt_flag(INT_WRITE_RDY, 200000u)) {
        mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
        return false;
    }
    mmio_write32(EMMC_INTERRUPT, INT_WRITE_RDY);

    for (u32 i = 0; i < 128u; ++i) {
        u32 word = 0;
        __builtin_memcpy(&word, &buffer[i * 4u], 4u);
        mmio_write32(EMMC_DATA, word);
    }

    if (!wait_interrupt_flag(INT_DATA_DONE, 250000u)) {
        mmio_write32(EMMC_INTERRUPT, 0xFFFFFFFFu);
        return false;
    }
    mmio_write32(EMMC_INTERRUPT, INT_DATA_DONE);
    return true;
}

#endif // defined(__arm__) && !defined(HOST_TEST)

} // namespace

void SDDriver::set_mock_backend(ReadSectorFn read_fn, WriteSectorFn write_fn, void* ctx) {
    s_mock_read = read_fn;
    s_mock_write = write_fn;
    s_mock_ctx = ctx;
    s_ready = false;
    s_sdhc = false;
}

void SDDriver::clear_mock_backend() {
    s_mock_read = nullptr;
    s_mock_write = nullptr;
    s_mock_ctx = nullptr;
    s_ready = false;
    s_sdhc = false;
}

bool SDDriver::is_ready() {
    return s_ready;
}

bool SDDriver::is_sdhc() {
    return s_sdhc;
}

bool SDDriver::init() {
    if (s_mock_read != nullptr) {
        s_ready = true;
        s_sdhc = true;
        return true;
    }
#if defined(__arm__) && !defined(HOST_TEST)
    return hw_init();
#else
    s_ready = false;
    return false;
#endif
}

bool SDDriver::read_sector(u32 lba, u8* buffer) {
    if (!buffer || !s_ready) return false;
    if (s_mock_read != nullptr) {
        return s_mock_read(lba, buffer, s_mock_ctx);
    }
#if defined(__arm__) && !defined(HOST_TEST)
    return hw_read_sector(lba, buffer);
#else
    (void)lba;
    return false;
#endif
}

bool SDDriver::read_sectors(u32 lba, u32 count, u8* buffer) {
    if (!buffer || !s_ready) return false;
    for (u32 i = 0; i < count; ++i) {
        if (!read_sector(lba + i, buffer + (i * 512u))) {
            return false;
        }
    }
    return true;
}

bool SDDriver::write_sector(u32 lba, const u8* buffer) {
    if (!buffer || !s_ready) return false;
    if (s_mock_read != nullptr) {
        if (s_mock_write == nullptr) return false;
        return s_mock_write(lba, buffer, s_mock_ctx);
    }
#if defined(__arm__) && !defined(HOST_TEST)
    return hw_write_sector(lba, buffer);
#else
    (void)lba;
    return false;
#endif
}

} // namespace Platform
