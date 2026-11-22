#ifndef MIPS_CORE_H
#define MIPS_CORE_H

#include "../types.h"

class PS1Bus;
namespace PS1 {
    class PS1GTE;
}

class MIPSCore
{
public:
    MIPSCore(PS1Bus* bus);
    void reset();

    void connect_bus(PS1Bus* bus)       { m_bus = bus; }
    void connect_gte(PS1::PS1GTE* gte) { m_gte = gte; }

    // Step a single MIPS instruction (handles interrupts, branch & load delay slots)
    void step();

    // Run N instructions
    void run(u32 cycles);

    u32 get_pc() const              { return m_pc; }
    u32 get_reg(u32 idx) const      { return m_regs[idx & 31]; }
    u32 get_cop0(u32 idx) const     { return m_cop0_regs[idx & 31]; }
    u32 get_hi() const              { return m_hi; }
    u32 get_lo() const              { return m_lo; }
    u64 get_cycles() const          { return m_cycles; }
    u32 get_unknown_opcodes() const { return m_unknown_opcodes; }

    void set_reg_direct(u32 idx, u32 val) { if ((idx & 31) != 0) m_regs[idx & 31] = val; }

private:
    PS1Bus* m_bus;
    PS1::PS1GTE* m_gte;

    u32 m_regs[32];   // General purpose registers r0-r31 ($zero is r0)
    u32 m_pc;         // Program Counter (starts at 0xBFC00000)
    u32 m_next_pc;    // Delayed branch target
    u32 m_current_pc; // PC of currently executing instruction

    bool m_in_delay_slot;
    bool m_next_in_delay_slot;

    // Load delay slot pipeline
    u32 m_load_reg;
    u32 m_load_val;
    u32 m_next_load_reg;
    u32 m_next_load_val;

    u32 m_hi;
    u32 m_lo;

    // COP0 Registers (System Control Coprocessor)
    u32 m_cop0_regs[32];

    u64 m_cycles;
    u32 m_unknown_opcodes;

    void set_reg(u32 reg, u32 val);
    void schedule_load(u32 reg, u32 val);
    void commit_load_delay();
    void raise_exception(u32 exc_code);
    void execute_instruction(u32 instr);
    void execute_special(u32 instr);
};

#endif // MIPS_CORE_H
