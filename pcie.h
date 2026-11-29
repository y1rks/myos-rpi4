#ifndef PCIE_H
#define PCIE_H

#include <stdint.h>

struct pcie_probe {
    uint32_t status;
    uint8_t secondary_bus;
    uint32_t device_id;
    uint32_t class_revision;
};

/* Returns 1 if the endpoint's configuration space was readable. */
int pcie_probe_usb(struct pcie_probe *probe);
const char *pcie_enable_xhci(void);

#define XHCI_MMIO_BASE 0x600000000ULL
#define XHCI_MMIO_SIZE 0x200000u

#endif
