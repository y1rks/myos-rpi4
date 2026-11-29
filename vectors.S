.section .text.vectors, "ax"
.balign 2048
.global vectors
vectors:
    .macro VECTOR target
        b \target
        .balign 128
    .endm

    // Current EL with SP0
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    // Current EL with SPx (EL1h)
    VECTOR sync_entry
    VECTOR irq_entry
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    // Lower EL, AArch64
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    // Lower EL, AArch32
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    VECTOR unexpected_exception
    VECTOR unexpected_exception

irq_entry:
    // Save every GPR: an IRQ can interrupt any point in compiled C.
    sub sp, sp, #256
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    str x30, [sp, #240]

    bl irq_handler

    ldr x30, [sp, #240]
    ldp x28, x29, [sp, #224]
    ldp x26, x27, [sp, #208]
    ldp x24, x25, [sp, #192]
    ldp x22, x23, [sp, #176]
    ldp x20, x21, [sp, #160]
    ldp x18, x19, [sp, #144]
    ldp x16, x17, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp, #0]
    add sp, sp, #256
    eret

unexpected_exception:
    b unexpected_exception

sync_entry:
    mrs x0, esr_el1
    mrs x1, elr_el1
    mrs x2, far_el1
    bl sync_exception
    b unexpected_exception
