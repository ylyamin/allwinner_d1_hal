// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: dmac.h
 * Author: ylyamin
 */
#ifndef DMAC_H_
#define DMAC_H_

#include "platform.h"

#define DMAC_CHANNELS   16
#define DMAC_LINK_END   0xFFFFF800
#define DMAC_WAIT_NORMAL 8

/* DRQ port */
#define DMAC_DRQ_SRAM   0
#define DMAC_DRQ_DRAM   1

/* Address mode */
#define DMAC_LINEAR     0
#define DMAC_IO         1

/* Burst length */
#define DMAC_BURST_1    0
#define DMAC_BURST_4    1
#define DMAC_BURST_8    2
#define DMAC_BURST_16   3

/* Data width */
#define DMAC_WIDTH_8    0
#define DMAC_WIDTH_16   1
#define DMAC_WIDTH_32   2
#define DMAC_WIDTH_64   3

/* Descriptor config: source in bits 0..15, destination in bits 16..31 */
#define DMAC_CFG(drq, mode, burst, width) \
	((drq) | ((burst) << 6) | ((mode) << 8) | ((width) << 9))
#define DMAC_CFG_SRC(drq, mode, burst, width)  DMAC_CFG(drq, mode, burst, width)
#define DMAC_CFG_DST(drq, mode, burst, width)  (DMAC_CFG(drq, mode, burst, width) << 16)

/* IRQ flags, per channel */
#define DMAC_IRQ_HALF   BV(0)
#define DMAC_IRQ_PKG    BV(1)
#define DMAC_IRQ_QUEUE  BV(2)

/* Descriptor in memory, 4 byte aligned, 32 bit addresses */
struct dmac_desc {
	uint32_t cfg;
	uint32_t src;
	uint32_t dst;
	uint32_t len;
	uint32_t para;
	uint32_t link;
};

typedef void (*dmac_handler_t)(int ch, uint32_t flags, void *arg);

void dmac_init(void);
void dmac_irq(int ch, uint32_t flags, dmac_handler_t fn, void *arg);
uint32_t dmac_irq_poll(int ch);
void dmac_desc_memcpy(struct dmac_desc *d, void *dst, const void *src, uint32_t len);
void dmac_start(int ch, struct dmac_desc *desc);
void dmac_stop(int ch);
int  dmac_busy(int ch);
int  dmac_memcpy(int ch, void *dst, const void *src, uint32_t len);

#endif
