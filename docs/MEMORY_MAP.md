# Peta Alamat Memori (Memory Map)

## 1. Peta Alamat PlayStation 1 (MIPS R3000A Virtual & Physical)

CPU MIPS R3000A menggunakan 3 segmen utama memori 32-bit:
- **KUSEG** (`0x00000000 - 0x7FFFFFFF`): 2GB User space (Cacheable, mapped via TLB/direct).
- **KSEG0** (`0x80000000 - 0x9FFFFFFF`): 512MB Kernel space (Cacheable, physical address = `addr & 0x1FFFFFFF`).
- **KSEG1** (`0xA0000000 - 0xBFFFFFFF`): 512MB Kernel space (Uncached, physical address = `addr & 0x1FFFFFFF`).

### Alamat Fisik PS1:

| Rentang Alamat Fisik       | Ukuran    | Deskripsi Perangkat Keras                              |
|:---------------------------|:---------:|:-------------------------------------------------------|
| `0x00000000 - 0x001FFFFF`  | 2 MB      | Main RAM Sistem (Mirror 2MB di 0x00200000-0x007FFFFF)  |
| `0x1F800000 - 0x1F8003FF`  | 1 KB      | Scratchpad RAM (Data Cache D-Cache)                   |
| `0x1F801000 - 0x1F801020`  | 36 Byte   | Memory Control Registers (RAM/ROM size & timing)       |
| `0x1F801040 - 0x1F80104E`  | 16 Byte   | SIO0 Controller (Gamepad Joypad & Memory Card)         |
| `0x1F801070 - 0x1F801074`  | 8 Byte    | Interrupt Controller (I_STAT, I_MASK)                 |
| `0x1F801080 - 0x1F8010F4`  | 120 Byte  | DMA Controller (7 Channels + DPCR, DICR)              |
| `0x1F801100 - 0x1F801128`  | 48 Byte   | Timers / Root Counters 0, 1, 2                        |
| `0x1F801800 - 0x1F801803`  | 4 Byte    | CD-ROM Drive Controller (Command & Sector FIFO)        |
| `0x1F801810 - 0x1F801814`  | 8 Byte    | GPU Registers (GP0 Draw Commands, GP1 Status/Control)  |
| `0x1F801820 - 0x1F801824`  | 8 Byte    | MDEC Motion Decoder (Macroblock IDCT Video Decompress) |
| `0x1F801C00 - 0x1F801E80`  | 640 Byte  | SPU Sound Processing Unit (24 ADPCM Voices & Reverb)   |
| `0x1FC00000 - 0x1FC7FFFF`  | 512 KB    | BIOS ROM (SCPH-7001 / SCPH-5500 / SCPH-9002)           |

---

## 2. Peta Alamat Fisik Raspberry Pi 3 (ARMv7 / AArch32)

| Rentang Alamat Fisik       | Ukuran   | Penggunaan di Bare-Metal                               |
|:---------------------------|:--------:|:-------------------------------------------------------|
| `0x00000000 - 0x00007FFF`  | 32 KB    | Exception Vector Table & ARM Boot Stubs                |
| `0x00008000 - 0x0008BFFF`  | ~531 KB  | **Bare-Metal Firmware (`kernel7.img`)**                |
| `0x0008C000 - 0x000FFFFF`  | 464 KB   | Stack Pointer CPU ARM Core 0                           |
| `0x00100000 - 0x002FFFFF`  | 2 MB     | Alokasi RAM PS1 (Main System RAM)                      |
| `0x00300000 - 0x003FFFFF`  | 1 MB     | Alokasi VRAM PS1 ($1024 \times 512$ 16-bit)            |
| `0x00400000 - 0x0047FFFF`  | 512 KB   | Alokasi SPU Audio RAM                                  |
| `0x00480000 - 0x004FFFFF`  | 512 KB   | Salinan ROM BIOS PS1 (SCPH-7001)                       |
| `0x01000000 - 0x013FFFFF`  | 4 MB     | Buffer CD-ROM Disk Cache & ISO Stream Buffer           |
| `0x3F000000 - 0x3FFFFFFF`  | 16 MB    | Broadcom BCM2837 Peripheral MMIO (UART, Mailbox, GPIO) |
