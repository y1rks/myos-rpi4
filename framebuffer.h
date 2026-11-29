#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

/* Returns an error message, or NULL on success. */
const char *framebuffer_console_clear(void);
void framebuffer_console_putc(char ch);

#endif
