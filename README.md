# Raspberry Pi 3 Bare-Metal PS1 Firmware (720p 60Hz)

Sistem firmware **Bare-Metal** berkecepatan tinggi untuk **Raspberry Pi 3 (BCM2837 / ARM Cortex-A53)** yang berjalan langsung di atas perangkat keras tanpa kernel Linux OS, langsung memuat antarmuka PlayStation 1 dalam hitungan detik.

---

## 1. Fitur Utama

* **Ultra-Fast Cold Boot (< 1.5 Detik):** Langsung masuk ke antarmuka BIOS PS1 setelah dinyalakan tanpa overhead Linux, systemd, atau X11.
* **Output Layar 720p 60Hz ($1280 \times 720$):**
  * **Pixel-Perfect 3x Integer Scaling:** $240 \times 3 = 720$ baris vertikal sempurna bebas blur.
  * **Pillarbox 4:3 Asli:** Gambar terpusat dengan garis tepi hitam 160px di kiri dan kanan.
  * **Optional Authentic CRT Scanlines:** Efek garis pindaian TV tabung retro menggunakan akselerasi SIMD.
* **MIPS R3000A Execution Engine:**
  * Decoder instruksi MIPS 32-bit dengan penanganan *branch delay slot* otentik.
  * Bus memori PS1: RAM 2MB, Scratchpad 1KB, ROM BIOS 512KB di `$1FC00000`, Hardware I/O Ports `$1F80xxxx`.
* **Hardware VideoCore IV Mailbox:**
  * Alokasi Framebuffer native $1280 \times 720$ @ 32bpp ARGB8888 melalui Mailbox Channel 8 (Property Tags).
* **Serial UART Debugging:**
  * Konsol log baud rate 115200 pada GPIO 14 (TX) & GPIO 15 (RX) untuk memantau siklus CPU MIPS dan booting secara real-time.

---

## 2. Struktur Repositori

```text
ps1-baremetal-pi3/
├── Makefile                 # Build system cross-compiler ARM (arm-none-eabi)
├── linker.ld                # Linker script bare-metal (Alamat muat 0x8000)
├── config.txt               # Konfigurasi boot GPU Raspberry Pi (720p 60Hz lock)
├── bios/                    # Direktori penampung file BIOS PS1 (SCPH-1001.BIN)
│   └── README.md
├── src/
│   ├── boot.S               # Entry point assembly, Core 0 setup, NEON enable, BSS clear
│   ├── main.cpp             # Kernel entry point C++, loop 60 FPS, VBlank refresh
│   ├── types.h              # Definisi tipe integer standar (u8, u16, u32) & MMIO helpers
│   ├── platform/
│   │   ├── mailbox.h/.cpp   # Driver Mailbox BCM2837 ke GPU VideoCore IV
│   │   ├── framebuffer.h/.cpp # Driver Framebuffer 720p + 3x Integer Scaler
│   │   ├── timer.h/.cpp     # Driver System Timer presisi mikrodetik
│   │   └── uart.h/.cpp      # Driver Mini-UART serial console (115200 baud)
│   ├── memory/
│   │   └── bus.h/.cpp       # Router bus memori PS1 (RAM, Scratchpad, BIOS, I/O)
│   ├── gpu/
│   │   └── ps1_gpu.h/.cpp   # Emulasi GPU PS1 (VRAM 1024x512, GP0/GP1 commands)
│   └── mips/
│       └── mips_core.h/.cpp # CPU MIPS R3000A, registers r0-r31, ALU, load/store
└── README.md
```

---

## 3. Cara Mengompilasi

### Prasyarat
Install cross-compiler ARM GNU Toolchain:
* **Ubuntu / Debian / WSL:**
  ```bash
  sudo apt update
  sudo apt install -y gcc-arm-none-eabi g++-arm-none-eabi build-essential
  ```
* **Windows:** Install [Arm GNU Toolchain (arm-none-eabi)](https://developer.arm.com/downloads/-/gnu-rm) atau kompilasi via WSL.

### Kompilasi
Cukup jalankan:
```bash
make
```
Proses ini akan menghasilkan berkas biner:
* **`kernel7.elf`**: File biner berformat ELF (dengan simbol debug).
* **`kernel7.img`**: Citra biner mentah (*raw binary*) siap pakai untuk Raspberry Pi 3.

---

## 4. Persiapan Kartu MicroSD

Format kartu MicroSD Anda menggunakan sistem berkas **FAT32**, lalu salin berkas-berkas berikut ke direktori *root* microSD:

1. **Berkas Bootloader Resmi Raspberry Pi** (dapat diunduh dari [Raspberry Pi Firmware GitHub](https://github.com/raspberrypi/firmware/tree/master/boot)):
   * `bootcode.bin`
   * `start.elf`
   * `fixup.dat`
2. **Berkas Konfigurasi & Firmware Anda:**
   * Salin `config.txt` dari repositori ini ke root microSD.
   * Salin file hasil build `kernel7.img` ke root microSD.
3. **Berkas BIOS (Opsional):**
   * Buat folder `bios/` di microSD dan letakkan berkas `scph1001.bin`.

---

## 5. Menjalankan di Raspberry Pi 3

1. Masukkan kartu MicroSD ke Raspberry Pi 3.
2. Sambungkan kabel HDMI dari Pi 3 ke TV atau monitor.
3. *(Opsional)* Sambungkan USB-to-TTL Serial Adapter ke pin GPIO Pi 3:
   * **Pin 8 (GPIO 14 - TX)** ➔ RX USB Adapter
   * **Pin 10 (GPIO 15 - RX)** ➔ TX USB Adapter
   * **Pin 6 (GND)** ➔ GND USB Adapter
   * Buka PuTTY / TeraTerm pada baud rate `115200`.
4. Nyalakan daya Raspberry Pi 3.
5. Monitor Anda akan langsung menyala dalam $\approx 1.5\text{ detik}$ menampilkan antarmuka awal PlayStation 1 dalam resolusi **720p ($1280 \times 720$) tajam pada 60 FPS**.
