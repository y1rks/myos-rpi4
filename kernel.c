#include "uart.h"
#include "timer.h"
#include "shell.h"
#include "irq.h"
#include "memory.h"
#include "mmu.h"

void kernel_main(void) {
    uart_init();
    uart_puts("[boot] EL1 kernel started\r\n");

    /* Configure the MMU before enabling the GIC and CPU interrupts. */
    uart_puts("[mmu] enabling identity map...\r\n");
    mmu_init();
    uart_puts("[mmu] identity mapping enabled\r\n");

    memory_init();
    timer_init();
    exceptions_init();
    gic_init();
    timer_irq_start();
    uart_puts("[irq] GIC and timer ready\r\n");
    irq_enable();
    shell_run();
}
