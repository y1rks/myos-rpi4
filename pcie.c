#include "pcie.h"
#include "timer.h"
#include "uart.h"
#include "mailbox.h"

#define PCIE_BASE 0xFD500000UL
#define PCIE_REG(offset) (*(volatile uint32_t *)(PCIE_BASE + (offset)))
#define PCIE_BUS_NUMBERS 0x0018
#define PCIE_MISC_CONTROL 0x4008
#define PCIE_STATUS      0x4068
#define PCIE_HARD_DEBUG  0x4204
#define PCIE_CONFIG_DATA 0x8000
#define PCIE_CONFIG_INDEX 0x9000
#define PCIE_RESET_CONTROL 0x9210
#define PCIE_ROOT_PORT   (1u << 7)
#define PCIE_LINK_ACTIVE (1u << 5)
#define PCIE_PHY_UP      (1u << 4)
#define PCIE_READY (PCIE_ROOT_PORT | PCIE_LINK_ACTIVE | PCIE_PHY_UP)
#define PCIE_BRIDGE_RESET (1u << 1)
#define PCIE_ENDPOINT_RESET (1u << 0)
#define PCIE_SERDES_POWER_DOWN (1u << 27)
#define PCIE_CFG_READ_UR_MODE (1u << 13)
#define PCIE_SCB_ACCESS_ENABLE (1u << 12)
#define PCIE_BURST_SIZE_MASK (3u << 20)

static int link_initialized;

static void start_pcie_link(void) {
    uart_puts("[pcie] asserting reset\r\n");
    /* Keep the endpoint in reset while bringing up the bridge and PHY. */
    PCIE_REG(PCIE_RESET_CONTROL) |= PCIE_BRIDGE_RESET;
    PCIE_REG(PCIE_RESET_CONTROL) |= PCIE_ENDPOINT_RESET;
    __asm__ volatile ("dsb sy" ::: "memory");
    timer_delay_us(200);

    uart_puts("[pcie] starting bridge and PHY\r\n");
    PCIE_REG(PCIE_RESET_CONTROL) &= ~PCIE_BRIDGE_RESET;
    PCIE_REG(PCIE_HARD_DEBUG) &= ~PCIE_SERDES_POWER_DOWN;
    __asm__ volatile ("dsb sy" ::: "memory");
    timer_delay_us(200);

    uart_puts("[pcie] releasing endpoint reset\r\n");
    uint32_t misc = PCIE_REG(PCIE_MISC_CONTROL);
    misc &= ~PCIE_BURST_SIZE_MASK; /* BCM2711 encodes 128-byte bursts as 0. */
    PCIE_REG(PCIE_MISC_CONTROL) = misc | PCIE_CFG_READ_UR_MODE | PCIE_SCB_ACCESS_ENABLE;
    PCIE_REG(PCIE_RESET_CONTROL) &= ~PCIE_ENDPOINT_RESET;
    __asm__ volatile ("dsb sy" ::: "memory");
    timer_delay_us(100000);

    for (unsigned i = 0; i < 20; i++) {
        if ((PCIE_REG(PCIE_STATUS) & PCIE_READY) == PCIE_READY) return;
        timer_delay_us(5000);
    }
}

int pcie_probe_usb(struct pcie_probe *probe) {
    /* The core's status register may not be accessible before reset release. */
    if (!link_initialized) start_pcie_link();
    probe->status = PCIE_REG(PCIE_STATUS);
    probe->secondary_bus = 0;
    link_initialized = (probe->status & PCIE_READY) == PCIE_READY;
    if (!link_initialized) return 0;

    uint32_t buses = PCIE_REG(PCIE_BUS_NUMBERS);
    if ((probe->status & PCIE_READY) == PCIE_READY &&
        ((buses >> 8) & 0xffu) == 0) {
        /* One directly attached endpoint on bus 1. Keep the latency byte. */
        buses = (buses & 0xff000000u) | 0x00010100u;
        PCIE_REG(PCIE_BUS_NUMBERS) = buses;
        buses = PCIE_REG(PCIE_BUS_NUMBERS);
    }
    probe->secondary_bus = (uint8_t)(buses >> 8);
    uint8_t subordinate_bus = (uint8_t)(buses >> 16);
    /* An external configuration read can abort if the link is down. */
    if ((PCIE_REG(PCIE_STATUS) & PCIE_READY) != PCIE_READY || probe->secondary_bus == 0 ||
        probe->secondary_bus > subordinate_bus) return 0;

    /* The on-board VL805 is device 0, function 0 on the downstream bus. */
    uart_puts("[pcie] reading endpoint configuration\r\n");
    PCIE_REG(PCIE_CONFIG_INDEX) = (uint32_t)probe->secondary_bus << 20;
    __asm__ volatile ("dsb sy" ::: "memory");
    uint32_t id = PCIE_REG(PCIE_CONFIG_DATA);
    if ((id & 0xffffu) == 0xffffu || (id & 0xffffu) == 0) return 0;
    probe->device_id = id;
    probe->class_revision = PCIE_REG(PCIE_CONFIG_DATA + 8);
    return 1;
}

const char *pcie_enable_xhci(void) {
    struct pcie_probe probe;
    if (!pcie_probe_usb(&probe)) return "VL805 not reachable";
    if (probe.device_id != 0x34831106u || (probe.class_revision >> 8) != 0x0c0330u) {
        return "unexpected PCI device";
    }

    /* The CPU window at 24 GiB forwards to PCIe address 0xf8000000. */
    PCIE_REG(0x400c) = 0xf8000000u;
    PCIE_REG(0x4010) = 0;
    PCIE_REG(0x4070) = 0x00100000u; /* 2 MiB, in 1 MiB units. */
    PCIE_REG(0x4080) = 6;
    PCIE_REG(0x4084) = 6;
    PCIE_REG(0x0020) = 0xf810f800u; /* Bridge memory base and limit. */

    /* DMA bus addresses 0..1 GiB map to the same CPU physical addresses. */
    PCIE_REG(0x402c) &= ~0x1fu;
    PCIE_REG(0x4034) = 15; /* log2(1 GiB) - 15 */
    PCIE_REG(0x4038) = 0;
    PCIE_REG(0x403c) &= ~0x1fu;
    PCIE_REG(PCIE_MISC_CONTROL) =
        (PCIE_REG(PCIE_MISC_CONTROL) & ~(31u << 27)) | (15u << 27);
    PCIE_REG(0x0188) &= ~(3u << 2); /* BAR2 DMA data is little-endian. */

    volatile uint16_t *bridge_command = (volatile uint16_t *)(PCIE_BASE + 4);
    volatile uint16_t *device_command =
        (volatile uint16_t *)(PCIE_BASE + PCIE_CONFIG_DATA + 4);
    *bridge_command |= 6u; /* Memory space and bus mastering. */
    *device_command &= (uint16_t)~6u;
    PCIE_REG(PCIE_CONFIG_DATA + 0x10) = 0xf8000000u;
    PCIE_REG(PCIE_CONFIG_DATA + 0x14) = 0;
    *device_command |= 6u | (1u << 10); /* Poll events with INTx disabled. */
    __asm__ volatile ("dsb sy" ::: "memory");

    static volatile uint32_t notify[7] __attribute__((aligned(16)));
    static int pending;
    if (pending) return "VL805 firmware request still pending";
    notify[0] = sizeof(notify);
    notify[1] = 0;
    notify[2] = 0x00030058u; /* Notify firmware after PCI reset. */
    notify[3] = 4;
    notify[4] = 0;
    notify[5] = (uint32_t)probe.secondary_bus << 20;
    notify[6] = 0;
    const char *error = mailbox_property_call(notify, &pending);
    if (error) return error;
    if (notify[1] != 0x80000000u) return "VL805 firmware notification rejected";
    timer_delay_us(1000);
    return 0;
}
