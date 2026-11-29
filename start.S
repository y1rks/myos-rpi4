.section .text.boot
.global _start
_start:
    mrs x0, mpidr_el1
    and x0, x0, #3
    cbnz x0, halt

    ldr x0, =__stack_top
    mov sp, x0
    bl kernel_main
halt:
    wfe
    b halt
