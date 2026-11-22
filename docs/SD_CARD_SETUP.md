# Panduan Lengkap Menyiapkan MicroSD Card

Panduan ini menjelaskan cara memformat dan mengisi kartu MicroSD untuk menjalankan PlayStation 1 Bare-Metal di Raspberry Pi 3.

---

## 1. Spesifikasi Kartu MicroSD
- **Kapasitas**: 4 GB hingga 64 GB (disarankan Class 10 atau UHS-1 untuk pembacaan game cepat).
- **Format Partisi**: **FAT32** (Tabel partisi MBR / Master Boot Record).
- *Catatan*: Raspberry Pi Bootloader tidak dapat membaca partisi exFAT atau NTFS secara langsung tanpa driver tambahan.

---

## 2. Cara Format di Windows

1. Masukkan kartu MicroSD ke card reader di komputer Anda.
2. Buka **Command Prompt (Admin)** atau **Disk Management**:
   ```cmd
   diskpart
   list disk
   select disk X  (Ganti X dengan nomor kartu MicroSD Anda)
   clean
   create partition primary
   format fs=fat32 quick
   active
   assign
   exit
   ```
   *(Atau gunakan tool seperti **Raspberry Pi Imager** (pilih 'Erase - FAT32') atau **Rufus** / **GUIFormat**)*.

---

## 3. Menyalin File Firmware

Salin seluruh isi folder:
```text
ps1-baremetal-pi3\sdcard\
```
ke **akar direktori (Root)** kartu MicroSD Anda sehingga strukturnya menjadi:

```text
E:\ (Huruf Drive MicroSD Anda)
 ├── bootcode.bin       <- Bootloader resmi VideoCore
 ├── start.elf          <- Firmware GPU VideoCore IV
 ├── fixup.dat          <- Alokasi memori
 ├── config.txt         <- Parameter HDMI 720p 60Hz
 ├── kernel7.img        <- Firmware Bare-Metal PS1
 ├── README.txt
 ├── bios\
 │    ├── SCPH7001.BIN
 │    ├── scph5500.bin
 │    └── SCPH9002.BIN
 ├── games\             <- Tempatkan file game .bin/.cue atau .iso
 ├── memcard\
 │    ├── memcard1.mcr  <- Slot 1 (128 KB terformat)
 │    └── memcard2.mcr  <- Slot 2 (128 KB terformat)
 ├── covers\            <- Tempat gambar cover boxart
 ├── saves\             <- Tempat save state instan
 ├── cheats\            <- Database cheat GameShark
 ├── screenshots\       <- Tangkapan layar 720p
 └── system\
      └── system.ini    <- Konfigurasi resolusi & opsi kontrol
```

---

## 4. Cara Menaruh Game PS1

1. Ambil file game PS1 Anda (biasanya berpasangan `.bin` dan `.cue`, atau file tunggal `.iso`).
2. Masukkan ke dalam folder `games\`.
3. Contoh:
   ```text
   games\
     ├── Crash_Bandicoot.bin
     ├── Crash_Bandicoot.cue
     ├── Tekken_3.bin
     └── Tekken_3.cue
   ```
4. Jika file `.cue` hilang, Anda dapat menggunakan script `tools/cue_generator.py` untuk membuatnya secara otomatis.
