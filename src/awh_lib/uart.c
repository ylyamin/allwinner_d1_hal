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
 *
 * ============================================================================
 *  BEGINNER'S GUIDE
 * ============================================================================
 *
 * UART (Universal Asynchronous Receiver/Transmitter): sends bytes one bit
 * after another over one wire (TX) and receives over another (RX). "8N1" =
 * 8 data bits, No parity bit, 1 stop bit: 10 bits on the wire per byte. At
 * 115200 baud (bits per second) one byte takes 10 / 115200 s = 87 us. That
 * is very slow for a CPU at 1 GHz: 87000 instructions per byte!
 *
 * FIFO (First In, First Out): the UART hardware has a small 64-byte queue
 * for TX and one for RX. The CPU can put up to 64 bytes in at once and the
 * UART sends them by itself.
 *
 * Three ways to get bytes out, from simple to fast:
 *   1. POLLING: the CPU waits in a loop until the FIFO has room, writes one
 *      byte, waits again... Simple, works always (even after a crash), but
 *      the CPU does nothing else meanwhile.
 *   2. INTERRUPT: the CPU puts the text into a RAM buffer and goes on. When
 *      the FIFO is empty, the UART interrupts the CPU, the handler refills
 *      the FIFO from the buffer.
 *   3. DMA (Direct Memory Access): a separate engine (DMAC) copies bytes from
 *      RAM to the UART by itself, whenever the UART asks for the next one.
 *      The CPU only says "send these N bytes from here" and gets one
 *      interrupt when all are sent.
 *
 * RING BUFFER (circular buffer): an array used as a queue. "head" counts
 * bytes written, "tail" counts bytes read; both only grow. The position in
 * the array is counter % size (with a power-of-2 size the CPU does this
 * cheaply). Bytes waiting = head - tail (correct even when the 32-bit
 * counters wrap around). One side only changes head, the other only tail.
 *
 *     tx_buf: [....tail#########head........]   # = waiting to be sent
 *
 * REGISTERS: the UART is controlled by reading/writing special addresses
 * (memory-mapped registers, struct UART_TypeDef). E.g. writing a byte to
 * UART_RBR_THR_DLL puts it into the TX FIFO; reading it takes a byte from
 * the RX FIFO. Some addresses mean different registers depending on a bit
 * (DLAB) or on read vs write: an old 16550 UART design to save addresses.
 */
#include "platform.h"   /* register structs (UART_TypeDef), CSR functions */
#include "gpio.h"       /* pin setup: TX/RX pins to the UART function */
#include "ccu.h"        /* clocks: UART clock on, APB1 frequency */
#include "irq.h"        /* irq_assign, irq_enable: the UART interrupt */
#include "log.h"        /* get_time_ms / get_time_us */
#include "uart.h"       /* our own API */

/* Bootloader has no DMAC driver: polling only */
#if defined(CONFIG_USE_DMAC) && !defined(BOOTLOADER)
#define UART_DMA        /* from here on: "#ifdef UART_DMA" = the DMA version */
#include "dmac.h"
#include "cache.h"
#endif

/* Bits of the UART registers. BV(n) = 1 << n, the value with only bit n set */

/* UART_DLH_IER (DLAB = 0): Interrupt Enable Register, which events interrupt */
#define IER_ERBFI       BV(0)   /* RX data available or timeout */
#define IER_ETBEI       BV(1)   /* TX holding register empty */

/* UART_IIR_FCR (read): Interrupt Identification Register, WHY it interrupted */
#define IIR_IID_MASK    0xF
#define IIR_IID_NONE    0x1     /* no interrupt pending */
#define IIR_IID_BUSY    0x7     /* busy detect: cleared by reading USR */

/* UART_IIR_FCR (write): FIFO Control Register */
#define FCR_FIFOE       BV(0)   /* FIFOs on */
#define FCR_RFIFOR      BV(1)   /* empty the RX FIFO */
#define FCR_XFIFOR      BV(2)   /* empty the TX FIFO */
#define FCR_TFT_HALF    (3 << 4)    /* TX "empty" trigger: FIFO half full */
#define FCR_RT_FULL2    (3 << 6)    /* RX interrupt when FIFO 2 bytes less than full */

/* UART_LCR: Line Control Register, the byte format */
#define LCR_DLS_8       (3 << 0)    /* 8 data bits */
#define LCR_DLAB        BV(7)       /* 1: addresses 0/4 are the baud divisor, not data/IER */

/* UART_LSR, read clears line errors (Line Status Register) */
#define LSR_DR          BV(0)   /* RX data ready */

/* UART_USR (UART Status Register) */
#define USR_BUSY        BV(0)   /* sending or receiving right now */
#define USR_TFNF        BV(1)   /* TX FIFO Not Full: room for one more byte */

/* UART_DMA_REQ_EN */
#define DMA_REQ_TX      BV(1)   /* UART may ask the DMAC for TX bytes */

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

/* The console UART (address of its registers), CONFIG_UART_NUM from config */
static UART_TypeDef *console = CONFIG_UART_NUM;

/* head: next write, tail: next read; free-running, index % size */
static char tx_buf[TX_BUF_SIZE];
static volatile uint32_t tx_head, tx_tail;      /* volatile: also changed in interrupts */
static volatile int tx_buffered;                /* 0: polling, 1: ring buffer + DMA/IRQ */

/* written by IRQ, read by uart_getc() */
static char rx_buf[RX_BUF_SIZE];
static volatile uint32_t rx_head, rx_tail;      /* IRQ moves head, uart_getc moves tail */

#ifdef UART_DMA
/* DMA job description, read by the DMAC from memory: 64-byte aligned so
 * it has a cache line of its own (see dcache_clean in dmac_start) */
static struct dmac_desc tx_desc __attribute__((aligned(64)));
static volatile uint32_t tx_dma_len;    /* bytes from tx_tail sent by DMA now */
#endif

/* RX with pull-up: an open RX pin reads as idle, not as noise */
/* (pull-up: a weak resistor to 3.3 V inside the chip; an idle UART line is
 * high, so an unconnected pin looks like "nothing sent") */
static struct gpio_t uart_gpio[] = {
	{ .gpio = CONFIG_UART_PIN_GROUP, .pin = BV(CONFIG_UART_PIN_TX),
	  .mode = GPIO_MODE_FNC6, .drv = GPIO_DRV_0 },          /* TX pin: function 6 = UART */
	{ .gpio = CONFIG_UART_PIN_GROUP, .pin = BV(CONFIG_UART_PIN_RX),
	  .mode = GPIO_MODE_FNC6, .pupd = GPIO_PUPD_UP, .drv = GPIO_DRV_0 },
};

/* 0..5 */
/* Which UART: UARTs are at equal steps in the address space */
static int uart_index(UART_TypeDef *uart)
{
	return (int)(((uintptr_t)uart - UART0_BASE) / (UART1_BASE - UART0_BASE));
}

/* LCR and divisor are ignored while busy */
static void uart_wait_idle(UART_TypeDef *uart)
{
	for (int i = 0; i < 100000 && (uart->UART_USR & USR_BUSY); i++)  /* bounded: never hang */
		;
}

/* Any UART: clock, baud, 8N1, FIFOs. Pins are set by the caller. */
void uart_config(UART_TypeDef *uart, uint32_t baudrate)
{
	ccu_uart_enable(uart);      /* clock on, reset off: before that the registers do nothing */

	/* baud = APB1 / (16 * divisor), rounded */
	/* (the UART samples each bit 16 times; "+ 8 * baudrate" rounds to nearest) */
	uint32_t div = (ccu_apb1_clk_get() + 8 * baudrate) / (16 * baudrate);

	uart->UART_DLH_IER = 0;     /* no interrupts yet */
	uart->UART_IIR_FCR = FCR_FIFOE | FCR_RFIFOR | FCR_XFIFOR | FCR_TFT_HALF | FCR_RT_FULL2;  /* FIFOs on and empty */
	uart->UART_MCR = 0;         /* modem control: not used */

	uart_wait_idle(uart);
	uart->UART_LCR = LCR_DLAB;                  /* next two writes go to the divisor */
	uart->UART_RBR_THR_DLL = div & 0xff;        /* divisor low byte */
	uart->UART_DLH_IER = (div >> 8) & 0xff;     /* divisor high byte */
	uart->UART_LCR = LCR_DLS_8;     /* 8 bit, no parity, 1 stop */ /* and DLAB = 0 again */
}

/* Console UART: pins from config.h */
void uart_init(UART_TypeDef *uart, uint32_t baudrate)
{
	gpio_init(uart_gpio, ARRAY_SIZE(uart_gpio));    /* connect the pins to the UART */
	uart_config(uart, baudrate);
	console = uart;
}

/* simplest polling sender, also used by exception report, no timer there */
static void uart_tx_poll(char c)
{
	for (int i = 0; i < 1000000 && !(console->UART_USR & USR_TFNF); i++)   /* wait for room */
		;
	console->UART_RBR_THR_DLL = c;      /* byte into the TX FIFO */
}

#ifdef UART_DMA
/* Idle DMA: send buffered bytes up to the buffer end. Interrupts off. */
static void uart_dma_start(void)
{
	uint32_t pos = tx_tail % TX_BUF_SIZE;   /* first waiting byte in the array */
	uint32_t len = tx_head - tx_tail;       /* waiting bytes */

	if (tx_dma_len || !len)                 /* DMA busy, or nothing to send */
		return;
	if (len > TX_BUF_SIZE - pos)            /* only up to the array end: */
		len = TX_BUF_SIZE - pos;            /* the rest (wrapped) is the next job */

	/* source: RAM, address goes up (LINEAR), 8-bit units;
	 * destination: the UART data register, same address every byte (IO),
	 * the DMAC waits for the UART's TX request before each byte */
	tx_desc.cfg  = DMAC_CFG_SRC(DMAC_SrcReqDRAM, DMAC_LINEAR, DMAC_BURST_1, DMAC_WIDTH_8) |
		       DMAC_CFG_DST(DMAC_DstReqUART0_TX + uart_index(console), DMAC_IO, DMAC_BURST_1, DMAC_WIDTH_8);
	tx_desc.src  = (uint32_t)(uintptr_t)&tx_buf[pos];               /* from */
	tx_desc.dst  = (uint32_t)(uintptr_t)&console->UART_RBR_THR_DLL;  /* to */
	tx_desc.len  = len;                                             /* how many bytes */
	tx_desc.para = UART_DMA_WAIT;
	tx_desc.link = DMAC_LINK_END;           /* one job, no next descriptor */

	/* The CPU wrote the bytes into its data cache; the DMAC reads RAM.
	 * Clean = write the cached bytes to RAM, or the DMAC sends old data */
	dcache_clean(&tx_buf[pos], len);
	tx_dma_len = len;                       /* remember: these bytes are "in flight" */
	dmac_start(TX_DMA_CH, &tx_desc);        /* go */
}

/* DMA done: free its bytes, start the next ones */
static void uart_dma_done(void)
{
	tx_tail += tx_dma_len;      /* those bytes are sent: their room is free */
	tx_dma_len = 0;             /* DMA idle */
	uart_dma_start();           /* more waiting? next job */
}

/* DMAC interrupt for channel TX_DMA_CH (dmac.c calls it): job finished */
static void uart_dma_irq(int ch, uint32_t flags, void *arg)
{
	(void)ch; (void)flags; (void)arg;   /* not needed: "(void)" silences "unused" warnings */
	uart_dma_done();
}

/* Buffer full, interrupts off: wait for the DMA by its IRQ flag (cleared here,
 * so the IRQ handler does not run for it again) */
static void uart_tx_wait(void)
{
	unsigned long t = get_time_ms();

	while (!(dmac_irq_poll(TX_DMA_CH) & DMAC_IRQ_QUEUE))   /* not finished yet */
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
/* One byte out: into the ring buffer (or by polling before uart_irq_init) */
static void uart_tx(char c)
{
	if (!tx_buffered) {             /* early boot, bootloader, crash report */
		uart_tx_poll(c);
		return;
	}

	/* Interrupts off while we touch the buffer: an interrupt handler that
	 * prints (LOG) or the DMA-done interrupt would change head/tail in the
	 * middle of our update. Old MIE kept to put it back at the end. */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

#ifdef UART_DMA
	/* DMA done but its IRQ not handled (lost or not yet): finish it here */
	if (tx_dma_len && (dmac_irq_poll(TX_DMA_CH) & DMAC_IRQ_QUEUE))
		uart_dma_done();
#endif
	if (tx_head - tx_tail == TX_BUF_SIZE)   /* buffer full: make room first */
		uart_tx_wait();
	tx_buf[tx_head++ % TX_BUF_SIZE] = c;    /* store the byte, move head */
#ifdef UART_DMA
	uart_dma_start();                       /* DMA idle? start it */
#else
	console->UART_DLH_IER |= IER_ETBEI;     /* "FIFO empty" interrupt on: it will send */
#endif

	csr_set_bits_mstatus(mie);              /* interrupts as before */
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
 * interrupts keep coming with nothing pending, RX is switched off.
 *
 * (An interrupt STORM: the interrupt fires, the handler returns, but the
 * cause was not cleared, so it fires again at once, forever. The CPU then
 * runs only this handler and nothing else gets done.) */
#define IRQ_ROUNDS_MAX  16          /* causes handled in one interrupt */
#define IRQ_EMPTY_MAX   100         /* interrupts with nothing pending ... */
#define IRQ_EMPTY_US    1000        /* ... within this time: storm (a few now
                                     * and then are normal, e.g. irq_enable) */

/* UART interrupt: runs in a trap (irq.c), interrupts off, on the ISR stack */
static void uart_irq_handler(void)
{
	/* static locals: keep their value between calls (like globals, but only
	 * visible here) */
	static uint32_t empty_irqs;
	static unsigned long empty_start;
	int round;

	for (round = 0; round < IRQ_ROUNDS_MAX; round++) {
		uint32_t iid = console->UART_IIR_FCR & IIR_IID_MASK;   /* why did it interrupt */

		(void)console->UART_USR;    /* busy detect off */      /* reading is enough: value not needed */
		(void)console->UART_LSR;    /* line status off */

		if (iid == IIR_IID_NONE) {
			if (round > 0)
				return;             /* all handled */
			/* nothing pending on the very first look: count it */
			if (get_time_us() - empty_start > IRQ_EMPTY_US) {   /* new 1 ms window */
				empty_start = get_time_us();
				empty_irqs = 0;
			}
			if (++empty_irqs < IRQ_EMPTY_MAX)
				return;             /* occasional empty interrupt */
			uart_puts("\nuart: interrupt storm (no cause pending), RX off\n");
			goto rx_off;
		}

		while (console->UART_LSR & LSR_DR) {        /* a received byte is in the RX FIFO */
			char c = console->UART_RBR_THR_DLL;     /* reading takes it out of the FIFO */
			if (rx_head - rx_tail < RX_BUF_SIZE)    /* room in the ring? */
				rx_buf[rx_head++ % RX_BUF_SIZE] = c;
		}                                           /* (full: the byte is lost) */

#ifndef UART_DMA
		/* TX by interrupt: refill the FIFO from the ring buffer */
		while (tx_tail != tx_head && (console->UART_USR & USR_TFNF))
			console->UART_RBR_THR_DLL = tx_buf[tx_tail++ % TX_BUF_SIZE];

		if (tx_tail == tx_head)                     /* all sent: stop "FIFO empty" interrupts */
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
	int irq = UART0_IRQn + uart_index(console);     /* PLIC interrupt number of this UART */

#ifdef UART_DMA
	uart_wait_idle(console);
	console->UART_IIR_FCR = CONSOLE_FCR;            /* FIFOs, DMA mode 0 */
	console->UART_DMA_REQ_EN = DMA_REQ_TX;          /* UART may request TX bytes from the DMAC */
	dmac_irq(TX_DMA_CH, DMAC_IRQ_QUEUE, uart_dma_irq, NULL);   /* "job done" -> uart_dma_irq */
#endif
	irq_assign(irq, (void *)uart_irq_handler);      /* our handler for this interrupt */
	irq_enable(irq);                                /* allow it in the PLIC */
	console->UART_DLH_IER |= IER_ERBFI;             /* UART: interrupt on received data */
	tx_buffered = 1;                                /* from now on uart_tx uses the ring */
}

/* Back to polling, send what is buffered: exception report */
/* (after a crash, interrupts may never come again: whatever is still in
 * the ring buffer is sent by polling, so the last messages are not lost) */
void uart_flush(void)
{
	tx_buffered = 0;                    /* new bytes: polling */
#ifdef UART_DMA
	dmac_irq(TX_DMA_CH, 0, NULL, NULL); /* no more DMA interrupts */
	/* no timer here: bounded loop */
	for (int i = 0; i < 100000000 && tx_dma_len && dmac_busy(TX_DMA_CH); i++)  /* let the job finish */
		;
	dmac_stop(TX_DMA_CH);
	dmac_irq_poll(TX_DMA_CH);           /* clear its flags */
	tx_tail += tx_dma_len;              /* those bytes are sent */
	tx_dma_len = 0;
#else
	console->UART_DLH_IER &= ~IER_ETBEI;
#endif
	while (tx_tail != tx_head)          /* the rest of the ring, by polling */
		uart_tx_poll(tx_buf[tx_tail++ % TX_BUF_SIZE]);
}

/* Received byte, -1 if none */
/* Normal code takes bytes the interrupt put into rx_buf (never waits) */
int uart_getc(void)
{
	if (rx_tail == rx_head)             /* ring empty */
		return -1;
	return (unsigned char)rx_buf[rx_tail++ % RX_BUF_SIZE];  /* unsigned: 0..255, never -1 */
}

/* One character, '\n' as "\r\n" (terminals need CR to go to column 0).
 * Also tinyprintf output: p unused. */
void uart_putc(void *p, char c)
{
	(void)p;
	if (c == '\n')
		uart_tx('\r');      /* carriage return: back to column 0 */
	uart_tx(c);             /* the character itself ('\n' = next line) */
}

/* Print string */
void uart_puts(const char *s)
{
	while (*s)              /* until the terminating 0 */
		uart_putc(NULL, *s++);
}

/* "0x" + 16 hex digits, no printf: exception report */
void uart_puthex(uint64_t v)
{
	uart_puts("0x");
	for (int i = 60; i >= 0; i -= 4)    /* 16 groups of 4 bits, highest first */
		uart_putc(NULL, "0123456789abcdef"[(v >> i) & 0xf]);   /* 4 bits -> one hex digit */
}
