================================================================================
 PANDUAN STRUKTUR ROOT MICROSD CARD - PS1 BARE-METAL RASPBERRY PI 3
================================================================================

Format MicroSD: FAT32 (MBR Partition Scheme)

Struktur file di direktori utama (Root):
--------------------------------------------------------------------------------
/ (Root MicroSD)
 │
 ├── bootcode.bin       <- Bootloader GPU VideoCore tahap 2 (Broadcom resmi)
 ├── start.elf          <- Firmware GPU VideoCore IV (Broadcom resmi)
 ├── fixup.dat          <- Konfigurator alokasi memori VC4/ARM (Broadcom resmi)
 ├── config.txt         <- Parameter hardware (HDMI 720p 60Hz, 32-bit framebuffer, core clock)
 ├── kernel7.img        <- Firmware Bare-Metal PS1 kita (dimuat di RAM 0x8000)
 │
 ├── bios/
 │    └── SCPH7001.BIN  <- ROM BIOS Asli PlayStation 1 (512 KB)
 │
 ├── games/             <- Folder tempat menyimpan game (.bin/.cue atau .iso)
 │    ├── CrashBandicoot.bin
 │    ├── CrashBandicoot.cue
 │    ├── Tekken3.bin
 │    └── Tekken3.cue
 │
 └── memcard/           <- Virtual Memory Card (128 KB per slot)
      ├── memcard1.mcr  <- Slot 1 (131.072 bytes)
      └── memcard2.mcr  <- Slot 2 (131.072 bytes)

--------------------------------------------------------------------------------
Catatan Booting:
1. Saat RPi3 dinyalakan, GPU langsung membaca 'bootcode.bin' & 'start.elf'.
2. Layar HDMI akan diset ke 1280x720p 60Hz sesuai 'config.txt'.
3. 'kernel7.img' dieksekusi langsung tanpa Linux OS (cold-boot < 2 detik).
4. Emulasi MIPS R3000A dan GPU PS1 langsung merender boot BIOS Sony Computer Entertainment.
================================================================================
