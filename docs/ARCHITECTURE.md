# Arsitektur Bare-Metal PlayStation 1 di Raspberry Pi 3

Sistem ini dirancang untuk mengeksekusi firmware BIOS dan Game PlayStation 1 langsung di atas *hardware* Raspberry Pi 3 (Broadcom BCM2837 SoC) tanpa Linux OS, menghasilkan cold-boot instan (< 2 detik) dan output grafis 720p 60Hz.

## Diagram Blok Subsistem

```
+-------------------------------------------------------------------------+
|                        Raspberry Pi 3 Hardware                          |
|  ARM Cortex-A53 (1.2 GHz)  |  VideoCore IV GPU  |  1GB LPDDR2 SDRAM     |
+-------------------------------------------------------------------------+
                                    |
+-------------------------------------------------------------------------+
|                    Bare-Metal Firmware Kernel                           |
|                                                                         |
|  [Platform Drivers]                                                     |
|  - Mailbox API (HDMI 720p 60Hz, Clock 1.2GHz, Core 400MHz)              |
|  - Integer 3x Video Scaler + 720p Scanline Engine                       |
|  - Mini UART (115200 Baud Console Debug)                                |
|  - System Timer & Audio PWM / HDMI PCM Driver                           |
|  - EMMC SD Card Controller & FAT32 File System                          |
|                                                                         |
|  [PS1 Hardware Emulation Subsystems]                                    |
|  - MIPS R3000A CPU Core + GTE Coprocessor 2                             |
|  - 2MB Main RAM, 1KB Scratchpad, 512KB BIOS ROM                         |
|  - PS1 GPU (1024x512 VRAM, GP0 Draw Commands, GP1 Status)               |
|  - DMA Controller (7 Channels: MDEC, GPU, CDROM, SPU, OTC)              |
|  - CD-ROM Controller & ISO9660 Sector Parser                            |
|  - SPU (24 Voice ADPCM Sound Processing Unit)                           |
|  - Root Timers 0, 1, 2 & Interrupt Controller (I_STAT/I_MASK)           |
|  - SIO0 Controller & 128KB Virtual Memory Card Manager                  |
+-------------------------------------------------------------------------+
```

## Alur Booting (Cold Boot Sequence)
1. **Daya Masuk**: GPU VideoCore IV membaca `bootcode.bin` dan `start.elf` dari MicroSD.
2. **Setup Layar**: GPU membaca `config.txt` dan mengunci HDMI ke `1280x720 @ 60Hz` 32-bit framebuffer.
3. **Pemuatan Kernel**: GPU memuat `kernel7.img` ke alamat memori fisik `0x00008000`.
4. **ARM Startup (`boot.S`)**: Core 0 mengambil alih, mematikan Core 1-3, menyetel Exception Vectors dan Stack Pointer ke `0x00080000`, mengaktifkan cache L1 & unit NEON SIMD.
5. **Inisialisasi C++ (`main.cpp`)**: Menginisialisasi UART, Framebuffer 720p, Bus PS1, GPU, SPU, CDROM, dan MIPS Core.
6. **Eksekusi BIOS**: CPU MIPS R3000A mulai mengeksekusi instruksi dari alamat reset `0xBFC00000` (ROM BIOS SCPH-7001), memunculkan logo resmi Sony Computer Entertainment.
