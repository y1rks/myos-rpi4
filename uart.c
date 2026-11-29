#include <stdint.h>
#include "uart.h"

#define MMIO32(addr) (*(volatile uint32_t *)(addr))

#define GPIO_BASE 0xFE200000UL
#define UART_BASE 0xFE201000UL

#define GPFSEL1   MMIO32(GPIO_BASE + 0x04)
#define GPPUPPDN0 MMIO32(GPIO_BASE + 0xE4)

#define UART_DR   MMIO32(UART_BASE + 0x00)
#define UART_FR   MMIO32(UART_BASE + 0x18)
#define UART_IBRD MMIO32(UART_BASE + 0x24)
#define UART_FBRD MMIO32(UART_BASE + 0x28)
#define UART_LCRH MMIO32(UART_BASE + 0x2C)
#define UART_CR   MMIO32(UART_BASE + 0x30)
#define UART_IMSC MMIO32(UART_BASE + 0x38)
#define UART_ICR  MMIO32(UART_BASE + 0x44)

void uart_init(void) {
    // 送信処理が完了するまで待つ
    while (UART_FR & (1u << 3)) {}

    // UARTを無効化
    UART_CR = 0;

    // GPIO14/15をUART0用のALT0に設定
    uint32_t selector = GPFSEL1;
    selector &= ~((7u << 12) | (7u << 15));
    selector |= (4u << 12) | (4u << 15);
    GPFSEL1 = selector;

    // GPIO14/15のプルアップ・プルダウンを無効化
    GPPUPPDN0 &= ~((3u << 28) | (3u << 30));

    __asm__ volatile ("dsb sy" ::: "memory");

    // 割り込みを無効化・クリア
    UART_IMSC = 0;
    UART_ICR = 0x7FF;

    UART_LCRH = 0;

    // UARTクロック48MHz、通信速度115200bps
    UART_IBRD = 26;
    UART_FBRD = 3;

    // 8bit、パリティなし、1ストップビット、FIFO有効
    UART_LCRH = (3u << 5) | (1u << 4);

    // UART、送信、受信を有効化
    UART_CR = (1u << 0) | (1u << 8) | (1u << 9);
}

void uart_putc(char ch) {
    while (UART_FR & (1u << 5)) {}
    UART_DR = (uint8_t)ch;
}

char uart_getc(void) {
    while (UART_FR & (1u << 4)) {}
    return (char)(UART_DR & 0xFF);
}

int uart_try_getc(void) {
    if (UART_FR & (1u << 4)) return -1;
    return UART_DR & 0xffu;
}

void uart_puts(const char *str) {
    while (*str) {
        uart_putc(*str++);
    }
}
