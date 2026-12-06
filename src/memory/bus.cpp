#include "bus.h"
#include "../gpu/ps1_gpu.h"
#include "../dma/ps1_dma.h"
#include "../irq/ps1_irq.h"
#include "../timers/ps1_timers.h"
#include "../cdrom/ps1_cdrom.h"
#include "../spu/ps1_spu.h"
#include "../mdec/ps1_mdec.h"
#include "../pad/ps1_pad.h"
#include "../pad/ps1_memcard.h"
#include "../platform/runtime.h"

static inline u16 read_le16_fast(const u8* p)
{
    u16 v;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
}

static inline u32 read_le32_fast(const u8* p)
{
    u32 v;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
}

static inline void write_le16_fast(u8* p, u16 v)
{
    __builtin_memcpy(p, &v, sizeof(v));
}

static inline void write_le32_fast(u8* p, u32 v)
{
    __builtin_memcpy(p, &v, sizeof(v));
}

u8 PS1Bus::s_ram[RAM_SIZE] __attribute__((aligned(4)));
u8 PS1Bus::s_scratchpad[SCRATCHPAD_SIZE] __attribute__((aligned(4)));
u8 PS1Bus::s_bios[BIOS_SIZE] __attribute__((aligned(4)));

PS1Bus::PS1Bus()
    : m_bios_loaded(false),
      m_gpu(nullptr),
      m_dma(nullptr),
      m_irq(nullptr),
      m_timers(nullptr),
      m_cdrom(nullptr),
      m_spu(nullptr),
      m_mdec(nullptr),
      m_pads{nullptr, nullptr},
      m_memcards{nullptr, nullptr},
      m_joy_rx_byte(0xFF),
      m_sio_device(0),
      m_joy_has_rx(false),
      m_joy_ack(false),
      m_joy_irq(false)
{
    reset();
}

void PS1Bus::reset()
{
    memset(s_ram, 0, RAM_SIZE);
    memset(s_scratchpad, 0, SCRATCHPAD_SIZE);
    if (!m_bios_loaded) {
        memset(s_bios, 0, BIOS_SIZE);
    }
    for (int i = 0; i < 9; i++) {
        m_mem_ctrl[i] = 0;
    }
    m_ram_size = 0x00000B88;
    m_cache_ctrl = 0;
    m_post_code = 0;
    m_joy_mode = 0;
    m_joy_ctrl = 0;
    m_joy_baud = 0x0088;
    m_joy_rx_byte = 0xFF;
    m_sio_device = 0;
    m_joy_has_rx = false;
    m_joy_ack = false;
    m_joy_irq = false;
}

void PS1Bus::connect_gpu(PS1GPU* gpu)
{
    m_gpu = gpu;
    if (m_gpu) {
        m_gpu->connect_irq(m_irq);
    }
}

void PS1Bus::connect_irq(PS1::PS1IRQ* irq)
{
    m_irq = irq;
    if (m_gpu) {
        m_gpu->connect_irq(m_irq);
    }
}

bool PS1Bus::load_bios(const u8* bios_data, u32 size)
{
    if (size > BIOS_SIZE) size = BIOS_SIZE;
    if (bios_data && bios_data != s_bios) {
        memcpy(s_bios, bios_data, size);
    }
    m_bios_loaded = (bios_data != nullptr && size > 0);
    return true;
}

bool PS1Bus::is_irq_pending() const
{
    return m_irq ? m_irq->is_pending() : false;
}

u8 PS1Bus::read8(u32 addr)
{
    if (addr == 0xFFFE0130) {
        return static_cast<u8>(m_cache_ctrl);
    }

    u32 paddr = mask_address(addr);

    // RAM (2MB mirrored across 8MB region)
    if (paddr < 0x00800000) {
        return s_ram[paddr & (RAM_SIZE - 1)];
    }
    // Expansion 1 (No parallel port ROM)
    if (paddr >= 0x1F000000 && paddr < 0x1F800000) {
        return 0xFF;
    }
    // Scratchpad (1KB)
    if (paddr >= 0x1F800000 && paddr < (0x1F800000 + SCRATCHPAD_SIZE)) {
        return s_scratchpad[paddr - 0x1F800000];
    }
    // Hardware I/O Ports & Expansion 2
    if (paddr >= 0x1F801000 && paddr < 0x1F802100) {
        return read_io8(paddr);
    }
    // BIOS ROM (512KB)
    if (paddr >= 0x1FC00000 && paddr < (0x1FC00000 + BIOS_SIZE)) {
        return s_bios[paddr - 0x1FC00000];
    }

    return 0xFF;
}

u16 PS1Bus::read16(u32 addr)
{
    if (addr == 0xFFFE0130) {
        return static_cast<u16>(m_cache_ctrl);
    }

    u32 paddr = mask_address(addr);

    if (paddr < 0x00800000) {
        u32 ram_addr = paddr & (RAM_SIZE - 1);
        if (ram_addr <= RAM_SIZE - 2) {
            return read_le16_fast(&s_ram[ram_addr]);
        }
        return static_cast<u16>(s_ram[ram_addr]) | (static_cast<u16>(s_ram[(ram_addr + 1) & (RAM_SIZE - 1)]) << 8);
    }
    if (paddr >= 0x1F000000 && paddr < 0x1F800000) {
        return 0xFFFF;
    }
    if (paddr >= 0x1F800000 && paddr <= (0x1F800000 + SCRATCHPAD_SIZE - 2)) {
        return read_le16_fast(&s_scratchpad[paddr - 0x1F800000]);
    }
    if (paddr >= 0x1F801000 && paddr < 0x1F802100) {
        return read_io16(paddr);
    }
    if (paddr >= 0x1FC00000 && paddr <= (0x1FC00000 + BIOS_SIZE - 2)) {
        return read_le16_fast(&s_bios[paddr - 0x1FC00000]);
    }

    return 0xFFFF;
}

u32 PS1Bus::read32(u32 addr)
{
    if (addr == 0xFFFE0130) {
        return m_cache_ctrl;
    }

    u32 paddr = mask_address(addr);

    if (paddr < 0x00800000) {
        u32 ram_addr = paddr & (RAM_SIZE - 1);
        if (ram_addr <= RAM_SIZE - 4) {
            return read_le32_fast(&s_ram[ram_addr]);
        }
        return 0;
    }
    if (paddr >= 0x1F000000 && paddr < 0x1F800000) {
        return 0xFFFFFFFF;
    }
    if (paddr >= 0x1F800000 && paddr <= (0x1F800000 + SCRATCHPAD_SIZE - 4)) {
        return read_le32_fast(&s_scratchpad[paddr - 0x1F800000]);
    }
    if (paddr >= 0x1F801000 && paddr < 0x1F802100) {
        return read_io32(paddr);
    }
    if (paddr >= 0x1FC00000 && paddr <= (0x1FC00000 + BIOS_SIZE - 4)) {
        return read_le32_fast(&s_bios[paddr - 0x1FC00000]);
    }

    return 0;
}

void PS1Bus::write8(u32 addr, u8 val)
{
    if (addr == 0xFFFE0130) {
        m_cache_ctrl = (m_cache_ctrl & ~0xFFu) | val;
        return;
    }

    u32 paddr = mask_address(addr);

    if (paddr < 0x00800000) {
        s_ram[paddr & (RAM_SIZE - 1)] = val;
    } else if (paddr >= 0x1F800000 && paddr < (0x1F800000 + SCRATCHPAD_SIZE)) {
        s_scratchpad[paddr - 0x1F800000] = val;
    } else if (paddr >= 0x1F801000 && paddr < 0x1F802100) {
        write_io8(paddr, val);
    }
}

void PS1Bus::write16(u32 addr, u16 val)
{
    if (addr == 0xFFFE0130) {
        m_cache_ctrl = (m_cache_ctrl & ~0xFFFFu) | val;
        return;
    }

    u32 paddr = mask_address(addr);

    if (paddr < 0x00800000) {
        u32 ram_addr = paddr & (RAM_SIZE - 1);
        if (ram_addr <= RAM_SIZE - 2) {
            write_le16_fast(&s_ram[ram_addr], val);
        } else {
            s_ram[ram_addr] = static_cast<u8>(val);
            s_ram[(ram_addr + 1) & (RAM_SIZE - 1)] = static_cast<u8>(val >> 8);
        }
    } else if (paddr >= 0x1F800000 && paddr <= (0x1F800000 + SCRATCHPAD_SIZE - 2)) {
        write_le16_fast(&s_scratchpad[paddr - 0x1F800000], val);
    } else if (paddr >= 0x1F801000 && paddr < 0x1F802100) {
        write_io16(paddr, val);
    }
}

void PS1Bus::write32(u32 addr, u32 val)
{
    if (addr == 0xFFFE0130) {
        m_cache_ctrl = val;
        return;
    }

    u32 paddr = mask_address(addr);

    if (paddr < 0x00800000) {
        u32 ram_addr = paddr & (RAM_SIZE - 1);
        if (ram_addr <= RAM_SIZE - 4) {
            write_le32_fast(&s_ram[ram_addr], val);
        }
    } else if (paddr >= 0x1F800000 && paddr <= (0x1F800000 + SCRATCHPAD_SIZE - 4)) {
        write_le32_fast(&s_scratchpad[paddr - 0x1F800000], val);
    } else if (paddr >= 0x1F801000 && paddr < 0x1F802100) {
        write_io32(paddr, val);
    }
}

u8 PS1Bus::read_io8(u32 paddr)
{
    if (paddr >= 0x1F801800 && paddr < 0x1F801804) {
        return m_cdrom ? m_cdrom->read(paddr - 0x1F801800) : 0;
    }
    if (paddr == 0x1F801040) {
        u8 val = m_joy_rx_byte;
        m_joy_rx_byte = 0xFF;
        m_joy_has_rx = false;
        return val;
    }
    if (paddr == 0x1F802041) {
        return m_post_code;
    }
    u32 aligned = read_io32(paddr & ~3u);
    return static_cast<u8>(aligned >> ((paddr & 3u) * 8));
}

u16 PS1Bus::read_io16(u32 paddr)
{
    if (paddr >= 0x1F801C00 && paddr < 0x1F802000) {
        return m_spu ? m_spu->read(paddr - 0x1F801C00) : 0;
    }
    if (paddr == 0x1F801802u) {
        if (!m_cdrom) return 0u;
        u16 lo = m_cdrom->read_data_byte();
        u16 hi = m_cdrom->read_data_byte();
        return static_cast<u16>(lo | (hi << 8));
    }
    if (paddr >= 0x1F801040 && paddr < 0x1F801050) {
        u32 reg = paddr - 0x1F801040;
        if (reg == 0x00) {
            u8 val = m_joy_rx_byte;
            m_joy_rx_byte = 0xFF;
            m_joy_has_rx = false;
            return static_cast<u16>(val) | 0xFF00u;
        }
        if (reg == 0x04) {
            u16 stat = 0x0005u | (m_joy_has_rx ? 0x0002u : 0x0000u) |
                       (m_joy_ack ? 0x0080u : 0x0000u) | (m_joy_irq ? 0x0200u : 0x0000u);
            m_joy_ack = false;
            return stat;
        }
        if (reg == 0x08) return m_joy_mode;
        if (reg == 0x0A) return m_joy_ctrl;
        if (reg == 0x0E) return m_joy_baud;
        return 0;
    }
    if (paddr >= 0x1F801050 && paddr < 0x1F801060) {
        return ((paddr - 0x1F801050) == 0x04) ? 0x0005u : 0;
    }
    if (paddr >= 0x1F801070 && paddr < 0x1F801078) {
        if (!m_irq) return 0;
        u32 word = m_irq->read((paddr - 0x1F801070) & ~3u);
        return static_cast<u16>((paddr & 2u) ? (word >> 16) : word);
    }
    if (paddr >= 0x1F801100 && paddr < 0x1F801130) {
        if (!m_timers) return 0;
        u32 word = m_timers->read((paddr - 0x1F801100) & ~3u);
        return static_cast<u16>((paddr & 2u) ? (word >> 16) : word);
    }
    u32 word = read_io32(paddr & ~3u);
    return static_cast<u16>((paddr & 2u) ? (word >> 16) : word);
}

u32 PS1Bus::read_io32(u32 paddr)
{
    if (paddr >= 0x1F801000 && paddr < 0x1F801024) {
        return m_mem_ctrl[(paddr - 0x1F801000) >> 2];
    }
    if (paddr >= 0x1F801040 && paddr < 0x1F801050) {
        return read_io16(paddr) | (static_cast<u32>(read_io16(paddr + 2)) << 16);
    }
    if (paddr >= 0x1F801050 && paddr < 0x1F801060) {
        return ((paddr - 0x1F801050) == 0x04) ? 0x0005u : 0;
    }
    if (paddr == 0x1F801060) {
        return m_ram_size;
    }
    if (paddr >= 0x1F801070 && paddr < 0x1F801078) {
        return m_irq ? m_irq->read(paddr - 0x1F801070) : 0;
    }
    if (paddr >= 0x1F801080 && paddr < 0x1F801100) {
        return m_dma ? m_dma->read(paddr - 0x1F801080) : 0;
    }
    if (paddr >= 0x1F801100 && paddr < 0x1F801130) {
        return m_timers ? m_timers->read(paddr - 0x1F801100) : 0;
    }
    if (paddr == 0x1F801802u) {
        return m_cdrom ? m_cdrom->read_data_word() : 0u;
    }
    if (paddr >= 0x1F801800 && paddr < 0x1F801804) {
        return m_cdrom ? m_cdrom->read(paddr - 0x1F801800) : 0;
    }
    if (paddr == 0x1F801810 && m_gpu) {
        return m_gpu->read_gpuread();
    }
    if (paddr == 0x1F801814 && m_gpu) {
        return m_gpu->read_gpustat();
    }
    if (paddr >= 0x1F801820 && paddr < 0x1F801828) {
        return m_mdec ? m_mdec->read(paddr - 0x1F801820) : 0;
    }
    if (paddr >= 0x1F801C00 && paddr < 0x1F802000) {
        if (!m_spu) return 0;
        u32 off = paddr - 0x1F801C00;
        return static_cast<u32>(m_spu->read(off)) | (static_cast<u32>(m_spu->read(off + 2)) << 16);
    }
    if (paddr == 0x1F802041) {
        return m_post_code;
    }
    return 0;
}

void PS1Bus::write_io8(u32 paddr, u8 val)
{
    if (paddr >= 0x1F801800 && paddr < 0x1F801804) {
        if (m_cdrom && m_irq) {
            m_cdrom->write(paddr - 0x1F801800, val, *m_irq);
        }
        return;
    }
    if (paddr == 0x1F801040) {
        u32 port = (m_joy_ctrl >> 13) & 1u;
        bool selected = (m_joy_ctrl & (1u << 1)) != 0;
        m_joy_rx_byte = 0xFF;
        m_joy_ack = false;

        if (selected) {
            if (m_sio_device == 0u) {
                if (val == 0x01u) m_sio_device = 1u;
                else if (val == 0x81u) m_sio_device = 2u;
            }

            if (m_sio_device == 1u && m_pads[port] && m_pads[port]->is_connected()) {
                m_joy_rx_byte = m_pads[port]->exchange_byte(val, m_joy_ack);
            } else if (m_sio_device == 2u && m_memcards[port] && m_memcards[port]->is_attached()) {
                m_joy_rx_byte = m_memcards[port]->exchange_byte(val, m_joy_ack);
            }
        }
        m_joy_has_rx = true;
        if (m_joy_ack && (m_joy_ctrl & (1u << 12)) != 0u) {
            m_joy_irq = true;
            if (m_irq) {
                m_irq->trigger(PS1::IRQ_CONTROLLER);
            }
        }
        return;
    }
    if (paddr >= 0x1F801044 && paddr < 0x1F801050) {
        u32 aligned16 = paddr & ~1u;
        u16 cur = read_io16(aligned16);
        u16 next = (paddr & 1u) ? static_cast<u16>((cur & 0x00FFu) | (static_cast<u16>(val) << 8))
                                : static_cast<u16>((cur & 0xFF00u) | val);
        write_io16(aligned16, next);
        return;
    }
    if (paddr == 0x1F802041) {
        m_post_code = val;
        return;
    }
    if (paddr >= 0x1F801070 && paddr < 0x1F801074) {
        if (m_irq) {
            u32 shift = (paddr & 3u) * 8u;
            u32 mask_val = 0xFFFFFFFFu & ~(0xFFu << shift);
            mask_val |= static_cast<u32>(val) << shift;
            m_irq->write(0x00, mask_val);
        }
        return;
    }
    if (paddr >= 0x1F8010F4 && paddr < 0x1F8010F8 && m_dma && m_irq) {
        // DICR byte access: preserve low bytes while handling byte 3 W1C safely
        u32 cur = m_dma->read(0x74);
        u32 byte_idx = paddr - 0x1F8010F4;
        if (byte_idx < 3) {
            u32 mask = 0xFFu << (byte_idx * 8);
            u32 next = (cur & 0x00FFFFFFu & ~mask) | (static_cast<u32>(val) << (byte_idx * 8));
            m_dma->write(0x74, next, *this, *m_irq);
        } else {
            u32 next = (cur & 0x00FFFFFFu) | (static_cast<u32>(val & 0x7Fu) << 24);
            m_dma->write(0x74, next, *this, *m_irq);
        }
        return;
    }
    if (paddr >= 0x1F801080 && paddr < 0x1F801100 && m_dma && m_irq) {
        u32 offset = (paddr - 0x1F801080) & ~3u;
        u32 shift = (paddr & 3u) * 8;
        u32 cur = m_dma->read(offset);
        u32 next = (cur & ~(0xFFu << shift)) | (static_cast<u32>(val) << shift);
        m_dma->write(offset, next, *this, *m_irq);
        return;
    }
    if (paddr >= 0x1F801C00 && paddr < 0x1F802000 && m_spu) {
        u32 off = (paddr - 0x1F801C00) & ~1u;
        u16 cur = m_spu->read(off);
        u16 next = (paddr & 1u) ? ((cur & 0x00FFu) | (static_cast<u16>(val) << 8))
                                : ((cur & 0xFF00u) | val);
        m_spu->write(off, next);
        return;
    }
    // Generic 32-bit RMW fallback for remaining I/O registers (I_MASK, Timers, MemCtrl, RAM_SIZE)
    u32 aligned = paddr & ~3u;
    u32 shift = (paddr & 3u) * 8u;
    u32 cur = read_io32(aligned);
    u32 next = (cur & ~(0xFFu << shift)) | (static_cast<u32>(val) << shift);
    write_io32(aligned, next);
}

void PS1Bus::write_io16(u32 paddr, u16 val)
{
    if (paddr >= 0x1F801C00 && paddr < 0x1F802000) {
        if (m_spu) {
            m_spu->write(paddr - 0x1F801C00, val);
        }
        return;
    }
    if (paddr >= 0x1F801040 && paddr < 0x1F801050) {
        u32 reg = paddr - 0x1F801040;
        if (reg == 0x00) {
            write_io8(paddr, static_cast<u8>(val));
        } else if (reg == 0x08) {
            m_joy_mode = val;
        } else if (reg == 0x0A) {
            m_joy_ctrl = val;
            if ((val & (1u << 4)) != 0u) {
                m_joy_ack = false;
                m_joy_irq = false;
            }
            if ((val & (1u << 6)) || !(val & (1u << 1))) {
                if (m_pads[0]) m_pads[0]->reset_transfer();
                if (m_pads[1]) m_pads[1]->reset_transfer();
                if (m_memcards[0]) m_memcards[0]->reset_transfer();
                if (m_memcards[1]) m_memcards[1]->reset_transfer();
                m_sio_device = 0u;
                m_joy_has_rx = false;
                m_joy_rx_byte = 0xFF;
                m_joy_ack = false;
                m_joy_irq = false;
            }
        } else if (reg == 0x0E) {
            m_joy_baud = val;
        }
        return;
    }
    if (paddr >= 0x1F801070 && paddr < 0x1F801078) {
        if (!m_irq) return;
        u32 offset = (paddr - 0x1F801070) & ~3u;
        if ((paddr & 2u) == 0) {
            if (offset == 0x00) {
                m_irq->write(0x00, static_cast<u32>(val) | 0xFFFF0000u);
            } else {
                u32 cur = m_irq->read(0x04);
                m_irq->write(0x04, (cur & 0xFFFF0000u) | val);
            }
        }
        return;
    }
    if (paddr >= 0x1F801100 && paddr < 0x1F801130) {
        if (m_timers && m_irq && (paddr & 2u) == 0) {
            m_timers->write(paddr - 0x1F801100, val, *m_irq);
        }
        return;
    }
    if (paddr >= 0x1F801080 && paddr < 0x1F801100 && m_dma && m_irq) {
        u32 offset = (paddr - 0x1F801080) & ~3u;
        if (offset == 0x74) {
            u32 cur = m_dma->read(0x74);
            if ((paddr & 2u) == 0) {
                m_dma->write(0x74, (cur & 0x00FF0000u) | val, *this, *m_irq);
            } else {
                m_dma->write(0x74, (cur & 0x0000FFFFu) | (static_cast<u32>(val) << 16), *this, *m_irq);
            }
        } else {
            u32 cur = m_dma->read(offset);
            u32 shift = (paddr & 2u) ? 16u : 0u;
            u32 next = (cur & ~(0xFFFFu << shift)) | (static_cast<u32>(val) << shift);
            m_dma->write(offset, next, *this, *m_irq);
        }
        return;
    }
    if (paddr == 0x1F802040) {
        m_post_code = static_cast<u8>(val >> 8);
        return;
    }
    u32 aligned = paddr & ~3u;
    u32 cur = read_io32(aligned);
    u32 shift = (paddr & 2u) ? 16u : 0u;
    u32 next = (cur & ~(0xFFFFu << shift)) | (static_cast<u32>(val) << shift);
    write_io32(aligned, next);
}

void PS1Bus::write_io32(u32 paddr, u32 val)
{
    if (paddr >= 0x1F801000 && paddr < 0x1F801024) {
        m_mem_ctrl[(paddr - 0x1F801000) >> 2] = val;
        return;
    }
    if (paddr >= 0x1F801040 && paddr < 0x1F801050) {
        write_io16(paddr, static_cast<u16>(val));
        write_io16(paddr + 2, static_cast<u16>(val >> 16));
        return;
    }
    if (paddr == 0x1F801060) {
        m_ram_size = val;
        return;
    }
    if (paddr >= 0x1F801070 && paddr < 0x1F801078) {
        if (m_irq) m_irq->write(paddr - 0x1F801070, val);
        return;
    }
    if (paddr >= 0x1F801080 && paddr < 0x1F801100) {
        if (m_dma && m_irq) m_dma->write(paddr - 0x1F801080, val, *this, *m_irq);
        return;
    }
    if (paddr >= 0x1F801100 && paddr < 0x1F801130) {
        if (m_timers && m_irq) m_timers->write(paddr - 0x1F801100, val, *m_irq);
        return;
    }
    if (paddr >= 0x1F801800 && paddr < 0x1F801804) {
        if (m_cdrom && m_irq) m_cdrom->write(paddr - 0x1F801800, static_cast<u8>(val), *m_irq);
        return;
    }
    if (paddr == 0x1F801810 && m_gpu) {
        m_gpu->write_gp0(val);
        return;
    }
    if (paddr == 0x1F801814 && m_gpu) {
        m_gpu->write_gp1(val);
        return;
    }
    if (paddr >= 0x1F801820 && paddr < 0x1F801828) {
        if (m_mdec) m_mdec->write(paddr - 0x1F801820, val);
        return;
    }
    if (paddr >= 0x1F801C00 && paddr < 0x1F802000) {
        if (m_spu) {
            u32 off = paddr - 0x1F801C00;
            m_spu->write(off, static_cast<u16>(val));
            m_spu->write(off + 2, static_cast<u16>(val >> 16));
        }
        return;
    }
    if (paddr == 0x1F802040) {
        m_post_code = static_cast<u8>(val >> 8);
        return;
    }
    u32 aligned = paddr & ~3u;
    u32 cur = read_io32(aligned);
    u32 shift = (paddr & 2u) ? 16u : 0u;
    u32 next = (cur & ~(0xFFFFu << shift)) | (static_cast<u32>(val) << shift);
    write_io32(aligned, next);
}
