/*
 * File: dmac.c
 * Author: ylyamin
 * DMA controller, polling mode. Clock enabled in ccu_init().
 */
#include "platform.h"
#include "dmac.h"
#include "cache.h"
#include "ccu.h"
#include "log.h"

void dmac_init(void)
{
	for (int ch = 0; ch < DMAC_CHANNELS; ch++)
		DMAC->CH[ch].DMAC_EN_REGN = 0;

	DMAC->DMAC_IRQ_EN_REG0 = 0;
	DMAC->DMAC_IRQ_EN_REG1 = 0;
	DMAC->DMAC_IRQ_PEND_REG0 = 0xFFFFFFFF;
	DMAC->DMAC_IRQ_PEND_REG1 = 0xFFFFFFFF;
	DMAC->DMAC_AUTO_GATE_REG = 0x7;
}

void dmac_start(int ch, struct dmac_desc *desc)
{
	struct dmac_desc *d = desc;

	for (;;) {
		dcache_clean(d, sizeof(*d));
		if (d->link == DMAC_LINK_END)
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

int dmac_memcpy(int ch, void *dst, const void *src, uint32_t len)
{
	static struct dmac_desc desc[DMAC_CHANNELS] __attribute__((aligned(64)));
	struct dmac_desc *d = &desc[ch];

	if (((uintptr_t)dst | (uintptr_t)src | len) & 3)
		return -1;

	d->cfg  = DMAC_CFG_SRC(DMAC_DRQ_DRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_32) |
	          DMAC_CFG_DST(DMAC_DRQ_DRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_32);
	d->src  = (uint32_t)(uintptr_t)src;
	d->dst  = (uint32_t)(uintptr_t)dst;
	d->len  = len;
	d->para = DMAC_WAIT_NORMAL;
	d->link = DMAC_LINK_END;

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
void dmac_test(void)
{
	static uint32_t src[16 * 1024] __attribute__((aligned(64)));
	static uint32_t dst[16 * 1024] __attribute__((aligned(64)));

	for (uint32_t i = 0; i < ARRAY_SIZE(src); i++) {
		src[i] = i * 0x9E3779B9u;
		dst[i] = 0;
	}

	unsigned long t = get_time_us();
	int ret = dmac_memcpy(0, dst, src, sizeof(src));
	t = get_time_us() - t;

	if (ret) {
		LOG_E("dma: timeout, sta 0x%x", DMAC->DMAC_STA_REG);
		return;
	}

	for (uint32_t i = 0; i < ARRAY_SIZE(src); i++) {
		if (dst[i] != src[i]) {
			LOG_E("dma: mismatch at %d: 0x%x != 0x%x", i, dst[i], src[i]);
			return;
		}
	}

	LOG_I("dma: %d bytes in %d us, ok", (int)sizeof(src), (int)t);
}
