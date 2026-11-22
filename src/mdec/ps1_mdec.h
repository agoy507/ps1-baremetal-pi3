#pragma once

#include "../types.h"

namespace PS1 {

class PS1MDEC {
public:
    PS1MDEC();
    void reset();

    u32 read(u32 offset);
    void write(u32 offset, u32 val);

private:
    u32 m_status;
    u16 m_param_count;
};

} // namespace PS1
