#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/types.h"
#include "../src/platform/mmu.h"
#include "../src/platform/framebuffer.h"
#include "../src/memory/bus.h"
#include "../src/gpu/ps1_gpu.h"
#include "../src/dma/ps1_dma.h"
#include "../src/irq/ps1_irq.h"
#include "../src/timers/ps1_timers.h"
#include "../src/cdrom/ps1_cdrom.h"
#include "../src/spu/ps1_spu.h"
#include "../src/mdec/ps1_mdec.h"
#include "../src/pad/ps1_pad.h"
#include "../src/pad/gpio_pad.h"
#include "../src/storage/sd_driver.h"
#include "../src/storage/fat32.h"
#include "../src/ui/menu.h"
#include "../src/gte/ps1_gte.h"
#include "../src/mips/mips_core.h"

static int g_failures = 0;

#define CHECK_EQ(actual, expected, msg) do { \
    u64 _a = static_cast<u64>(actual); \
    u64 _e = static_cast<u64>(expected); \
    if (_a != _e) { \
        std::printf("[FAIL] %s:%d (%s): got 0x%llx, expected 0x%llx\n", \
                    __FILE__, __LINE__, (msg), \
                    static_cast<unsigned long long>(_a), \
                    static_cast<unsigned long long>(_e)); \
        g_failures++; \
    } \
} while (0)

#define CHECK_TRUE(cond, msg) do { \
    if (!(cond)) { \
        std::printf("[FAIL] %s:%d (%s): condition false\n", __FILE__, __LINE__, (msg)); \
        g_failures++; \
    } \
} while (0)

struct TestMachine {
    PS1Bus bus;
    PS1GPU gpu;
    PS1::PS1DMA dma;
    PS1::PS1IRQ irq;
    PS1::PS1Timers timers;
    PS1::PS1CDROM cdrom;
    PS1::PS1SPU spu;
    PS1::PS1MDEC mdec;
    PS1::PS1Pad pad;
    PS1::PS1GTE gte;
    MIPSCore cpu;

    TestMachine() : cpu(&bus) {
        reset();
    }

    void reset() {
        bus.reset();
        gpu.reset();
        dma.reset();
        irq.reset();
        timers.reset();
        cdrom.reset();
        spu.reset();
        mdec.reset();
        pad.reset();
        gte.reset();
        bus.connect_gpu(&gpu);
        bus.connect_dma(&dma);
        bus.connect_irq(&irq);
        bus.connect_timers(&timers);
        bus.connect_cdrom(&cdrom);
        bus.connect_spu(&spu);
        bus.connect_mdec(&mdec);
        bus.connect_pad(&pad);
        cpu.connect_gte(&gte);
        cpu.reset();
    }

    void load_program(const std::vector<u32>& words) {
        std::vector<u8> bytes(words.size() * 4);
        for (size_t i = 0; i < words.size(); i++) {
            u32 w = words[i];
            bytes[i * 4 + 0] = static_cast<u8>(w & 0xFF);
            bytes[i * 4 + 1] = static_cast<u8>((w >> 8) & 0xFF);
            bytes[i * 4 + 2] = static_cast<u8>((w >> 16) & 0xFF);
            bytes[i * 4 + 3] = static_cast<u8>((w >> 24) & 0xFF);
        }
        bus.load_bios(bytes.data(), static_cast<u32>(bytes.size()));
    }
};

// MIPS Assembler helpers
constexpr u32 R_OP(u32 rs, u32 rt, u32 rd, u32 sh, u32 fn) {
    return (rs << 21) | (rt << 16) | (rd << 11) | (sh << 6) | fn;
}
constexpr u32 I_OP(u32 op, u32 rs, u32 rt, u16 imm) {
    return (op << 26) | (rs << 21) | (rt << 16) | imm;
}
constexpr u32 J_OP(u32 op, u32 addr) {
    return (op << 26) | ((addr >> 2) & 0x03FFFFFFu);
}

static void test_mips_alu_shifts_mult_div()
{
    TestMachine m;
    // Regs: r8=$t0, r9=$t1, r10=$t2, r11=$t3, r12=$t4, r13=$t5, r14=$t6, r15=$t7
    std::vector<u32> prog = {
        I_OP(0x09, 0, 8, 5),            // addiu $t0, $0, 5
        I_OP(0x09, 0, 9, 0xFFF0),       // addiu $t1, $0, -16
        R_OP(8, 9, 10, 0, 0x07),        // srav  $t2, $t1, $t0  -> -16 >> 5 = -1 (0xFFFFFFFF)
        I_OP(0x09, 0, 11, 20),          // addiu $t3, $0, 20
        R_OP(8, 11, 12, 0, 0x04),       // sllv  $t4, $t3, $t0  -> 20 << 5 = 640
        R_OP(8, 12, 13, 0, 0x06),       // srlv  $t5, $t4, $t0  -> 640 >> 5 = 20
        I_OP(0x0B, 11, 14, 0xFFFF),     // sltiu $t6, $t3, -1   -> 20 < 0xFFFFFFFF -> 1
        R_OP(9, 11, 0, 0, 0x18),        // mult  $t1, $t3       -> -16 * 20 = -320
        R_OP(0, 0, 15, 0, 0x12),        // mflo  $t7            -> -320 (0xFFFFFEC0)
        R_OP(0, 0, 16, 0, 0x10),        // mfhi  $s0            -> 0xFFFFFFFF
        // DIV by 0 (positive dividend 20 / 0 -> lo=-1, hi=20)
        R_OP(11, 0, 0, 0, 0x1A),        // div   $t3, $0
        R_OP(0, 0, 17, 0, 0x12),        // mflo  $s1
        R_OP(0, 0, 18, 0, 0x10),        // mfhi  $s2
        // Signed INT32_MIN / -1 -> lo=0x80000000, hi=0
        I_OP(0x0F, 0, 19, 0x8000),      // lui   $s3, 0x8000
        I_OP(0x09, 0, 20, 0xFFFF),      // addiu $s4, $0, -1
        R_OP(19, 20, 0, 0, 0x1A),       // div   $s3, $s4
        R_OP(0, 0, 21, 0, 0x12),        // mflo  $s5
        R_OP(0, 0, 22, 0, 0x10),        // mfhi  $s6
    };
    m.load_program(prog);
    m.cpu.run(static_cast<u32>(prog.size()));

    CHECK_EQ(m.cpu.get_reg(10), 0xFFFFFFFFu, "SRAV negative sign-extend");
    CHECK_EQ(m.cpu.get_reg(12), 640u, "SLLV");
    CHECK_EQ(m.cpu.get_reg(13), 20u, "SRLV");
    CHECK_EQ(m.cpu.get_reg(14), 1u, "SLTIU sign-extends immediate");
    CHECK_EQ(m.cpu.get_reg(15), static_cast<u32>(-320), "MULT LO");
    CHECK_EQ(m.cpu.get_reg(16), 0xFFFFFFFFu, "MULT HI");
    CHECK_EQ(m.cpu.get_reg(17), 0xFFFFFFFFu, "DIV by 0 LO");
    CHECK_EQ(m.cpu.get_reg(18), 20u, "DIV by 0 HI");
    CHECK_EQ(m.cpu.get_reg(21), 0x80000000u, "DIV INT_MIN/-1 LO");
    CHECK_EQ(m.cpu.get_reg(22), 0u, "DIV INT_MIN/-1 HI");
    CHECK_EQ(m.cpu.get_unknown_opcodes(), 0u, "ALU test no unknown opcodes");
}

static void test_mips_overflow_and_syscall_rfe()
{
    TestMachine m;
    // Place SYSCALL handler at RAM 0x80000080 (BEV=0): addiu $v0, $0, 0x42; mfc0 $k0, $14; nop; addiu $k0, $k0, 4; jr $k0; rfe
    m.bus.write32(0x80000080, I_OP(0x09, 0, 2, 0x0042));
    m.bus.write32(0x80000084, (0x10u << 26) | (0u << 21) | (26u << 16) | (14u << 11)); // mfc0 $k0, EPC
    m.bus.write32(0x80000088, 0); // nop (load delay)
    m.bus.write32(0x8000008C, I_OP(0x09, 26, 26, 4));    // addiu $k0, $k0, 4
    m.bus.write32(0x80000090, R_OP(26, 0, 0, 0, 0x08));  // jr $k0
    m.bus.write32(0x80000094, 0x42000010u);              // rfe

    std::vector<u32> prog = {
        I_OP(0x0F, 0, 8, 0x7FFF),       // lui   $t0, 0x7FFF
        I_OP(0x0D, 8, 8, 0xFFFF),       // ori   $t0, $t0, 0xFFFF (INT32_MAX)
        I_OP(0x09, 0, 9, 1),            // addiu $t1, $0, 1
        R_OP(8, 9, 10, 0, 0x21),        // addu  $t2, $t0, $t1 (MUST NOT trap -> 0x80000000)
        I_OP(0x09, 0, 11, 0x0001),      // set SR.IEc = 1
        (0x10u << 26) | (4u << 21) | (11u << 16) | (12u << 11), // mtc0 $t3, $12 (BEV=0, IEc=1)
        R_OP(8, 9, 12, 0, 0x20),        // add   $t4, $t0, $t1 (TRAPS! Overflow, $t4 stays 0, handler runs & skips)
        I_OP(0x09, 0, 13, 0x1234),      // addiu $t5, $0, 0x1234 (executed after return from exception!)
    };
    m.load_program(prog);
    m.cpu.run(25);

    CHECK_EQ(m.cpu.get_reg(10), 0x80000000u, "ADDU wraps without trapping");
    CHECK_EQ(m.cpu.get_reg(12), 0u, "ADD overflow does not write rd");
    CHECK_EQ(m.cpu.get_reg(2), 0x42u, "Exception handler ran at 0x80000080");
    CHECK_EQ((m.cpu.get_cop0(13) >> 2) & 0x1Fu, 12u, "Overflow exception code = 12");
    CHECK_EQ(m.cpu.get_reg(13), 0x1234u, "RFE returned cleanly to next instruction");
    CHECK_EQ(m.cpu.get_cop0(12) & 1u, 1u, "RFE restored IEc=1");
}

static void test_mips_branches_regimm()
{
    TestMachine m;
    std::vector<u32> prog = {
        // BGEZAL $0, +2 (0xBFC00000 -> delay slot 0xBFC00004, target 0xBFC0000C, $ra=0xBFC00008)
        I_OP(0x01, 0, 0x11, 2),         // 0x00: bgezal $0, +2
        I_OP(0x09, 0, 8, 11),           // 0x04: delay slot: $t0 = 11
        I_OP(0x09, 0, 8, 99),           // 0x08: skipped
        // BLTZAL negative (-1) with $ra($31) as source edge case!
        I_OP(0x09, 0, 9, 0xFFFF),       // 0x0C: $t1 = -1
        I_OP(0x06, 9, 0, 2),            // 0x10: blez $t1, +2 -> taken to 0x1C
        I_OP(0x09, 0, 10, 22),          // 0x14: delay slot: $t2 = 22
        I_OP(0x09, 0, 10, 99),          // 0x18: skipped
        I_OP(0x07, 9, 0, 2),            // 0x1C: bgtz $t1, +2 -> NOT taken
        I_OP(0x09, 0, 11, 33),          // 0x20: $t3 = 33
        I_OP(0x09, 0, 12, 44),          // 0x24: $t4 = 44 (executed!)
    };
    m.load_program(prog);
    m.cpu.run(8);

    CHECK_EQ(m.cpu.get_reg(31), 0xBFC00008u, "BGEZAL sets $ra to PC+8");
    CHECK_EQ(m.cpu.get_reg(8), 11u, "BGEZAL delay slot executed & target skipped 0x08");
    CHECK_EQ(m.cpu.get_reg(10), 22u, "BLEZ taken");
    CHECK_EQ(m.cpu.get_reg(11), 33u, "BGTZ not taken delay slot");
    CHECK_EQ(m.cpu.get_reg(12), 44u, "BGTZ fell through");
}

static void test_mips_load_delay_and_unaligned()
{
    TestMachine m;
    m.bus.write32(0x80002000, 0x44332211u);
    m.bus.write32(0x80002004, 0x88776655u);

    std::vector<u32> prog = {
        I_OP(0x0F, 0, 8, 0x8000),       // lui  $t0, 0x8000
        I_OP(0x09, 0, 9, 0x7777),       // $t1 = 0x7777
        I_OP(0x23, 8, 9, 0x2000),       // lw   $t1, 0x2000($t0)
        R_OP(9, 0, 10, 0, 0x21),        // addu $t2, $t1, $0  (load delay! STILL sees 0x7777!)
        R_OP(9, 0, 11, 0, 0x21),        // addu $t3, $t1, $0  (NOW sees 0x44332211!)
        // Cancellation test:
        I_OP(0x23, 8, 12, 0x2000),      // lw   $t4, 0x2000($t0)
        I_OP(0x09, 0, 12, 99),          // addiu $t4, $0, 99 (cancels LW to $t4)
        0,                              // nop
        // LWL/LWR reading 32-bit word at 0x80002001 -> expected 0x55443322
        I_OP(0x22, 8, 13, 0x2004),      // lwl $t5, 0x2004($t0)
        I_OP(0x26, 8, 13, 0x2001),      // lwr $t5, 0x2001($t0)
        0,                              // nop (commit LWR)
        // SWL/SWR storing 0xAABBCCDD at 0x80002011
        I_OP(0x0F, 0, 14, 0xAABB),      // lui $t6, 0xAABB
        I_OP(0x0D, 14, 14, 0xCCDD),     // ori $t6, $t6, 0xCCDD
        I_OP(0x2A, 8, 14, 0x2014),      // swl $t6, 0x2014($t0)
        I_OP(0x2E, 8, 14, 0x2011),      // swr $t6, 0x2011($t0)
    };
    m.load_program(prog);
    m.cpu.run(static_cast<u32>(prog.size()));

    CHECK_EQ(m.cpu.get_reg(10), 0x7777u, "Load delay slot preserves old value");
    CHECK_EQ(m.cpu.get_reg(11), 0x44332211u, "Load visible 1 cycle later");
    CHECK_EQ(m.cpu.get_reg(12), 99u, "Immediate write cancels pending load");
    CHECK_EQ(m.cpu.get_reg(13), 0x55443322u, "LWL+LWR unaligned load");
    CHECK_EQ(m.bus.read8(0x80002011), 0xDDu, "SWL+SWR byte 0");
    CHECK_EQ(m.bus.read8(0x80002012), 0xCCu, "SWL+SWR byte 1");
    CHECK_EQ(m.bus.read8(0x80002013), 0xBBu, "SWL+SWR byte 2");
    CHECK_EQ(m.bus.read8(0x80002014), 0xAAu, "SWL+SWR byte 3");
}

static void test_cop0_isc_and_irq()
{
    TestMachine m;
    m.bus.write32(0x80000100, 0xCAFEBABEu);
    m.bus.write32(0x80000080, I_OP(0x09, 0, 2, 0x55)); // IRQ handler sets $v0=0x55
    m.bus.write32(0x80000084, 0x03400008u);            // jr $k0
    m.bus.write32(0x80000088, 0x42000010u);            // rfe

    std::vector<u32> prog = {
        I_OP(0x0F, 0, 8, 0x0001),       // $t0 = 1 << 16 (IsC = 1)
        (0x10u << 26) | (4u << 21) | (8u << 16) | (12u << 11), // mtc0 $t0, $12
        I_OP(0x0F, 0, 9, 0x8000),       // $t1 = 0x80000000
        I_OP(0x2B, 9, 0, 0x0100),       // sw $zero, 0x100($t1) -> MUST BE IGNORED because IsC=1
        // Now clear IsC and enable IRQ2 + IEc (SR = 0x0401)
        I_OP(0x09, 0, 8, 0x0401),
        (0x10u << 26) | (4u << 21) | (8u << 16) | (12u << 11), // mtc0 $t0, $12
        I_OP(0x09, 0, 26, 0x8000),      // dummy
    };
    m.load_program(prog);
    m.cpu.run(static_cast<u32>(prog.size()));

    CHECK_EQ(m.bus.read32(0x80000100), 0xCAFEBABEu, "COP0 IsC prevents RAM corruption");

    // Enable VBLANK IRQ in I_MASK and trigger VBLANK
    m.bus.write16(0x1F801074, 0x0001u);
    m.irq.trigger(PS1::IRQ_VBLANK);
    m.bus.write32(0x80000084, I_OP(0x09, 0, 3, 0x77)); // update handler to avoid infinite IRQ re-entry without I_STAT ack
    m.bus.write32(0x80000088, I_OP(0x0F, 0, 26, 0xBFC0));
    m.cpu.step();

    CHECK_EQ((m.cpu.get_cop0(13) >> 2) & 0x1Fu, 0u, "Hardware IRQ took exception code 0");
    CHECK_EQ(m.cpu.get_pc(), 0x80000080u, "CPU vectored to 0x80000080 on IRQ");
}

static void test_bus_dma_spu_and_gpu()
{
    TestMachine m;

    // 1. RAM mirroring & Expansion 1
    m.bus.write32(0x00000120, 0x12345678u);
    CHECK_EQ(m.bus.read32(0x00200120), 0x12345678u, "RAM 2MB mirror");
    CHECK_EQ(m.bus.read32(0x80000120), 0x12345678u, "KSEG0 mirror");
    CHECK_EQ(m.bus.read32(0xA0000120), 0x12345678u, "KSEG1 mirror");
    CHECK_EQ(m.bus.read8(0x1F000000), 0xFFu, "Expansion 1 reads 0xFF");

    // 2. SPUCNT -> SPUSTAT echo
    m.bus.write16(0x1F801DAA, 0xC035u);
    CHECK_EQ(m.bus.read16(0x1F801DAE) & 0x3Fu, 0x35u, "SPUSTAT echoes SPUCNT bits 0..5");

    // 3. DMA6 OTC (enable DMA2 & DMA6 in DPCR first, per PS1 hardware spec)
    m.bus.write32(0x1F8010F0, 0x0F654B21u);
    m.bus.write32(0x1F8010E0, 0x00001010u); // base
    m.bus.write32(0x1F8010E4, 4u);          // count = 4
    m.bus.write32(0x1F8010E8, 0x11000002u); // trigger
    CHECK_EQ(m.bus.read32(0x00001010), 0x0000100Cu, "OTC entry 0");
    CHECK_EQ(m.bus.read32(0x0000100C), 0x00001008u, "OTC entry 1");
    CHECK_EQ(m.bus.read32(0x00001004), 0x00FFFFFFu, "OTC terminator");

    // 4. DMA DICR W1C
    m.bus.write32(0x1F8010F4, 0x00FF0000u); // Enable master + all channel IRQs
    m.bus.write32(0x1F8010E0, 0x00001020u);
    m.bus.write32(0x1F8010E4, 2u);
    m.bus.write32(0x1F8010E8, 0x11000002u);
    CHECK_TRUE((m.bus.read32(0x1F8010F4) & (1u << 31)) != 0, "DICR bit 31 active after DMA6 IRQ");
    m.bus.write8(0x1F8010F7, 1u << 6); // Clear channel 6 flag
    CHECK_TRUE((m.bus.read32(0x1F8010F4) & (1u << 31)) == 0, "DICR bit 31 cleared via W1C");

    // 5. GPU CPU->VRAM (0xA0) odd pixels + VRAM->CPU (0xC0) readback
    m.gpu.write_gp0(0xA0000000u);
    m.gpu.write_gp0(0x00100010u); // dst (16, 16)
    m.gpu.write_gp0(0x00010003u); // w=3, h=1 (3 pixels = 2 words!)
    m.gpu.write_gp0(0x22221111u);
    m.gpu.write_gp0(0x99993333u); // 0x9999 must NOT be written at (19,16)
    CHECK_EQ(m.gpu.get_vram()[16 * 1024 + 16], 0x1111u, "CPU->VRAM pixel 0");
    CHECK_EQ(m.gpu.get_vram()[16 * 1024 + 17], 0x2222u, "CPU->VRAM pixel 1");
    CHECK_EQ(m.gpu.get_vram()[16 * 1024 + 18], 0x3333u, "CPU->VRAM pixel 2");
    CHECK_EQ(m.gpu.get_vram()[16 * 1024 + 19], 0x0000u, "CPU->VRAM odd pixel guard");

    // 6. GPU DMA Linked List drawing flat triangle
    m.bus.write32(0x00003000, (4u << 24) | 0x00FFFFFFu); // 4 words, end
    m.bus.write32(0x00003004, 0x200000F8u);              // Red flat tri (r=0xF8)
    m.bus.write32(0x00003008, (20u << 16) | 20u);        // (20, 20)
    m.bus.write32(0x0000300C, (20u << 16) | 40u);        // (40, 20)
    m.bus.write32(0x00003010, (40u << 16) | 20u);        // (20, 40)
    m.bus.write32(0x1F8010A0, 0x00003000u);
    m.bus.write32(0x1F8010A4, 0u);
    m.bus.write32(0x1F8010A8, 0x01000401u);              // Linked list from RAM, start
    CHECK_EQ(m.gpu.get_vram()[22 * 1024 + 22] & 0x1Fu, 31u, "DMA Linked List rendered Red triangle");

    // 7. GPU Monochrome rect (0x60) & VRAM->CPU readback (0xC0)
    m.gpu.write_gp0(0x6000F800u); // Green (g=0xF8 -> 31 << 5 = 0x03E0)
    m.gpu.write_gp0((50u << 16) | 50u);
    m.gpu.write_gp0((2u << 16) | 2u);
    m.gpu.write_gp0(0xC0000000u);
    m.gpu.write_gp0((50u << 16) | 50u);
    m.gpu.write_gp0((2u << 16) | 2u);
    CHECK_EQ(m.gpu.read_gpuread(), 0x03E003E0u, "VRAM->CPU readback matches rendered rect");

    // 8. DMA2 empty linked list starting directly at 0x00FFFFFF must not touch GPU
    u64 prev_gp0 = m.gpu.get_gp0_count();
    m.bus.write32(0x1F8010A0, 0x00FFFFFFu);
    m.bus.write32(0x1F8010A4, 0u);
    m.bus.write32(0x1F8010A8, 0x01000401u);
    CHECK_EQ(m.gpu.get_gp0_count(), prev_gp0, "DMA Linked List 0x00FFFFFF MADR terminates immediately");
}

static void test_gte_near_camera_rtps()
{
    TestMachine m;
    // Near-camera vertex where h / sz3 >= 1.0 (h=1000, sz3=512 -> tests 64-bit UNR multiply)
    m.gte.write_control(24, 0);    // OFX = 0
    m.gte.write_control(25, 0);    // OFY = 0
    m.gte.write_control(26, 1000); // H = 1000
    m.gte.write_control(7, 512);   // TRZ = 512
    m.gte.write_data(0, (static_cast<u32>(16) << 16) | 32u); // VXY0 = (32, 16)
    m.gte.write_data(1, 0);        // VZ0 = 0
    m.gte.execute_command(0x00180001u);   // RTPS (sf=1)
    u32 sxy2 = m.gte.read_data(14);
    s16 sx = static_cast<s16>(sxy2 & 0xFFFFu);
    s16 sy = static_cast<s16>(sxy2 >> 16);
    // Expected: sx ≈ 32 * (1000/512) = 62, sy ≈ 16 * (1000/512) = 31 (would corrupt without u64)
    CHECK_TRUE(sx >= 61 && sx <= 63, "GTE RTPS near-camera SX accuracy");
    CHECK_TRUE(sy >= 30 && sy <= 32, "GTE RTPS near-camera SY accuracy");
}

static void test_mmu_l1_page_table()
{
    std::vector<u32> table(4096, 0);
    mmu_build_l1_table(table.data());

    // 0x00000000..0x37FFFFFF (sections 0..895): Normal WB-WA RAM
    CHECK_EQ(table[0],    0x00000000u | MMU_SECT_NORMAL_WBWA, "MMU section 0 WB-WA");
    CHECK_EQ(table[895],  (895u << 20) | MMU_SECT_NORMAL_WBWA, "MMU section 895 WB-WA");
    // 0x38000000..0x3EFFFFFF (sections 896..1007): GPU / Framebuffer NC
    CHECK_EQ(table[896],  (896u << 20) | MMU_SECT_NORMAL_NC,   "MMU section 896 NC");
    CHECK_EQ(table[1007], (1007u << 20) | MMU_SECT_NORMAL_NC,  "MMU section 1007 NC");
    // 0x3F000000..0x400FFFFF (sections 1008..1024): BCM2837 + ARM Local Device MMIO
    CHECK_EQ(table[1008], (1008u << 20) | MMU_SECT_DEVICE,     "MMU section 1008 Device");
    CHECK_EQ(table[1024], (1024u << 20) | MMU_SECT_DEVICE,     "MMU section 1024 Device");
    // 0x40100000..0xFFFFFFFF (sections 1025..4095): Unmapped Fault
    CHECK_EQ(table[1025], MMU_SECT_FAULT, "MMU section 1025 Fault");
    CHECK_EQ(table[4095], MMU_SECT_FAULT, "MMU section 4095 Fault");

    // Re-marking a 4MB slice at 0x30000000..0x303FFFFF to NC leaves neighbors untouched
    mmu_set_sections_in_table(table.data(), 0x30000000u, 0x00400000u, MMU_SECT_NORMAL_NC);
    CHECK_EQ(table[0x2FF], (0x2FFu << 20) | MMU_SECT_NORMAL_WBWA, "MMU lower neighbor preserved");
    CHECK_EQ(table[0x300], (0x300u << 20) | MMU_SECT_NORMAL_NC,   "MMU marked start NC");
    CHECK_EQ(table[0x303], (0x303u << 20) | MMU_SECT_NORMAL_NC,   "MMU marked end NC");
    CHECK_EQ(table[0x304], (0x304u << 20) | MMU_SECT_NORMAL_WBWA, "MMU upper neighbor preserved");
}

static void test_framebuffer_lut_and_vram_wrap()
{
    std::vector<u32> out_buf(SCREEN_720P_WIDTH * SCREEN_720P_HEIGHT, 0u);
    std::vector<u16> vram(VRAM_SIZE, 0u);

    Framebuffer720p fb;
    fb.init_for_buffer(out_buf.data(), SCREEN_720P_WIDTH * 4u);

    // Place BGR555 pixels at wrap boundaries relative to start=(1000, 500)
    vram[500u * VRAM_WIDTH + 1000u] = 0x001Fu; // Pure Red at (sx=0, sy=0)
    vram[500u * VRAM_WIDTH + 10u]   = 0x03E0u; // Pure Green wrapped X at (sx=34, sy=0)
    vram[12u  * VRAM_WIDTH + 1000u] = 0x7C00u; // Pure Blue wrapped Y at (sx=0, sy=24)

    // 320x240 3x path with scanlines
    fb.blit_ps1_frame(vram.data(), 1000u, 500u, 320u, 240u, true);
    CHECK_EQ(out_buf[0],                                       0xFF000000u, "Pillarbox border black");
    CHECK_EQ(out_buf[0u * SCREEN_720P_WIDTH + PILLARBOX_OFFSET_X], 0xFFF80000u, "320x240 Pure Red R/B order");
    CHECK_EQ(out_buf[2u * SCREEN_720P_WIDTH + PILLARBOX_OFFSET_X], 0xFFBA0000u, "320x240 Scanline darkened Red");
    CHECK_EQ(out_buf[0u * SCREEN_720P_WIDTH + PILLARBOX_OFFSET_X + 34u * 3u], 0xFF00F800u, "320x240 VRAM X wrap Green");
    CHECK_EQ(out_buf[24u * 3u * SCREEN_720P_WIDTH + PILLARBOX_OFFSET_X],     0xFF0000F8u, "320x240 VRAM Y wrap Blue");

    // 640x480 generic DDA path with VRAM X/Y wrap (sx=0,sy=24 maps to oy=36)
    fb.blit_ps1_frame(vram.data(), 1000u, 500u, 640u, 480u, true);
    CHECK_EQ(out_buf[0u  * SCREEN_720P_WIDTH + PILLARBOX_OFFSET_X], 0xFFF80000u, "640x480 Pure Red");
    CHECK_EQ(out_buf[36u * SCREEN_720P_WIDTH + PILLARBOX_OFFSET_X], 0xFF0000F8u, "640x480 VRAM Y wrap Blue");
}

static void test_bus_write_io8_rmw()
{
    TestMachine m;

    // Trigger IRQs on byte 0 (VBlank=bit0, CDROM=bit2) and byte 1 (DMA=bit3 -> check bit8=SIO)
    m.irq.trigger(PS1::IRQ_VBLANK);
    m.irq.trigger(PS1::IRQ_CDROM);
    m.irq.trigger(PS1::IRQ_TIMER0); // bit 4
    m.irq.trigger(PS1::IRQ_SIO);    // bit 8 (byte 1)

    // Byte write to I_STAT byte 1 (0x1F801071) with 0x00 clears bit 8 but must preserve bits 0,2,4
    m.bus.write8(0x1F801071u, 0x00u);
    CHECK_EQ(m.irq.read(0x00u), 0x15u, "write8 I_STAT byte 1 preserves byte 0 IRQs");

    // Byte writes to I_MASK (0x1F801074..0x1F801075)
    m.bus.write8(0x1F801074u, 0x15u);
    m.bus.write8(0x1F801075u, 0x03u);
    CHECK_EQ(m.irq.read(0x04u), 0x0315u, "write8 I_MASK RMW combines low & high bytes");

    // Byte writes to Timer 0 target (0x1F801108..0x1F801109)
    m.bus.write8(0x1F801108u, 0x34u);
    m.bus.write8(0x1F801109u, 0x12u);
    CHECK_EQ(m.timers.read(0x08u), 0x1234u, "write8 Timer0 target RMW sets 16-bit target");
}

static void test_dual_pad_and_gpio_packet_decode()
{
    PS1::PS1Pad pad1;
    PS1::PS1Pad pad2;

    // Valid Digital Pad packet (0x41): BTN_START (bit 3=0 -> 0xF7), BTN_CROSS (bit 14=0 -> 0xBF)
    const u8 dig_pkt[5] = {0xFFu, 0x41u, 0x5Au, 0xF7u, 0xBFu};
    CHECK_TRUE(Platform::GPIOPadDriver::decode_ps1_packet(dig_pkt, 5u, pad1), "Decode P1 Digital packet");
    CHECK_TRUE(pad1.is_connected(), "P1 connected");
    CHECK_TRUE(!pad1.is_analog(), "P1 digital mode");
    CHECK_TRUE(pad1.is_pressed(PS1::BTN_START), "P1 START pressed");
    CHECK_TRUE(pad1.is_pressed(PS1::BTN_CROSS), "P1 CROSS pressed");
    CHECK_TRUE(!pad1.is_pressed(PS1::BTN_UP), "P1 UP released");

    // Valid DualShock packet (0x73): BTN_UP (bit 4=0 -> 0xEF), BTN_CIRCLE (bit 13=0 -> 0xDF)
    const u8 ds_pkt[9] = {0xFFu, 0x73u, 0x5Au, 0xEFu, 0xDFu, 0x10u, 0xE0u, 0x20u, 0xD0u};
    CHECK_TRUE(Platform::GPIOPadDriver::decode_ps1_packet(ds_pkt, 9u, pad2), "Decode P2 DualShock packet");
    CHECK_TRUE(pad2.is_connected(), "P2 connected");
    CHECK_TRUE(pad2.is_analog(), "P2 analog mode");
    CHECK_TRUE(pad2.is_pressed(PS1::BTN_UP), "P2 UP pressed");
    CHECK_TRUE(pad2.is_pressed(PS1::BTN_CIRCLE), "P2 CIRCLE pressed");

    // Disconnected response resets state
    PS1::PS1Pad dead_pad;
    const u8 no_pkt[5] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
    CHECK_TRUE(!Platform::GPIOPadDriver::decode_ps1_packet(no_pkt, 5u, dead_pad), "Decode disconnected pad");
    CHECK_TRUE(!dead_pad.is_connected(), "Dead pad disconnected");
    CHECK_EQ(dead_pad.get_buttons(), 0xFFFFu, "Dead pad releases all buttons");

    // Verify PS1Bus dual-port routing & reset_transfer preservation
    TestMachine m;
    m.bus.connect_pad(0u, &pad1);
    m.bus.connect_pad(1u, &pad2);

    // Deselecting JOY_CTRL should NOT clear button state
    m.bus.write16(0x1F80104Au, 0x0000u);
    CHECK_TRUE(pad1.is_pressed(PS1::BTN_CROSS), "JOY_CTRL deselect preserves P1 buttons");

    // Poll Port 1 (bit 13 = 0, bit 1 = 1 -> 0x0003)
    m.bus.write16(0x1F80104Au, 0x0003u);
    m.bus.write8(0x1F801040u, 0x01u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xFFu, "P1 byte 0");
    m.bus.write8(0x1F801040u, 0x42u); CHECK_EQ(m.bus.read8(0x1F801040u), 0x41u, "P1 ID 0x41");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0x5Au, "P1 0x5A");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xF7u, "P1 buttons lo");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xBFu, "P1 buttons hi");

    // Poll Port 2 (bit 13 = 1, bit 1 = 1 -> 0x2003)
    m.bus.write16(0x1F80104Au, 0x0000u);
    m.bus.write16(0x1F80104Au, 0x2003u);
    m.bus.write8(0x1F801040u, 0x01u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xFFu, "P2 byte 0");
    m.bus.write8(0x1F801040u, 0x42u); CHECK_EQ(m.bus.read8(0x1F801040u), 0x73u, "P2 ID 0x73");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0x5Au, "P2 0x5A");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xEFu, "P2 buttons lo");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xDFu, "P2 buttons hi");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0x10u, "P2 rx");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xE0u, "P2 ry");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0x20u, "P2 lx");
    m.bus.write8(0x1F801040u, 0x00u); CHECK_EQ(m.bus.read8(0x1F801040u), 0xD0u, "P2 ly");
}

struct MockSDImage {
    std::vector<u8> sectors;

    explicit MockSDImage(u32 total_sectors) : sectors(total_sectors * 512u, 0u) {}

    static void wr16(u8* p, u16 v) { p[0] = static_cast<u8>(v & 0xFFu); p[1] = static_cast<u8>(v >> 8); }
    static void wr32(u8* p, u32 v) {
        p[0] = static_cast<u8>(v & 0xFFu); p[1] = static_cast<u8>((v >> 8) & 0xFFu);
        p[2] = static_cast<u8>((v >> 16) & 0xFFu); p[3] = static_cast<u8>((v >> 24) & 0xFFu);
    }

    static bool read_cb(u32 lba, u8* buf, void* ctx) {
        MockSDImage* self = static_cast<MockSDImage*>(ctx);
        if ((lba + 1u) * 512u > self->sectors.size()) return false;
        std::memcpy(buf, &self->sectors[lba * 512u], 512u);
        return true;
    }

    static bool write_cb(u32 lba, const u8* buf, void* ctx) {
        MockSDImage* self = static_cast<MockSDImage*>(ctx);
        if ((lba + 1u) * 512u > self->sectors.size()) return false;
        std::memcpy(&self->sectors[lba * 512u], buf, 512u);
        return true;
    }

    void write_dirent(u32 lba, u32 slot, const char sfn[11], u8 attr, u32 cluster, u32 size) {
        u8* e = &sectors[lba * 512u + slot * 32u];
        std::memcpy(e, sfn, 11u);
        e[11] = attr;
        wr16(&e[20], static_cast<u16>(cluster >> 16));
        wr16(&e[26], static_cast<u16>(cluster & 0xFFFFu));
        wr32(&e[28], size);
    }

    void write_lfn(u32 lba, u32 slot, u8 ord, u8 checksum, const char* part13) {
        static const u8 k_off[13] = {1u, 3u, 5u, 7u, 9u, 14u, 16u, 18u, 20u, 22u, 24u, 28u, 30u};
        u8* e = &sectors[lba * 512u + slot * 32u];
        std::memset(e, 0, 32u);
        e[0] = ord;
        e[11] = 0x0Fu;
        e[13] = checksum;
        bool ended = false;
        for (u32 i = 0; i < 13u; ++i) {
            u16 val = 0xFFFFu;
            if (!ended) {
                char c = part13[i];
                val = static_cast<u16>(static_cast<u8>(c));
                if (c == '\0') ended = true;
            }
            wr16(&e[k_off[i]], val);
        }
    }

    static u8 sfn_sum(const char sfn[11]) {
        u8 sum = 0;
        for (u32 i = 0; i < 11u; ++i) {
            sum = static_cast<u8>(((sum & 1u) ? 0x80u : 0u) + (sum >> 1) + static_cast<u8>(sfn[i]));
        }
        return sum;
    }
};

static void build_test_fat32_disk(MockSDImage& disk)
{
    constexpr u32 kPartLba = 2048u;
    constexpr u32 kResSecs = 32u;
    constexpr u32 kFatSecs = 16u;
    constexpr u32 kFatLba  = kPartLba + kResSecs;           // 2080
    constexpr u32 kDataLba = kFatLba + 2u * kFatSecs;       // 2112
    constexpr u32 kSpc     = 4u;                            // 2048 B / cluster

    auto cl_lba = [&](u32 c) { return kDataLba + (c - 2u) * kSpc; };

    // MBR at LBA 0
    u8* mbr = &disk.sectors[0];
    mbr[446 + 4] = 0x0Cu;
    MockSDImage::wr32(&mbr[446 + 8], kPartLba);
    MockSDImage::wr32(&mbr[446 + 12], 2048u);
    MockSDImage::wr16(&mbr[510], 0xAA55u);

    // VBR at kPartLba
    u8* vbr = &disk.sectors[kPartLba * 512u];
    MockSDImage::wr16(&vbr[11], 512u);
    vbr[13] = static_cast<u8>(kSpc);
    MockSDImage::wr16(&vbr[14], kResSecs);
    vbr[16] = 2u;
    MockSDImage::wr16(&vbr[17], 0u);
    MockSDImage::wr32(&vbr[32], 2048u);
    MockSDImage::wr32(&vbr[36], kFatSecs);
    MockSDImage::wr32(&vbr[44], 2u); // root cluster = 2
    std::memcpy(&vbr[82], "FAT32   ", 8u);
    MockSDImage::wr16(&vbr[510], 0xAA55u);

    // FAT table at kFatLba
    u8* fat = &disk.sectors[kFatLba * 512u];
    MockSDImage::wr32(&fat[0 * 4u], 0x0FFFFFF8u);
    MockSDImage::wr32(&fat[1 * 4u], 0x0FFFFFFFu);
    MockSDImage::wr32(&fat[2 * 4u], 0x0FFFFFFFu); // root dir
    MockSDImage::wr32(&fat[3 * 4u], 0x0FFFFFFFu); // games dir
    MockSDImage::wr32(&fat[4 * 4u], 0x0FFFFFFFu); // memcard dir
    MockSDImage::wr32(&fat[5 * 4u], 6u);          // Crash Bandicoot cluster 5 -> 6
    MockSDImage::wr32(&fat[6 * 4u], 0x0FFFFFFFu); // EOC
    MockSDImage::wr32(&fat[7 * 4u], 0x0FFFFFFFu); // TEKKEN3.ISO
    MockSDImage::wr32(&fat[8 * 4u], 0x0FFFFFFFu); // memcard1.mcr
    MockSDImage::wr32(&fat[9 * 4u], 0x0FFFFFFFu); // NOTES.TXT

    // Root dir (cluster 2): GAMES, MEMCARD
    disk.write_dirent(cl_lba(2u), 0u, "GAMES      ", 0x10u, 3u, 0u);
    disk.write_dirent(cl_lba(2u), 1u, "MEMCARD    ", 0x10u, 4u, 0u);

    // Games dir (cluster 3): LFN "Crash Bandicoot (USA).bin", deleted entry, TEKKEN3.ISO, NOTES.TXT
    const char crash_sfn[11] = {'C','R','A','S','H','B','~','1','B','I','N'};
    u8 crash_sum = MockSDImage::sfn_sum(crash_sfn);
    disk.write_lfn(cl_lba(3u), 0u, 0x42u, crash_sum, "ot (USA).bin");
    disk.write_lfn(cl_lba(3u), 1u, 0x01u, crash_sum, "Crash Bandico");
    disk.write_dirent(cl_lba(3u), 2u, crash_sfn, 0x20u, 5u, 2500u);
    disk.sectors[cl_lba(3u) * 512u + 3u * 32u] = 0xE5u; // deleted entry
    disk.write_dirent(cl_lba(3u), 4u, "TEKKEN3 ISO", 0x20u, 7u, 600u);
    disk.write_dirent(cl_lba(3u), 5u, "NOTES   TXT", 0x20u, 9u, 16u);

    // Memcard dir (cluster 4): memcard1.mcr
    disk.write_dirent(cl_lba(4u), 0u, "MEMCARD1MCR", 0x20u, 8u, 1024u);

    // Populate Crash Bandicoot bytes across cluster 5 (0..2047) and cluster 6 (2048..2499)
    for (u32 i = 0; i < 2048u; ++i) {
        disk.sectors[cl_lba(5u) * 512u + i] = static_cast<u8>((i * 37u + 11u) & 0xFFu);
    }
    for (u32 i = 0; i < 452u; ++i) {
        disk.sectors[cl_lba(6u) * 512u + i] = static_cast<u8>(((2048u + i) * 37u + 11u) & 0xFFu);
    }
    for (u32 i = 0; i < 600u; ++i) {
        disk.sectors[cl_lba(7u) * 512u + i] = static_cast<u8>((i ^ 0xA5u) & 0xFFu);
    }
}

static void test_fat32_mount_lfn_list_read_write()
{
    MockSDImage disk(4096u);
    build_test_fat32_disk(disk);

    Platform::SDDriver::set_mock_backend(MockSDImage::read_cb, MockSDImage::write_cb, &disk);
    CHECK_TRUE(Platform::FAT32Reader::mount(), "FAT32 mount succeeds with MBR+VBR");

    Platform::FAT32FileInfo list[8] = {};
    u32 count = Platform::FAT32Reader::list_directory("games", list, 8u);
    CHECK_EQ(count, 3u, "FAT32 list_directory returns 3 active entries in /games");

    Platform::FAT32FileInfo crash = {};
    CHECK_TRUE(Platform::FAT32Reader::find_file("/games/crash bandicoot (usa).bin", crash),
               "FAT32 find LFN file case-insensitively");
    CHECK_EQ(crash.file_size, 2500u, "LFN file size");

    u8 rx[600] = {};
    CHECK_TRUE(Platform::FAT32Reader::read_file_chunk(crash, 1900u, rx, 600u),
               "Cross-cluster read_file_chunk succeeds");
    for (u32 i = 0; i < 600u; ++i) {
        u8 expected = static_cast<u8>(((1900u + i) * 37u + 11u) & 0xFFu);
        if (rx[i] != expected) {
            CHECK_EQ(rx[i], expected, "Cross-cluster byte mismatch");
            break;
        }
    }

    Platform::FAT32FileInfo tekken = {};
    CHECK_TRUE(Platform::FAT32Reader::find_file("games/TEKKEN3.ISO", tekken), "Find 8.3 ISO file");
    CHECK_EQ(tekken.file_size, 600u, "8.3 ISO size");

    Platform::FAT32FileInfo mc = {};
    CHECK_TRUE(Platform::FAT32Reader::find_file("memcard/memcard1.mcr", mc), "Find memcard1.mcr");

    u8 patch[512];
    for (u32 i = 0; i < 512u; ++i) {
        patch[i] = static_cast<u8>((i ^ 0x5Cu) & 0xFFu);
    }
    CHECK_TRUE(Platform::FAT32Reader::write_file_chunk(mc, 256u, patch, 512u),
               "Partial-sector spanning write_file_chunk succeeds");

    u8 mc_read[1024] = {};
    CHECK_TRUE(Platform::FAT32Reader::read_file_chunk(mc, 0u, mc_read, 1024u), "Read back memcard");
    CHECK_EQ(mc_read[255], 0u, "Byte before memcard patch untouched");
    CHECK_EQ(mc_read[256], static_cast<u8>(0u ^ 0x5Cu), "First memcard patched byte");
    CHECK_EQ(mc_read[767], static_cast<u8>(511u ^ 0x5Cu), "Last memcard patched byte");
    CHECK_EQ(mc_read[768], 0u, "Byte after memcard patch untouched");

    Platform::FAT32Reader::unmount();
    Platform::SDDriver::clear_mock_backend();
}

static void test_game_menu_scan_input_and_render()
{
    MockSDImage disk(4096u);
    build_test_fat32_disk(disk);

    Platform::SDDriver::set_mock_backend(MockSDImage::read_cb, MockSDImage::write_cb, &disk);
    CHECK_TRUE(Platform::FAT32Reader::mount(), "Mount FAT32 for GameMenu test");

    UI::GameMenu::init();
    CHECK_TRUE(UI::GameMenu::has_games(), "GameMenu sees games on SD");
    CHECK_EQ(UI::GameMenu::get_item_count(), 3u, "Menu has BIOS + 2 filtered games (excludes NOTES.TXT)");

    PS1::PS1Pad pad;
    int sel = 0;
    bool launched = false;

    // Frame 1: hold BTN_DOWN -> moves 0 -> 1
    pad.set_button(PS1::BTN_DOWN, true);
    UI::GameMenu::handle_input(pad, sel, launched);
    CHECK_EQ(sel, 1, "Menu selection advances to 1");
    CHECK_TRUE(!launched, "Not launched yet");

    // Frame 2: keep holding BTN_DOWN -> edge-triggered must NOT advance again
    UI::GameMenu::handle_input(pad, sel, launched);
    CHECK_EQ(sel, 1, "Held BTN_DOWN does not repeat immediately");

    // Release DOWN, then press DOWN again -> advances 1 -> 2
    pad.set_button(PS1::BTN_DOWN, false);
    UI::GameMenu::handle_input(pad, sel, launched);
    pad.set_button(PS1::BTN_DOWN, true);
    UI::GameMenu::handle_input(pad, sel, launched);
    CHECK_EQ(sel, 2, "Second press advances selection to 2");

    // Press CROSS -> launches selected game
    pad.set_button(PS1::BTN_CROSS, true);
    UI::GameMenu::handle_input(pad, sel, launched);
    CHECK_TRUE(launched, "BTN_CROSS launches selected menu item");
    const UI::MenuItem* item = UI::GameMenu::get_item(2u);
    CHECK_TRUE(item != nullptr && std::strcmp(item->title, "TEKKEN3.ISO") == 0, "Selected title is TEKKEN3.ISO");

    // Render to 720p buffer and verify non-background UI colors drawn cleanly
    std::vector<u32> fb_mem(SCREEN_720P_WIDTH * SCREEN_720P_HEIGHT, 0u);
    Framebuffer720p fb;
    fb.init_for_buffer(fb_mem.data(), SCREEN_720P_WIDTH * 4u);
    UI::GameMenu::render(fb, sel);

    bool saw_divider = false;
    bool saw_highlight = false;
    bool saw_text = false;
    for (u32 px : fb_mem) {
        if (px == 0xFF3B82F6u) saw_divider = true;
        if (px == 0xFF2563EBu) saw_highlight = true;
        if (px == 0xFFFFFFFFu) saw_text = true;
    }
    CHECK_TRUE(saw_divider && saw_highlight && saw_text, "GameMenu rendered divider, highlight, and font text");

    Platform::FAT32Reader::unmount();
    Platform::SDDriver::clear_mock_backend();
}

static void test_bugfix_regressions_core()
{
    // 1. MIPS reset sets BEV=1 (bit 22) in COP0 SR
    TestMachine m;
    CHECK_EQ(m.cpu.get_cop0(12), 0x00400000u, "MIPS reset sets COP0 SR.BEV=1");

    // 2. GTE DPCS sf=0 must shift fc_diff by 12 (not by shift=0)
    m.gte.reset();
    m.gte.write_data(6, 0x00102030u);    // RGBC: R=0x30, G=0x20, B=0x10
    m.gte.write_data(8, 0x0800);         // IR0 = 0x0800 (0.5)
    m.gte.write_control(21, 0x0100);     // RFC = 0x100
    m.gte.write_control(22, 0x0100);     // GFC = 0x100
    m.gte.write_control(23, 0x0100);     // BFC = 0x100
    m.gte.execute_command(0x10u);        // DPCS with sf=0
    // col_r = 0x30<<4 = 0x300; fc_diff>>12 = 0x100 - 0x300 = -0x200; mac1 = (0x300<<12) + 0x800*(-0x200) = 0x200000
    CHECK_EQ(static_cast<u32>(m.gte.read_data(25)), 0x00200000u, "GTE DPCS sf=0 MAC1 uses >>12 for fc_diff");

    // 3. GPU GP0(1Fh) triggers IRQ_GPU & GP1(00h) preserves VRAM while disabling display
    m.gpu.write_gp0(0x020000FFu);
    m.gpu.write_gp0(0x00000000u);
    m.gpu.write_gp0(0x00040010u);
    CHECK_EQ(m.gpu.get_vram()[0], 31u, "GPU FillRect before GP1(00h)");
    m.gpu.write_gp0(0x1F000000u);
    CHECK_TRUE((m.irq.read(0x00u) & PS1::IRQ_GPU) != 0u, "GP0(1Fh) triggers IRQ_GPU");
    m.gpu.write_gp1(0x00000000u);
    CHECK_TRUE(m.gpu.is_display_disabled(), "GP1(00h) sets display disabled bit");
    CHECK_EQ(m.gpu.get_vram()[0], 31u, "GP1(00h) preserves VRAM contents");

    // 4. GPU overlapping VRAM-to-VRAM copy downward does not corrupt pixels
    m.gpu.reset();
    for (u32 y = 0; y < 4u; ++y) {
        m.gpu.write_gp0(0xA0000000u);
        m.gpu.write_gp0((y << 16) | 0u);
        m.gpu.write_gp0((1u << 16) | 2u);
        m.gpu.write_gp0(static_cast<u32>(0x1000u + y) | (static_cast<u32>(0x2000u + y) << 16));
    }
    m.gpu.write_gp0(0x80000000u);
    m.gpu.write_gp0(0x00000000u); // src (0,0)
    m.gpu.write_gp0(0x00020000u); // dst (0,2) overlapping rows 2..3
    m.gpu.write_gp0(0x00040002u); // w=2, h=4
    CHECK_EQ(m.gpu.get_vram()[2u * VRAM_WIDTH + 0u], 0x1000u, "Overlap copy row 2 matches original row 0");
    CHECK_EQ(m.gpu.get_vram()[5u * VRAM_WIDTH + 1u], 0x2003u, "Overlap copy row 5 matches original row 3");

    // 5. Framebuffer 24-bit decode & display-disabled blanking
    std::vector<u32> out_buf(SCREEN_720P_WIDTH * SCREEN_720P_HEIGHT, 0u);
    std::vector<u16> vram24(VRAM_SIZE, 0u);
    u8* vram_b = reinterpret_cast<u8*>(vram24.data());
    vram_b[0] = 0xAAu; vram_b[1] = 0x55u; vram_b[2] = 0x12u; // RGB888 at (0,0)
    Framebuffer720p fb;
    fb.init_for_buffer(out_buf.data(), SCREEN_720P_WIDTH * 4u);
    fb.blit_ps1_frame(vram24.data(), 0u, 0u, 320u, 240u, false, false, true);
    CHECK_EQ(out_buf[PILLARBOX_OFFSET_X], 0xFFAA5512u, "Framebuffer 24-bit mode RGB888 decode");
    fb.blit_ps1_frame(vram24.data(), 0u, 0u, 320u, 240u, false, true, true);
    CHECK_EQ(out_buf[PILLARBOX_OFFSET_X], 0xFF000000u, "Framebuffer display_disabled outputs black");

    // 6. Timer target==0 IRQ & bit 10 update
    m.timers.reset();
    m.irq.reset();
    m.timers.write(0x08u, 0u, m.irq);     // Target = 0
    m.timers.write(0x04u, 0x0018u, m.irq);// Reset on target + IRQ on target
    m.timers.step_cycles(1u, m.irq);
    CHECK_TRUE((m.irq.read(0x00u) & PS1::IRQ_TIMER0) != 0u, "Timer target=0 fires IRQ");
    CHECK_TRUE((m.timers.read(0x04u) & (1u << 10)) == 0u, "Timer pulse IRQ clears bit 10");

    // 7. GameMenu CUE+BIN deduplication keeps .cue only
    MockSDImage disk(4096u);
    build_test_fat32_disk(disk);
    constexpr u32 kDataLba = 2048u + 32u + 2u * 16u;
    auto cl_lba = [&](u32 c) { return kDataLba + (c - 2u) * 4u; };
    const char cue_sfn[11] = {'C','R','A','S','H','B','~','1','C','U','E'};
    u8 cue_sum = MockSDImage::sfn_sum(cue_sfn);
    disk.write_lfn(cl_lba(3u), 6u, 0x42u, cue_sum, "ot (USA).cue");
    disk.write_lfn(cl_lba(3u), 7u, 0x01u, cue_sum, "Crash Bandico");
    disk.write_dirent(cl_lba(3u), 8u, cue_sfn, 0x20u, 10u, 64u);
    const char cue_txt[] = "FILE \"Crash Bandicoot (USA).bin\" BINARY\n";
    std::memcpy(&disk.sectors[cl_lba(10u) * 512u], cue_txt, sizeof(cue_txt) - 1u);
    disk.sectors[(2048u + 32u) * 512u + 10u * 4u + 0u] = 0xFFu;
    disk.sectors[(2048u + 32u) * 512u + 10u * 4u + 1u] = 0xFFu;
    disk.sectors[(2048u + 32u) * 512u + 10u * 4u + 2u] = 0xFFu;
    disk.sectors[(2048u + 32u) * 512u + 10u * 4u + 3u] = 0x0Fu;

    Platform::SDDriver::set_mock_backend(MockSDImage::read_cb, MockSDImage::write_cb, &disk);
    CHECK_TRUE(Platform::FAT32Reader::mount(), "Mount FAT32 for CUE dedup regression");
    UI::GameMenu::init();
    CHECK_EQ(UI::GameMenu::get_item_count(), 3u, "GameMenu deduplicates Crash .bin when .cue is present");
    CHECK_TRUE(UI::GameMenu::get_item(2u) != nullptr &&
               std::strcmp(UI::GameMenu::get_item(2u)->title, "Crash Bandicoot (USA).cue") == 0,
               "GameMenu retains .cue entry instead of .bin");
    Platform::FAT32Reader::unmount();
    Platform::SDDriver::clear_mock_backend();
}

int main()
{
    test_mips_alu_shifts_mult_div();
    test_mips_overflow_and_syscall_rfe();
    test_mips_branches_regimm();
    test_mips_load_delay_and_unaligned();
    test_cop0_isc_and_irq();
    test_bus_dma_spu_and_gpu();
    test_gte_near_camera_rtps();
    test_mmu_l1_page_table();
    test_framebuffer_lut_and_vram_wrap();
    test_bus_write_io8_rmw();
    test_dual_pad_and_gpio_packet_decode();
    test_fat32_mount_lfn_list_read_write();
    test_game_menu_scan_input_and_render();
    test_bugfix_regressions_core();

    if (g_failures == 0) {
        std::printf("[PASS] All PS1 core unit tests passed cleanly.\n");
        return 0;
    }
    std::printf("[FAIL] %d assertion(s) failed.\n", g_failures);
    return 1;
}
