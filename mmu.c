#include <stdint.h>
#include "mmu.h"
#include "pcie.h"

/* Raspberry Pi 4 (1 GiB RAM model), ARM low-peripheral address mode.
 * AArch64 EL1, 4 KiB translation granule, 39-bit virtual addresses.
 * This is a deliberately SMALL identity map, not a general RAM manager.
 *
 *   VA 0x00000000-0x3fffffff -> same PA, Normal memory, L1 1 GiB block
 *   VA 0xfd400000-0xfd5fffff -> same PA, Device, PCIe host register block
 *   VA 0xfe000000-0xffffffff -> same PA, Device, L2 2 MiB blocks
 *   VA 0x600000000-0x6001fffff -> same PA, Device, xHCI register window
 *   Everything else: unmapped. Reserved firmware/GPU RAM is NOT allocated.
 *
 * For the first MMU test, SCTLR.C and SCTLR.I remain disabled.
 */

#define TABLE_ENTRIES   512u
#define L2_BLOCK_SIZE   0x200000ULL
#define DEVICE_START    0xFE000000ULL
#define DEVICE_END      0x100000000ULL
#define PCIE_BLOCK      0xFD400000ULL
#define L1_DEVICE_INDEX 3u /* 0xC0000000 / 1 GiB */

/* Long-descriptor format: valid block=0b01, next-level table=0b11. */
#define DESC_BLOCK    0x1ULL
#define DESC_TABLE    0x3ULL
#define ATTR_NORMAL   (0ULL << 2) /* MAIR AttrIdx[0] = 0xff */
#define ATTR_DEVICE   (1ULL << 2) /* MAIR AttrIdx[1] = 0x00 */
#define SH_INNER      (3ULL << 8)
#define ACCESS_FLAG   (1ULL << 10)
#define PXN           (1ULL << 53)
#define UXN           (1ULL << 54)

static uint64_t l1_table[TABLE_ENTRIES] __attribute__((aligned(4096)));
static uint64_t device_l2_table[TABLE_ENTRIES] __attribute__((aligned(4096)));
static uint64_t xhci_l2_table[TABLE_ENTRIES] __attribute__((aligned(4096)));

void mmu_init(void) {
    for (unsigned i = 0; i < TABLE_ENTRIES; i++) {
        l1_table[i] = 0;
        device_l2_table[i] = 0;
    }

    /* One 1 GiB L1 block: low RAM. This covers the kernel and its stack.
     * UXN forbids EL0 instruction fetches; EL1 code is executable.
     */
    l1_table[0] = DESC_BLOCK | ATTR_NORMAL | SH_INNER |
                  ACCESS_FLAG | UXN;

    /* Use an L2 table for the last 1 GiB VA region. Device accesses cannot
     * be cached. Map the main peripheral window and the PCIe host block.
     */
    l1_table[L1_DEVICE_INDEX] = (uint64_t)(uintptr_t)device_l2_table | DESC_TABLE;
    const uint64_t device_block = DESC_BLOCK | ATTR_DEVICE | ACCESS_FLAG | PXN | UXN;
    device_l2_table[(PCIE_BLOCK - 0xC0000000ULL) / L2_BLOCK_SIZE] =
        PCIE_BLOCK | device_block;
    for (uint64_t pa = DEVICE_START; pa < DEVICE_END; pa += L2_BLOCK_SIZE) {
        unsigned index = (unsigned)((pa - 0xC0000000ULL) / L2_BLOCK_SIZE);
        device_l2_table[index] = pa | device_block;
    }
    l1_table[XHCI_MMIO_BASE >> 30] = (uint64_t)(uintptr_t)xhci_l2_table | DESC_TABLE;
    xhci_l2_table[0] = XHCI_MMIO_BASE | device_block;

    const uint64_t mair = 0x00FFULL; /* idx0: Normal WBWA, idx1: Device-nGnRnE */
    const uint64_t tcr =
        25ULL                /* T0SZ=25: 39-bit lower VA range */
        | (1ULL << 8)       /* IRGN0: Inner WBWA table walks */
        | (1ULL << 10)      /* ORGN0: Outer WBWA table walks */
        | (3ULL << 12)      /* SH0: Inner Shareable table walks */
        | (25ULL << 16)     /* T1SZ: legal size for disabled TTBR1 */
        | (1ULL << 23)     /* EPD1: disable TTBR1 table walks */
        | (1ULL << 32);    /* IPS=1: 36-bit physical addresses for PCIe MMIO. */
    const uint64_t ttbr0 = (uint64_t)(uintptr_t)l1_table;

    /* Tables were written while caches were disabled by start.S. */
    __asm__ volatile (
        "dsb sy\n"
        "msr mair_el1, %0\n"
        "msr tcr_el1, %1\n"
        "msr ttbr0_el1, %2\n"
        "isb\n"
        "tlbi vmalle1\n"
        "dsb ish\n"
        "isb\n"
        :: "r"(mair), "r"(tcr), "r"(ttbr0) : "memory"
    );

    uint64_t sctlr;
    __asm__ volatile ("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= 1ULL; /* SCTLR_EL1.M: enable the stage-1 MMU */
    __asm__ volatile (
        "dsb sy\n"
        "msr sctlr_el1, %0\n"
        "isb\n"
        :: "r"(sctlr) : "memory"
    );
}

int mmu_is_enabled(void) {
    uint64_t sctlr;
    __asm__ volatile ("mrs %0, sctlr_el1" : "=r"(sctlr));
    return (sctlr & 1ULL) != 0;
}
