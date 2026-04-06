/*
 * ==============================================================================
 * RIZA OS - ENTRY.S (ARM64)
 * The exact moment silicone turns into an operating system.
 * ==============================================================================
 */

.global _start
.section .text.boot

_start:
    /* Read CPU ID from MPIDR_EL1 (Multiprocessor Affinity Register) */
    mrs x0, mpidr_el1
    and x0, x0, #0xFF          /* Mask out non-affinity bits */
    cbz x0, primary_cpu        /* If CPU 0, branch to primary_cpu */

halt:
    /* If we are a secondary core, go to sleep. We'll wake you up later. */
    wfe
    b halt

primary_cpu:
    /* We are the chosen one. Set up the C environment. */

    /* 1. Zero out the BSS segment */
    ldr x0, =__bss_start
    ldr x1, =__bss_end
clear_bss:
    cmp x0, x1
    b.eq setup_stack
    str xzr, [x0], #8          /* Store zero register, increment by 8 bytes */
    b clear_bss

setup_stack:
    /* 2. Setup the stack pointer for EL1 (Exception Level 1 - Kernel Mode) */
    ldr x0, =__stack_top
    mov sp, x0

    /* 3. Ensure memory barriers before jumping to C */
    dsb sy                     /* Data Synchronization Barrier */
    isb                        /* Instruction Synchronization Barrier */

    /* 4. Branch and Link to our C entry point */
    bl riza_boot_main

    /* If C ever returns (it shouldn't), hang here forever. */
hang:
    wfe
    b hang
