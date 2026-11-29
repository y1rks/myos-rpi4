#ifndef XHCI_H
#define XHCI_H

#include <stdint.h>

/* Start the controller, check one command completion, and read port status. */
const char *xhci_probe(uint32_t *connected_ports);
const char *xhci_start_keyboard(void);
int xhci_keyboard_getc(void);

#endif
