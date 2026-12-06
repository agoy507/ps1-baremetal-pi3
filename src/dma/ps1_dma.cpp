#include "ps1_dma.h"
#include "../memory/bus.h"
#include "../gpu/ps1_gpu.h"
#include "../cdrom/ps1_cdrom.h"
#include "../spu/ps1_spu.h"

namespace PS1 {

PS1DMA::PS1DMA() {
    reset();
}

void PS1DMA::reset() {
    for (int i = 0; i < 7; i++) {
        m_channels[i].base_addr = 0;
        m_channels[i].block_ctrl = 0;
        m_channels[i].ch_ctrl = 0;
    }
    m_dpcr = 0x07654321; // Default DMA priority
    m_dicr = 0;
}

void PS1DMA::update_dicr_master_flag() {
    bool force_irq = (m_dicr & (1u << 15)) != 0;
    bool master_en = (m_dicr & (1u << 23)) != 0;
    bool ch_irq = (((m_dicr >> 16) & (m_dicr >> 24)) & 0x7F) != 0;
    if (force_irq || (master_en && ch_irq)) {
        m_dicr |= (1u << 31);
    } else {
        m_dicr &= ~(1u << 31);
    }
}

u32 PS1DMA::read(u32 offset) {
    if (offset < 0x70) {
        u32 ch = offset / 0x10;
        u32 reg = offset % 0x10;
        if (ch < 7) {
            if (reg == 0x00) return m_channels[ch].base_addr;
            if (reg == 0x04) return m_channels[ch].block_ctrl;
            if (reg == 0x08) return m_channels[ch].ch_ctrl;
        }
    } else if (offset == 0x70) {
        return m_dpcr;
    } else if (offset == 0x74) {
        update_dicr_master_flag();
        return m_dicr;
    }
    return 0;
}

void PS1DMA::write(u32 offset, u32 val, ::PS1Bus& bus, PS1IRQ& irq) {
    if (offset < 0x70) {
        u32 ch = offset / 0x10;
        u32 reg = offset % 0x10;
        if (ch < 7) {
            if (reg == 0x00) {
                m_channels[ch].base_addr = val & 0x00FFFFFF;
            } else if (reg == 0x04) {
                m_channels[ch].block_ctrl = val;
            } else if (reg == 0x08) {
                m_channels[ch].ch_ctrl = val;
                bool channel_enabled = (m_dpcr & (0x08u << (ch * 4))) != 0;
                if (channel_enabled && (val & (1u << 24))) {
                    if (ch == 6) {
                        execute_otc(bus);
                    } else if (ch == 2) {
                        execute_gpu(bus);
                    } else if (ch == 3) {
                        execute_cdrom(bus);
                    } else if (ch == 4) {
                        execute_spu(bus);
                    }

                    // Clear Start/Busy (bit 24) and Trigger (bit 28) on completion
                    m_channels[ch].ch_ctrl &= ~((1u << 24) | (1u << 28));

                    bool old_master = (m_dicr & (1u << 31)) != 0;
                    if (m_dicr & (1u << (16 + ch))) {
                        m_dicr |= (1u << (24 + ch));
                    }
                    update_dicr_master_flag();
                    if (!old_master && (m_dicr & (1u << 31))) {
                        irq.trigger(IRQ_DMA);
                    }
                }
            }
        }
    } else if (offset == 0x70) {
        m_dpcr = val;
    } else if (offset == 0x74) {
        // Bits 24..30 are Write-1-to-Clear; bit 31 is read-only master flag
        bool old_master = (m_dicr & (1u << 31)) != 0;
        u32 ack = val & 0x7F000000u;
        u32 flags = (m_dicr & 0x7F000000u) & ~ack;
        m_dicr = flags | (val & 0x00FF803Fu);
        update_dicr_master_flag();
        if (!old_master && (m_dicr & (1u << 31)) != 0) {
            irq.trigger(IRQ_DMA);
        }
    }
}

void PS1DMA::execute_otc(::PS1Bus& bus) {
    // Channel 6: Reverse linked list for Ordering Table
    DMAChannel& ch = m_channels[6];
    u32 addr = ch.base_addr & 0x1FFFFC;
    u32 count = ch.block_ctrl & 0xFFFF;
    if (count == 0) count = 0x10000;

    while (count > 0) {
        if (count == 1) {
            bus.write32(addr, 0x00FFFFFF); // End of linked list terminator
        } else {
            bus.write32(addr, (addr - 4) & 0x00FFFFFF);
        }
        addr = (addr - 4) & 0x1FFFFC;
        count--;
    }
}

void PS1DMA::execute_gpu(::PS1Bus& bus) {
    // Channel 2: GPU DMA transfer (SyncMode 1 Block or SyncMode 2 Linked List)
    PS1GPU* gpu = bus.get_gpu();
    if (!gpu) return;

    DMAChannel& ch = m_channels[2];
    u32 sync_mode = (ch.ch_ctrl >> 9) & 0x03;
    bool from_ram = (ch.ch_ctrl & 1) != 0;
    s32 step = (ch.ch_ctrl & 2) ? -4 : 4;

    if (sync_mode == 1) {
        u32 bs = ch.block_ctrl & 0xFFFF;
        u32 ba = (ch.block_ctrl >> 16) & 0xFFFF;
        if (bs == 0) bs = 0x10000;
        if (ba == 0) ba = 0x10000;
        u32 words = bs * ba;
        u32 addr = ch.base_addr & 0x1FFFFC;

        for (u32 i = 0; i < words; i++) {
            if (from_ram) {
                gpu->write_gp0(bus.read32(addr));
            } else {
                bus.write32(addr, gpu->read_gpuread());
            }
            addr = static_cast<u32>(static_cast<s32>(addr) + step) & 0x1FFFFC;
        }
    } else if (sync_mode == 2 && from_ram) {
        // Linked list mode: PS1 GPU packet chain (check bit 23 before masking RAM address)
        u32 addr = ch.base_addr & 0x9FFFFCu;
        u32 safety_limit = 0x10000;
        while ((addr & 0x800000u) == 0 && safety_limit-- > 0) {
            addr &= 0x1FFFFCu;
            u32 header = bus.read32(addr);
            u32 words = header >> 24;
            u32 next_addr = header & 0x00FFFFFF;

            for (u32 i = 0; i < words; i++) {
                addr = (addr + 4) & 0x1FFFFC;
                u32 cmd = bus.read32(addr);
                gpu->write_gp0(cmd);
            }
            if ((next_addr & 0x800000) != 0) break;
            addr = next_addr & 0x1FFFFC;
        }
    } else if (sync_mode == 0) {
        u32 words = ch.block_ctrl & 0xFFFF;
        if (words == 0) words = 0x10000;
        u32 addr = ch.base_addr & 0x1FFFFC;
        for (u32 i = 0; i < words; i++) {
            if (from_ram) {
                gpu->write_gp0(bus.read32(addr));
            } else {
                bus.write32(addr, gpu->read_gpuread());
            }
            addr = static_cast<u32>(static_cast<s32>(addr) + step) & 0x1FFFFC;
        }
    }
}

void PS1DMA::execute_cdrom(::PS1Bus& bus) {
    // Channel 3: CDROM -> RAM
    DMAChannel& ch = m_channels[3];
    if (ch.ch_ctrl & 1) return; // Direction must be to RAM
    PS1CDROM* cd = bus.get_cdrom();
    u32 words = ch.block_ctrl & 0xFFFF;
    if (words == 0) words = 0x10000;
    s32 step = (ch.ch_ctrl & 2) ? -4 : 4;
    u32 addr = ch.base_addr & 0x1FFFFC;
    for (u32 i = 0; i < words; i++) {
        bus.write32(addr, cd ? cd->read_data_word() : 0u);
        addr = static_cast<u32>(static_cast<s32>(addr) + step) & 0x1FFFFC;
    }
}

void PS1DMA::execute_spu(::PS1Bus& bus) {
    // Channel 4: SPU <-> RAM
    DMAChannel& ch = m_channels[4];
    PS1SPU* spu = bus.get_spu();
    u32 sync_mode = (ch.ch_ctrl >> 9) & 0x03u;
    u32 words = 0u;
    if (sync_mode == 0u) {
        words = ch.block_ctrl & 0xFFFFu;
        if (words == 0u) words = 0x10000u;
    } else {
        u32 bs = ch.block_ctrl & 0xFFFFu;
        u32 ba = (ch.block_ctrl >> 16) & 0xFFFFu;
        if (bs == 0u) bs = 0x10000u;
        if (ba == 0u) ba = 0x10000u;
        words = bs * ba;
    }
    s32 step = (ch.ch_ctrl & 2) ? -4 : 4;
    u32 addr = ch.base_addr & 0x1FFFFC;
    bool from_ram = (ch.ch_ctrl & 1) != 0;
    for (u32 i = 0; i < words; i++) {
        if (from_ram) {
            if (spu) spu->write_dma_word(bus.read32(addr));
        } else {
            bus.write32(addr, spu ? spu->read_dma_word() : 0u);
        }
        addr = static_cast<u32>(static_cast<s32>(addr) + step) & 0x1FFFFC;
    }
}

} // namespace PS1
