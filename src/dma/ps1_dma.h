#pragma once

#include "../types.h"
#include "../irq/ps1_irq.h"

class PS1Bus; // Global forward declaration

namespace PS1 {

struct DMAChannel {
    u32 base_addr;
    u32 block_ctrl;
    u32 ch_ctrl;
};

class PS1DMA {
public:
    PS1DMA();
    void reset();

    u32 read(u32 offset);
    void write(u32 offset, u32 val, ::PS1Bus& bus, PS1IRQ& irq);

    void execute_otc(::PS1Bus& bus);
    void execute_gpu(::PS1Bus& bus);

private:
    DMAChannel m_channels[7];
    u32 m_dpcr; // Control register
    u32 m_dicr; // Interrupt register

    void update_dicr_master_flag();
    void execute_cdrom(::PS1Bus& bus);
    void execute_spu(::PS1Bus& bus);
};

} // namespace PS1
