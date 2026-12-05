// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: uart.c
 * Author: ylyamin
 * UART 8N1, polling TX. Pins from config.h.
 */
#include "platform.h"
#include "gpio.h"
#include "ccu.h"
#include "log.h"
#include "uart.h"

/* UART_IIR_FCR (write) */
#define FCR_FIFOE       BV(0)
#define FCR_RFIFOR      BV(1)
#define FCR_XFIFOR      BV(2)
#define FCR_TFT_HALF    (3 << 4)
#define FCR_RT_FULL2    (3 << 6)

/* UART_LCR */
#define LCR_DLS_8       (3 << 0)
#define LCR_DLAB        BV(7)

/* UART_USR */
#define USR_BUSY        BV(0)
#define USR_TFNF        BV(1)

static UART_TypeDef *console = CONFIG_UART_NUM;

static struct gpio_t uart_gpio[] = {
	{ .gpio = CONFIG_UART_PIN_GROUP, .pin = BV(CONFIG_UART_PIN_TX) | BV(CONFIG_UART_PIN_RX),
	  .mode = GPIO_MODE_FNC6, .drv = GPIO_DRV_0 },
};

/* LCR and divisor are ignored while busy */
static void uart_wait_idle(UART_TypeDef *uart)
{
	for (int i = 0; i < 100000 && (uart->UART_USR & USR_BUSY); i++)
		;
}

void uart_init(UART_TypeDef *uart, uint32_t baudrate)
{
	gpio_init(uart_gpio, ARRAY_SIZE(uart_gpio));
	ccu_uart_enable(uart);

	/* baud = APB1 / (16 * divisor), rounded */
	uint32_t div = (ccu_apb1_clk_get() + 8 * baudrate) / (16 * baudrate);

	uart->UART_DLH_IER = 0;
	uart->UART_IIR_FCR = FCR_FIFOE | FCR_RFIFOR | FCR_XFIFOR | FCR_TFT_HALF | FCR_RT_FULL2;
	uart->UART_MCR = 0;

	uart_wait_idle(uart);
	uart->UART_LCR = LCR_DLAB;
	uart->UART_RBR_THR_DLL = div & 0xff;
	uart->UART_DLH_IER = (div >> 8) & 0xff;
	uart->UART_LCR = LCR_DLS_8;     /* 8 bit, no parity, 1 stop */

	console = uart;
}

/* Bounded wait: also used by exception report, no timer there */
static void uart_tx(char c)
{
	for (int i = 0; i < 1000000 && !(console->UART_USR & USR_TFNF); i++)
		;
	console->UART_RBR_THR_DLL = c;
}

void uart_putchar(char c)
{
	uart_tx(c);
	if (c == '\n')
		uart_tx('\r');
}

void uart_puts(const char *s)
{
	while (*s)
		uart_putchar(*s++);
}

void uart_puthex(uint64_t v)
{
	uart_puts("0x");
	for (int i = 60; i >= 0; i -= 4)
		uart_putchar("0123456789abcdef"[(v >> i) & 0xf]);
}

void uart_putc(void *p, char c)
{
	(void)p;
	uart_putchar(c);
}

/* Console command "uart": settings and all printable characters */
void uart_test(void)
{
	/* divisor readable only with DLAB */
	uart_wait_idle(console);
	console->UART_LCR |= LCR_DLAB;
	uint32_t div = (console->UART_RBR_THR_DLL & 0xff) | ((console->UART_DLH_IER & 0xff) << 8);
	console->UART_LCR &= ~LCR_DLAB;

	LOG_I("uart: APB1 %d Hz, divisor %d, baud %d", (int)ccu_apb1_clk_get(), (int)div,
	      div ? (int)(ccu_apb1_clk_get() / (16 * div)) : 0);
	for (char c = ' '; c <= '~'; c++)
		uart_putchar(c);
	uart_putchar('\n');
	LOG_I("uart: ok");
}
