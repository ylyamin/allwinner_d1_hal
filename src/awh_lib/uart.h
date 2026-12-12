// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: uart.h
 * Author: ylyamin
 */
#ifndef UART_H_
#define UART_H_

#include "platform.h"

/* uart_init() also selects the console UART used by the output functions */
void uart_init(UART_TypeDef *uart, uint32_t baudrate);
void uart_irq_init(void);            /* after irq_init(), dmac_init(): TX buffered, RX on */
int  uart_getc(void);                /* received byte, -1 if none */
void uart_flush(void);               /* back to polling */
void uart_putc(void *p, char c);    /* one char, also tinyprintf output */
void uart_puts(const char *s);
void uart_puthex(uint64_t v);

/* Any UART: clock, baud, 8N1; pins set by the caller */
void uart_config(UART_TypeDef *uart, uint32_t baudrate);

#endif
