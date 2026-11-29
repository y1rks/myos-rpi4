#include <stdint.h>
#include "shell.h"
#include "uart.h"
#include "timer.h"
#include "memory.h"
#include "mmu.h"
#include "framebuffer.h"
#include "pcie.h"
#include "xhci.h"

#define INPUT_SIZE 128
#define MYOS_VERSION "v0.8-dev-usb-hubs"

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

static void shell_putc(char ch) {
    uart_putc(ch);
    framebuffer_console_putc(ch);
}

static void shell_puts(const char *text) {
    while (*text) shell_putc(*text++);
}

static void clear_hdmi_console(void) {
    const char *error = framebuffer_console_clear();
    if (error) {
        uart_puts("HDMI console: ");
        uart_puts(error);
        uart_puts("\r\n");
    }
}

static void start_usb_keyboard(void) {
    const char *error = xhci_start_keyboard();
    shell_puts("USB keyboard: ");
    shell_puts(error ? error : "ready");
    shell_puts("\r\n");
}

static void shell_put_uint64(uint64_t value) {
    char digits[20];
    unsigned int length = 0;
    do {
        digits[length++] = '0' + (value % 10);
        value /= 10;
    } while (value > 0);
    while (length > 0) shell_putc(digits[--length]);
}

static void shell_put_hex32(uint32_t value) {
    static const char digits[] = "0123456789abcdef";
    shell_puts("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        shell_putc(digits[(value >> shift) & 15u]);
    }
}

static void execute_command(const char *line) {
    if (str_equal(line, "help")) {
        shell_puts("Available commands:\r\n");
        shell_puts("  help\r\n");
        shell_puts("  version\r\n");
        shell_puts("  echo <text>\r\n");
        shell_puts("  clear\r\n");
        shell_puts("  uptime\r\n");
        shell_puts("  ticks\r\n");
        shell_puts("  meminfo\r\n");
        shell_puts("  memtest\r\n");
        shell_puts("  mmuinfo\r\n");
        shell_puts("  fbtest\r\n");
        shell_puts("  fbtext <text>\r\n");
        shell_puts("  usbinfo\r\n");
        shell_puts("  usbstart\r\n");
    } else if (str_equal(line, "version")) {
        shell_puts("MyOS " MYOS_VERSION "\r\n");
    } else if (str_equal(line, "clear")) {
        uart_puts("\x1b[2J\x1b[H");
        clear_hdmi_console();
    } else if (str_equal(line, "uptime")) {
        shell_puts("Uptime: ");
        shell_put_uint64(timer_uptime_seconds());
        shell_puts(" seconds\r\n");
    } else if (str_equal(line, "ticks")) {
        shell_puts("Timer interrupts: ");
        shell_put_uint64(timer_irq_count());
        shell_puts("\r\n");
    } else if (str_equal(line, "mmuinfo")) {
        shell_puts("MMU: ");
        shell_puts(mmu_is_enabled() ? "enabled\r\n" : "disabled\r\n");
        shell_puts("Mapping: identity (VA == PA)\r\n");
        shell_puts("RAM block: 0x00000000-0x3FFFFFFF Normal\r\n");
        shell_puts("PCIe block: 0xFD400000-0xFD5FFFFF Device\r\n");
        shell_puts("xHCI block: 0x600000000-0x6001FFFFF Device\r\n");
        shell_puts("MMIO blocks: 0xFE000000-0xFFFFFFFF Device\r\n");
        shell_puts("Translation granule: 4 KiB\r\n");
    } else if (str_equal(line, "usbinfo")) {
        struct pcie_probe probe;
        int found = pcie_probe_usb(&probe);
        shell_puts("PCIe status: ");
        shell_put_hex32(probe.status);
        shell_puts(", secondary bus: ");
        shell_put_uint64(probe.secondary_bus);
        shell_puts("\r\n");
        if (found) {
            shell_puts("USB host PCI ID: ");
            shell_put_hex32(probe.device_id);
            shell_puts(", class/revision: ");
            shell_put_hex32(probe.class_revision);
            shell_puts("\r\n");
        } else {
            shell_puts("USB host PCI configuration unavailable\r\n");
        }
    } else if (str_equal(line, "usbstart")) {
        uint32_t ports;
        const char *error = xhci_probe(&ports);
        shell_puts("USB: ");
        if (error) {
            shell_puts(error);
        } else {
            shell_puts("xHCI command completed, connected ports: ");
            shell_put_hex32(ports);
        }
        shell_puts("\r\n");
        if (!error) start_usb_keyboard();
    } else if (str_equal(line, "fbtext") || str_equal(line, "fbtext ")) {
        shell_puts("Usage: fbtext <text>\r\n");
    } else if (str_equal(line, "fbtest") || str_prefix(line, "fbtext ")) {
        const char *label = str_equal(line, "fbtest") ? "MYOS" : line + 7;
        struct framebuffer_info info;
        const char *error = framebuffer_test(label, &info);
        if (error) {
            shell_puts("Framebuffer: ");
            shell_puts(error);
            shell_puts("\r\n");
        } else {
            shell_puts("Framebuffer: ");
            shell_put_uint64(info.width);
            shell_putc('x');
            shell_put_uint64(info.height);
            shell_puts(", pitch ");
            shell_put_uint64(info.pitch);
            shell_puts(" bytes, 32 bpp ");
            shell_puts(info.rgb_order ? "RGB" : "BGR");
            shell_puts(", color bars drawn\r\n");
        }
    } else if (str_equal(line, "meminfo")) {
        shell_puts("Page size: ");
        shell_put_uint64(PAGE_SIZE);
        shell_puts(" bytes\r\nPool: ");
        shell_put_uint64(memory_total_pages());
        shell_puts(" pages (262144 bytes)\r\nUsed: ");
        shell_put_uint64(memory_used_pages());
        shell_puts(" pages\r\nFree: ");
        shell_put_uint64(memory_free_pages());
        shell_puts(" pages\r\n");
    } else if (str_equal(line, "memtest")) {
        shell_puts("Page allocator self-test: ");
        shell_puts(memory_self_test() ? "PASS\r\n" : "FAIL\r\n");
    } else if (str_equal(line, "echo")) {
        shell_puts("\r\n");
    } else if (str_prefix(line, "echo ")) {
        shell_puts(line + 5);
        shell_puts("\r\n");
    } else {
        shell_puts("Unknown command: ");
        shell_puts(line);
        shell_puts("\r\n");
    }
}

void shell_run(void) {
    char input[INPUT_SIZE];
    unsigned int length = 0;
    int previous_cr = 0;

    clear_hdmi_console();
    shell_puts("Welcome to MyOS " MYOS_VERSION "!\r\n\r\n");
    start_usb_keyboard();
    shell_puts("myos> ");

    while (1) {
        int input_byte = uart_try_getc();
        if (input_byte < 0) input_byte = xhci_keyboard_getc();
        if (input_byte < 0) continue;
        char ch = (char)input_byte;
        if (ch == '\r' || ch == '\n') {
            if (ch == '\n' && previous_cr) {
                previous_cr = 0;
                continue;
            }
            previous_cr = (ch == '\r');
            shell_puts("\r\n");
            input[length] = '\0';
            if (length > 0) execute_command(input);
            length = 0;
            shell_puts("myos> ");
        } else if (ch == '\b' || ch == 127) {
            previous_cr = 0;
            if (length > 0) {
                length--;
                shell_puts("\b \b");
            }
        } else {
            previous_cr = 0;
            if (ch >= 32 && ch <= 126 && length < INPUT_SIZE - 1) {
                input[length++] = ch;
                shell_putc(ch);
            }
        }
    }
}
