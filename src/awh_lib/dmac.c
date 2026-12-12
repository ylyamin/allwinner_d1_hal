// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: dmac.c
 * Author: ylyamin
 * DMA controller. Clock enabled in ccu_init().
 */
#include "platform.h"
#include "dmac.h"
#include "cache.h"
#include "ccu.h"
#include "irq.h"
#include "log.h"

static struct {
	dmac_handler_t fn;
	void *arg;
} handlers[DMAC_CHANNELS];

/* Repeat until no flags: a transfer started by a handler can end before
 * this IRQ is completed, its new IRQ would be lost */
static void dmac_irq_handler(void)
{
	uint32_t pend[2];

	for (;;) {
		pend[0] = DMAC->DMAC_IRQ_PEND_REG0 & DMAC->DMAC_IRQ_EN_REG0;
		pend[1] = DMAC->DMAC_IRQ_PEND_REG1 & DMAC->DMAC_IRQ_EN_REG1;
		if (!pend[0] && !pend[1])
			break;
		DMAC->DMAC_IRQ_PEND_REG0 = pend[0];
		DMAC->DMAC_IRQ_PEND_REG1 = pend[1];

		for (int ch = 0; ch < DMAC_CHANNELS; ch++) {
			uint32_t flags = (pend[ch / 8] >> (4 * (ch % 8))) & 7;
			if (flags && handlers[ch].fn)
				handlers[ch].fn(ch, flags, handlers[ch].arg);
		}
	}
}

void dmac_init(void)
{
	for (int ch = 0; ch < DMAC_CHANNELS; ch++)
		DMAC->CH[ch].DMAC_EN_REGN = 0;

	DMAC->DMAC_IRQ_EN_REG0 = 0;
	DMAC->DMAC_IRQ_EN_REG1 = 0;
	DMAC->DMAC_IRQ_PEND_REG0 = 0xFFFFFFFF;
	DMAC->DMAC_IRQ_PEND_REG1 = 0xFFFFFFFF;
	DMAC->DMAC_AUTO_GATE_REG = 0x7;

	irq_assign(DMAC_NS_IRQn, (void *)dmac_irq_handler);
	irq_enable(DMAC_NS_IRQn);
}

/* Device to register a callback for DMA. flags = 0: disable */
void dmac_irq(int ch, uint32_t flags, dmac_handler_t fn, void *arg)
{
	volatile uint32_t *en = (ch < 8) ? &DMAC->DMAC_IRQ_EN_REG0 : &DMAC->DMAC_IRQ_EN_REG1;
	int shift = 4 * (ch % 8);

	*en &= ~(7 << shift);
	handlers[ch].fn  = fn;
	handlers[ch].arg = arg;
	*en |= (flags & 7) << shift;
}

/* Read and clear IRQ flags of one channel: wait with interrupts off */
uint32_t dmac_irq_poll(int ch)
{
	volatile uint32_t *pend = (ch < 8) ? &DMAC->DMAC_IRQ_PEND_REG0 : &DMAC->DMAC_IRQ_PEND_REG1;
	int shift = 4 * (ch % 8);
	uint32_t flags = (*pend >> shift) & 7;

	*pend = flags << shift;
	return flags;
}

void dmac_desc_memcpy(struct dmac_desc *d, void *dst, const void *src, uint32_t len)
{
	d->cfg  = DMAC_CFG_SRC(DMAC_SrcReqDRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_32) |
			  DMAC_CFG_DST(DMAC_DstReqDRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_32);
	d->src  = (uint32_t)(uintptr_t)src;
	d->dst  = (uint32_t)(uintptr_t)dst;
	d->len  = len;
	d->para = DMAC_WAIT_NORMAL;
	d->link = DMAC_LINK_END;
}

void dmac_start(int ch, struct dmac_desc *desc)
{
	struct dmac_desc *d = desc;

	/* descriptor chain to memory, stop at end or loop back */
	for (;;) {
		dcache_clean(d, sizeof(*d));
		if (d->link == DMAC_LINK_END || d->link == (uint32_t)(uintptr_t)desc)
			break;
		d = (struct dmac_desc *)(uintptr_t)d->link;
	}

	DMAC->CH[ch].DMAC_EN_REGN = 0;
	DMAC->CH[ch].DMAC_MODE_REGN = 0;    /* waiting mode */
	DMAC->CH[ch].DMAC_DESC_ADDR_REGN = (uint32_t)(uintptr_t)desc;
	DMAC->CH[ch].DMAC_PAU_REGN = 0;
	DMAC->CH[ch].DMAC_EN_REGN = 1;
}

void dmac_stop(int ch)
{
	DMAC->CH[ch].DMAC_EN_REGN = 0;
}

int dmac_busy(int ch)
{
	return (DMAC->DMAC_STA_REG >> ch) & 1;
}

/* Blocking, polling */
int dmac_memcpy(int ch, void *dst, const void *src, uint32_t len)
{
	static struct dmac_desc desc[DMAC_CHANNELS] __attribute__((aligned(64)));
	struct dmac_desc *d = &desc[ch];

	if (((uintptr_t)dst | (uintptr_t)src | len) & 3)
		return -1;

	dmac_desc_memcpy(d, dst, src, len);

	dcache_clean((void *)src, len);
	dcache_flush(dst, len);

	dmac_start(ch, d);

	unsigned long t = get_time_ms();
	while (dmac_busy(ch)) {
		if (get_time_ms() - t > 1000) {
			dmac_stop(ch);
			return -1;
		}
	}

	dcache_invalidate(dst, len);
	return 0;
}
