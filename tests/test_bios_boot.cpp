#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../src/types.h"
#include "../src/memory/bus.h"
#include "../src/gpu/ps1_gpu.h"
#include "../src/dma/ps1_dma.h"
#include "../src/irq/ps1_irq.h"
#include "../src/timers/ps1_timers.h"
#include "../src/cdrom/ps1_cdrom.h"
#include "../src/spu/ps1_spu.h"
#include "../src/mdec/ps1_mdec.h"
#include "../src/pad/ps1_pad.h"
#include "../src/gte/ps1_gte.h"
#include "../src/mips/mips_core.h"

static void dump_ppm(const char* path, const u16* vram, u32 start_x, u32 start_y, u32 w, u32 h)
{
    FILE* f = std::fopen(path, "wb");
    if (!f) {
        std::printf("[WARN] Failed to open %s for writing\n", path);
        return;
    }
    std::fprintf(f, "P6\n%u %u\n255\n", w, h);
    std::vector<u8> row(w * 3);
    for (u32 y = 0; y < h; y++) {
        u32 vy = (start_y + y) & 511u;
        for (u32 x = 0; x < w; x++) {
            u32 vx = (start_x + x) & 1023u;
            u16 c = vram[vy * 1024u + vx];
            row[x * 3 + 0] = static_cast<u8>((c & 0x1Fu) << 3);
            row[x * 3 + 1] = static_cast<u8>(((c >> 5) & 0x1Fu) << 3);
            row[x * 3 + 2] = static_cast<u8>(((c >> 10) & 0x1Fu) << 3);
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}

static u32 count_nonblack_display(const u16* vram, u32 start_x, u32 start_y, u32 w, u32 h)
{
    u32 count = 0;
    for (u32 y = 0; y < h; y++) {
        u32 vy = (start_y + y) & 511u;
        for (u32 x = 0; x < w; x++) {
            u32 vx = (start_x + x) & 1023u;
            if ((vram[vy * 1024u + vx] & 0x7FFFu) != 0) {
                count++;
            }
        }
    }
    return count;
}

static u32 count_nonblack_vram(const u16* vram)
{
    u32 count = 0;
    for (u32 i = 0; i < VRAM_SIZE; i++) {
        if ((vram[i] & 0x7FFFu) != 0) {
            count++;
        }
    }
    return count;
}

int main()
{
    FILE* bios_file = std::fopen("bios/SCPH7001.BIN", "rb");
    if (!bios_file) {
        std::printf("[FAIL] Cannot open bios/SCPH7001.BIN (run from ps1-baremetal-pi3 directory)\n");
        return 1;
    }
    std::vector<u8> bios_data(524288);
    size_t read_bytes = std::fread(bios_data.data(), 1, bios_data.size(), bios_file);
    std::fclose(bios_file);
    if (read_bytes != 524288) {
        std::printf("[FAIL] Expected 524288 BIOS bytes, read %zu\n", read_bytes);
        return 1;
    }

    static PS1Bus         bus;
    static PS1GPU         gpu;
    static PS1::PS1DMA    dma;
    static PS1::PS1IRQ    irq;
    static PS1::PS1Timers timers;
    static PS1::PS1CDROM  cdrom;
    static PS1::PS1SPU    spu;
    static PS1::PS1MDEC   mdec;
    static PS1::PS1Pad    pad;
    static PS1::PS1GTE    gte;
    static MIPSCore       cpu(&bus);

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

    bus.load_bios(bios_data.data(), static_cast<u32>(bios_data.size()));
    cpu.reset();

    std::string tty_log;
    u8 last_post = 0xFF;

    constexpr u32 kTotalFrames = 450;
    constexpr u32 kScanlinesPerFrame = 263;
    constexpr u32 kInstrsPerScanline = 715;
    constexpr u32 kCyclesPerScanline = 2146;

    for (u32 frame = 1; frame <= kTotalFrames; frame++) {
        for (u32 sl = 0; sl < kScanlinesPerFrame; sl++) {
            for (u32 c = 0; c < kInstrsPerScanline; c++) {
                u32 pc = cpu.get_pc() & 0x1FFFFFFFu;
                u32 t1 = cpu.get_reg(9);
                if ((pc == 0xB0u && t1 == 0x3Du) || (pc == 0xA0u && t1 == 0x3Cu)) {
                    char ch = static_cast<char>(cpu.get_reg(4) & 0xFFu);
                    if (ch >= 0x20 || ch == '\n') {
                        tty_log.push_back(ch);
                    }
                }
                cpu.step();
                if (bus.get_post_code() != last_post) {
                    last_post = bus.get_post_code();
                    std::printf("[POST] Frame %3u: code = 0x%02X (PC=0x%08X)\n",
                                frame, last_post, cpu.get_pc());
                }
            }
            timers.step_cycles(kCyclesPerScanline, irq);
            timers.step_hblank(irq);
            cdrom.step(kCyclesPerScanline, irq);
        }

        gpu.on_vblank();
        irq.trigger(PS1::IRQ_VBLANK);

        if (frame == 150 || frame == 300 || frame == 420) {
            char fname[128];
            std::snprintf(fname, sizeof(fname), "build/bios_frame_%u.ppm", frame);
            dump_ppm(fname, gpu.get_vram(), gpu.get_display_start_x(), gpu.get_display_start_y(),
                     gpu.get_display_width(), gpu.get_display_height());
            u32 nonblack = count_nonblack_display(
                gpu.get_vram(), gpu.get_display_start_x(), gpu.get_display_start_y(),
                gpu.get_display_width(), gpu.get_display_height());
            std::printf("[FRAME %3u] Display %ux%u @ (%u,%u), GP0 cmds=%llu, NonBlack=%u, PC=0x%08X\n",
                        frame, gpu.get_display_width(), gpu.get_display_height(),
                        gpu.get_display_start_x(), gpu.get_display_start_y(),
                        static_cast<unsigned long long>(gpu.get_gp0_count()),
                        nonblack, cpu.get_pc());
        }
    }

    dump_ppm("build/bios_vram_450.ppm", gpu.get_vram(), 0, 0, 1024, 512);

    u32 disp_nonblack = count_nonblack_display(
        gpu.get_vram(), gpu.get_display_start_x(), gpu.get_display_start_y(),
        gpu.get_display_width(), gpu.get_display_height());
    u32 total_vram_nonblack = count_nonblack_vram(gpu.get_vram());

    std::printf("\n=== BIOS BOOT SUMMARY ===\n");
    std::printf("Cycles executed : %llu\n", static_cast<unsigned long long>(cpu.get_cycles()));
    std::printf("Unknown opcodes : %u\n", cpu.get_unknown_opcodes());
    std::printf("Final PC        : 0x%08X\n", cpu.get_pc());
    std::printf("Final POST code : 0x%02X\n", last_post);
    std::printf("Display Mode    : %ux%u (start %u,%u)\n",
                gpu.get_display_width(), gpu.get_display_height(),
                gpu.get_display_start_x(), gpu.get_display_start_y());
    std::printf("GP0 cmds total  : %llu\n", static_cast<unsigned long long>(gpu.get_gp0_count()));
    std::printf("Display nonblack: %u pixels\n", disp_nonblack);
    std::printf("VRAM nonblack   : %u pixels\n", total_vram_nonblack);
    std::printf("BIOS TTY Output :\n%s\n", tty_log.empty() ? "(none)" : tty_log.c_str());

    if (cpu.get_unknown_opcodes() != 0) {
        std::printf("[FAIL] Unknown MIPS opcodes encountered: %u\n", cpu.get_unknown_opcodes());
        return 1;
    }
    if (gpu.get_gp0_count() == 0) {
        std::printf("[FAIL] No GP0 commands executed!\n");
        return 1;
    }
    if (disp_nonblack <= 1000 && total_vram_nonblack <= 1000) {
        std::printf("[FAIL] Screen remains mostly blank (display=%u, vram=%u)\n",
                    disp_nonblack, total_vram_nonblack);
        return 1;
    }

    std::printf("[PASS] SCPH7001.BIN booted and rendered visual frames!\n");
    return 0;
}
