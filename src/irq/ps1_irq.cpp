#include "ps1_irq.h"

namespace PS1 {

PS1IRQ::PS1IRQ() : m_i_stat(0), m_i_mask(0) {}

void PS1IRQ::reset() {
    m_i_stat = 0;
    m_i_mask = 0;
}

u32 PS1IRQ::read(u32 offset) {
    if (offset == 0x00) {
        return m_i_stat;
    } else if (offset == 0x04) {
        return m_i_mask;
    }
    return 0;
}

void PS1IRQ::write(u32 offset, u32 val) {
    if (offset == 0x00) {
        // PS1 I_STAT write: Acknowledges interrupts by AND-ing with inverse
        m_i_stat &= val;
    } else if (offset == 0x04) {
        m_i_mask = val;
    }
}

void PS1IRQ::trigger(IRQType irq) {
    m_i_stat |= static_cast<u32>(irq);
}

bool PS1IRQ::is_pending() const {
    return (m_i_stat & m_i_mask) != 0;
}

} // namespace PS1
