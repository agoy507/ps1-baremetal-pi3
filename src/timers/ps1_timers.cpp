#include "ps1_timers.h"

namespace PS1 {

PS1Timers::PS1Timers() {
    reset();
}

void PS1Timers::reset() {
    for (int i = 0; i < 3; i++) {
        m_channels[i].counter = 0;
        m_channels[i].mode = 0x0400; // Bit 10: IRQ not active
        m_channels[i].target = 0xFFFF;
        m_channels[i].subcycle = 0;
        m_channels[i].irq_fired = false;
    }
}

void PS1Timers::advance_channel(int idx, u32 ticks, PS1IRQ& irq) {
    if (ticks == 0) return;

    TimerChannel& ch = m_channels[idx];
    u32 old_counter = ch.counter;
    u32 new_counter = old_counter + ticks;

    IRQType irq_type = (idx == 0) ? IRQ_TIMER0 : ((idx == 1) ? IRQ_TIMER1 : IRQ_TIMER2);
    bool target_reset = (ch.mode & (1 << 3)) != 0;
    bool irq_on_target = (ch.mode & (1 << 4)) != 0;
    bool irq_on_overflow = (ch.mode & (1 << 5)) != 0;
    bool repeat_irq = (ch.mode & (1 << 6)) != 0;
    bool toggle_irq = (ch.mode & (1 << 7)) != 0;

    auto fire_timer_irq = [&]() {
        if (repeat_irq || !ch.irq_fired) {
            irq.trigger(irq_type);
            ch.irq_fired = true;
            if (toggle_irq) {
                ch.mode ^= (1u << 10);
            } else {
                ch.mode &= ~(1u << 10);
            }
        }
    };

    bool hit_target = (ch.target == 0 && old_counter == 0) ||
                      (old_counter < ch.target && new_counter >= ch.target);
    if (hit_target) {
        ch.mode |= (1 << 11); // Reached Target flag
        if (irq_on_target) {
            fire_timer_irq();
        }
        if (target_reset) {
            new_counter = (ch.target > 0) ? (new_counter % ch.target) : 0;
        }
    }

    if (new_counter > 0xFFFF) {
        ch.mode |= (1 << 12); // Reached Overflow flag
        if (irq_on_overflow) {
            fire_timer_irq();
        }
        new_counter &= 0xFFFF;
        if (!hit_target && ch.target > 0 && new_counter >= ch.target) {
            ch.mode |= (1 << 11);
            if (irq_on_target) {
                fire_timer_irq();
            }
            if (target_reset) {
                new_counter %= ch.target;
            }
        }
    }

    ch.counter = static_cast<u16>(new_counter);
}

void PS1Timers::step(u32 cycles, PS1IRQ& irq) {
    step_cycles(cycles, irq);
}

void PS1Timers::step_cycles(u32 cycles, PS1IRQ& irq) {
    // Timer 0: source 0/2 = sysclk, 1/3 = dotclock (~sysclk / 5)
    u32 src0 = (m_channels[0].mode >> 8) & 3;
    if (src0 == 0 || src0 == 2) {
        advance_channel(0, cycles, irq);
    } else {
        m_channels[0].subcycle += cycles;
        u32 dot_ticks = m_channels[0].subcycle / 5;
        m_channels[0].subcycle %= 5;
        advance_channel(0, dot_ticks, irq);
    }

    // Timer 1: source 0/2 = sysclk, 1/3 = hblank (handled in step_hblank)
    u32 src1 = (m_channels[1].mode >> 8) & 3;
    if (src1 == 0 || src1 == 2) {
        advance_channel(1, cycles, irq);
    }

    // Timer 2: sync stop if bit 0 == 1 and sync mode (bits 1..2) is 0 or 3
    bool sync_en2 = (m_channels[2].mode & 1) != 0;
    u32 sync_mode2 = (m_channels[2].mode >> 1) & 3;
    if (sync_en2 && (sync_mode2 == 0 || sync_mode2 == 3)) {
        return;
    }

    u32 src2 = (m_channels[2].mode >> 8) & 3;
    if (src2 == 2 || src2 == 3) {
        m_channels[2].subcycle += cycles;
        u32 div8_ticks = m_channels[2].subcycle >> 3;
        m_channels[2].subcycle &= 7;
        advance_channel(2, div8_ticks, irq);
    } else {
        advance_channel(2, cycles, irq);
    }
}

void PS1Timers::step_hblank(PS1IRQ& irq) {
    u32 src1 = (m_channels[1].mode >> 8) & 3;
    if (src1 == 1 || src1 == 3) {
        advance_channel(1, 1, irq);
    }
}

u32 PS1Timers::read(u32 offset) {
    u32 channel = (offset >> 4) & 0x03;
    if (channel > 2) return 0;

    u32 reg = offset & 0x0F;
    if (reg == 0x00) {
        return m_channels[channel].counter;
    } else if (reg == 0x04) {
        u16 mode = m_channels[channel].mode;
        // Reading Mode register clears bits 11 and 12 (Target/Overflow reached)
        m_channels[channel].mode &= ~((1 << 11) | (1 << 12));
        return mode;
    } else if (reg == 0x08) {
        return m_channels[channel].target;
    }
    return 0;
}

void PS1Timers::write(u32 offset, u32 val, PS1IRQ& /*irq*/) {
    u32 channel = (offset >> 4) & 0x03;
    if (channel > 2) return;

    u32 reg = offset & 0x0F;
    if (reg == 0x00) {
        m_channels[channel].counter = static_cast<u16>(val);
        m_channels[channel].subcycle = 0;
    } else if (reg == 0x04) {
        // Mode write sets bit 10 = 1 (IRQ = No), resets counter and subcycle
        m_channels[channel].mode = static_cast<u16>((val & 0x03FF) | 0x0400);
        m_channels[channel].counter = 0;
        m_channels[channel].subcycle = 0;
        m_channels[channel].irq_fired = false;
    } else if (reg == 0x08) {
        m_channels[channel].target = static_cast<u16>(val);
    }
}

} // namespace PS1
