#include <stdint.h>
#include "timer.h"

static uint64_t boot_ticks;
static uint64_t counter_freq;
static volatile uint64_t interrupt_ticks;

static uint64_t timer_get_ticks(void) {
    uint64_t ticks;
    __asm__ volatile ("isb\n mrs %0, cntvct_el0" : "=r"(ticks) :: "memory");
    return ticks;
}

void timer_init(void) {
    __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(counter_freq));
    boot_ticks = timer_get_ticks();
}

void timer_delay_us(uint32_t microseconds) {
    uint64_t duration = (counter_freq * microseconds + 999999u) / 1000000u;
    uint64_t start = timer_get_ticks();
    while (timer_get_ticks() - start < duration) {}
}

uint64_t timer_uptime_seconds(void) {
    if (counter_freq == 0) return 0;
    return (timer_get_ticks() - boot_ticks) / counter_freq;
}

void timer_irq_start(void) {
    uint64_t interval = counter_freq; // every 1 second
    __asm__ volatile (
        "msr cntp_tval_el0, %0\n"
        :: "r"(interval) : "memory"
    );
    uint64_t enable = 1;
    __asm__ volatile ("msr cntp_ctl_el0, %0\n isb" :: "r"(enable) : "memory");
}

void timer_irq_on_tick(void) {
    uint64_t interval = counter_freq;
    __asm__ volatile ("msr cntp_tval_el0, %0" :: "r"(interval) : "memory");
    interrupt_ticks++;
}

uint64_t timer_irq_count(void) {
    return interrupt_ticks;
}
