#include <stdint.h>
#include "mailbox.h"
#include "timer.h"

#define MMIO32(addr) (*(volatile uint32_t *)(addr))
#define MAILBOX_BASE         0xFE00B880UL
#define MAILBOX_READ         MMIO32(MAILBOX_BASE + 0x00)
#define MAILBOX_READ_STATUS  MMIO32(MAILBOX_BASE + 0x18)
#define MAILBOX_WRITE        MMIO32(MAILBOX_BASE + 0x20)
#define MAILBOX_WRITE_STATUS MMIO32(MAILBOX_BASE + 0x38)
#define MAILBOX_FULL         (1u << 31)
#define MAILBOX_EMPTY        (1u << 30)
#define PROPERTY_CHANNEL     8u

const char *mailbox_property_call(volatile void *message, int *response_pending) {
    uint32_t token = (uint32_t)(uintptr_t)message | PROPERTY_CHANNEL;
    uint64_t start = timer_uptime_seconds();
    while (MAILBOX_WRITE_STATUS & MAILBOX_FULL) {
        if (timer_uptime_seconds() - start >= 2) return "mailbox write timeout";
    }

    __asm__ volatile ("dsb sy" ::: "memory");
    MAILBOX_WRITE = token;
    *response_pending = 1;
    start = timer_uptime_seconds();
    for (;;) {
        if (!(MAILBOX_READ_STATUS & MAILBOX_EMPTY) && MAILBOX_READ == token) break;
        if (timer_uptime_seconds() - start >= 2) return "mailbox response timeout";
    }
    __asm__ volatile ("dsb sy" ::: "memory");
    *response_pending = 0;

    return 0;
}
