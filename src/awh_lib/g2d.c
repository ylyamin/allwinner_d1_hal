// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: g2d.c
 * Author: ylyamin
 * G2D: rotate / flip engine (interrupt on finish),
 * mixer: fill, blit with scaling, alpha blend (polling, ARGB8888).
 * Mixer setup follows hftrx (ua1arn) and Linux sun8i: pipe 0 = V0 (bottom,
 * has the scaler), pipe 1 = UI2 (top), result written by WB.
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

/* G2D_MIXER_CTRL / G2D_MIXER_INTERRUPT */
#define MIX_START       BV(31)
#define MIX_FINISH      BV(0)   /* write 1 to clear */

/* V0_ATTCTL / UI_ATTR */
#define LAY_EN          BV(0)
#define LAY_ALPHA_MIX   (2 << 1)        /* pixel alpha * global alpha */
#define LAY_FMT(x)      ((x) << 8)
#define LAY_V0_UI_FMT   BV(15)          /* V0 reads UI (RGB) formats */
#define LAY_GALPHA(x)   ((uint32_t)(x) << 24)

/* BLD_FILL_COLOR_CTL */
#define BLD_P0_FCEN     BV(0)           /* pipe 0 = fill color */
#define BLD_P0_EN       BV(8)
#define BLD_P1_EN       BV(9)

#define BLD_ROP_V0      0x00F0
#define BLD_SRC_OVER    0x03010301      /* pipe 1 over pipe 0 */

/* VS_CTRL */
#define VS_EN           BV(0)
#define VS_COEF_WR      BV(8)           /* set while writing coefficients */
#define VS_FRAC_BITS    19
#define VS_STEP_SHIFT   1
#define VS_COEFS        32              /* phases, 2 taps each */

#define FMT             LAY_FBFMT_ARGB_8888
#define BPP             4
#define SIZE(w, h)      ((((h) - 1) << 16) | ((w) - 1))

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

/* Mixer */

static uint32_t rect_addr(const struct g2d_rect_t *r)
{
	return (uint32_t)(uintptr_t)r->fb + BPP * (r->y * r->stride + r->x);
}

static uint32_t rect_bytes(const struct g2d_rect_t *r)
{
	return BPP * ((r->h - 1) * r->stride + r->w);
}

static int rect_bad(const struct g2d_rect_t *r)
{
	return !r || !r->fb || !r->w || !r->h || r->x + r->w > r->stride;
}

/* All inputs off, rotate engine untouched */
static void mix_reset(void)
{
	G2D_MIXER->G2D_MIXER_CTRL = 0;
	G2D_VSU->VS_CTRL = 0;
	G2D_V0->V0_ATTCTL = 0;
	G2D_UI0->UI_ATTR = 0;
	G2D_UI1->UI_ATTR = 0;
	G2D_UI2->UI_ATTR = 0;
	G2D_BLD->BLD_FILL_COLOR_CTL = 0;
	G2D_BLD->BLD_KEY_CTL = 0;
	G2D_BLD->BLD_PREMUL_CTL = 0;
	G2D_BLD->BLD_OUT_COLOR = 0;
	G2D_BLD->BLD_CSC_CTL = 0;
	G2D_BLD->BLD_BK_COLOR = 0;
	G2D_BLD->ROP_INDEX[0] = 0;
	G2D_BLD->ROP_INDEX[1] = 0;
}

static void mix_v0(const struct g2d_rect_t *r, uint32_t attr)
{
	G2D_V0->V0_ATTCTL = attr;
	G2D_V0->V0_PITCH0 = BPP * r->stride;
	G2D_V0->V0_LADD0 = rect_addr(r);
	G2D_V0->V0_HADD = 0;
	G2D_V0->V0_FILLC = 0;
	G2D_V0->V0_COOR = 0;
	G2D_V0->V0_MBSIZE = SIZE(r->w, r->h);
	G2D_V0->V0_SIZE = SIZE(r->w, r->h);
}

static void mix_ui2(const struct g2d_rect_t *r, uint32_t attr)
{
	G2D_UI2->UI_ATTR = attr;
	G2D_UI2->UI_PITCH = BPP * r->stride;
	G2D_UI2->UI_LADD = rect_addr(r);
	G2D_UI2->UI_HADD = 0;
	G2D_UI2->UI_FILLC = 0;
	G2D_UI2->UI_COOR = 0;
	G2D_UI2->UI_MBSIZE = SIZE(r->w, r->h);
	G2D_UI2->UI_SIZE = SIZE(r->w, r->h);
}

/* Output size, write back to dst, start and wait */
static int mix_run(const struct g2d_rect_t *dst)
{
	G2D_BLD->BLD_SIZE = SIZE(dst->w, dst->h);
	G2D_WB->WB_ATT = FMT;
	G2D_WB->WB_SIZE = SIZE(dst->w, dst->h);
	G2D_WB->WB_PITCH0 = BPP * dst->stride;
	G2D_WB->WB_LADD0 = rect_addr(dst);
	G2D_WB->WB_HADD0 = 0;

	G2D_MIXER->G2D_MIXER_INTERRUPT = MIX_FINISH;
	G2D_MIXER->G2D_MIXER_CTRL |= MIX_START;

	unsigned long t = get_time_ms();
	while (!(G2D_MIXER->G2D_MIXER_INTERRUPT & MIX_FINISH))
		if (get_time_ms() - t > TIMEOUT_MS) {
			LOG_E("g2d: mixer timeout");
			return -1;
		}
	G2D_MIXER->G2D_MIXER_INTERRUPT = MIX_FINISH;
	return 0;
}

/* Linear filter: phase i weights (64 - 2i, 2i), sum 64 */
static void vsu_coef(volatile uint32_t *c)
{
	for (int i = 0; i < 2 * VS_COEFS; i++)
		c[i] = (i < VS_COEFS) ? ((2 * i) << 16) | ((64 - 2 * i) << 8) : 0;
}

static void vsu_set(const struct g2d_rect_t *dst, const struct g2d_rect_t *src)
{
	uint32_t hstep = ((uint64_t)src->w << VS_FRAC_BITS) / dst->w;
	uint32_t vstep = ((uint64_t)src->h << VS_FRAC_BITS) / dst->h;

	G2D_VSU->VS_CTRL = VS_EN;
	G2D_VSU->VS_OUT_SIZE = SIZE(dst->w, dst->h);
	G2D_VSU->VS_GLB_ALPHA = 0xFF;
	G2D_VSU->VS_Y_SIZE = SIZE(src->w, src->h);
	G2D_VSU->VS_Y_HSTEP = hstep << VS_STEP_SHIFT;
	G2D_VSU->VS_Y_VSTEP = vstep << VS_STEP_SHIFT;
	G2D_VSU->VS_Y_HPHASE = 0;
	G2D_VSU->VS_Y_VPHASE0 = 0;
	G2D_VSU->VS_C_SIZE = SIZE(src->w, src->h);
	G2D_VSU->VS_C_HSTEP = hstep << VS_STEP_SHIFT;
	G2D_VSU->VS_C_VSTEP = vstep << VS_STEP_SHIFT;
	G2D_VSU->VS_C_HPHASE = 0;
	G2D_VSU->VS_C_VPHASE0 = 0;

	G2D_VSU->VS_CTRL |= VS_COEF_WR;
	vsu_coef(G2D_VSU->VS_Y_HCOEF);
	vsu_coef(G2D_VSU->VS_Y_VCOEF);
	vsu_coef(G2D_VSU->VS_C_HCOEF);
	G2D_VSU->VS_CTRL &= ~VS_COEF_WR;
}

int g2d_fill(const struct g2d_rect_t *dst, uint32_t argb)
{
	if (rect_bad(dst))
		return -1;
	dcache_flush((void *)(uintptr_t)rect_addr(dst), rect_bytes(dst));

	mix_reset();
	G2D_BLD->BLD_FILL_COLOR[0] = argb;
	G2D_BLD->BLD_CH_ISIZE[0] = SIZE(dst->w, dst->h);
	G2D_BLD->BLD_CH_OFFSET[0] = 0;
	G2D_BLD->BLD_FILL_COLOR_CTL = BLD_P0_EN | BLD_P0_FCEN;
	G2D_BLD->ROP_CTL = 0;
	G2D_BLD->BLD_CTL = 0;
	return mix_run(dst);
}

int g2d_blit(const struct g2d_rect_t *dst, const struct g2d_rect_t *src)
{
	if (rect_bad(dst) || rect_bad(src))
		return -1;
	dcache_clean((void *)(uintptr_t)rect_addr(src), rect_bytes(src));
	dcache_flush((void *)(uintptr_t)rect_addr(dst), rect_bytes(dst));

	mix_reset();
	if (dst->w != src->w || dst->h != src->h)
		vsu_set(dst, src);
	mix_v0(src, LAY_EN | LAY_V0_UI_FMT | LAY_FMT(FMT) | LAY_GALPHA(0xFF));
	G2D_BLD->BLD_CH_ISIZE[0] = SIZE(dst->w, dst->h);
	G2D_BLD->BLD_CH_OFFSET[0] = 0;
	G2D_BLD->BLD_FILL_COLOR_CTL = BLD_P0_EN;
	G2D_BLD->ROP_CTL = BLD_ROP_V0;
	G2D_BLD->BLD_CTL = BLD_SRC_OVER;
	return mix_run(dst);
}

/* One pass: bg (pipe 0) and fg (pipe 1) read, result written to dst by WB */
int g2d_blend(const struct g2d_rect_t *dst, const struct g2d_rect_t *bg,
              const struct g2d_rect_t *fg, uint8_t alpha)
{
	if (rect_bad(dst) || rect_bad(bg) || rect_bad(fg) ||
	    dst->w != bg->w || dst->h != bg->h || dst->w != fg->w || dst->h != fg->h)
		return -1;
	dcache_clean((void *)(uintptr_t)rect_addr(bg), rect_bytes(bg));
	dcache_clean((void *)(uintptr_t)rect_addr(fg), rect_bytes(fg));
	dcache_flush((void *)(uintptr_t)rect_addr(dst), rect_bytes(dst));

	mix_reset();
	mix_v0(bg, LAY_EN | LAY_V0_UI_FMT | LAY_FMT(FMT) | LAY_GALPHA(0xFF));
	mix_ui2(fg, LAY_EN | LAY_ALPHA_MIX | LAY_FMT(FMT) | LAY_GALPHA(alpha));
	for (int p = 0; p < 2; p++) {
		G2D_BLD->BLD_CH_ISIZE[p] = SIZE(dst->w, dst->h);
		G2D_BLD->BLD_CH_OFFSET[p] = 0;
	}
	G2D_BLD->BLD_FILL_COLOR_CTL = BLD_P0_EN | BLD_P1_EN;
	G2D_BLD->ROP_CTL = BLD_ROP_V0;
	G2D_BLD->BLD_CTL = BLD_SRC_OVER;
	return mix_run(dst);
}
