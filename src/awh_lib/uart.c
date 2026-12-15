// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: uart.c
 * Author: ylyamin
 * UART 8N1, console. Pins from config.h; other UARTs: uart_config().
 *
 * TX  printf -> tx_buf ring (4 KB) -> DMA -> TX FIFO
 *     DMAC channel 1, one job per buffered block. UART DMA mode 0: request
 *     only while TX FIFO is empty. Without CONFIG_USE_DMAC: TX interrupt
 *     refills the FIFO. Before uart_irq_init(), bootloader, exception:
 *     polling.
 *
 * RX  RX FIFO -> RX interrupt -> rx_buf ring (256 B) -> uart_getc()
 *     Interrupt reads up to the whole 64 byte FIFO.
 *
 * RX by DMA does not work on D1 (tried 2026-12):
 *   - DMAC never gets the UART RX request (DRQ 14 + n). Tried DMA mode 0
 *     and 1, DMA_PTE_RX 0 and 1, RX interrupt off in UART and PLIC, and
 *     the exact setup of the Allwinner BSP sunxi-uart.c.
 *   - UART RX DMA engine (UART_A_RXDMA_*, 0x100..0x138): registers read
 *     back 0, not present.
 */
#include "platform.h"
#include "gpio.h"
#include "ccu.h"
#include "irq.h"
#include "log.h"
#include "uart.h"

/* Bootloader has no DMAC driver: polling only */
#if defined(CONFIG_USE_DMAC) && !defined(BOOTLOADER)
#define UART_DMA
#include "dmac.h"
#include "cache.h"
#endif

/* UART_DLH_IER (DLAB = 0) */
#define IER_ERBFI       BV(0)   /* RX data available or timeout */
#define IER_ETBEI       BV(1)   /* TX holding register empty */

/* UART_IIR_FCR (read) */
#define IIR_IID_MASK    0xF
#define IIR_IID_NONE    0x1     /* no interrupt pending */
#define IIR_IID_BUSY    0x7     /* busy detect: cleared by reading USR */

/* UART_IIR_FCR (write) */
#define FCR_FIFOE       BV(0)
#define FCR_RFIFOR      BV(1)
#define FCR_XFIFOR      BV(2)
#define FCR_TFT_HALF    (3 << 4)
#define FCR_RT_FULL2    (3 << 6)

/* UART_LCR */
#define LCR_DLS_8       (3 << 0)
#define LCR_DLAB        BV(7)

/* UART_LSR, read clears line errors */
#define LSR_DR          BV(0)   /* RX data ready */

/* UART_USR */
#define USR_BUSY        BV(0)
#define USR_TFNF        BV(1)

/* UART_DMA_REQ_EN */
#define DMA_REQ_TX      BV(1)

#define TX_BUF_SIZE     4096    /* power of 2 */
#define RX_BUF_SIZE     256     /* power of 2 */

/* Console FIFOs after uart_irq_init(). With TX DMA this is DMA mode 0
 * (FCR DMAM = 0): TX request only while TX FIFO is empty, so a late request
 * can not overflow it. Mode 1 (request until full) lost bytes. */
#define CONSOLE_FCR     (FCR_FIFOE | FCR_TFT_HALF | FCR_RT_FULL2)

#ifdef UART_DMA
#define TX_DMA_CH       1       /* audio: 2 */
/* DMA clocks between two UART bytes (max 255, ~1 us): the UART request,
 * on 24 MHz APB, must update first. 8 was too short. */
#define UART_DMA_WAIT   0xFF
#endif

static UART_TypeDef *console = CONFIG_UART_NUM;

/* head: next write, tail: next read; free-running, index % size */
static char tx_buf[TX_BUF_SIZE];
static volatile uint32_t tx_head, tx_tail;
static volatile int tx_buffered;

/* written by IRQ, read by uart_getc() */
static char rx_buf[RX_BUF_SIZE];
static volatile uint32_t rx_head, rx_tail;

#ifdef UART_DMA
static struct dmac_desc tx_desc __attribute__((aligned(64)));
static volatile uint32_t tx_dma_len;    /* bytes from tx_tail sent by DMA now */
#endif

/* RX with pull-up: an open RX pin reads as idle, not as noise */
static struct gpio_t uart_gpio[] = {
	{ .gpio = CONFIG_UART_PIN_GROUP, .pin = BV(CONFIG_UART_PIN_TX),
	  .mode = GPIO_MODE_FNC6, .drv = GPIO_DRV_0 },
	{ .gpio = CONFIG_UART_PIN_GROUP, .pin = BV(CONFIG_UART_PIN_RX),
	  .mode = GPIO_MODE_FNC6, .pupd = GPIO_PUPD_UP, .drv = GPIO_DRV_0 },
};

/* 0..5 */
static int uart_index(UART_TypeDef *uart)
{
	return (int)(((uintptr_t)uart - UART0_BASE) / (UART1_BASE - UART0_BASE));
}

/* LCR and divisor are ignored while busy */
static void uart_wait_idle(UART_TypeDef *uart)
{
	for (int i = 0; i < 100000 && (uart->UART_USR & USR_BUSY); i++)
		;
}

/* Any UART: clock, baud, 8N1, FIFOs. Pins are set by the caller. */
void uart_config(UART_TypeDef *uart, uint32_t baudrate)
{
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
}

/* Console UART: pins from config.h */
void uart_init(UART_TypeDef *uart, uint32_t baudrate)
{
	gpio_init(uart_gpio, ARRAY_SIZE(uart_gpio));
	uart_config(uart, baudrate);
	console = uart;
}

/* simplest polling sender, also used by exception report, no timer there */
static void uart_tx_poll(char c)
{
	for (int i = 0; i < 1000000 && !(console->UART_USR & USR_TFNF); i++)
		;
	console->UART_RBR_THR_DLL = c;
}

#ifdef UART_DMA
/* Idle DMA: send buffered bytes up to the buffer end. Interrupts off. */
static void uart_dma_start(void)
{
	uint32_t pos = tx_tail % TX_BUF_SIZE;
	uint32_t len = tx_head - tx_tail;

	if (tx_dma_len || !len)
		return;
	if (len > TX_BUF_SIZE - pos)
		len = TX_BUF_SIZE - pos;

	tx_desc.cfg  = DMAC_CFG_SRC(DMAC_SrcReqDRAM, DMAC_LINEAR, DMAC_BURST_1, DMAC_WIDTH_8) |
		       DMAC_CFG_DST(DMAC_DstReqUART0_TX + uart_index(console), DMAC_IO, DMAC_BURST_1, DMAC_WIDTH_8);
	tx_desc.src  = (uint32_t)(uintptr_t)&tx_buf[pos];
	tx_desc.dst  = (uint32_t)(uintptr_t)&console->UART_RBR_THR_DLL;
	tx_desc.len  = len;
	tx_desc.para = UART_DMA_WAIT;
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

#ifdef UART_DMA
	/* DMA done but its IRQ not handled (lost or not yet): finish it here */
	if (tx_dma_len && (dmac_irq_poll(TX_DMA_CH) & DMAC_IRQ_QUEUE))
		uart_dma_done();
#endif
	if (tx_head - tx_tail == TX_BUF_SIZE)
		uart_tx_wait();
	tx_buf[tx_head++ % TX_BUF_SIZE] = c;
#ifdef UART_DMA
	uart_dma_start();
#else
	console->UART_DLH_IER |= IER_ETBEI;
#endif

	csr_set_bits_mstatus(mie);
}

/* RX: FIFO to ring buffer (full: dropped). TX without DMA: ring buffer to
 * FIFO, interrupt off when empty.
 *
 * Storm-proof, as Linux 8250_dw / Xen ns16550 for this DesignWare UART: under
 * constant RX (e.g. an unpowered adapter on RX) it can raise causes the old
 * one-pass handler left pending, the interrupt then fired again at once and
 * starved everything else (blank display):
 *   - busy detect: not maskable in IER, cleared only by reading USR -> USR
 *     is read every round
 *   - line status (break, framing, parity): cleared by reading LSR -> LSR
 *     is read every round
 * Rounds until IIR says nothing is pending; when that does not happen, or
 * interrupts keep coming with nothing pending, RX is switched off. */
#define IRQ_ROUNDS_MAX  16          /* causes handled in one interrupt */
#define IRQ_EMPTY_MAX   100         /* interrupts with nothing pending ... */
#define IRQ_EMPTY_US    1000        /* ... within this time: storm (a few now
                                     * and then are normal, e.g. irq_enable) */

static void uart_irq_handler(void)
{
	static uint32_t empty_irqs;
	static unsigned long empty_start;
	int round;

	for (round = 0; round < IRQ_ROUNDS_MAX; round++) {
		uint32_t iid = console->UART_IIR_FCR & IIR_IID_MASK;

		(void)console->UART_USR;    /* busy detect off */
		(void)console->UART_LSR;    /* line status off */

		if (iid == IIR_IID_NONE) {
			if (round > 0)
				return;             /* all handled */
			if (get_time_us() - empty_start > IRQ_EMPTY_US) {
				empty_start = get_time_us();
				empty_irqs = 0;
			}
			if (++empty_irqs < IRQ_EMPTY_MAX)
				return;             /* occasional empty interrupt */
			uart_puts("\nuart: interrupt storm (no cause pending), RX off\n");
			goto rx_off;
		}

		while (console->UART_LSR & LSR_DR) {
			char c = console->UART_RBR_THR_DLL;
			if (rx_head - rx_tail < RX_BUF_SIZE)
				rx_buf[rx_head++ % RX_BUF_SIZE] = c;
		}

#ifndef UART_DMA
		while (tx_tail != tx_head && (console->UART_USR & USR_TFNF))
			console->UART_RBR_THR_DLL = tx_buf[tx_tail++ % TX_BUF_SIZE];

		if (tx_tail == tx_head)
			console->UART_DLH_IER &= ~IER_ETBEI;
#endif
	}

	uart_puts("\nuart: interrupt storm (cause stays pending), RX off\n");
rx_off:
	/* storm: RX off (TX keeps working; USB keyboard unaffected) */
	console->UART_DLH_IER &= ~IER_ERBFI;
	empty_irqs = 0;
}

/* After irq_init() and dmac_init(): TX through ring buffer, RX on */
void uart_irq_init(void)
{
	int irq = UART0_IRQn + uart_index(console);

#ifdef UART_DMA
	uart_wait_idle(console);
	console->UART_IIR_FCR = CONSOLE_FCR;
	console->UART_DMA_REQ_EN = DMA_REQ_TX;
	dmac_irq(TX_DMA_CH, DMAC_IRQ_QUEUE, uart_dma_irq, NULL);
#endif
	irq_assign(irq, (void *)uart_irq_handler);
	irq_enable(irq);
	console->UART_DLH_IER |= IER_ERBFI;
	tx_buffered = 1;
}

/* Back to polling, send what is buffered: exception report */
void uart_flush(void)
{
	tx_buffered = 0;
#ifdef UART_DMA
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

/* Received byte, -1 if none */
int uart_getc(void)
{
	if (rx_tail == rx_head)
		return -1;
	return (unsigned char)rx_buf[rx_tail++ % RX_BUF_SIZE];
}

/* One character, '\n' as "\r\n" (terminals need CR to go to column 0).
 * Also tinyprintf output: p unused. */
void uart_putc(void *p, char c)
{
	(void)p;
	if (c == '\n')
		uart_tx('\r');
	uart_tx(c);
}

/* Print string */
void uart_puts(const char *s)
{
	while (*s)
		uart_putc(NULL, *s++);
}

/* "0x" + 16 hex digits, no printf: exception report */
void uart_puthex(uint64_t v)
{
	uart_puts("0x");
	for (int i = 60; i >= 0; i -= 4)
		uart_putc(NULL, "0123456789abcdef"[(v >> i) & 0xf]);
}