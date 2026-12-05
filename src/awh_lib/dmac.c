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

static void dmac_irq_handler(void)
{
	uint32_t pend[2];

	pend[0] = DMAC->DMAC_IRQ_PEND_REG0 & DMAC->DMAC_IRQ_EN_REG0;
	pend[1] = DMAC->DMAC_IRQ_PEND_REG1 & DMAC->DMAC_IRQ_EN_REG1;
	DMAC->DMAC_IRQ_PEND_REG0 = pend[0];
	DMAC->DMAC_IRQ_PEND_REG1 = pend[1];

	for (int ch = 0; ch < DMAC_CHANNELS; ch++) {
		uint32_t flags = (pend[ch / 8] >> (4 * (ch % 8))) & 7;
		if (flags && handlers[ch].fn)
			handlers[ch].fn(ch, flags, handlers[ch].arg);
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

/* flags = 0: disable */
void dmac_irq(int ch, uint32_t flags, dmac_handler_t fn, void *arg)
{
	volatile uint32_t *en = (ch < 8) ? &DMAC->DMAC_IRQ_EN_REG0 : &DMAC->DMAC_IRQ_EN_REG1;
	int shift = 4 * (ch % 8);

	*en &= ~(7 << shift);
	handlers[ch].fn  = fn;
	handlers[ch].arg = arg;
	*en |= (flags & 7) << shift;
}

void dmac_desc_memcpy(struct dmac_desc *d, void *dst, const void *src, uint32_t len)
{
	d->cfg  = DMAC_CFG_SRC(DMAC_DRQ_DRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_32) |
			  DMAC_CFG_DST(DMAC_DRQ_DRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_32);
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
	DMAC->CH[ch].DMAC_MODE_REGN = 0;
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

/* Console command "dma" */
#define TEST_WORDS  (16 * 1024)
#define TEST_DESCS  4

static uint32_t test_src[TEST_WORDS] __attribute__((aligned(64)));
static uint32_t test_dst[TEST_WORDS] __attribute__((aligned(64)));
static volatile int test_pkg, test_done;

static void test_fill(void)
{
	for (uint32_t i = 0; i < TEST_WORDS; i++) {
		test_src[i] = i * 0x9E3779B9u;
		test_dst[i] = 0;
	}
}

static int test_check(void)
{
	for (uint32_t i = 0; i < TEST_WORDS; i++) {
		if (test_dst[i] != test_src[i]) {
			LOG_E("dma: mismatch at %d: 0x%x != 0x%x", i, test_dst[i], test_src[i]);
			return -1;
		}
	}
	return 0;
}

static void test_handler(int ch, uint32_t flags, void *arg)
{
	(void)ch; (void)arg;
	if (flags & DMAC_IRQ_PKG)
		test_pkg++;
	if (flags & DMAC_IRQ_QUEUE)
		test_done = 1;
}

void dmac_test(void)
{
	static struct dmac_desc desc[TEST_DESCS] __attribute__((aligned(64)));
	const uint32_t len = sizeof(test_src);
	const uint32_t part = len / TEST_DESCS;
	unsigned long t;

	/* 1: one descriptor, polling */
	test_fill();
	t = get_time_us();
	if (dmac_memcpy(0, test_dst, test_src, len)) {
		LOG_E("dma: timeout, sta 0x%x", DMAC->DMAC_STA_REG);
		return;
	}
	t = get_time_us() - t;
	if (test_check())
		return;
	LOG_I("dma poll: %d bytes in %d us, ok", (int)len, (int)t);

	/* 2: linked descriptors, IRQ */
	test_fill();
	for (int i = 0; i < TEST_DESCS; i++) {
		dmac_desc_memcpy(&desc[i], (uint8_t *)test_dst + i * part, (uint8_t *)test_src + i * part, part);
		if (i < TEST_DESCS - 1)
			desc[i].link = (uint32_t)(uintptr_t)&desc[i + 1];
	}

	test_pkg = 0;
	test_done = 0;
	dmac_irq(1, DMAC_IRQ_PKG | DMAC_IRQ_QUEUE, test_handler, NULL);

	dcache_clean(test_src, len);
	dcache_flush(test_dst, len);

	t = get_time_us();
	dmac_start(1, desc);
	while (!test_done) {
		if (get_time_us() - t > 1000000) {
			dmac_stop(1);
			dmac_irq(1, 0, NULL, NULL);
			LOG_E("dma: irq timeout, sta 0x%x pend 0x%x", DMAC->DMAC_STA_REG, DMAC->DMAC_IRQ_PEND_REG0);
			return;
		}
	}
	t = get_time_us() - t;
	dmac_irq(1, 0, NULL, NULL);

	dcache_invalidate(test_dst, len);
	if (test_check())
		return;
	LOG_I("dma irq: %d bytes, %d descriptors, %d pkg irq, %d us, ok", (int)len, TEST_DESCS, test_pkg, (int)t);
}
