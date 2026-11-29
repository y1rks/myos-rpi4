#include "shell.h"
#include "uart.h"

#define INPUT_SIZE 128

// 文字列が一致するか比較する
static int str_equal(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

// 入力されたコマンドを実行する
static void execute_command(const char *line) {
    if (str_equal(line, "help")) {
        uart_puts("Available commands:\r\n");
        uart_puts("  help\r\n");
        uart_puts("  version\r\n");
        uart_puts("  echo <text>\r\n");
        uart_puts("  clear\r\n");
    }
    else if (str_equal(line, "version")) {
        uart_puts("MyOS v0.2\r\n");
    }
    else if (str_equal(line, "clear")) {
        uart_puts("\x1b[2J\x1b[H");
    }
    else if (str_equal(line, "echo")) {
        uart_puts("\r\n");
    }
    else if (line[0] == 'e' &&
             line[1] == 'c' &&
             line[2] == 'h' &&
             line[3] == 'o' &&
             line[4] == ' ') {
        uart_puts(line + 5);
        uart_puts("\r\n");
    }
    else {
        uart_puts("Unknown command: ");
        uart_puts(line);
        uart_puts("\r\n");
    }
}

// シェルのメインループ
void shell_run(void) {
    char input[INPUT_SIZE];
    unsigned int length = 0;
    int previous_cr = 0;

    uart_puts("Welcome to MyOS v0.2!\r\n\r\n");
    uart_puts("myos> ");

    while (1) {
        char ch = uart_getc();

        // Enterキー
        if (ch == '\r' || ch == '\n') {
            if (ch == '\n' && previous_cr) {
                previous_cr = 0;
                continue;
            }
            previous_cr = (ch == '\r');

            uart_puts("\r\n");
            input[length] = '\0';

            if (length > 0) {
                execute_command(input);
            }

            length = 0;
            uart_puts("myos> ");
        }
        // Backspaceキー
        else if (ch == '\b' || ch == 127) {
            previous_cr = 0;
            if (length > 0) {
                length--;
                uart_puts("\b \b");
            }
        }
        // 通常の文字
        else {
            previous_cr = 0;
            if (ch >= 32 && ch <= 126 &&
                length < INPUT_SIZE - 1) {
                input[length++] = ch;
                uart_putc(ch);
            }
        }
    }
}
