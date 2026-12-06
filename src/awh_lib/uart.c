// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: uart.c
 * Author: ylyamin
 * UART 8N1. TX: polling until uart_tx_irq_init(), then ring buffer + interrupt.
 * Pins from config.h.
 */
#include "platform.h"
#include "gpio.h"
#include "ccu.h"
#include "irq.h"
#include "log.h"
#include "uart.h"

/* UART_DLH_IER (DLAB = 0) */
#define IER_ETBEI       BV(1)   /* TX holding register empty */

/* UART_IIR_FCR (read) */
#define IIR_IID_MASK    0xF
#define IIR_IID_BUSY    0x7     /* cleared by reading USR */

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

#define TX_BUF_SIZE     4096    /* power of 2 */

static UART_TypeDef *console = CONFIG_UART_NUM;

/* head: next write, tail: next read; free-running, index % size */
static char tx_buf[TX_BUF_SIZE];
static volatile uint32_t tx_head, tx_tail;
static volatile int tx_irq;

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
static void uart_tx_poll(char c)
{
	for (int i = 0; i < 1000000 && !(console->UART_USR & USR_TFNF); i++)
		;
	console->UART_RBR_THR_DLL = c;
}

/* Fill TX FIFO from ring buffer, interrupt off when empty */
static void uart_irq_handler(void)
{
	if ((console->UART_IIR_FCR & IIR_IID_MASK) == IIR_IID_BUSY)
		(void)console->UART_USR;

	while (tx_tail != tx_head && (console->UART_USR & USR_TFNF))
		console->UART_RBR_THR_DLL = tx_buf[tx_tail++ % TX_BUF_SIZE];

	if (tx_tail == tx_head)
		console->UART_DLH_IER &= ~IER_ETBEI;
}

/* Interrupts off: called from main code and from IRQ handlers (LOG) */
static void uart_tx(char c)
{
	if (!tx_irq) {
		uart_tx_poll(c);
		return;
	}

	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	/* full: send oldest byte by polling, works with interrupts off too */
	if (tx_head - tx_tail == TX_BUF_SIZE)
		uart_tx_poll(tx_buf[tx_tail++ % TX_BUF_SIZE]);
	tx_buf[tx_head++ % TX_BUF_SIZE] = c;
	console->UART_DLH_IER |= IER_ETBEI;

	csr_set_bits_mstatus(mie);
}

/* After irq_init(): TX through ring buffer + interrupt */
void uart_tx_irq_init(void)
{
	int irq = UART0_IRQn + (int)(((uintptr_t)console - UART0_BASE) / (UART1_BASE - UART0_BASE));

	irq_assign(irq, (void *)uart_irq_handler);
	irq_enable(irq);
	tx_irq = 1;
}

/* Back to polling, send what is buffered: exception report */
void uart_flush(void)
{
	tx_irq = 0;
	console->UART_DLH_IER &= ~IER_ETBEI;
	while (tx_tail != tx_head)
		uart_tx_poll(tx_buf[tx_tail++ % TX_BUF_SIZE]);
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