#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>

struct framebuffer_info {
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint32_t rgb_order;
};

/* Returns an error message, or NULL on success. */
const char *framebuffer_test(const char *label, struct framebuffer_info *info);
const char *framebuffer_console_clear(void);
void framebuffer_console_putc(char ch);

#endif
