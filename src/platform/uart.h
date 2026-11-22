#ifndef UART_H
#define UART_H

#include "../types.h"

void uart_init();
void uart_putc(char c);
void uart_puts(const char* str);
void uart_print_hex32(u32 val);

#endif // UART_H
