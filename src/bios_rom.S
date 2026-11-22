/*
 * bios_rom.S - Embedded Genuine PS1 BIOS ROM (512 KB)
 * Compiles the real Sony BIOS directly into the firmware binary .rodata section
 */
.section .rodata.bios, "a"
.global ps1_embedded_bios
.global ps1_embedded_bios_end

.balign 4
ps1_embedded_bios:
    .incbin "bios/SCPH7001.BIN"
ps1_embedded_bios_end:
