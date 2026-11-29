#include "uart.h"
#include "timer.h"
#include "shell.h"

void kernel_main(void) {
    uart_init();
    timer_init();
    shell_run();
}
