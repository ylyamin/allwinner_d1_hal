// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: g2d.c
 * Author: ylyamin
 * G2D rotate / flip engine, interrupt on finish
 */
#include "platform.h"
#include "ccu.h"
#include "log.h"
#include "de.h"
#include "irq.h"
#include "cache.h"
#include "g2d.h"

/* G2D_TOP: mixer and rotate engines */
#define TOP_MIXER       BV(0)
#define TOP_ROT         BV(1)

/* ROT_CTL */
#define CTL_EN          BV(0)
#define CTL_ANGLE(x)    ((x) << 4)
#define CTL_VFLIP       BV(6)
#define CTL_HFLIP       BV(7)
#define CTL_START       BV(31)

/* ROT_INT */
#define INT_FINISH      BV(0)   /* write 1 to clear */
#define INT_FINISH_EN   BV(16)

#define TIMEOUT_MS      100

static volatile int done;

static void g2d_irq_handler(void)
{
	if (G2D_ROT->ROT_INT & INT_FINISH) {
		G2D_ROT->ROT_INT = INT_FINISH_EN | INT_FINISH;
		done = 1;
	}
}

void g2d_init(void)
{
	ccu_g2d_set_peripx2_div(4);     /* 1.2 GHz / 4 */
	ccu_g2d_enable();

	G2D_TOP->G2D_SCLK_GATE = TOP_MIXER | TOP_ROT;
	G2D_TOP->G2D_HCLK_GATE = TOP_MIXER | TOP_ROT;
	G2D_TOP->G2D_SCLK_DIV = 0;
	G2D_TOP->G2D_AHB_RST = 0;
	G2D_TOP->G2D_AHB_RST = TOP_MIXER | TOP_ROT;

	irq_assign(G2D_IRQn, (void *)g2d_irq_handler);
	irq_enable(G2D_IRQn);
}

int g2d_rotate(const struct g2d_rot_t *cfg)
{
	uint32_t bpp = fmt_to_pitch(cfg->fmt);

	if (!cfg->src_fb || !cfg->dst_fb || !bpp)
		return -1;

	/* engine reads src, writes dst: CPU data to memory, drop dst lines */
	dcache_clean(cfg->src_fb, bpp * cfg->src_w * cfg->src_h);
	dcache_flush(cfg->dst_fb, bpp * cfg->dst_w * cfg->dst_h);
	done = 0;

	G2D_ROT->ROT_IFMT = cfg->fmt;
	G2D_ROT->ROT_ISIZE = ((cfg->src_h - 1) << 16) | (cfg->src_w - 1);
	G2D_ROT->ROT_IPITCH0 = bpp * cfg->src_w;
	G2D_ROT->ROT_ILADD0 = (uint32_t)(uintptr_t)cfg->src_fb;

	G2D_ROT->ROT_OSIZE = ((cfg->dst_h - 1) << 16) | (cfg->dst_w - 1);
	G2D_ROT->ROT_OPITCH0 = bpp * cfg->dst_w;
	G2D_ROT->ROT_OLADD0 = (uint32_t)(uintptr_t)cfg->dst_fb;

	G2D_ROT->ROT_INT = INT_FINISH_EN | INT_FINISH;
	G2D_ROT->ROT_CTL = CTL_START | CTL_EN | CTL_ANGLE(cfg->rot_angle) |
	                   (cfg->vflip ? CTL_VFLIP : 0) | (cfg->hflip ? CTL_HFLIP : 0);
	return 0;
}

int g2d_wait(void)
{
	unsigned long t = get_time_ms();

	while (!done)
		if (get_time_ms() - t > TIMEOUT_MS)
			return -1;
	return 0;
}

/* Console command "g2d": rotate 64x32 by 90 degrees, check every pixel */
void g2d_test(void)
{
	enum { W = 64, H = 32 };
	static uint32_t src[W * H] __attribute__((aligned(64)));
	static uint32_t dst[W * H] __attribute__((aligned(64)));
	struct g2d_rot_t cfg = {
		.src_fb = src, .dst_fb = dst, .src_w = W, .src_h = H, .dst_w = H, .dst_h = W,
		.rot_angle = CW_90, .fmt = LAY_FBFMT_ARGB_8888,
	};
	int bad = 0;

	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			src[y * W + x] = (y << 16) | x;
	for (int i = 0; i < W * H; i++)
		dst[i] = 0;

	unsigned long t = get_time_us();
	if (g2d_rotate(&cfg) || g2d_wait()) {
		LOG_E("g2d: timeout");
		return;
	}
	t = get_time_us() - t;
	dcache_invalidate(dst, sizeof(dst));

	/* clockwise: src (x, y) -> dst (H - 1 - y, x) */
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			if (dst[x * H + (H - 1 - y)] != src[y * W + x])
				bad++;

	if (bad)
		LOG_E("g2d: %d of %d pixels wrong", bad, W * H);
	else
		LOG_I("g2d: %dx%d rotated in %d us, ok", W, H, (int)t);
}
