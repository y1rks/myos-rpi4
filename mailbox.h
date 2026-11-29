#ifndef MAILBOX_H
#define MAILBOX_H

/* Use a 16-byte aligned static buffer and leave it untouched after a timeout. */
const char *mailbox_property_call(volatile void *message, int *response_pending);

#endif
