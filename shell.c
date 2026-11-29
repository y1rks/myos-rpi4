#include <stdint.h>
#include "shell.h"
#include "uart.h"
#include "timer.h"
#include "memory.h"
#include "mmu.h"
#include "framebuffer.h"

#define INPUT_SIZE 128
#define MYOS_VERSION "v0.8-dev"

static int str_equal(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static int str_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        if (*s++ != *prefix++) return 0;
    }
    return 1;
}

static void uart_put_uint64(uint64_t value) {
    char digits[20];
    unsigned int length = 0;
    do {
        digits[length++] = '0' + (value % 10);
        value /= 10;
    } while (value > 0);
    while (length > 0) uart_putc(digits[--length]);
}

static void execute_command(const char *line) {
    if (str_equal(line, "help")) {
        uart_puts("Available commands:\r\n");
        uart_puts("  help\r\n");
        uart_puts("  version\r\n");
        uart_puts("  echo <text>\r\n");
        uart_puts("  clear\r\n");
        uart_puts("  uptime\r\n");
        uart_puts("  ticks\r\n");
        uart_puts("  meminfo\r\n");
        uart_puts("  memtest\r\n");
        uart_puts("  mmuinfo\r\n");
        uart_puts("  fbtest\r\n");
        uart_puts("  fbtext <text>\r\n");
    } else if (str_equal(line, "version")) {
        uart_puts("MyOS " MYOS_VERSION "\r\n");
    } else if (str_equal(line, "clear")) {
        uart_puts("\x1b[2J\x1b[H");
    } else if (str_equal(line, "uptime")) {
        uart_puts("Uptime: ");
        uart_put_uint64(timer_uptime_seconds());
        uart_puts(" seconds\r\n");
    } else if (str_equal(line, "ticks")) {
        uart_puts("Timer interrupts: ");
        uart_put_uint64(timer_irq_count());
        uart_puts("\r\n");
    } else if (str_equal(line, "mmuinfo")) {
        uart_puts("MMU: ");
        uart_puts(mmu_is_enabled() ? "enabled\r\n" : "disabled\r\n");
        uart_puts("Mapping: identity (VA == PA)\r\n");
        uart_puts("RAM block: 0x00000000-0x3FFFFFFF Normal\r\n");
        uart_puts("MMIO blocks: 0xFE000000-0xFFFFFFFF Device\r\n");
        uart_puts("Translation granule: 4 KiB\r\n");
    } else if (str_equal(line, "fbtext") || str_equal(line, "fbtext ")) {
        uart_puts("Usage: fbtext <text>\r\n");
    } else if (str_equal(line, "fbtest") || str_prefix(line, "fbtext ")) {
        const char *label = str_equal(line, "fbtest") ? "MYOS" : line + 7;
        struct framebuffer_info info;
        const char *error = framebuffer_test(label, &info);
        if (error) {
            uart_puts("Framebuffer: ");
            uart_puts(error);
            uart_puts("\r\n");
        } else {
            uart_puts("Framebuffer: ");
            uart_put_uint64(info.width);
            uart_putc('x');
            uart_put_uint64(info.height);
            uart_puts(", pitch ");
            uart_put_uint64(info.pitch);
            uart_puts(" bytes, 32 bpp ");
            uart_puts(info.rgb_order ? "RGB" : "BGR");
            uart_puts(", color bars drawn\r\n");
        }
    } else if (str_equal(line, "meminfo")) {
        uart_puts("Page size: ");
        uart_put_uint64(PAGE_SIZE);
        uart_puts(" bytes\r\nPool: ");
        uart_put_uint64(memory_total_pages());
        uart_puts(" pages (262144 bytes)\r\nUsed: ");
        uart_put_uint64(memory_used_pages());
        uart_puts(" pages\r\nFree: ");
        uart_put_uint64(memory_free_pages());
        uart_puts(" pages\r\n");
    } else if (str_equal(line, "memtest")) {
        uart_puts("Page allocator self-test: ");
        uart_puts(memory_self_test() ? "PASS\r\n" : "FAIL\r\n");
    } else if (str_equal(line, "echo")) {
        uart_puts("\r\n");
    } else if (str_prefix(line, "echo ")) {
        uart_puts(line + 5);
        uart_puts("\r\n");
    } else {
        uart_puts("Unknown command: ");
        uart_puts(line);
        uart_puts("\r\n");
    }
}

void shell_run(void) {
    char input[INPUT_SIZE];
    unsigned int length = 0;
    int previous_cr = 0;

    uart_puts("Welcome to MyOS " MYOS_VERSION "!\r\n\r\n");
    uart_puts("myos> ");

    while (1) {
        char ch = uart_getc();
        if (ch == '\r' || ch == '\n') {
            if (ch == '\n' && previous_cr) {
                previous_cr = 0;
                continue;
            }
            previous_cr = (ch == '\r');
            uart_puts("\r\n");
            input[length] = '\0';
            if (length > 0) execute_command(input);
            length = 0;
            uart_puts("myos> ");
        } else if (ch == '\b' || ch == 127) {
            previous_cr = 0;
            if (length > 0) {
                length--;
                uart_puts("\b \b");
            }
        } else {
            previous_cr = 0;
            if (ch >= 32 && ch <= 126 && length < INPUT_SIZE - 1) {
                input[length++] = ch;
                uart_putc(ch);
            }
        }
    }
}
