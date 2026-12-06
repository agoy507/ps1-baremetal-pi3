#include "types.h"
#include "platform/mmu.h"
#include "platform/uart.h"
#include "platform/timer.h"
#include "platform/framebuffer.h"
#include "memory/bus.h"
#include "gpu/ps1_gpu.h"
#include "mips/mips_core.h"
#include "dma/ps1_dma.h"
#include "irq/ps1_irq.h"
#include "timers/ps1_timers.h"
#include "cdrom/ps1_cdrom.h"
#include "cdrom/iso_reader.h"
#include "spu/ps1_spu.h"
#include "spu/audio_driver.h"
#include "mdec/ps1_mdec.h"
#include "pad/ps1_pad.h"
#include "pad/ps1_memcard.h"
#include "pad/gpio_pad.h"
#include "gte/ps1_gte.h"
#include "storage/sd_driver.h"
#include "storage/fat32.h"
#include "ui/menu.h"

// Symbol boundaries from bios_rom.S (embedded genuine BIOS 512KB)
extern "C" const u8 ps1_embedded_bios[];
extern "C" const u8 ps1_embedded_bios_end[];

// Fallback Minimal BIOS Splash Screen / Test Routine (used only if no embedded BIOS)
static const u8 minimal_bios_stub[] = {
    0x80, 0x1F, 0x08, 0x3C, // lui $t0, 0x1F80
    0x80, 0x14, 0x09, 0x3C, // lui $t1, 0x1480
    0x14, 0x18, 0x09, 0xAD, // sw  $t1, 0x1814($t0)
    0x10, 0x02, 0x0A, 0x3C, // lui $t2, 0x0210
    0x00, 0x40, 0x4A, 0x35, // ori $t2, $t2, 0x4000
    0x10, 0x18, 0x0A, 0xAD, // sw  $t2, 0x1810($t0)
    0x10, 0x18, 0x00, 0xAD, // sw  $zero, 0x1810($t0)
    0xF0, 0x00, 0x0B, 0x3C, // lui $t3, 0x00F0
    0x40, 0x01, 0x6B, 0x35, // ori $t3, $t3, 0x0140
    0x10, 0x18, 0x0B, 0xAD, // sw  $t3, 0x1810($t0)
    0x0A, 0x00, 0xF0, 0x0B, // j   0xBFC00028
    0x00, 0x00, 0x00, 0x00  // nop
};

// Keep PS1 subsystems in .bss (Core 0 stack in linker.ld is 64 KB)
static Framebuffer720p s_fb;
static PS1Bus          s_bus;
static PS1GPU          s_gpu;
static PS1::PS1DMA     s_dma;
static PS1::PS1IRQ     s_irq;
static PS1::PS1Timers  s_timers;
static PS1::PS1CDROM   s_cdrom;
static PS1::CDDiscImage s_disc;
static PS1::PS1SPU     s_spu;
static PS1::PS1MDEC    s_mdec;
static PS1::PS1Pad     s_pad;
static PS1::PS1Pad     s_pad2;
static PS1::PS1MemCard s_mc1;
static PS1::PS1MemCard s_mc2;
static PS1::PS1GTE     s_gte;
static MIPSCore        s_cpu(&s_bus);

static u8  s_mc1_buf[PS1::MEMCARD_SIZE] __attribute__((aligned(4)));
static u8  s_mc2_buf[PS1::MEMCARD_SIZE] __attribute__((aligned(4)));
static s16 s_scanline_audio_buf[16 * 2] __attribute__((aligned(4)));
static u32 s_audio_accum = 0u;

static void reset_emulation_state()
{
    s_bus.reset();
    s_gpu.reset();
    s_dma.reset();
    s_irq.reset();
    s_timers.reset();
    s_cdrom.reset();
    s_spu.reset();
    s_mdec.reset();
    s_gte.reset();
    s_mc1.reset_transfer();
    s_mc2.reset_transfer();
    s_cpu.reset();
    s_audio_accum = 0u;
}

static void step_ps1_frame()
{
    // NTSC 263 scanlines/frame @ ~33.8688 MHz (~2146 HW cycles, ~715 MIPS instrs @ ~3 CPI)
    constexpr u32 kScanlinesPerFrame = 263;
    constexpr u32 kInstrsPerScanline = 715;
    constexpr u32 kCyclesPerScanline = 2146;

    for (u32 sl = 0; sl < kScanlinesPerFrame; sl++) {
        s_cpu.run(kInstrsPerScanline);
        s_timers.step_cycles(kCyclesPerScanline, s_irq);
        s_timers.step_hblank(s_irq);
        s_cdrom.step(kCyclesPerScanline, s_irq);

        // Spread 735 stereo SPU samples across 263 scanlines to feed PWM FIFO smoothly
        s_audio_accum += 735u;
        u32 n_samples = 0u;
        while (s_audio_accum >= kScanlinesPerFrame) {
            s_audio_accum -= kScanlinesPerFrame;
            ++n_samples;
        }
        if (n_samples > 0u) {
            s_spu.generate_samples(s_scanline_audio_buf, n_samples);
            Platform::AudioDriver::output_samples(s_scanline_audio_buf, n_samples);
        }
    }

    s_gpu.on_vblank();
    s_irq.trigger(PS1::IRQ_VBLANK);
}

extern "C" void kernel_main()
{
    uart_init();
    uart_puts("\n========================================================\n");
    uart_puts("   Raspberry Pi 3 PS1 Bare-Metal Firmware (720p 60Hz)   \n");
    uart_puts("========================================================\n");
    uart_puts("[BOOT] ARM Cortex-A53 Core 0 initialized.\n");

    // Enable ARMv7 MMU, L1/L2 Cache & Branch Prediction before Mailbox/Framebuffer setup
    mmu_init();
    uart_puts("[BOOT] ARMv7 MMU + L1/L2 Cache & Branch Prediction enabled.\n");

    uart_puts("[BOOT] Requesting 720p 60Hz HDMI Framebuffer via Mailbox...\n");
    if (s_fb.initialize()) {
        uart_puts("[BOOT] HDMI Framebuffer allocated at 1280x720 @ 32bpp.\n");
    } else {
        uart_puts("[WARN] Mailbox Framebuffer request failed!\n");
    }

    uart_puts("[BOOT] Initializing Dual-Port GPIO Controllers (P1 & P2) & PWM Audio...\n");
    Platform::GPIOPadDriver::init();
    Platform::AudioDriver::init();

    bool sd_ready = Platform::SDDriver::init();
    bool fat_ready = sd_ready && Platform::FAT32Reader::mount();
    if (fat_ready) {
        uart_puts("[BOOT] MicroSD EMMC & FAT32 filesystem mounted successfully.\n");
    } else if (sd_ready) {
        uart_puts("[WARN] MicroSD initialized, but FAT32 mount failed.\n");
    } else {
        uart_puts("[WARN] MicroSD not detected or EMMC init timed out.\n");
    }

    s_mc1.attach_buffer(s_mc1_buf);
    s_mc2.attach_buffer(s_mc2_buf);
    if (fat_ready && s_mc1.load_from_fat32("memcard/memcard1.mcr")) {
        uart_puts("[BOOT] Memory Card 1 loaded from memcard/memcard1.mcr (128 KB).\n");
    } else {
        uart_puts("[BOOT] Memory Card 1 initialized (formatted RAM fallback).\n");
    }
    if (fat_ready && s_mc2.load_from_fat32("memcard/memcard2.mcr")) {
        uart_puts("[BOOT] Memory Card 2 loaded from memcard/memcard2.mcr (128 KB).\n");
    } else {
        uart_puts("[BOOT] Memory Card 2 initialized (formatted RAM fallback).\n");
    }

    uart_puts("[BOOT] Wiring PS1 Bus, GPU, DMA, IRQ, Timers, CDROM, SPU, GTE, MemCards...\n");
    s_pad.reset();
    s_pad2.reset();

    s_cdrom.connect_disc(&s_disc);
    s_bus.connect_gpu(&s_gpu);
    s_bus.connect_dma(&s_dma);
    s_bus.connect_irq(&s_irq);
    s_bus.connect_timers(&s_timers);
    s_bus.connect_cdrom(&s_cdrom);
    s_bus.connect_spu(&s_spu);
    s_bus.connect_mdec(&s_mdec);
    s_bus.connect_pad(0u, &s_pad);
    s_bus.connect_pad(1u, &s_pad2);
    s_bus.connect_memcard(0u, &s_mc1);
    s_bus.connect_memcard(1u, &s_mc2);
    s_cpu.connect_bus(&s_bus);
    s_cpu.connect_gte(&s_gte);

    reset_emulation_state();

    bool bios_from_sd = false;
    if (fat_ready) {
        struct BiosCandidate {
            const char* path;
            const char* region;
        };
        static const BiosCandidate kBiosCandidates[] = {
            {"bios/SCPH7001.BIN", "SCEA"},
            {"bios/SCPH1001.BIN", "SCEA"},
            {"bios/scph5501.bin", "SCEA"},
            {"bios/scph5500.bin", "SCEI"},
            {"bios/SCPH9002.BIN", "SCEE"}
        };
        for (const BiosCandidate& cand : kBiosCandidates) {
            Platform::FAT32FileInfo sd_bios = {};
            if (Platform::FAT32Reader::find_file(cand.path, sd_bios) &&
                !sd_bios.is_directory && sd_bios.file_size == BIOS_SIZE &&
                Platform::FAT32Reader::read_file_chunk(sd_bios, 0u, s_bus.get_bios(), BIOS_SIZE)) {
                s_bus.load_bios(s_bus.get_bios(), BIOS_SIZE);
                s_cdrom.set_region(cand.region);
                bios_from_sd = true;
                uart_puts("[BOOT] Loaded PS1 BIOS from SD card: ");
                uart_puts(cand.path);
                uart_puts(" (512 KB).\n");
                break;
            }
        }
    }

    if (!bios_from_sd) {
        u32 embedded_size = (u32)(uintptr_t)(ps1_embedded_bios_end - ps1_embedded_bios);
        if (embedded_size >= 524288) {
            uart_puts("[BOOT] Genuine Sony PlayStation BIOS ROM found embedded (512 KB)!\n");
            s_bus.load_bios(ps1_embedded_bios, 524288);
        } else {
            uart_puts("[BOOT] Loading minimal BIOS test stub into 0x1FC00000...\n");
            s_bus.load_bios(minimal_bios_stub, sizeof(minimal_bios_stub));
        }
    }

    s_cpu.reset();
    UI::GameMenu::init();

    bool menu_active = UI::GameMenu::has_games();
    int  selected_idx = 0;
    bool prev_combo = false;

    if (menu_active) {
        uart_puts("[BOOT] Games found in /games/: entering 720p Game Selector Menu.\n");
    } else {
        uart_puts("[BOOT] Starting MIPS R3000A CPU Engine at Reset Vector (0xBFC00000)...\n");
    }

    const u64 frame_interval_us = 16666; // 60 FPS
    u64 last_frame_time = timer_get_ticks_us();
    u32 flush_counter = 0u;

    while (1) {
        Platform::GPIOPadDriver::poll_dual(s_pad, s_pad2);
        bool combo = s_pad.is_pressed(PS1::BTN_SELECT) && s_pad.is_pressed(PS1::BTN_START);

        if (menu_active) {
            bool launched = false;
            UI::GameMenu::handle_input(s_pad, selected_idx, launched);
            UI::GameMenu::render(s_fb, selected_idx);

            if (launched) {
                const UI::MenuItem* chosen = UI::GameMenu::get_item(static_cast<u32>(selected_idx));
                if (chosen) {
                    uart_puts("[MENU] Launching: ");
                    uart_puts(chosen->title);
                    uart_puts("\n");
                    if (chosen->is_bios_entry) {
                        s_disc.unmount();
                    } else if (s_disc.mount_fat32(chosen->file_info)) {
                        uart_puts("[CDROM] Mounted disc image cleanly.\n");
                    } else {
                        uart_puts("[WARN] Failed to mount disc image; booting BIOS.\n");
                    }
                } else {
                    s_disc.unmount();
                }
                reset_emulation_state();
                s_pad.reset_transfer();
                s_pad2.reset_transfer();
                s_fb.clear(0xFF000000u);
                flush_counter = 0u;
                menu_active = false;
            }
        } else {
            if (combo && !prev_combo) {
                uart_puts("[MENU] Returning to 720p Game Selector Menu (SELECT+START).\n");
                s_mc1.flush_to_fat32();
                s_mc2.flush_to_fat32();
                menu_active = true;
                UI::GameMenu::reset_input_state(s_pad.get_buttons());
            } else {
                step_ps1_frame();
                if (++flush_counter >= 60u) {
                    flush_counter = 0u;
                    s_mc1.flush_to_fat32();
                    s_mc2.flush_to_fat32();
                }
            }
        }

        prev_combo = combo;

        while ((timer_get_ticks_us() - last_frame_time) < frame_interval_us) {
            Platform::AudioDriver::service();
            memory_barrier();
        }
        last_frame_time = timer_get_ticks_us();

        if (!menu_active) {
            s_fb.blit_ps1_frame(
                s_gpu.get_vram(),
                s_gpu.get_display_start_x(),
                s_gpu.get_display_start_y(),
                s_gpu.get_display_width(),
                s_gpu.get_display_height(),
                true,
                s_gpu.is_display_disabled(),
                s_gpu.is_24bit_mode());
        }
    }
}
