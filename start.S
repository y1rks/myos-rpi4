.section .text.boot, "ax"
.global _start
_start:
    msr daifset, #0xf
    mrs x0, mpidr_el1
    and x0, x0, #3
    cbnz x0, halt

    mrs x0, CurrentEL
    cmp x0, #8
    b.eq from_el2
    cmp x0, #4
    b.eq el1_entry
    b halt

from_el2:
    // Raspberry Pi 4 firmware normally enters at EL2.
    mov x0, #0x80000000
    msr hcr_el2, x0

    // Allow EL1 to access physical and virtual generic counters/timers.
    mrs x0, cnthctl_el2
    orr x0, x0, #3
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr

    // Start EL1 with the MMU disabled.
    ldr x0, =0x30d00800
    msr sctlr_el1, x0

    ldr x0, =__stack_top
    msr sp_el1, x0

    adr x0, el1_entry
    msr elr_el2, x0
    mov x0, #0x3c5      // EL1h, exception masks set
    msr spsr_el2, x0
    isb
    eret

el1_entry:
    ldr x0, =__stack_top
    mov sp, x0

    // Zero .bss, excluding the stack reservation.
    ldr x0, =__bss_start
    ldr x1, =__bss_end
clear_bss:
    cmp x0, x1
    b.hs bss_done
    str xzr, [x0], #8
    b clear_bss
bss_done:
    bl kernel_main

halt:
    wfe
    b halt
