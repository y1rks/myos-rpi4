#include <stdint.h>
#include "timer.h"

static uint64_t boot_ticks;
static uint64_t counter_freq;

static uint64_t timer_get_ticks(void) {
    uint64_t ticks;

    __asm__ volatile (
        "isb\n"
        "mrs %0, cntvct_el0"
        : "=r"(ticks)
        :
        : "memory"
    );

    return ticks;
}

void timer_init(void) {
    __asm__ volatile (
        "mrs %0, cntfrq_el0"
        : "=r"(counter_freq)
    );

    boot_ticks = timer_get_ticks();
}

uint64_t timer_uptime_seconds(void) {
    uint64_t now = timer_get_ticks();

    if (counter_freq == 0) {
        return 0;
    }

    return (now - boot_ticks) / counter_freq;
}
