/*
 * boot.S - Bare-Metal Entry Point for Raspberry Pi 3 (ARM Cortex-A53)
 */
.section ".text.boot"

.global _start

_start:
    // Read Multiprocessor Affinity Register (MPIDR) to check Core ID
    mrc p15, 0, r5, c0, c0, 5
    and r5, r5, #3
    cmp r5, #0
    beq core0_entry

secondary_cores_park:
    // Park Core 1, 2, 3 in a low-power wait-for-event state
    wfe
    b secondary_cores_park

core0_entry:
    // Ensure we are in SVC mode (drop from HYP mode if entered from bootloader)
    mrs r0, cpsr
    and r1, r0, #0x1F
    cmp r1, #0x1A
    bne in_svc_mode
    bic r0, r0, #0x1F
    orr r0, r0, #0x13
    msr spsr_cxsf, r0
    adr lr, in_svc_mode
    msr elr_hyp, lr
    eret

in_svc_mode:
    // Enable VFP / NEON (Coprocessors CP10 and CP11 full access)
    mrc p15, 0, r0, c1, c0, 2
    orr r0, r0, #(0xF << 20)
    mcr p15, 0, r0, c1, c0, 2
    isb
    mov r0, #(1 << 30) // Set EN bit in FPEXC
    vmsr fpexc, r0

    // Setup initial stack pointer for Core 0
    ldr sp, =__stack_top

    // Clear .bss section (16-byte aligned)
    ldr r4, =__bss_start
    ldr r9, =__bss_end
    mov r5, #0
    mov r6, #0
    mov r7, #0
    mov r8, #0

bss_clear_loop:
    cmp r4, r9
    bhs bss_clear_done
    stmia r4!, {r5, r6, r7, r8}
    b bss_clear_loop

bss_clear_done:
    // Run C++ global constructors (.init_array)
    ldr r4, =__init_array_start
    ldr r5, =__init_array_end
init_array_loop:
    cmp r4, r5
    bhs init_array_done
    ldr r0, [r4], #4
    blx r0
    b init_array_loop
init_array_done:

    // Jump to C++ main kernel entry point
    bl kernel_main

halt_loop:
    wfe
    b halt_loop
