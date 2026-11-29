#include "uart.h"
#include "timer.h"
#include "shell.h"
#include "irq.h"
#include "memory.h"

void kernel_main(void) {
    uart_init();
    uart_puts("[boot] EL1 kernel started\r\n");
    memory_init();
    timer_init();
    exceptions_init();
    gic_init();
    timer_irq_start();
    uart_puts("[irq] GIC and timer ready\r\n");
    irq_enable();
    shell_run();
}
