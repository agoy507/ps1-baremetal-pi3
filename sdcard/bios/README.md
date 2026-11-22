# Petunjuk File BIOS PlayStation 1

Letakkan berkas ROM BIOS resmi PlayStation 1 di folder ini untuk digunakan oleh firmware bare-metal:

* **Nama Berkas yang Didukung:** `scph1001.bin` (US/NTSC), `scph7001.bin`, atau `scph5500.bin` (Japan).
* **Ukuran Berkas:** Tepat **524.288 byte (512 KB)**.
* **MD5 Hash SCPH-1001:** `924e392ed05558ffdb115408c163d773`

Jika tidak ada berkas BIOS eksternal, sistem firmware bare-metal akan secara otomatis menggunakan *Minimal BIOS stub* bawaan untuk menginisialisasi framebuffer 720p dan menjalankan tes instruksi CPU MIPS.
