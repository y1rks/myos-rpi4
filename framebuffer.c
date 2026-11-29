#include "framebuffer.h"
#include "timer.h"
#include "uart.h"

#define MMIO32(addr) (*(volatile uint32_t *)(addr))
#define MAILBOX_BASE         0xFE00B880UL
#define MAILBOX_READ         MMIO32(MAILBOX_BASE + 0x00)
#define MAILBOX_READ_STATUS  MMIO32(MAILBOX_BASE + 0x18)
#define MAILBOX_WRITE        MMIO32(MAILBOX_BASE + 0x20)
#define MAILBOX_WRITE_STATUS MMIO32(MAILBOX_BASE + 0x38)
#define MAILBOX_FULL         (1u << 31)
#define MAILBOX_EMPTY        (1u << 30)
#define PROPERTY_CHANNEL     8u
#define RESPONSE_OK          0x80000000u
#define RESPONSE_PARTIAL     0x80000001u
#define RAM_END              0x40000000u

struct property_tag {
    uint32_t id;
    uint32_t size;
    uint32_t response;
};

struct property_message {
    uint32_t size;
    uint32_t response;
    struct property_tag physical;
    uint32_t width, height;
    struct property_tag virtual;
    uint32_t virtual_width, virtual_height;
    struct property_tag offset;
    uint32_t x, y;
    struct property_tag depth;
    uint32_t bits_per_pixel;
    struct property_tag order;
    uint32_t rgb_order;
    struct property_tag alpha;
    uint32_t alpha_mode;
    struct property_tag allocate;
    uint32_t bus_address, buffer_size;
    struct property_tag get_pitch;
    uint32_t pitch;
    uint32_t end;
};

static const struct property_message request = {
    .size = sizeof(struct property_message),
    .physical = {0x00048003, 8, 0},
    .width = 640, .height = 480,
    .virtual = {0x00048004, 8, 0},
    .virtual_width = 640, .virtual_height = 480,
    .offset = {0x00048009, 8, 0},
    .depth = {0x00048005, 4, 0},
    .bits_per_pixel = 32,
    .order = {0x00048006, 4, 0},
    .rgb_order = 1,
    .alpha = {0x00048007, 4, 0},
    .alpha_mode = 2, /* Ignore alpha. */
    .allocate = {0x00040001, 8, 0},
    .bus_address = 4096, /* Allocation alignment on request. */
    .get_pitch = {0x00040008, 4, 0},
};

static volatile struct property_message message __attribute__((aligned(16)));
static int response_pending;
static uintptr_t framebuffer_base;
static struct framebuffer_info framebuffer;
extern char __stack_top[];

static void print_response(const char *name, uint32_t code) {
    static const char hex[] = "0123456789abcdef";
    uart_puts(name);
    uart_puts("=0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        uart_putc(hex[(code >> shift) & 15u]);
    }
}

static const char *allocate_framebuffer(void) {
    /* A timed-out request may still be using the shared buffer. */
    if (response_pending) return "previous request still pending; reboot to retry";

    const unsigned char *source = (const unsigned char *)&request;
    volatile unsigned char *destination = (volatile unsigned char *)&message;
    for (unsigned i = 0; i < sizeof(message); i++) {
        destination[i] = source[i];
    }
    uint32_t token = (uint32_t)(uintptr_t)&message | PROPERTY_CHANNEL;
    uint64_t start = timer_uptime_seconds();
    while (MAILBOX_WRITE_STATUS & MAILBOX_FULL) {
        if (timer_uptime_seconds() - start >= 2) return "mailbox write timeout";
    }

    __asm__ volatile ("dsb sy" ::: "memory");
    MAILBOX_WRITE = token;
    response_pending = 1;
    start = timer_uptime_seconds();
    for (;;) {
        if (!(MAILBOX_READ_STATUS & MAILBOX_EMPTY) && MAILBOX_READ == token) break;
        if (timer_uptime_seconds() - start >= 2) return "mailbox response timeout";
    }
    __asm__ volatile ("dsb sy" ::: "memory");
    response_pending = 0;

    uint32_t status = message.response;
    if ((status != RESPONSE_OK && status != RESPONSE_PARTIAL) ||
        message.physical.response < (RESPONSE_OK | 8u) ||
        message.virtual.response < (RESPONSE_OK | 8u) ||
        message.offset.response < (RESPONSE_OK | 8u) ||
        message.depth.response < (RESPONSE_OK | 4u) ||
        message.order.response < (RESPONSE_OK | 4u) ||
        message.alpha.response < (RESPONSE_OK | 4u) ||
        message.allocate.response < (RESPONSE_OK | 8u) ||
        message.get_pitch.response < (RESPONSE_OK | 4u)) {
        print_response("Mailbox", status);
        print_response(" physical", message.physical.response);
        print_response(" virtual", message.virtual.response);
        print_response(" offset", message.offset.response);
        uart_puts("\r\n");
        print_response("Tags: depth", message.depth.response);
        print_response(" order", message.order.response);
        print_response(" alpha", message.alpha.response);
        print_response(" allocate", message.allocate.response);
        print_response(" pitch", message.get_pitch.response);
        uart_puts("\r\n");
        return "mailbox response failed validation";
    }

    uint32_t width = message.width;
    uint32_t height = message.height;
    uint32_t pitch = message.pitch;
    uint32_t rgb_order = message.rgb_order;
    uint32_t size = message.buffer_size;
    uint32_t bus_address = message.bus_address;
    if (status == RESPONSE_PARTIAL) {
        print_response("Mailbox partial", status);
        print_response(" width", width);
        print_response(" height", height);
        print_response(" pitch", pitch);
        print_response(" address", bus_address);
        print_response(" size", size);
        uart_puts("\r\n");
    }
    /* Strip the VideoCore alias bits for the Pi 4's low 1 GiB mapping. */
    uintptr_t base = bus_address & (RAM_END - 1u);
    if (width < 3 || height == 0 || message.virtual_width < width ||
        message.virtual_height < height || message.x != 0 || message.y != 0 ||
        message.bits_per_pixel != 32 || rgb_order > 1 || message.alpha_mode != 2) {
        return "unsupported framebuffer mode";
    }
    if ((base & 3u) || (pitch & 3u) || pitch < (uint64_t)width * 4u ||
        (uint64_t)pitch * height > size || base < (uintptr_t)__stack_top ||
        size > RAM_END - base) {
        return "invalid framebuffer address, pitch, or size";
    }

    framebuffer = (struct framebuffer_info){width, height, pitch, rgb_order};
    framebuffer_base = base;
    return 0;
}

static void draw_label(const char *text) {
    enum { WIDTH = 5, HEIGHT = 7, SCALE = 4, MARGIN = 16, ADVANCE = 6 };
    /* One byte per row, with bit 4 at the left edge of each glyph. */
    static const uint8_t letters[][HEIGHT] = {
        {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, /* A */
        {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}, /* B */
        {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e}, /* C */
        {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}, /* D */
        {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}, /* E */
        {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10}, /* F */
        {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0f}, /* G */
        {0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, /* H */
        {0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e}, /* I */
        {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0c}, /* J */
        {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, /* K */
        {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f}, /* L */
        {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11}, /* M */
        {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, /* N */
        {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}, /* O */
        {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}, /* P */
        {0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d}, /* Q */
        {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11}, /* R */
        {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e}, /* S */
        {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* T */
        {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}, /* U */
        {0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04}, /* V */
        {0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11}, /* W */
        {0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11}, /* X */
        {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04}, /* Y */
        {0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f}, /* Z */
    };
    static const uint8_t digits[][HEIGHT] = {
        {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}, /* 0 */
        {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e}, /* 1 */
        {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f}, /* 2 */
        {0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e}, /* 3 */
        {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}, /* 4 */
        {0x1f, 0x10, 0x10, 0x1e, 0x01, 0x01, 0x1e}, /* 5 */
        {0x0e, 0x10, 0x10, 0x1e, 0x11, 0x11, 0x0e}, /* 6 */
        {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, /* 7 */
        {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}, /* 8 */
        {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x01, 0x0e}, /* 9 */
    };
    static const uint8_t unknown[HEIGHT] = {0x0e, 0x11, 0x01, 0x02, 0x04, 0, 0x04};
    if (framebuffer.height < MARGIN + HEIGHT * SCALE) return;

    for (unsigned left = MARGIN; *text && left + WIDTH * SCALE <= framebuffer.width;
         left += ADVANCE * SCALE, text++) {
        char ch = *text;
        if (ch == ' ') continue;
        if (ch >= 'a' && ch <= 'z') ch = ch - 'a' + 'A';
        const uint8_t *glyph = unknown;
        if (ch >= 'A' && ch <= 'Z') glyph = letters[ch - 'A'];
        else if (ch >= '0' && ch <= '9') glyph = digits[ch - '0'];

        for (unsigned y = 0; y < HEIGHT * SCALE; y++) {
            volatile uint32_t *row = (volatile uint32_t *)(
                framebuffer_base + (uintptr_t)(MARGIN + y) * framebuffer.pitch);
            uint8_t bits = glyph[y / SCALE];
            for (unsigned x = 0; x < WIDTH * SCALE; x++) {
                if (bits & (1u << (WIDTH - 1 - x / SCALE))) {
                    row[left + x] = 0xffffffffu;
                }
            }
        }
    }
}

const char *framebuffer_test(const char *label, struct framebuffer_info *info) {
    if (!framebuffer_base) {
        const char *error = allocate_framebuffer();
        if (error) return error;
    }

    /* On little-endian ARM, RGB puts red in the low byte. */
    uint32_t red = framebuffer.rgb_order ? 0xff0000ffu : 0xffff0000u;
    uint32_t blue = framebuffer.rgb_order ? 0xffff0000u : 0xff0000ffu;
    uint32_t first_edge = framebuffer.width / 3;
    uint32_t second_edge = framebuffer.width * 2 / 3;
    for (uint32_t y = 0; y < framebuffer.height; y++) {
        volatile uint32_t *row =
            (volatile uint32_t *)(framebuffer_base + (uintptr_t)y * framebuffer.pitch);
        for (uint32_t x = 0; x < framebuffer.width; x++) {
            row[x] = x < first_edge ? red : (x < second_edge ? 0xff00ff00u : blue);
        }
    }
    draw_label(label);
    __asm__ volatile ("dsb sy" ::: "memory");
    *info = framebuffer;
    return 0;
}
