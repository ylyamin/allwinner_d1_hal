// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: uart.c
 * Author: ylyamin
 * UART 8N1. TX: polling until uart_tx_init(), then ring buffer sent by DMA
 * (CONFIG_USE_DMAC) or by TX interrupt. Pins from config.h.
 */
#include "platform.h"
#include "gpio.h"
#include "ccu.h"
#include "irq.h"
#include "log.h"
#include "uart.h"

/* Bootloader has no DMAC driver: polling only */
#if defined(CONFIG_USE_DMAC) && !defined(BOOTLOADER)
#define UART_TX_DMA
#include "dmac.h"
#include "cache.h"
#endif

/* UART_DLH_IER (DLAB = 0) */
#define IER_ETBEI       BV(1)   /* TX holding register empty */

/* UART_IIR_FCR (read) */
#define IIR_IID_MASK    0xF
#define IIR_IID_BUSY    0x7     /* cleared by reading USR */

/* UART_IIR_FCR (write) */
#define FCR_FIFOE       BV(0)
#define FCR_RFIFOR      BV(1)
#define FCR_XFIFOR      BV(2)
#define FCR_DMAM        BV(3)   /* DMA mode 1: request until TX FIFO full */
#define FCR_TFT_HALF    (3 << 4)
#define FCR_RT_FULL2    (3 << 6)

/* UART_LCR */
#define LCR_DLS_8       (3 << 0)
#define LCR_DLAB        BV(7)

/* UART_USR */
#define USR_BUSY        BV(0)
#define USR_TFNF        BV(1)

/* UART_DMA_REQ_EN */
#define DMA_REQ_TX      BV(1)

#define TX_BUF_SIZE     4096    /* power of 2 */

#ifdef UART_TX_DMA
#define TX_DMA_CH       1
#define DRQ_UART0_TX    14      /* UARTn TX: 14 + n */
#endif

static UART_TypeDef *console = CONFIG_UART_NUM;

/* head: next write, tail: next read; free-running, index % size */
static char tx_buf[TX_BUF_SIZE];
static volatile uint32_t tx_head, tx_tail;
static volatile int tx_buffered;

#ifdef UART_TX_DMA
static struct dmac_desc tx_desc __attribute__((aligned(64)));
static volatile uint32_t tx_dma_len;    /* bytes from tx_tail sent by DMA now */
#endif

static struct gpio_t uart_gpio[] = {
	{ .gpio = CONFIG_UART_PIN_GROUP, .pin = BV(CONFIG_UART_PIN_TX) | BV(CONFIG_UART_PIN_RX),
	  .mode = GPIO_MODE_FNC6, .drv = GPIO_DRV_0 },
};

/* 0..5 */
static int uart_index(void)
{
	return (int)(((uintptr_t)console - UART0_BASE) / (UART1_BASE - UART0_BASE));
}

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

#ifdef UART_TX_DMA
/* Idle DMA: send buffered bytes up to the buffer end. Interrupts off. */
static void uart_dma_start(void)
{
	uint32_t pos = tx_tail % TX_BUF_SIZE;
	uint32_t len = tx_head - tx_tail;

	if (tx_dma_len || !len)
		return;
	if (len > TX_BUF_SIZE - pos)
		len = TX_BUF_SIZE - pos;

	tx_desc.cfg  = DMAC_CFG_SRC(DMAC_DRQ_DRAM, DMAC_LINEAR, DMAC_BURST_1, DMAC_WIDTH_8) |
		       DMAC_CFG_DST(DRQ_UART0_TX + uart_index(), DMAC_IO, DMAC_BURST_1, DMAC_WIDTH_8);
	tx_desc.src  = (uint32_t)(uintptr_t)&tx_buf[pos];
	tx_desc.dst  = (uint32_t)(uintptr_t)&console->UART_RBR_THR_DLL;
	tx_desc.len  = len;
	tx_desc.para = DMAC_WAIT_NORMAL;
	tx_desc.link = DMAC_LINK_END;

	dcache_clean(&tx_buf[pos], len);
	tx_dma_len = len;
	dmac_start(TX_DMA_CH, &tx_desc);
}

/* DMA done: free its bytes, start the next ones */
static void uart_dma_done(void)
{
	tx_tail += tx_dma_len;
	tx_dma_len = 0;
	uart_dma_start();
}

static void uart_dma_irq(int ch, uint32_t flags, void *arg)
{
	(void)ch; (void)flags; (void)arg;
	uart_dma_done();
}

/* Buffer full, interrupts off: wait for the DMA by its IRQ flag (cleared here,
 * so the IRQ handler does not run for it again) */
static void uart_tx_wait(void)
{
	unsigned long t = get_time_ms();

	while (!(dmac_irq_poll(TX_DMA_CH) & DMAC_IRQ_QUEUE))
		if (get_time_ms() - t > 1000)
			break;      /* lost: drop it, never hang */
	uart_dma_done();
}
#else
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

/* Buffer full: send oldest byte by polling, works with interrupts off too */
static void uart_tx_wait(void)
{
	uart_tx_poll(tx_buf[tx_tail++ % TX_BUF_SIZE]);
}
#endif

/* Interrupts off: called from main code and from IRQ handlers (LOG) */
static void uart_tx(char c)
{
	if (!tx_buffered) {
		uart_tx_poll(c);
		return;
	}

	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	if (tx_head - tx_tail == TX_BUF_SIZE)
		uart_tx_wait();
	tx_buf[tx_head++ % TX_BUF_SIZE] = c;
#ifdef UART_TX_DMA
	uart_dma_start();
#else
	console->UART_DLH_IER |= IER_ETBEI;
#endif

	csr_set_bits_mstatus(mie);
}

/* After irq_init() and dmac_init(): TX through ring buffer */
void uart_tx_init(void)
{
#ifdef UART_TX_DMA
	uart_wait_idle(console);
	console->UART_IIR_FCR = FCR_FIFOE | FCR_DMAM | FCR_TFT_HALF | FCR_RT_FULL2;
	console->UART_DMA_REQ_EN = DMA_REQ_TX;
	dmac_irq(TX_DMA_CH, DMAC_IRQ_QUEUE, uart_dma_irq, NULL);
#else
	int irq = UART0_IRQn + uart_index();

	irq_assign(irq, (void *)uart_irq_handler);
	irq_enable(irq);
#endif
	tx_buffered = 1;
}

/* Back to polling, send what is buffered: exception report */
void uart_flush(void)
{
	tx_buffered = 0;
#ifdef UART_TX_DMA
	dmac_irq(TX_DMA_CH, 0, NULL, NULL);
	/* no timer here: bounded loop */
	for (int i = 0; i < 100000000 && tx_dma_len && dmac_busy(TX_DMA_CH); i++)
		;
	dmac_stop(TX_DMA_CH);
	dmac_irq_poll(TX_DMA_CH);
	tx_tail += tx_dma_len;
	tx_dma_len = 0;
#else
	console->UART_DLH_IER &= ~IER_ETBEI;
#endif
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
