#include "mips_core.h"
#include "../memory/bus.h"
#include "../gte/ps1_gte.h"
#include "../platform/runtime.h"

#define RESET_VECTOR 0xBFC00000u

MIPSCore::MIPSCore(PS1Bus* bus)
    : m_bus(bus), m_gte(nullptr)
{
    reset();
}

void MIPSCore::reset()
{
    memset(m_regs, 0, sizeof(m_regs));
    memset(m_cop0_regs, 0, sizeof(m_cop0_regs));

    m_cop0_regs[12] = 0x00400000u; // BEV = 1 (boot exception vector 0xBFC00180)
    m_cop0_regs[15] = 0x00000002u; // R3000A Processor ID
    m_pc = RESET_VECTOR;
    m_next_pc = RESET_VECTOR + 4;
    m_current_pc = RESET_VECTOR;

    m_in_delay_slot = false;
    m_next_in_delay_slot = false;

    m_load_reg = 0;
    m_load_val = 0;
    m_next_load_reg = 0;
    m_next_load_val = 0;

    m_hi = 0;
    m_lo = 0;
    m_cycles = 0;
    m_unknown_opcodes = 0;
}

void MIPSCore::set_reg(u32 reg, u32 val)
{
    if (reg == 0) return;
    m_regs[reg] = val;
    if (m_load_reg == reg) {
        m_load_reg = 0;
    }
}

void MIPSCore::schedule_load(u32 reg, u32 val)
{
    if (reg == 0) return;
    if (m_load_reg == reg) {
        m_load_reg = 0;
    }
    m_next_load_reg = reg;
    m_next_load_val = val;
}

void MIPSCore::commit_load_delay()
{
    if (m_load_reg != 0) {
        m_regs[m_load_reg] = m_load_val;
    }
    m_load_reg = m_next_load_reg;
    m_load_val = m_next_load_val;
    m_next_load_reg = 0;
    m_next_load_val = 0;
    m_regs[0] = 0;
}

void MIPSCore::raise_exception(u32 exc_code)
{
    u32 sr = m_cop0_regs[12];
    u32 mode = sr & 0x3Fu;
    m_cop0_regs[12] = (sr & ~0x3Fu) | ((mode << 2) & 0x3Fu);

    u32 cause = m_cop0_regs[13] & ~0x8000007Cu;
    cause |= (exc_code & 0x1Fu) << 2;
    if (m_in_delay_slot) {
        cause |= 0x80000000u;
    }
    m_cop0_regs[13] = cause;
    m_cop0_regs[14] = m_in_delay_slot ? (m_current_pc - 4) : m_current_pc;

    u32 vector = (m_cop0_regs[12] & (1u << 22)) ? 0xBFC00180u : 0x80000080u;
    m_pc = vector;
    m_next_pc = vector + 4;
    m_next_in_delay_slot = false;
}

void MIPSCore::step()
{
    m_regs[0] = 0;
    m_cycles++;

    // Update IP2 hardware interrupt bit in COP0 CAUSE
    if (m_bus->is_irq_pending()) {
        m_cop0_regs[13] |= (1u << 10);
    } else {
        m_cop0_regs[13] &= ~(1u << 10);
    }

    // Check masked pending interrupts before fetching
    if ((m_cop0_regs[12] & 1u) && ((m_cop0_regs[12] & m_cop0_regs[13] & 0xFF00u) != 0)) {
        m_current_pc = m_pc;
        m_in_delay_slot = m_next_in_delay_slot;
        m_next_in_delay_slot = false;
        commit_load_delay();
        raise_exception(0);
        return;
    }

    m_current_pc = m_pc;
    m_in_delay_slot = m_next_in_delay_slot;
    m_next_in_delay_slot = false;

    // Fetch 32-bit instruction
    u32 instr = m_bus->read32(m_current_pc);

    // Advance PC (preserving branch delay slot target)
    m_pc = m_next_pc;
    m_next_pc = m_pc + 4;

    execute_instruction(instr);
    commit_load_delay();
}

void MIPSCore::run(u32 cycles)
{
    for (u32 i = 0; i < cycles; ++i) {
        step();
    }
}

static inline bool add_overflows(u32 a, u32 b, u32 res)
{
    return (((a ^ res) & (b ^ res)) >> 31) != 0;
}

static inline bool sub_overflows(u32 a, u32 b, u32 res)
{
    return (((a ^ b) & (a ^ res)) >> 31) != 0;
}

void MIPSCore::execute_special(u32 instr)
{
    u32 rs    = (instr >> 21) & 0x1Fu;
    u32 rt    = (instr >> 16) & 0x1Fu;
    u32 rd    = (instr >> 11) & 0x1Fu;
    u32 shamt = (instr >> 6)  & 0x1Fu;
    u32 funct = instr & 0x3Fu;

    switch (funct) {
        case 0x00: // SLL
            set_reg(rd, m_regs[rt] << shamt);
            break;
        case 0x02: // SRL
            set_reg(rd, m_regs[rt] >> shamt);
            break;
        case 0x03: // SRA
            set_reg(rd, static_cast<u32>(static_cast<s32>(m_regs[rt]) >> shamt));
            break;
        case 0x04: // SLLV
            set_reg(rd, m_regs[rt] << (m_regs[rs] & 0x1Fu));
            break;
        case 0x06: // SRLV
            set_reg(rd, m_regs[rt] >> (m_regs[rs] & 0x1Fu));
            break;
        case 0x07: // SRAV
            set_reg(rd, static_cast<u32>(static_cast<s32>(m_regs[rt]) >> (m_regs[rs] & 0x1Fu)));
            break;
        case 0x08: // JR
            m_next_pc = m_regs[rs];
            m_next_in_delay_slot = true;
            break;
        case 0x09: { // JALR
            u32 target = m_regs[rs];
            set_reg(rd, m_next_pc);
            m_next_pc = target;
            m_next_in_delay_slot = true;
            break;
        }
        case 0x0C: // SYSCALL
            raise_exception(8);
            break;
        case 0x0D: // BREAK
            raise_exception(9);
            break;
        case 0x10: // MFHI
            set_reg(rd, m_hi);
            break;
        case 0x11: // MTHI
            m_hi = m_regs[rs];
            break;
        case 0x12: // MFLO
            set_reg(rd, m_lo);
            break;
        case 0x13: // MTLO
            m_lo = m_regs[rs];
            break;
        case 0x18: { // MULT
            s64 prod = static_cast<s64>(static_cast<s32>(m_regs[rs])) *
                       static_cast<s64>(static_cast<s32>(m_regs[rt]));
            m_lo = static_cast<u32>(static_cast<u64>(prod) & 0xFFFFFFFFu);
            m_hi = static_cast<u32>(static_cast<u64>(prod) >> 32);
            break;
        }
        case 0x19: { // MULTU
            u64 prod = static_cast<u64>(m_regs[rs]) * static_cast<u64>(m_regs[rt]);
            m_lo = static_cast<u32>(prod & 0xFFFFFFFFu);
            m_hi = static_cast<u32>(prod >> 32);
            break;
        }
        case 0x1A: { // DIV
            s32 a = static_cast<s32>(m_regs[rs]);
            s32 b = static_cast<s32>(m_regs[rt]);
            if (b == 0) {
                m_lo = (a >= 0) ? 0xFFFFFFFFu : 1u;
                m_hi = static_cast<u32>(a);
            } else if (a == static_cast<s32>(0x80000000u) && b == -1) {
                m_lo = 0x80000000u;
                m_hi = 0;
            } else {
                m_lo = static_cast<u32>(a / b);
                m_hi = static_cast<u32>(a % b);
            }
            break;
        }
        case 0x1B: { // DIVU
            u32 a = m_regs[rs];
            u32 b = m_regs[rt];
            if (b == 0) {
                m_lo = 0xFFFFFFFFu;
                m_hi = a;
            } else {
                m_lo = a / b;
                m_hi = a % b;
            }
            break;
        }
        case 0x20: { // ADD
            u32 a = m_regs[rs], b = m_regs[rt];
            u32 res = a + b;
            if (add_overflows(a, b, res)) raise_exception(12);
            else                            set_reg(rd, res);
            break;
        }
        case 0x21: // ADDU
            set_reg(rd, m_regs[rs] + m_regs[rt]);
            break;
        case 0x22: { // SUB
            u32 a = m_regs[rs], b = m_regs[rt];
            u32 res = a - b;
            if (sub_overflows(a, b, res)) raise_exception(12);
            else                            set_reg(rd, res);
            break;
        }
        case 0x23: // SUBU
            set_reg(rd, m_regs[rs] - m_regs[rt]);
            break;
        case 0x24: // AND
            set_reg(rd, m_regs[rs] & m_regs[rt]);
            break;
        case 0x25: // OR
            set_reg(rd, m_regs[rs] | m_regs[rt]);
            break;
        case 0x26: // XOR
            set_reg(rd, m_regs[rs] ^ m_regs[rt]);
            break;
        case 0x27: // NOR
            set_reg(rd, ~(m_regs[rs] | m_regs[rt]));
            break;
        case 0x2A: // SLT
            set_reg(rd, (static_cast<s32>(m_regs[rs]) < static_cast<s32>(m_regs[rt])) ? 1u : 0u);
            break;
        case 0x2B: // SLTU
            set_reg(rd, (m_regs[rs] < m_regs[rt]) ? 1u : 0u);
            break;
        default:
            m_unknown_opcodes++;
            raise_exception(10);
            break;
    }
}

void MIPSCore::execute_instruction(u32 instr)
{
    u32 opcode = (instr >> 26) & 0x3Fu;
    u32 rs     = (instr >> 21) & 0x1Fu;
    u32 rt     = (instr >> 16) & 0x1Fu;
    u32 rd     = (instr >> 11) & 0x1Fu;
    u32 funct  = instr & 0x3Fu;
    u32 imm16  = instr & 0xFFFFu;
    u32 imm_se = static_cast<u32>(static_cast<s32>(static_cast<s16>(imm16)));
    u32 target = instr & 0x03FFFFFFu;
    bool cache_isolated = (m_cop0_regs[12] & (1u << 16)) != 0;

    switch (opcode) {
        case 0x00: // SPECIAL
            execute_special(instr);
            break;

        case 0x01: { // REGIMM (BLTZ, BGEZ, BLTZAL, BGEZAL)
            s32 val = static_cast<s32>(m_regs[rs]);
            bool is_bgez = (rt & 1u) != 0;
            bool is_link = (rt & 0x1Eu) == 0x10u;
            if (is_link) {
                set_reg(31, m_next_pc);
            }
            bool cond = is_bgez ? (val >= 0) : (val < 0);
            m_next_in_delay_slot = true;
            if (cond) {
                m_next_pc = m_pc + (imm_se << 2);
            }
            break;
        }

        case 0x02: // J
            m_next_pc = (m_pc & 0xF0000000u) | (target << 2);
            m_next_in_delay_slot = true;
            break;

        case 0x03: // JAL
            set_reg(31, m_next_pc);
            m_next_pc = (m_pc & 0xF0000000u) | (target << 2);
            m_next_in_delay_slot = true;
            break;

        case 0x04: // BEQ
            m_next_in_delay_slot = true;
            if (m_regs[rs] == m_regs[rt]) {
                m_next_pc = m_pc + (imm_se << 2);
            }
            break;

        case 0x05: // BNE
            m_next_in_delay_slot = true;
            if (m_regs[rs] != m_regs[rt]) {
                m_next_pc = m_pc + (imm_se << 2);
            }
            break;

        case 0x06: // BLEZ
            m_next_in_delay_slot = true;
            if (static_cast<s32>(m_regs[rs]) <= 0) {
                m_next_pc = m_pc + (imm_se << 2);
            }
            break;

        case 0x07: // BGTZ
            m_next_in_delay_slot = true;
            if (static_cast<s32>(m_regs[rs]) > 0) {
                m_next_pc = m_pc + (imm_se << 2);
            }
            break;

        case 0x08: { // ADDI
            u32 a = m_regs[rs];
            u32 res = a + imm_se;
            if (add_overflows(a, imm_se, res)) raise_exception(12);
            else                                 set_reg(rt, res);
            break;
        }

        case 0x09: // ADDIU
            set_reg(rt, m_regs[rs] + imm_se);
            break;

        case 0x0A: // SLTI
            set_reg(rt, (static_cast<s32>(m_regs[rs]) < static_cast<s32>(imm_se)) ? 1u : 0u);
            break;

        case 0x0B: // SLTIU
            set_reg(rt, (m_regs[rs] < imm_se) ? 1u : 0u);
            break;

        case 0x0C: // ANDI
            set_reg(rt, m_regs[rs] & imm16);
            break;

        case 0x0D: // ORI
            set_reg(rt, m_regs[rs] | imm16);
            break;

        case 0x0E: // XORI
            set_reg(rt, m_regs[rs] ^ imm16);
            break;

        case 0x0F: // LUI
            set_reg(rt, imm16 << 16);
            break;

        case 0x10: // COP0
            if (rs == 0x00) {
                schedule_load(rt, m_cop0_regs[rd]);
            } else if (rs == 0x04) {
                if (rd == 13) {
                    m_cop0_regs[13] = (m_cop0_regs[13] & ~0x300u) | (m_regs[rt] & 0x300u);
                } else if (rd != 14 && rd != 15) {
                    m_cop0_regs[rd] = m_regs[rt];
                }
            } else if ((rs & 0x10u) && funct == 0x10u) { // RFE
                u32 sr = m_cop0_regs[12];
                m_cop0_regs[12] = (sr & ~0x0Fu) | ((sr & 0x3Fu) >> 2);
            }
            break;

        case 0x12: // COP2 (GTE)
            if (m_gte) {
                if (rs == 0x00)      schedule_load(rt, m_gte->read_data(rd));
                else if (rs == 0x02) schedule_load(rt, m_gte->read_control(rd));
                else if (rs == 0x04) m_gte->write_data(rd, m_regs[rt]);
                else if (rs == 0x06) m_gte->write_control(rd, m_regs[rt]);
                else if (rs & 0x10u) m_gte->execute_command(instr);
            }
            break;

        case 0x20: // LB
            if (!cache_isolated) {
                schedule_load(rt, static_cast<u32>(static_cast<s32>(static_cast<s8>(m_bus->read8(m_regs[rs] + imm_se)))));
            }
            break;

        case 0x21: // LH
            if (!cache_isolated) {
                schedule_load(rt, static_cast<u32>(static_cast<s32>(static_cast<s16>(m_bus->read16(m_regs[rs] + imm_se)))));
            }
            break;

        case 0x22: { // LWL
            if (cache_isolated) break;
            u32 addr = m_regs[rs] + imm_se;
            u32 cur = (rt == m_load_reg) ? m_load_val : m_regs[rt];
            u32 mem = m_bus->read32(addr & ~3u);
            u32 shift = addr & 3u;
            u32 val = (shift == 0) ? ((cur & 0x00FFFFFFu) | (mem << 24)) :
                      (shift == 1) ? ((cur & 0x0000FFFFu) | (mem << 16)) :
                      (shift == 2) ? ((cur & 0x000000FFu) | (mem << 8)) : mem;
            schedule_load(rt, val);
            break;
        }

        case 0x23: // LW
            if (!cache_isolated) {
                schedule_load(rt, m_bus->read32(m_regs[rs] + imm_se));
            }
            break;

        case 0x24: // LBU
            if (!cache_isolated) {
                schedule_load(rt, static_cast<u32>(m_bus->read8(m_regs[rs] + imm_se)));
            }
            break;

        case 0x25: // LHU
            if (!cache_isolated) {
                schedule_load(rt, static_cast<u32>(m_bus->read16(m_regs[rs] + imm_se)));
            }
            break;

        case 0x26: { // LWR
            if (cache_isolated) break;
            u32 addr = m_regs[rs] + imm_se;
            u32 cur = (rt == m_load_reg) ? m_load_val : m_regs[rt];
            u32 mem = m_bus->read32(addr & ~3u);
            u32 shift = addr & 3u;
            u32 val = (shift == 0) ? mem :
                      (shift == 1) ? ((cur & 0xFF000000u) | (mem >> 8)) :
                      (shift == 2) ? ((cur & 0xFFFF0000u) | (mem >> 16)) :
                                     ((cur & 0xFFFFFF00u) | (mem >> 24));
            schedule_load(rt, val);
            break;
        }

        case 0x28: // SB
            if (!cache_isolated) {
                m_bus->write8(m_regs[rs] + imm_se, static_cast<u8>(m_regs[rt]));
            }
            break;

        case 0x29: // SH
            if (!cache_isolated) {
                m_bus->write16(m_regs[rs] + imm_se, static_cast<u16>(m_regs[rt]));
            }
            break;

        case 0x2A: { // SWL
            if (cache_isolated) break;
            u32 addr = m_regs[rs] + imm_se;
            u32 aligned = addr & ~3u;
            u32 mem = m_bus->read32(aligned);
            u32 reg = m_regs[rt];
            u32 shift = addr & 3u;
            u32 val = (shift == 0) ? ((mem & 0xFFFFFF00u) | (reg >> 24)) :
                      (shift == 1) ? ((mem & 0xFFFF0000u) | (reg >> 16)) :
                      (shift == 2) ? ((mem & 0xFF000000u) | (reg >> 8)) : reg;
            m_bus->write32(aligned, val);
            break;
        }

        case 0x2B: // SW
            if (!cache_isolated) {
                m_bus->write32(m_regs[rs] + imm_se, m_regs[rt]);
            }
            break;

        case 0x2E: { // SWR
            if (cache_isolated) break;
            u32 addr = m_regs[rs] + imm_se;
            u32 aligned = addr & ~3u;
            u32 mem = m_bus->read32(aligned);
            u32 reg = m_regs[rt];
            u32 shift = addr & 3u;
            u32 val = (shift == 0) ? reg :
                      (shift == 1) ? ((mem & 0x000000FFu) | (reg << 8)) :
                      (shift == 2) ? ((mem & 0x0000FFFFu) | (reg << 16)) :
                                     ((mem & 0x00FFFFFFu) | (reg << 24));
            m_bus->write32(aligned, val);
            break;
        }

        case 0x32: // LWC2
            if (!cache_isolated && m_gte) {
                m_gte->write_data(rt, m_bus->read32(m_regs[rs] + imm_se));
            }
            break;

        case 0x3A: // SWC2
            if (!cache_isolated && m_gte) {
                m_bus->write32(m_regs[rs] + imm_se, m_gte->read_data(rt));
            }
            break;

        default:
            m_unknown_opcodes++;
            raise_exception(10);
            break;
    }
}
