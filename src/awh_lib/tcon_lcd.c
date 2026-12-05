// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: tcon_lcd.c
 * Author: ylyamin
 * TCON LCD0, panel type from timing.lcd_type:
 *   RGB, LVDS: HV interface (sync + DE), timing from TCON
 *   DSI: 8080 interface triggered by DSI host, port of sun4i_tcon0_mode_set_cpu() (Linux)
 */
#include "platform.h"
#include "ccu.h"
#include "log.h"
#include "irq.h"
#include "de.h"
#include "tcon_lcd.h"

/* LCD_GCTL_REG, LCD_CTL_REG */
#define GCTL_EN             BV(31)
#define CTL_EN              BV(31)
#define CTL_IF_8080         BV(24)
#define CTL_START_DELAY(x)  (((x) & 0x1f) << 4)

/* LCD_DCLK_REG: DSI uses dclk only, HV all four phases */
#define DCLK_EN_DSI         BV(31)
#define DCLK_EN_HV          (0xf << 28)

/* LCD_HV_IF_REG */
#define HV_IF_MODE_MASK     (0xf << 28)     /* 0: 24 bit / 1 cycle parallel */

/* LCD_GINT0_REG: enable bits, flags cleared by writing 0 */
#define GINT0_VB_EN(p)      BV(31 - (p))
#define GINT0_TRI_FINISH_EN BV(27)
#define GINT0_VB_INT(p)     BV(15 - (p))
#define GINT0_LINE_INT      BV(13)
#define GINT0_TRI_FINISH_INT BV(11)
#define GINT0_INT_MASK      (GINT0_VB_INT(0) | GINT0_VB_INT(1) | GINT0_LINE_INT | GINT0_TRI_FINISH_INT)

/* LCD_FRM_CTL_REG */
#define FRM_EN              BV(31)

/* LCD_CPU_IF_REG */
#define CPU_IF_DSI          (1 << 28)
#define CPU_IF_FLUSH        BV(16)
#define CPU_IF_FIFO_EN      BV(2)
#define CPU_IF_TRI_EN       BV(0)

/* LCD_ECC_FIFO_REG */
#define ECC_FIFO_EN         BV(3)

/* LCD_LVDS_IF_REG */
#define LVDS_EN             BV(31)
#define LVDS_CLK_SEL        BV(20)

/* LCD_LVDS_ANA_REG[0] */
#define LVDS_ANA_EN_MB      BV(31)
#define LVDS_ANA_EN_LDO     BV(30)
#define LVDS_ANA_EN_LVDS    BV(29)
#define LVDS_ANA_EN_24M     BV(28)
#define LVDS_ANA_HPREN_DRVC (1 << 24)
#define LVDS_ANA_HPREN_DRV  (0xf << 20)     /* 24 bit, 0x7 for 18 bit */
#define LVDS_ANA_REG_C      (4 << 17)       /* differential voltage 336 mV */
#define LVDS_ANA_REG_V      (3 << 8)        /* common mode voltage */

/* TCON_TOP */
#define TCON_TOP_DSI_GATE   BV(16)

/*
 * Clock: dclk = PLL_VIDEO0(4x) / tcon_div / dclk_div
 *   PLL_VIDEO0(4x) = 24 MHz * N / M, limits from ccu-sun20i-d1.c
 */
#define PLL_VIDEO0_N_MIN    12
#define PLL_VIDEO0_N_MAX    255
#define PLL_VIDEO0_M_MAX    2
#define PLL_VIDEO0_MIN      252000000U
#define PLL_VIDEO0_MAX      2400000000U
#define TCON_DIV_MAX        16              /* CCU TCONLCD_CLK M */
#define DCLK_DIV_MIN        6               /* HV: LCD_DCLK_REG */
#define DCLK_DIV_MAX        127
#define DSI_DCLK_DIV        4               /* SUN6I_DSI_TCON_DIV (Linux) */
#define LVDS_DCLK_DIV       7

static uint32_t lcd_type;

static void tcon_irq_handler(void)
{
	uint32_t gint0 = TCON_LCD0->LCD_GINT0_REG;

	if (gint0 & GINT0_INT_MASK) {
		TCON_LCD0->LCD_GINT0_REG = gint0 & ~GINT0_INT_MASK;
		de_int_vblank();
	}
}

/* Frame rate modulation: 6 bit per color panel shows 8 bit image */
static void tcon_dither(void)
{
	for (int i = 0; i < 6; i++)
		TCON_LCD0->LCD_FRM_SEED_REG[i] = 0x11111111;
	TCON_LCD0->LCD_FRM_TAB_REG[0] = 0x01010000;
	TCON_LCD0->LCD_FRM_TAB_REG[1] = 0x15151111;
	TCON_LCD0->LCD_FRM_TAB_REG[2] = 0x57575555;
	TCON_LCD0->LCD_FRM_TAB_REG[3] = 0x7f7f7777;
	TCON_LCD0->LCD_FRM_CTL_REG = FRM_EN;
}

/*
 * Bit rate of one lane the D-PHY PLL really makes for this timing:
 * 24 MHz * n / div, from sun50i_a100_mipi_dphy_tx_power_on().
 * div limits the VCO frequency to around 2 GHz:
 * div = 16 >> order_base_2(DIV_ROUND_UP(symbol_rate, 264 MHz))
 * n is rounded down, the result is never above the requested rate.
 *
 * 54.465 MHz * 24 / 4 = 326.79 Mbps -> div = 8, n = 108 -> 324 Mbps
 */
uint32_t dsi_get_lane_rate(const timing_t *timing, uint32_t *pll_n, uint32_t *pll_div)
{
	if (timing->dsi_lanes == 0)
		return 0;

	uint32_t hosc = ccu_clk_hosc_get();
	uint32_t rate = (uint64_t)timing->pixclk * timing->dsi_bpp / timing->dsi_lanes;
	uint32_t ratio = ((uint64_t)rate + 264000000U - 1) / 264000000U;
	uint32_t div = 16;

	for (uint32_t i = 1; i < ratio && div > 1; i <<= 1)
		div >>= 1;

	uint32_t n = (uint64_t)rate * div / hosc;

	if (pll_n)
		*pll_n = n;
	if (pll_div)
		*pll_div = div;

	return hosc / div * n;
}

/* PLL N, M and divider for 24 MHz * N / M / div == target, div in [div_min, div_max] */
static int tcon_pll_find(uint32_t target, uint32_t div_min, uint32_t div_max,
                         uint32_t *pn, uint32_t *pm, uint32_t *pdiv)
{
	uint32_t osc = ccu_clk_hosc_get();
	uint32_t best_err = 0xffffffff;

	*pn = 0;
	for (uint32_t div = div_min; div <= div_max && best_err; div++) {
		for (uint32_t m = 1; m <= PLL_VIDEO0_M_MAX && best_err; m++) {
			uint32_t n = ((uint64_t)target * div * m + osc / 2) / osc;
			if (n < PLL_VIDEO0_N_MIN || n > PLL_VIDEO0_N_MAX)
				continue;
			uint64_t pll = (uint64_t)osc * n / m;
			if (pll < PLL_VIDEO0_MIN || pll > PLL_VIDEO0_MAX)
				continue;
			uint32_t freq = pll / div;
			uint32_t err = freq > target ? freq - target : target - freq;
			if (err < best_err) {
				*pn = n;
				*pm = m;
				*pdiv = div;
				best_err = err;
			}
		}
	}
	LOG_D("tcon: target %dHz: n=%d m=%d div=%d err=%dHz", target, *pn, *pm, *pdiv, best_err);
	return *pn ? 0 : -1;
}

/*
 * Set PLL and TCON clock, return dclk divider:
 *   DSI:  TCON clock = lane rate the D-PHY PLL really makes, dclk = / 4
 *   LVDS: TCON clock = 7 * pixclk, dclk = / 7 (D1 manual LVDS step 2)
 *   RGB:  TCON clock = PLL, dclk = / div
 */
static uint32_t tcon_clk_set(const timing_t *t)
{
	uint32_t n, m, div, dclk_div;
	int ret;

	if (t->lcd_type == RGB) {
		ret = tcon_pll_find(t->pixclk, DCLK_DIV_MIN, DCLK_DIV_MAX, &n, &m, &div);
		dclk_div = div;
		div = 1;
	} else {
		dclk_div = (t->lcd_type == DSI) ? DSI_DCLK_DIV : LVDS_DCLK_DIV;
		uint32_t target = (t->lcd_type == DSI) ? dsi_get_lane_rate(t, NULL, NULL) : t->pixclk * dclk_div;
		ret = tcon_pll_find(target, 1, TCON_DIV_MAX, &n, &m, &div);
	}
	if (ret) {
		LOG_E("tcon: no PLL setting for pixclk %dHz", t->pixclk);
		return 1;
	}
	ccu_video0_pll_set(n, m);
	ccu_tcon_set_video0x4_div(div);
	return dclk_div;
}

/* RGB, LVDS: HV interface, timing from TCON */
static void tcon_hv_if(const timing_t *t)
{
	/* start delay as Linux sun4i_tcon_get_clk_delay() */
	uint32_t delay = MIN(t->vt - t->lcd_h, 30);

	TCON_LCD0->LCD_CTL_REG = CTL_START_DELAY(delay);
	TCON_LCD0->LCD_HV_IF_REG &= ~HV_IF_MODE_MASK;

	TCON_LCD0->LCD_BASIC0_REG = ((t->lcd_w - 1) << 16) | (t->lcd_h - 1);
	TCON_LCD0->LCD_BASIC1_REG = ((t->ht - 1) << 16) | (t->hbp - 1);
	TCON_LCD0->LCD_BASIC2_REG = ((t->vt * 2) << 16) | (t->vbp - 1);
	TCON_LCD0->LCD_BASIC3_REG = ((t->hspw - 1) << 16) | (t->vspw - 1);

	TCON_LCD0->LCD_IO_TRI_REG = 0;      /* outputs on */
	TCON_LCD0->LCD_IO_POL_REG = 0;
}

/* DSI: 8080 interface triggered by DSI host, porches come from the host */
static void tcon_dsi_if(const timing_t *t)
{
	TCON_LCD0->LCD_IO_TRI_REG = 0xffffffff;
	TCON_LCD0->LCD_BASIC0_REG = ((t->lcd_w - 1) << 16) | (t->lcd_h - 1);

	TCON_LCD0->LCD_CTL_REG = CTL_IF_8080;
	TCON_LCD0->LCD_ECC_FIFO_REG = ECC_FIFO_EN;
	TCON_LCD0->LCD_CPU_IF_REG = CPU_IF_DSI | CPU_IF_FLUSH | CPU_IF_FIFO_EN | CPU_IF_TRI_EN;

	uint32_t block_space = t->ht * t->dsi_bpp / (DSI_DCLK_DIV * t->dsi_lanes);
	block_space -= t->lcd_w + 40;
	TCON_LCD0->LCD_CPU_TRIx_REG[0] = ((block_space - 1) << 16) | (t->lcd_w - 1);
	TCON_LCD0->LCD_CPU_TRIx_REG[1] = t->lcd_h - 1;

	uint32_t start_delay = (t->vt - t->lcd_h - 10 - 1) * t->ht * 149;
	start_delay = start_delay / (t->pixclk / 1000000) / 8;
	TCON_LCD0->LCD_CPU_TRIx_REG[2] = (start_delay << 16) | 10;
	TCON_LCD0->LCD_SAFE_PERIOD_REG = (3000 << 16) | 3;

	TCON_LCD0->LCD_IO_TRI_REG = 0xe0000000;
}

/* LVDS uses the DSI combo PHY */
static void tcon_lvds_phy(int on)
{
	if (!on) {
		TCON_LCD0->LCD_LVDS_ANA_REG[0] = 0;
		DSI_DPHY->COMBO_PHY_REG1 = 0;
		DSI_DPHY->COMBO_PHY_REG0 = 0;
		DSI_DPHY->DPHY_ANA4 = 0;
		DSI_DPHY->DPHY_ANA3 = 0;
		DSI_DPHY->DPHY_ANA1 = 0;
		return;
	}

	DSI_DPHY->COMBO_PHY_REG1 = 0x43;
	DSI_DPHY->COMBO_PHY_REG0 = 0x1;
	delay_us(5);
	DSI_DPHY->COMBO_PHY_REG0 = 0x5;
	delay_us(5);
	DSI_DPHY->COMBO_PHY_REG0 = 0x7;
	delay_us(5);
	DSI_DPHY->COMBO_PHY_REG0 = 0xf;
	delay_us(5);
	DSI_DPHY->DPHY_ANA4 = 0x84000000;
	DSI_DPHY->DPHY_ANA3 = 0x01040000;
	DSI_DPHY->DPHY_ANA2 = 0;
	DSI_DPHY->DPHY_ANA1 = 0;

	TCON_LCD0->LCD_LVDS_ANA_REG[0] = LVDS_ANA_HPREN_DRV | LVDS_ANA_HPREN_DRVC | LVDS_ANA_REG_C | LVDS_ANA_REG_V;
	TCON_LCD0->LCD_LVDS_ANA_REG[0] |= LVDS_ANA_EN_LDO;
	delay_us(1);
	TCON_LCD0->LCD_LVDS_ANA_REG[0] |= LVDS_ANA_EN_MB;
	delay_us(1);
	TCON_LCD0->LCD_LVDS_ANA_REG[0] |= LVDS_ANA_EN_LVDS;
	delay_us(1);
	TCON_LCD0->LCD_LVDS_ANA_REG[0] |= LVDS_ANA_EN_24M;
	delay_us(1);
}

void tcon_lcd_init(timing_t timing)
{
	static const char *names[] = { [RGB] = "rgb", [DSI] = "dsi", [LVDS] = "lvds" };

	if (timing.lcd_type > LVDS) {
		LOG_E("tcon: unknown lcd_type %d", timing.lcd_type);
		return;
	}
	lcd_type = timing.lcd_type;
	LOG_D("tcon: init %s", names[lcd_type]);
	tcon_lcd_disable();

	/* clocks */
	uint32_t dclk_div = tcon_clk_set(&timing);
	if (lcd_type == DSI) {
		ccu_dpss_top_enable();
		TCON_TOP->TCON_TOP_PORT_SEL = 0;            /* DE0 -> TCON_LCD0 */
		TCON_TOP->TCON_TOP_GATE_SRC = TCON_TOP_DSI_GATE;
	}
	if (lcd_type == LVDS) {
		ccu_dsi_enable();
		ccu_lvds_enable();
	}
	ccu_tcon_lcd_enable();
	LOG_D("tcon: clk %dHz, dclk div %d", ccu_tcon_get_clk(), dclk_div);

	/* off, then interface */
	TCON_LCD0->LCD_GCTL_REG = 0;
	TCON_LCD0->LCD_GINT0_REG = 0;
	TCON_LCD0->LCD_GINT1_REG = 0;
	TCON_LCD0->LCD_DCLK_REG = dclk_div;

	if (lcd_type == DSI)
		tcon_dsi_if(&timing);
	else
		tcon_hv_if(&timing);

	if (lcd_type == LVDS) {
		TCON_LCD0->LCD_LVDS_IF_REG |= LVDS_CLK_SEL | LVDS_EN;
		tcon_lvds_phy(1);
		tcon_dither();
	} else {
		TCON_LCD0->LCD_FRM_CTL_REG = 0;             /* 8 bit panel: no dithering */
	}

	irq_assign(LCD_IRQn, (void *)tcon_irq_handler);
	irq_enable(LCD_IRQn);
	TCON_LCD0->LCD_GINT0_REG = (lcd_type == DSI) ?
		GINT0_VB_EN(0) | GINT0_VB_EN(1) | GINT0_TRI_FINISH_EN : GINT0_VB_EN(0);

	LOG_D("tcon: init done");
}

void tcon_lcd_enable(void)
{
	TCON_LCD0->LCD_GCTL_REG |= GCTL_EN;
	TCON_LCD0->LCD_CTL_REG |= CTL_EN;
	TCON_LCD0->LCD_DCLK_REG |= (lcd_type == DSI) ? DCLK_EN_DSI : DCLK_EN_HV;
	if (lcd_type == LVDS)
		TCON_LCD0->LCD_LVDS_IF_REG |= LVDS_EN;
}

void tcon_lcd_disable(void)
{
	TCON_LCD0->LCD_GCTL_REG &= ~GCTL_EN;
	TCON_LCD0->LCD_CTL_REG &= ~CTL_EN;
	TCON_LCD0->LCD_DCLK_REG &= ~DCLK_EN_HV;
	if (lcd_type == LVDS) {
		TCON_LCD0->LCD_LVDS_IF_REG &= ~LVDS_EN;
		tcon_lvds_phy(0);
	}
}

/* Console command "tcon": clocks and TCON registers */
void tcon_lcd_test(void)
{
	LOG_I("tcon: type %d, clk %d Hz, PLL_VIDEO0 0x%08x, TCONLCD_CLK 0x%08x BGR 0x%08x", (int)lcd_type,
	      (int)ccu_tcon_get_clk(), CCU->PLL_VIDEO0_CTRL_REG, CCU->TCONLCD_CLK_REG, CCU->TCONLCD_BGR_REG);
	LOG_I("tcon: GCTL 0x%08x GINT0 0x%08x CTL 0x%08x DCLK 0x%08x",
	      TCON_LCD0->LCD_GCTL_REG, TCON_LCD0->LCD_GINT0_REG, TCON_LCD0->LCD_CTL_REG, TCON_LCD0->LCD_DCLK_REG);
	LOG_I("tcon: BASIC 0x%08x 0x%08x 0x%08x 0x%08x",
	      TCON_LCD0->LCD_BASIC0_REG, TCON_LCD0->LCD_BASIC1_REG, TCON_LCD0->LCD_BASIC2_REG, TCON_LCD0->LCD_BASIC3_REG);
	LOG_I("tcon: HV_IF 0x%08x CPU_IF 0x%08x LVDS_IF 0x%08x IO_POL 0x%08x IO_TRI 0x%08x",
	      TCON_LCD0->LCD_HV_IF_REG, TCON_LCD0->LCD_CPU_IF_REG, TCON_LCD0->LCD_LVDS_IF_REG,
	      TCON_LCD0->LCD_IO_POL_REG, TCON_LCD0->LCD_IO_TRI_REG);
	LOG_I("tcon: CPU_TRI 0x%08x 0x%08x 0x%08x, TOP PORT_SEL 0x%x GATE 0x%x",
	      TCON_LCD0->LCD_CPU_TRIx_REG[0], TCON_LCD0->LCD_CPU_TRIx_REG[1], TCON_LCD0->LCD_CPU_TRIx_REG[2],
	      TCON_TOP->TCON_TOP_PORT_SEL, TCON_TOP->TCON_TOP_GATE_SRC);
}
