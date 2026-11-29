#ifndef UART_H
#define UART_H

void uart_init(void);
void uart_putc(char ch);
char uart_getc(void);
int uart_try_getc(void);
void uart_puts(const char *str);

#endif
