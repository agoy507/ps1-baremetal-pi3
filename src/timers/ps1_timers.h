#pragma once

#include "../types.h"
#include "../irq/ps1_irq.h"

namespace PS1 {

struct TimerChannel {
    u16 counter;
    u16 mode;
    u16 target;
    u32 subcycle;
    bool irq_fired;
};

class PS1Timers {
public:
    PS1Timers();
    void reset();

    void step(u32 cycles, PS1IRQ& irq);
    void step_cycles(u32 cycles, PS1IRQ& irq);
    void step_hblank(PS1IRQ& irq);

    u32 read(u32 offset);
    void write(u32 offset, u32 val, PS1IRQ& irq);

private:
    TimerChannel m_channels[3];
    void advance_channel(int idx, u32 ticks, PS1IRQ& irq);
};

} // namespace PS1
