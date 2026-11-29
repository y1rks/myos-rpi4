#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

void timer_delay_us(uint32_t microseconds);

void timer_init(void);
uint64_t timer_uptime_seconds(void);
void timer_irq_start(void);
void timer_irq_on_tick(void);
uint64_t timer_irq_count(void);

#endif
