#include "ps1_mdec.h"

namespace PS1 {

PS1MDEC::PS1MDEC() {
    reset();
}

void PS1MDEC::reset() {
    m_status = 0x80040000; // Ready for command / data
    m_param_count = 0;
}

u32 PS1MDEC::read(u32 offset) {
    if (offset == 0x00) {
        // Data output
        return 0;
    } else if (offset == 0x04) {
        // Status register
        return m_status;
    }
    return 0;
}

void PS1MDEC::write(u32 offset, u32 val) {
    if (offset == 0x00) {
        // Command / Parameter write
    } else if (offset == 0x04) {
        // Control register: Bit 31 resets MDEC
        if (val & (1 << 31)) {
            reset();
        }
    }
}

} // namespace PS1
