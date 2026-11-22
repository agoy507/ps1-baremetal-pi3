/* Linker Script for Raspberry Pi 3 Bare-Metal (ARMv7 32-bit / kernel7.img) */
ENTRY(_start)

SECTIONS
{
    /* Raspberry Pi GPU bootloader loads kernel7.img to address 0x8000 */
    . = 0x8000;

    .text : {
        KEEP(*(.text.boot))   /* Startup assembly code must be at 0x8000 */
        *(.text*)
        *(.rodata*)
    }

    . = ALIGN(4096);

    .data : {
        *(.data*)
    }

    . = ALIGN(4);
    __init_array_start = .;
    .init_array : {
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
    }
    __init_array_end = .;

    . = ALIGN(16);

    __bss_start = .;
    .bss : {
        *(.bss*)
        *(COMMON)
    }
    . = ALIGN(16);
    __bss_end = .;

    . = ALIGN(4096);

    /* Allocate 64KB stack space for ARM Core 0 */
    . = . + 0x10000;
    __stack_top = .;

    _end = .;
}
