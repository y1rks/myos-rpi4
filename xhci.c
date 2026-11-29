#include "xhci.h"
#include "hid_keyboard.h"
#include "pcie.h"
#include "timer.h"
#include "uart.h"

#define RUN (1u << 0)
#define RESET (1u << 1)
#define HALTED (1u << 0)
#define NOT_READY (1u << 11)
#define CYCLE (1u << 0)
#define TRB_TYPE(type) ((type) << 10)

/* VL805 advertises 31 scratchpad buffers. */
enum { RING_ENTRIES = 64, MAX_SCRATCHPADS = 31, PAGE_SIZE = 4096 };
enum { USB_DEVICE_SLOTS = 3 };

struct trb {
    uint64_t parameter;
    uint32_t status;
    uint32_t control;
};

struct event_segment {
    uint64_t base;
    uint32_t entries;
    uint32_t reserved;
};

/* The PCIe DMA window preserves these identity-mapped RAM addresses. */
struct ring {
    volatile struct trb entries[RING_ENTRIES] __attribute__((aligned(PAGE_SIZE)));
    unsigned enqueue;
    unsigned cycle;
};

struct usb_device {
    struct ring control;
    uint32_t output[32 * 16] __attribute__((aligned(64)));
    unsigned slot;
    unsigned speed;
    unsigned root_port;
    unsigned route;
    unsigned depth;
    unsigned tt_slot;
    unsigned tt_port;
};

static struct ring command_ring;
static struct ring keyboard_ring;
static struct usb_device devices[USB_DEVICE_SLOTS];
static uint32_t input_context[33 * 16] __attribute__((aligned(64)));
static volatile uint8_t usb_data[1024] __attribute__((aligned(PAGE_SIZE)));
static volatile uint8_t keyboard_report[64] __attribute__((aligned(64)));
static uint8_t configuration[sizeof(usb_data)];
static struct hid_keyboard keyboard_layout;
static volatile struct trb event_ring[RING_ENTRIES] __attribute__((aligned(PAGE_SIZE)));
static volatile struct event_segment event_table __attribute__((aligned(64)));
static uint64_t device_contexts[256] __attribute__((aligned(64)));
static uint64_t scratch_pointers[MAX_SCRATCHPADS] __attribute__((aligned(64)));
static uint8_t scratch[MAX_SCRATCHPADS][PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static uintptr_t operational;
static uintptr_t doorbells;
static uintptr_t interrupter;
static unsigned event_index;
static unsigned event_cycle = CYCLE;
static unsigned context_words;
static uint32_t port_count;
static int running;
static int attempted;

static uint32_t read_reg(uintptr_t base, unsigned offset) {
    return *(volatile uint32_t *)(base + offset);
}

static void write_reg(uintptr_t base, unsigned offset, uint32_t value) {
    *(volatile uint32_t *)(base + offset) = value;
}

static void write_address(uintptr_t base, unsigned offset, uint64_t value) {
    write_reg(base, offset, (uint32_t)value);
    write_reg(base, offset + 4, (uint32_t)(value >> 32));
}

static int wait_bits(uintptr_t base, unsigned offset, uint32_t mask, uint32_t wanted) {
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        if ((read_reg(base, offset) & mask) == wanted) return 1;
        timer_delay_us(1000);
    }
    return 0;
}

static void reset_ring(struct ring *ring) {
    for (unsigned i = 0; i < RING_ENTRIES; i++) ring->entries[i].control = 0;
    ring->enqueue = 0;
    ring->cycle = CYCLE;
    ring->entries[RING_ENTRIES - 1].parameter = (uintptr_t)ring->entries;
    ring->entries[RING_ENTRIES - 1].status = 0;
}

static uintptr_t queue_trb(struct ring *ring, uint64_t parameter, uint32_t status,
                           uint32_t control) {
    volatile struct trb *entry = &ring->entries[ring->enqueue++];
    unsigned cycle = ring->cycle;
    if (ring->enqueue == RING_ENTRIES - 1) {
        ring->entries[RING_ENTRIES - 1].control = TRB_TYPE(6) | (1u << 1) | cycle;
        ring->enqueue = 0;
        ring->cycle ^= CYCLE;
    }
    entry->parameter = parameter;
    entry->status = status;
    __asm__ volatile ("dsb sy" ::: "memory");
    entry->control = control | cycle;
    return (uintptr_t)entry;
}

static void ring_doorbell(unsigned slot, unsigned target) {
    __asm__ volatile ("dsb sy" ::: "memory");
    write_reg(doorbells, slot * 4, target);
}

static int take_event(struct trb *event) {
    volatile struct trb *entry = &event_ring[event_index];
    uint32_t control = entry->control;
    if ((control & CYCLE) != event_cycle) return 0;
    __asm__ volatile ("dsb sy" ::: "memory");
    event->parameter = entry->parameter;
    event->status = entry->status;
    event->control = control;
    if (++event_index == RING_ENTRIES) {
        event_index = 0;
        event_cycle ^= CYCLE;
    }
    write_address(interrupter, 0x18, (uintptr_t)&event_ring[event_index] | (1u << 3));
    return 1;
}

/* Without a completion, leave the submitted buffers owned by the controller. */
static int transfer_timed_out;

static void log_completion(const char *label, unsigned code) {
    static const char digits[] = "0123456789abcdef";
    uart_puts(label);
    uart_putc(digits[(code >> 4) & 15u]);
    uart_putc(digits[code & 15u]);
    uart_puts("\r\n");
}

static unsigned wait_completion(unsigned type, uintptr_t pointer, unsigned *slot) {
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        for (unsigned i = 0; i < RING_ENTRIES; i++) {
            struct trb event;
            if (!take_event(&event)) break;
            if (((event.control >> 10) & 63u) != type) continue;
            unsigned code = event.status >> 24;
            /* Transfer errors may point at an earlier TRB in the same TD. */
            if (event.parameter != pointer && (type != 32 || code == 1)) continue;
            if (slot) *slot = event.control >> 24;
            return code;
        }
        timer_delay_us(1000);
    }
    transfer_timed_out = 1;
    return 0;
}

static unsigned command(unsigned type, unsigned slot, uintptr_t input, unsigned *result_slot) {
    if (transfer_timed_out) return 0;
    uintptr_t trb = queue_trb(&command_ring, input, 0, TRB_TYPE(type) | (slot << 24));
    ring_doorbell(0, 0);
    unsigned code = wait_completion(33, trb, result_slot);
    if (code != 1) log_completion("[xhci] command completion=0x", code);
    return code;
}

static const char *start_controller(void) {
    const char *error = pcie_enable_xhci();
    if (error) return error;

    const uintptr_t base = XHCI_MMIO_BASE;
    uart_puts("[xhci] reading capabilities\r\n");
    uint32_t capability = read_reg(base, 0);
    unsigned length = capability & 0xffu;
    if (length < 0x20 || (length & 3u) || (capability >> 16) < 0x0100u ||
        capability == UINT32_MAX) return "invalid xHCI capability header";
    uint32_t params1 = read_reg(base, 4);
    uint32_t params2 = read_reg(base, 8);
    unsigned slots = params1 & 0xffu;
    port_count = params1 >> 24;
    unsigned scratch_count = (((params2 >> 21) & 31u) << 5) | (params2 >> 27);
    unsigned doorbell = read_reg(base, 0x14) & ~3u;
    unsigned runtime = read_reg(base, 0x18) & ~31u;
    if (!slots || !port_count || port_count > 32) return "invalid xHCI slot or port count";
    if (scratch_count > MAX_SCRATCHPADS) return "too many xHCI scratchpad buffers";
    if (doorbell < length || doorbell > XHCI_MMIO_SIZE - 12 ||
        runtime < length || runtime > XHCI_MMIO_SIZE - 0x40) {
        return "invalid xHCI doorbell or runtime register offset";
    }

    if (slots < USB_DEVICE_SLOTS) return "too few xHCI device slots";
    context_words = (read_reg(base, 0x10) & (1u << 2)) ? 16 : 8;
    operational = base + length;
    doorbells = base + doorbell;
    interrupter = base + runtime + 0x20;
    if (!wait_bits(operational, 4, NOT_READY, 0)) return "xHCI not ready";
    write_reg(operational, 0, 0);
    if (!wait_bits(operational, 4, HALTED, HALTED)) return "xHCI halt timed out";
    write_reg(operational, 0, RESET);
    if (!wait_bits(operational, 0, RESET, 0) ||
        !wait_bits(operational, 4, NOT_READY, 0)) return "xHCI reset timed out";
    if (!(read_reg(operational, 8) & 1u)) return "xHCI does not support 4 KiB pages";

    if (scratch_count) {
        for (unsigned i = 0; i < scratch_count; i++) {
            scratch_pointers[i] = (uintptr_t)&scratch[i][0];
        }
        device_contexts[0] = (uintptr_t)scratch_pointers;
    }
    event_table.base = (uintptr_t)event_ring;
    event_table.entries = RING_ENTRIES;
    reset_ring(&command_ring);
    __asm__ volatile ("dsb sy" ::: "memory");

    write_reg(operational, 0x38, USB_DEVICE_SLOTS); /* Two hubs and one keyboard. */
    write_address(operational, 0x30, (uintptr_t)device_contexts);
    write_address(operational, 0x18, (uintptr_t)command_ring.entries | CYCLE);
    write_reg(interrupter, 8, 1); /* One event ring segment. */
    write_address(interrupter, 0x18, (uintptr_t)event_ring);
    write_address(interrupter, 0x10, (uintptr_t)&event_table);
    write_reg(operational, 0, RUN);
    if (!wait_bits(operational, 4, HALTED, 0)) return "xHCI start timed out";

    uart_puts("[xhci] waiting for command completion\r\n");
    unsigned completion = command(23, 0, 0, 0);
    if (completion == 0) return "xHCI command timed out";
    return completion == 1 ? 0 : "xHCI command failed";
}

const char *xhci_probe(uint32_t *connected_ports) {
    if (!running) {
        if (attempted) return "xHCI initialization already attempted; reboot to retry";
        attempted = 1;
        const char *error = start_controller();
        if (error) return error;
        running = 1;
    }
    *connected_ports = 0;
    for (unsigned port = 0; port < port_count; port++) {
        if (read_reg(operational, 0x400 + port * 16) & 1u) {
            *connected_ports |= 1u << port;
        }
    }
    return 0;
}

static const char *keyboard_error;
static unsigned keyboard_slot;
static unsigned keyboard_dci;
static uintptr_t keyboard_transfer;
static uint8_t previous_keys[HID_KEY_BYTES];
static char key_queue[32];
static unsigned keyboard_report_size;
static unsigned key_count;
static unsigned key_read;
static int caps_lock;

static void clear_context(void) {
    for (unsigned i = 0; i < sizeof(input_context) / sizeof(input_context[0]); i++) {
        input_context[i] = 0;
    }
}

static uint32_t *slot_context(void) {
    return &input_context[context_words];
}

static uint32_t *endpoint_context(unsigned dci) {
    return &input_context[(dci + 1) * context_words];
}

static void set_endpoint(unsigned dci, unsigned type, unsigned packet,
                         unsigned interval, const struct ring *ring) {
    uint32_t *ep = endpoint_context(dci);
    ep[0] = interval << 16;
    ep[1] = ((packet & 0xffffu) << 16) | (type << 3) | (3u << 1);
    ep[2] = (uint32_t)(uintptr_t)ring->entries | CYCLE;
    ep[4] = type == 7 ? ((packet & 0xffffu) << 16) | 8u : 8u;
}

/* USB control transfer on endpoint zero. All reads use the shared DMA buffer. */
static int control(struct usb_device *dev, unsigned request_type, unsigned request,
                   unsigned value, unsigned index, unsigned length) {
    if (transfer_timed_out || length > sizeof(usb_data)) return 0;
    for (unsigned i = 0; i < length; i++) usb_data[i] = 0;

    int in = (request_type & 0x80u) != 0;
    uint64_t setup = request_type | (request << 8) | ((uint64_t)value << 16) |
                     ((uint64_t)index << 32) | ((uint64_t)length << 48);
    uint32_t transfer_type = length ? (in ? 3u : 2u) : 0;
    queue_trb(&dev->control, setup, 8, TRB_TYPE(2) | (1u << 6) | (transfer_type << 16));
    if (length) {
        queue_trb(&dev->control, (uintptr_t)usb_data, length, TRB_TYPE(3) |
                  (in ? (1u << 16) : 0));
    }
    uintptr_t status = queue_trb(&dev->control, 0, 0, TRB_TYPE(4) | (1u << 5) |
                                 ((length && in) ? 0 : (1u << 16)));
    ring_doorbell(dev->slot, 1);
    unsigned code = wait_completion(32, status, 0);
    if (code != 1) log_completion("[usb] control completion=0x", code);
    return code == 1;
}

static void release_device(struct usb_device *dev) {
    if (!dev->slot) return;
    if (command(10, dev->slot, 0, 0) != 1) {
        transfer_timed_out = 1;
        return;
    }
    device_contexts[dev->slot] = 0;
    dev->slot = 0;
}

static int address_device(struct usb_device *dev, unsigned port, unsigned speed,
                          const struct usb_device *hub) {
    if (command(9, 0, 0, &dev->slot) != 1 || !dev->slot ||
        dev->slot > USB_DEVICE_SLOTS) return 0;
    reset_ring(&dev->control);
    for (unsigned i = 0; i < sizeof(dev->output) / sizeof(dev->output[0]); i++) {
        dev->output[i] = 0;
    }
    device_contexts[dev->slot] = (uintptr_t)dev->output;
    dev->speed = speed;
    dev->root_port = hub ? hub->root_port : port;
    dev->depth = hub ? hub->depth + 1 : 0;
    dev->route = hub ? hub->route | (port << (4 * hub->depth)) : 0;
    dev->tt_slot = 0;
    dev->tt_port = 0;
    if (hub && speed < 3) {
        dev->tt_slot = hub->speed == 3 ? hub->slot : hub->tt_slot;
        dev->tt_port = hub->speed == 3 ? port : hub->tt_port;
    }

    clear_context();
    input_context[1] = 3; /* Add the slot and endpoint zero contexts. */
    uint32_t *slot = slot_context();
    slot[0] = (1u << 27) | (speed << 20) | dev->route;
    slot[1] = dev->root_port << 16;
    slot[2] = dev->tt_slot | (dev->tt_port << 8);
    unsigned packet = speed == 3 ? 64 : 8;
    set_endpoint(1, 4, packet, 0, &dev->control);
    if (command(11, dev->slot, (uintptr_t)input_context, 0) != 1) return 0;

    if (speed == 1) {
        if (!control(dev, 0x80, 6, 0x0100, 0, 8)) return 0;
        packet = usb_data[7];
        if (packet != 8 && packet != 16 && packet != 32 && packet != 64) return 0;
        if (packet != 8) {
            clear_context();
            input_context[1] = 2;
            endpoint_context(1)[1] = packet << 16;
            if (command(13, dev->slot, (uintptr_t)input_context, 0) != 1) return 0;
        }
    }
    if (!control(dev, 0x80, 6, 0x0100, 0, 18) || usb_data[0] != 18) return 0;
    log_completion("[usb] device class=0x", usb_data[4]);
    log_completion("[usb] vendor ID high byte=0x", usb_data[9]);
    log_completion("[usb] vendor ID low byte=0x", usb_data[8]);
    return 1;
}

static void copy_slot_context(const struct usb_device *dev) {
    uint32_t *slot = slot_context();
    for (unsigned i = 0; i < 3; i++) slot[i] = dev->output[i];
}

static unsigned descriptor16(unsigned offset) {
    return usb_data[offset] | ((unsigned)usb_data[offset + 1] << 8);
}

static unsigned read_configuration(struct usb_device *dev) {
    if (!control(dev, 0x80, 6, 0x0200, 0, 9) || usb_data[1] != 2) return 0;
    unsigned length = descriptor16(2);
    if (length < 9 || length > sizeof(usb_data)) return 0;
    return control(dev, 0x80, 6, 0x0200, 0, length) ? length : 0;
}

static void queue_keyboard_report(void) {
    keyboard_transfer = queue_trb(&keyboard_ring, (uintptr_t)keyboard_report, keyboard_report_size,
                                  TRB_TYPE(1) | (1u << 5) | (1u << 2));
    ring_doorbell(keyboard_slot, keyboard_dci);
}

static int configure_keyboard(struct usb_device *dev) {
    unsigned length = read_configuration(dev);
    if (!length) return 0;
    for (unsigned i = 0; i < length; i++) configuration[i] = usb_data[i];
    unsigned config = configuration[5];
    int keyboard_interface = -1;
    unsigned report_length = 0;
    int boot = 0;
    int configured = 0;
    for (unsigned offset = 0; offset + 2 <= length;) {
        unsigned size = configuration[offset];
        if (size < 2 || size > length - offset) break;
        unsigned type = configuration[offset + 1];
        const uint8_t *descriptor = &configuration[offset];
        offset += size;
        if (type == 4 && size >= 9) {
            keyboard_interface = descriptor[3] == 0 && descriptor[5] == 3
                ? descriptor[2] : -1;
            boot = descriptor[6] == 1 && descriptor[7] == 1;
            report_length = 0;
            log_completion("[usb] interface class=0x", descriptor[5]);
        } else if (type == 0x21 && size >= 9 && keyboard_interface >= 0) {
            for (unsigned entry = 6; entry + 3 <= size; entry += 3) {
                if (descriptor[entry] == 0x22) {
                    report_length = descriptor[entry + 1] | ((unsigned)descriptor[entry + 2] << 8);
                    break;
                }
            }
        } else if (type == 5 && size >= 7 && keyboard_interface >= 0) {
            unsigned address = descriptor[2];
            unsigned packet = (descriptor[4] | ((unsigned)descriptor[5] << 8)) & 0x7ffu;
            unsigned interval = descriptor[6];
            if ((address & 0x80u) && (address & 15u) && (descriptor[3] & 3u) == 3 &&
                packet && packet <= sizeof(keyboard_report) && interval) {
                unsigned dci = (address & 15u) * 2 + 1;
                int use_boot = boot && packet >= 8;
                if (!use_boot && (!report_length || report_length > sizeof(usb_data))) continue;
                if (!configured && !control(dev, 0, 9, config, 0, 0)) {
                    keyboard_error = "USB device rejected configuration";
                    return 0;
                }
                configured = 1;
                if (use_boot) {
                    if (!control(dev, 0x21, 0x0b, 0, (unsigned)keyboard_interface, 0)) {
                        keyboard_error = "USB keyboard rejected boot protocol";
                        return 0;
                    }
                    hid_keyboard_boot(&keyboard_layout);
                    keyboard_report_size = 8;
                } else {
                    if (!control(dev, 0x81, 6, 0x2200, (unsigned)keyboard_interface,
                                 report_length)) return 0;
                    if (!hid_keyboard_parse(&keyboard_layout, usb_data, report_length)) {
                        uart_puts("[usb] no supported keyboard layout in HID report descriptor\r\n");
                        continue;
                    }
                    keyboard_report_size = packet;
                }
                if (dev->speed == 3) {
                    interval = interval > 16 ? 15 : interval - 1;
                } else {
                    unsigned microframes = interval * 8;
                    interval = 0;
                    while (microframes >>= 1) interval++;
                }

                reset_ring(&keyboard_ring);
                clear_context();
                input_context[1] = 1u | (1u << dci);
                copy_slot_context(dev);
                slot_context()[0] = (slot_context()[0] & ~(31u << 27)) | (dci << 27);
                set_endpoint(dci, 7, packet, interval, &keyboard_ring);
                if (command(12, dev->slot, (uintptr_t)input_context, 0) != 1) {
                    keyboard_error = "xHCI rejected keyboard endpoint";
                    return 0;
                }
                keyboard_slot = dev->slot;
                keyboard_dci = dci;
                queue_keyboard_report();
                return 1;
            }
        }
    }
    return 0;
}

static unsigned configure_hub(struct usb_device *hub) {
    if (!read_configuration(hub)) return 0;
    unsigned config = usb_data[5];
    if (!control(hub, 0, 9, config, 0, 0) ||
        !control(hub, 0xa0, 6, 0x2900, 0, 7) || usb_data[1] != 0x29) return 0;
    unsigned ports = usb_data[2];
    unsigned characteristics = descriptor16(3);
    unsigned power_delay = usb_data[5] * 2000u + 100000u;
    if (!ports || ports > 15) return 0;

    clear_context();
    input_context[1] = 1;
    copy_slot_context(hub);
    slot_context()[0] |= 1u << 26; /* Hub. Default alternate setting uses one TT. */
    slot_context()[1] |= ports << 24;
    if (hub->speed == 3) slot_context()[2] |= ((characteristics >> 5) & 3u) << 16;
    if (command(12, hub->slot, (uintptr_t)input_context, 0) != 1) return 0;

    for (unsigned port = 1; port <= ports; port++) {
        if (!control(hub, 0x23, 3, 8, port, 0)) return 0; /* PORT_POWER */
    }
    timer_delay_us(power_delay);
    return ports;
}

static unsigned reset_hub_port(struct usb_device *hub, unsigned port) {
    if (!control(hub, 0xa3, 0, 0, port, 4) || !(usb_data[0] & 1u)) return 0;
    if (!control(hub, 0x23, 3, 4, port, 0)) return 0; /* PORT_RESET */
    for (unsigned attempt = 0; attempt < 20; attempt++) {
        timer_delay_us(10000);
        if (!control(hub, 0xa3, 0, 0, port, 4)) return 0;
        unsigned status = descriptor16(0);
        if (!(status & 1u)) return 0;
        if ((status & 0x13u) == 3u) {
            if (usb_data[2] & (1u << 4)) {
                if (!control(hub, 0x23, 1, 20, port, 0)) return 0; /* C_PORT_RESET */
            }
            timer_delay_us(10000);
            if (status & (1u << 9)) return 2; /* Low speed. */
            return (status & (1u << 10)) ? 3 : 1;
        }
    }
    return 0;
}

static int find_device_keyboard(struct usb_device *device) {
    if (usb_data[4] != 9) return configure_keyboard(device);
    if (device->depth + 1 >= USB_DEVICE_SLOTS) {
        keyboard_error = "USB hub nesting exceeds the supported two levels";
        return 0;
    }

    uart_puts("[usb] configuring USB 2 hub\r\n");
    unsigned ports = configure_hub(device);
    if (!ports) {
        keyboard_error = "USB hub configuration failed";
        return 0;
    }
    struct usb_device *child = &devices[device->depth + 1];
    for (unsigned port = 1; port <= ports && !transfer_timed_out; port++) {
        unsigned speed = reset_hub_port(device, port);
        if (!speed) continue;
        uart_puts("[usb] addressing device behind hub\r\n");
        if (address_device(child, port, speed, device)) {
            if (find_device_keyboard(child)) return 1;
        } else {
            keyboard_error = "USB hub child addressing failed";
        }
        release_device(child);
    }
    return 0;
}

const char *xhci_start_keyboard(void) {
    if (keyboard_slot) return 0;
    uint32_t ports;
    const char *error = xhci_probe(&ports);
    if (error) return error;
    if (transfer_timed_out) return "USB transfer timed out; reboot to retry";

    /* Some firmware versions leave root-port power disabled. */
    for (unsigned port = 0; port < port_count; port++) {
        unsigned offset = 0x400 + port * 16;
        if (!(read_reg(operational, offset) & (1u << 9))) {
            write_reg(operational, offset, 1u << 9);
        }
    }
    timer_delay_us(100000);
    keyboard_error = "no USB boot keyboard found";
    for (unsigned port = 0; port < port_count; port++) {
        unsigned offset = 0x400 + port * 16;
        uint32_t status = read_reg(operational, offset);
        unsigned speed = (status >> 10) & 15u;
        if (!(status & 1u) || speed > 3) continue;

        write_reg(operational, offset, (status & (1u << 9)) | (1u << 4));
        if (!wait_bits(operational, offset, (1u << 4) | 3u, 3u)) {
            keyboard_error = "USB root port reset failed";
            continue;
        }
        timer_delay_us(10000);
        speed = (read_reg(operational, offset) >> 10) & 15u;
        if (!speed || speed > 3) continue;

        uart_puts("[usb] addressing root-port device\r\n");
        if (address_device(&devices[0], port + 1, speed, 0)) {
            if (find_device_keyboard(&devices[0])) return 0;
        } else {
            keyboard_error = "USB root device addressing failed";
        }
        release_device(&devices[0]);
        if (transfer_timed_out) break;
    }
    return transfer_timed_out ? "USB transfer timed out; reboot to retry" : keyboard_error;
}

static char key_to_ascii(unsigned key, int shift) {
    if (key >= 4 && key <= 29) return (char)((shift != caps_lock ? 'A' : 'a') + key - 4);
    if (key >= 30 && key <= 39) {
        return shift ? "!@#$%^&*()"[key - 30] : "1234567890"[key - 30];
    }
    switch (key) {
    case 40: case 88: return '\r';
    case 42: return '\b';
    case 44: return ' ';
    default: break;
    }
    if (key >= 45 && key <= 56) {
        return shift ? "_+{}|~:\"~<>?"[key - 45] : "-=[]\\#;'\x60,./"[key - 45];
    }
    return 0;
}

int xhci_keyboard_getc(void) {
    if (key_read < key_count) return (unsigned char)key_queue[key_read++];
    if (!keyboard_slot) return -1;

    struct trb event;
    for (unsigned i = 0; i < RING_ENTRIES && take_event(&event); i++) {
        if (((event.control >> 10) & 63u) != 32 || event.parameter != keyboard_transfer) {
            continue;
        }
        unsigned code = event.status >> 24;
        unsigned remaining = event.status & 0xffffffu;
        if ((code != 1 && code != 13) || remaining > keyboard_report_size) {
            keyboard_slot = 0;
            transfer_timed_out = 1;
            log_completion("[usb] keyboard transfer stopped, completion=0x", code);
            return -1;
        }
        key_read = key_count = 0;
        uint8_t keys[HID_KEY_BYTES];
        if (hid_keyboard_decode(&keyboard_layout, keyboard_report,
                                keyboard_report_size - remaining, keys)) {
            int shift = (keys[28] & 0x22u) != 0;
            if ((keys[57 / 8] & ~previous_keys[57 / 8]) & (1u << (57 % 8))) {
                caps_lock = !caps_lock;
            }
            for (unsigned key = 4; key < 224; key++) {
                unsigned mask = 1u << (key % 8);
                if (!(keys[key / 8] & ~previous_keys[key / 8] & mask)) continue;
                char ch = key_to_ascii(key, shift);
                if (ch && key_count < sizeof(key_queue)) key_queue[key_count++] = ch;
            }
            for (unsigned n = 0; n < HID_KEY_BYTES; n++) previous_keys[n] = keys[n];
        }
        queue_keyboard_report();
        if (key_count) return (unsigned char)key_queue[key_read++];
    }
    return -1;
}
