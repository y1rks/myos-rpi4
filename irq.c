#include <stdint.h>
#include "irq.h"
#include "timer.h"
#include "uart.h"

#define REG32(addr) (*(volatile uint32_t *)(addr))
#define GICD_BASE 0xFF841000UL
#define GICC_BASE 0xFF842000UL
#define TIMER_IRQ 30u

extern char vectors[];

static void print_exception_register(const char *name, uint64_t value) {
    static const char hex[] = "0123456789abcdef";
    uart_puts(name);
    for (int shift = 60; shift >= 0; shift -= 4) {
        uart_putc(hex[(value >> shift) & 15u]);
    }
}

void sync_exception(uint64_t esr, uint64_t elr, uint64_t far) {
    print_exception_register("[exception] ESR_EL1=0x", esr);
    print_exception_register(" ELR_EL1=0x", elr);
    print_exception_register(" FAR_EL1=0x", far);
    uart_puts("\r\n");
}

void exceptions_init(void) {
    __asm__ volatile (
        "msr vbar_el1, %0\n"
        "isb\n"
        :: "r"((uint64_t)vectors) : "memory"
    );
}

void gic_init(void) {
    REG32(GICD_BASE + 0x000) = 0;  // disable distributor during setup
    REG32(GICC_BASE + 0x000) = 0;  // disable CPU interface

    REG32(GICD_BASE + 0x080) |= 1u << TIMER_IRQ; // Group 1 PPI

    // Set interrupt 30 priority to 0xa0.
    uint32_t prio = REG32(GICD_BASE + 0x400 + 4 * (TIMER_IRQ / 4));
    uint32_t shift = 8 * (TIMER_IRQ % 4);
    prio = (prio & ~(0xffu << shift)) | (0xa0u << shift);
    REG32(GICD_BASE + 0x400 + 4 * (TIMER_IRQ / 4)) = prio;

    REG32(GICC_BASE + 0x004) = 0xff; // priority mask
    REG32(GICC_BASE + 0x000) = 3;    // accept Group 1 IRQs
    REG32(GICD_BASE + 0x000) = 3;    // enable distributor
    REG32(GICD_BASE + 0x100) = 1u << TIMER_IRQ;
    __asm__ volatile ("dsb sy\n isb" ::: "memory");
}

void irq_enable(void) {
    __asm__ volatile ("msr daifclr, #2\n isb" ::: "memory");
}

void irq_handler(void) {
    uint32_t ack = REG32(GICC_BASE + 0x00c);
    uint32_t id = ack & 0x3ffu;
    if (id == TIMER_IRQ) {
        timer_irq_on_tick();
    }
    if (id < 1020u) {
        REG32(GICC_BASE + 0x010) = ack;
    }
}
