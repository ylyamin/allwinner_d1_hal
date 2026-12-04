// SPDX-License-Identifier: GPL-2.0+
/*
 * File: dram.c
 * DRAM controller init for Allwinner D1H (DDR3) / D1s (DDR2 in package).
 *
 * Port of lib-dram/mctl_hal.c from sun20i_d1_spl (GPL-2.0+):
 *   https://github.com/smaeul/sun20i_d1_spl/blob/mainline/drivers/dram/sun20iw1p1/lib-dram/mctl_hal.c
 * which is a reconstruction of Allwinner's boot0 DRAM library.
 *
 * NOTE: this file is GPL-2.0+, the rest of the project is Apache-2.0.
 * A firmware binary that links it must be distributed under GPLv3.
 *
 * Changes from the reference:
 *  - project style: rd32()/wr32(), delay_us(), LOG_*(), static helpers
 *  - board parameters taken from the dram_para block (offset 0x38) of the
 *    Allwinner boot0 binaries this project used before its own bootloader
 *    (boot0_sdcard_sun20iw1p1{,_d1s}.bin, see git history of src/bootloader)
 *  - removed functions the reference never calls (bit_delay_compensation,
 *    set_master_priority_pad, ccm_*_sscg, FPGA mctl_init, PMU stubs)
 *  - only DDR2 (D1s) and DDR3 (D1H): LPDDR2/LPDDR3/unknown-type paths
 *    removed, address remap reduced to the 3 tables these paths reach
 *  - "ZQ value" debug print reads aligned 0x3000170 (was 0x3000172)
 *  - for DDR2/DDR3 logic, register values and order are unchanged; two
 *    suspicious spots of the reference are kept as-is, marked "XXX reference"
 *
 * Must run before anything uses DRAM: from SRAM, i.e. in the bootloader
 * (src/bootloader), after clocks and UART are up.
 *
 * API:  unsigned int dram_init(void);   returns DRAM size in MB, 0 on error
 */
#include <stdint.h>
#include <string.h>
#include "platform.h"
#include "ccu.h"
#include "log.h"

/* Register access, argument order as in the reference: wr32(addr, value) */
#define rd32(a)     (*(volatile uint32_t *)(uintptr_t)(a))
#define wr32(a, v)  (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))

#define RAM_BASE    0x40000000UL

typedef struct {
	uint32_t dram_clk;      /* MHz */
	uint32_t dram_type;     /* 2 DDR2, 3 DDR3 (others not supported) */
	uint32_t dram_zq;
	uint32_t dram_odt_en;
	uint32_t dram_para1;    /* 16-19 page size, 20-27 rows, 28 banks 4/8 (per rank) */
	uint32_t dram_para2;    /* 0 DQ width, 12-13 ranks, 31 + 16-30 = size preset */
	uint32_t dram_mr0;
	uint32_t dram_mr1;
	uint32_t dram_mr2;
	uint32_t dram_mr3;
	uint32_t dram_tpr0;     /* DRAMTMG0 */
	uint32_t dram_tpr1;     /* DRAMTMG1 */
	uint32_t dram_tpr2;     /* DRAMTMG2 */
	uint32_t dram_tpr3;     /* DRAMTMG3 */
	uint32_t dram_tpr4;     /* DRAMTMG4 */
	uint32_t dram_tpr5;     /* DRAMTMG5 */
	uint32_t dram_tpr6;     /* DRAMTMG8 */
	uint32_t dram_tpr7;
	uint32_t dram_tpr8;
	uint32_t dram_tpr9;
	uint32_t dram_tpr10;
	uint32_t dram_tpr11;
	uint32_t dram_tpr12;
	uint32_t dram_tpr13;    /* feature flags, see users below */
} dram_para_t;

/* ------------------------------------------------------------------ */
/* Board parameters (from the Allwinner boot0 binaries, see above)     */
/* ------------------------------------------------------------------ */

#if defined(CONFIG_SOC_D1S)
/* D1s: 64 MB DDR2 in package */
static const dram_para_t dram_para_default = {
	.dram_clk   = 528,        .dram_type  = 2,
	.dram_zq    = 0x007b7bf9, .dram_odt_en = 0,
	.dram_para1 = 0x000000d2, .dram_para2 = 0,
	.dram_mr0   = 0x00000e73, .dram_mr1   = 0x02,
	.dram_mr2   = 0,          .dram_mr3   = 0,
	.dram_tpr0  = 0x00471992, .dram_tpr1  = 0x0131a10c,
	.dram_tpr2  = 0x00057041, .dram_tpr3  = 0xb4787896,
	.dram_tpr4  = 0,          .dram_tpr5  = 0x48484848,
	.dram_tpr6  = 0x00000048, .dram_tpr7  = 0x1621121e,
	.dram_tpr8  = 0,          .dram_tpr9  = 0,
	.dram_tpr10 = 0,          .dram_tpr11 = 0x00030010,
	.dram_tpr12 = 0x00000035, .dram_tpr13 = 0x34000000,
};
#else
/* D1H: external DDR3 */
static const dram_para_t dram_para_default = {
	.dram_clk   = 792,        .dram_type  = 3,
	.dram_zq    = 0x007b7bfb, .dram_odt_en = 1,
	.dram_para1 = 0x000010d2, .dram_para2 = 0,
	.dram_mr0   = 0x00001c70, .dram_mr1   = 0x42,
	.dram_mr2   = 0x18,       .dram_mr3   = 0,
	.dram_tpr0  = 0x004a2195, .dram_tpr1  = 0x02423190,
	.dram_tpr2  = 0x0008b061, .dram_tpr3  = 0xb4787896,
	.dram_tpr4  = 0,          .dram_tpr5  = 0x48484848,
	.dram_tpr6  = 0x00000048, .dram_tpr7  = 0x1620121e,
	.dram_tpr8  = 0,          .dram_tpr9  = 0,
	.dram_tpr10 = 0,          .dram_tpr11 = 0x00870000,
	.dram_tpr12 = 0x00000024, .dram_tpr13 = 0x34050100,
};
#endif

/* ------------------------------------------------------------------ */

static void dram_vol_set(dram_para_t *para)
{
	uint32_t reg;
	uint32_t vol = 25;   /* XXX reference: picks 47 for DDR2, then overrides to 25 */
	(void)para;

	reg  = rd32(0x3000150);
	reg &= ~0xff00;
	reg |= vol << 8;
	reg &= ~0x200000;
	wr32(0x3000150, reg);

	delay_us(1);
}

static void dram_enable_all_master(void)
{
	wr32(0x3102020, 0xffffffff);
	wr32(0x3102024, 0xff);
	wr32(0x3102028, 0xffff);
	delay_us(10);
}

static void dram_disable_all_master(void)
{
	wr32(0x3102020, 1);
	wr32(0x3102024, 0);
	wr32(0x3102028, 0);
	delay_us(10);
}

static void eye_delay_compensation(dram_para_t *para)
{
	uint32_t val, ptr;

	/* DATn0IOCR, n = 0...7 */
	for (ptr = 0x3103310; ptr != 0x3103334; ptr += 4) {
		val  = rd32(ptr);
		val |= (para->dram_tpr11 << 9) & 0x1e00;
		val |= (para->dram_tpr12 << 1) & 0x001e;
		wr32(ptr, val);
	}

	/* DATn1IOCR, n = 0...7 */
	for (ptr = 0x3103390; ptr != 0x31033b4; ptr += 4) {
		val  = rd32(ptr);
		val |= ((para->dram_tpr11 >> 4) << 9) & 0x1e00;
		val |= ((para->dram_tpr12 >> 4) << 1) & 0x001e;
		wr32(ptr, val);
	}

	/* PGCR0: assert AC loopback FIFO reset */
	wr32(0x3103100, rd32(0x3103100) & 0xfbffffff);

	val  = rd32(0x3103334);
	val |= ((para->dram_tpr11 >> 16) << 9) & 0x1e00;
	val |= ((para->dram_tpr12 >> 16) << 1) & 0x001e;
	wr32(0x3103334, val);

	val  = rd32(0x3103338);
	val |= ((para->dram_tpr11 >> 16) << 9) & 0x1e00;
	val |= ((para->dram_tpr12 >> 16) << 1) & 0x001e;
	wr32(0x3103338, val);

	val  = rd32(0x31033b4);
	val |= ((para->dram_tpr11 >> 20) << 9) & 0x1e00;
	val |= ((para->dram_tpr12 >> 20) << 1) & 0x001e;
	wr32(0x31033b4, val);

	val  = rd32(0x31033b8);
	val |= ((para->dram_tpr11 >> 20) << 9) & 0x1e00;
	val |= ((para->dram_tpr12 >> 20) << 1) & 0x001e;
	wr32(0x31033b8, val);

	wr32(0x310333c, rd32(0x310333c) | (((para->dram_tpr11 >> 16) << 25) & 0x1e000000));
	wr32(0x31033bc, rd32(0x31033bc) | (((para->dram_tpr11 >> 20) << 25) & 0x1e000000));

	/* PGCR0: release AC loopback FIFO reset */
	wr32(0x3103100, rd32(0x3103100) | 0x04000000);

	delay_us(1);

	for (ptr = 0x3103240; ptr != 0x310327c; ptr += 4)
		wr32(ptr, rd32(ptr) | (((para->dram_tpr10 >> 4) << 8) & 0x0f00));

	for (ptr = 0x3103228; ptr != 0x3103240; ptr += 4)
		wr32(ptr, rd32(ptr) | (((para->dram_tpr10 >> 4) << 8) & 0x0f00));

	wr32(0x3103218, rd32(0x3103218) | ((para->dram_tpr10 << 8) & 0x0f00));
	wr32(0x310321c, rd32(0x310321c) | ((para->dram_tpr10 << 8) & 0x0f00));
	wr32(0x3103280, rd32(0x3103280) | (((para->dram_tpr10 >> 12) << 8) & 0x0f00));
}

/* ns -> clock cycles at freq MHz, rounded up */
static uint32_t auto_cal_timing(uint32_t time, uint32_t freq)
{
	uint32_t t = time * freq;
	return t / 1000 + ((t % 1000) != 0 ? 1 : 0);
}

/* Calculate (or take from tpr0..2) all timings and program DRAMTMGx, PITMG, refresh */
static void auto_set_timing_para(dram_para_t *para)
{
	uint32_t freq  = para->dram_clk;
	uint32_t type  = para->dram_type;
	uint32_t tpr13 = para->dram_tpr13;
	uint32_t reg_val;

	uint8_t  tccd, trrd, trcd, trc, tfaw, tras, trp, twtr, twr, trtp, txp;
	uint16_t trefi, trfc;

	if (para->dram_tpr13 & 0x2) {
		/* timings given in tpr0..2 */
		tccd  = (para->dram_tpr0 >> 21) & 0x7;
		tfaw  = (para->dram_tpr0 >> 15) & 0x3f;
		trrd  = (para->dram_tpr0 >> 11) & 0xf;
		trcd  = (para->dram_tpr0 >>  6) & 0x1f;
		trc   = (para->dram_tpr0 >>  0) & 0x3f;
		txp   = (para->dram_tpr1 >> 23) & 0x1f;
		twtr  = (para->dram_tpr1 >> 20) & 0x7;
		trtp  = (para->dram_tpr1 >> 15) & 0x1f;
		twr   = (para->dram_tpr1 >> 11) & 0xf;
		trp   = (para->dram_tpr1 >>  6) & 0x1f;
		tras  = (para->dram_tpr1 >>  0) & 0x3f;
		trfc  = (para->dram_tpr2 >> 12) & 0x1ff;
		trefi = (para->dram_tpr2 >>  0) & 0xfff;
	} else {
		uint32_t frq2 = freq >> 1;

		if (type == 3) {            /* DDR3 */
			trfc  = auto_cal_timing( 350, frq2);
			trefi = auto_cal_timing(7800, frq2) / 32 + 1; /* XXX reference */
			twr   = auto_cal_timing(   8, frq2);
			trcd  = auto_cal_timing(  15, frq2);
			twtr  = twr + 2;                              /* XXX reference */
			if (twr < 2) twtr = 2;
			twr = trcd;
			if (trcd < 2) twr = 2;
			if (freq <= 800) {
				tfaw = auto_cal_timing(50, frq2);
				trrd = auto_cal_timing(10, frq2);
				if (trrd < 2) trrd = 2;
				trc  = auto_cal_timing(53, frq2);
				tras = auto_cal_timing(38, frq2);
				txp  = trrd;
				trp  = trcd;
			} else {
				tfaw = auto_cal_timing(35, frq2);
				trrd = auto_cal_timing(10, frq2);
				if (trrd < 2) trrd = 2;
				trcd = auto_cal_timing(14, frq2);
				trc  = auto_cal_timing(48, frq2);
				tras = auto_cal_timing(34, frq2);
				txp  = trrd;
				trp  = trcd;
			}
		} else {                    /* DDR2 */
			tfaw  = auto_cal_timing(  50, frq2);
			trrd  = auto_cal_timing(  10, frq2);
			trcd  = auto_cal_timing(  20, frq2);
			trc   = auto_cal_timing(  65, frq2);
			twtr  = auto_cal_timing(   8, frq2);
			trp   = auto_cal_timing(  15, frq2);
			tras  = auto_cal_timing(  45, frq2);
			trefi = auto_cal_timing(7800, frq2) / 32;
			trfc  = auto_cal_timing( 328, frq2);
			txp   = 2;
			twr   = trp;
		}

		tccd = 2;
		trtp = 4;
		para->dram_tpr0 = (trc << 0) | (trcd << 6) | (trrd << 11) | (tfaw << 15) | (tccd << 21);
		para->dram_tpr1 = (tras << 0) | (trp << 6) | (twr << 11) | (trtp << 15) | (twtr << 20) | (txp << 23);
		para->dram_tpr2 = (trefi << 0) | (trfc << 12);
	}

	uint32_t tcksrx, tckesr, trd2wr, trasmax, twtp, tcke, tmod, tmrd, tmrw;
	uint32_t t_rdata_en, tcl, wr_latency, tcwl;
	uint32_t mr0, mr1, mr2, mr3;
	uint32_t twr2rd, tdinit0, tdinit1, tdinit2, tdinit3;
	uint32_t dmr1 = para->dram_mr1;

	switch (type) {
	case 2: /* DDR2 */
		trasmax = freq / 30;
		if (freq < 409) {
			tcl        = 3;
			t_rdata_en = 1;
			mr0        = 0x06a3;
		} else {
			t_rdata_en = 2;
			tcl        = 4;
			mr0        = 0x0e73;
		}
		tmrd       =  2;
		twtp       =  twr + 5;
		tcksrx     =  5;
		tckesr     =  4;
		trd2wr     =  4;
		tcke       =  3;
		tmod       = 12;
		wr_latency =  1;
		mr3        =  0;
		mr2        =  0;
		tdinit0    = 200 * freq + 1;
		tdinit1    = 100 * freq / 1000 + 1;
		tdinit2    = 200 * freq + 1;
		tdinit3    =   1 * freq + 1;
		tmrw       =  0;
		twr2rd     = twtr + 5;
		tcwl       =  0;
		mr1        = dmr1;
		break;

	default: /* 3: DDR3 */
		trasmax = freq / 30;
		if (freq <= 800) {
			mr0        = 0x1c70;
			tcl        =  6;
			wr_latency =  2;
			tcwl       =  4;
			mr2        = 24;
		} else {
			mr0        = 0x1e14;
			tcl        =  7;
			wr_latency =  3;
			tcwl       =  5;
			mr2        = 32;
		}

		twtp    = tcwl + 2 + twtr;          /* WL + BL/2 + tWTR */
		twr2rd  = tcwl + twtr;              /* WL + tWTR        */

		tdinit0 = 500 * freq + 1;           /* 500 us */
		tdinit1 = 360 * freq / 1000 + 1;    /* 360 ns */
		tdinit2 = 200 * freq + 1;           /* 200 us */
		tdinit3 =   1 * freq + 1;           /*   1 us */

		mr1        = dmr1;
		t_rdata_en = tcwl;
		tcksrx     = 5;
		tckesr     = 4;
		trd2wr     = (((tpr13 >> 2) & 0x03) == 0x01 || freq < 912) ? 5 : 6;
		tcke = 3;
		tmod = 12;
		tmrd = 4;
		tmrw = 0;
		mr3  = 0;
		break;
	}
	trtp = 4; /* reference computes max(trtp, tcl - trp + 2), then overrides with 4 */

	/* Mode registers: keep values given in para unless upper half is 0 */
	if ((para->dram_mr0 & 0xffff0000) == 0) para->dram_mr0 = mr0;
	if ((para->dram_mr1 & 0xffff0000) == 0) para->dram_mr1 = mr1;
	if ((para->dram_mr2 & 0xffff0000) == 0) para->dram_mr2 = mr2;
	if ((para->dram_mr3 & 0xffff0000) == 0) para->dram_mr3 = mr3;

	wr32(0x3103030, para->dram_mr0);
	wr32(0x3103034, para->dram_mr1);
	wr32(0x3103038, para->dram_mr2);
	wr32(0x310303c, para->dram_mr3);
	wr32(0x310302c, (para->dram_odt_en >> 4) & 0x3);

	/* DRAMTMG0 - DRAMTMG5 */
	wr32(0x3103058, (twtp << 24) | (tfaw << 16) | (trasmax << 8) | (tras << 0));
	wr32(0x310305c, (txp << 16) | (trtp << 8) | (trc << 0));
	wr32(0x3103060, (tcwl << 24) | (tcl << 16) | (trd2wr << 8) | (twr2rd << 0));
	wr32(0x3103064, (tmrw << 16) | (tmrd << 12) | (tmod << 0));
	wr32(0x3103068, (trcd << 24) | (tccd << 16) | (trrd << 8) | (trp << 0));
	wr32(0x310306c, (tcksrx << 24) | (tcksrx << 16) | (tckesr << 8) | (tcke << 0));

	/* Two rank timing */
	reg_val  = rd32(0x3103078);
	reg_val &= 0x0fff0000;
	reg_val |= (para->dram_clk < 800) ? 0xf0006600 : 0xf0007600;
	reg_val |= 0x10;
	wr32(0x3103078, reg_val);

	/* PHY interface timing PITMG0, PTR3, PTR4 */
	wr32(0x3103080, (0x2 << 24) | (t_rdata_en << 16) | (0x1 << 8) | (wr_latency << 0));
	wr32(0x3103050, (tdinit0 << 0) | (tdinit1 << 20));
	wr32(0x3103054, (tdinit2 << 0) | (tdinit3 << 20));

	/* Refresh timing and mode */
	wr32(0x3103090, (trefi << 16) | (trfc << 0));
	wr32(0x3103094, 0x0fff0000 & (trefi << 15));
}

/* PLL_DDR0 for DRAM controller, returns PLL output in MHz */
static uint32_t ccm_set_pll_ddr_clk(dram_para_t *para)
{
	uint32_t val, clk, n;

	clk = (para->dram_tpr13 & (1 << 6)) ? para->dram_tpr9 : para->dram_clk;

	/* VCO divider */
	n = (clk * 2) / 24;
	val  = rd32(0x2001010);
	val &= 0xfff800fc;          /* clear dividers */
	val |= (n - 1) << 8;        /* N */
	val |= 0xc0000000;          /* enable PLL and LDO */
	wr32(0x2001010, val);

	/* Restart PLL locking */
	val &= 0xdfffffff;
	val |= 0xc0000000;
	wr32(0x2001010, val);
	val |= 0xe0000000;
	wr32(0x2001010, val);

	while ((rd32(0x2001010) & 0x10000000) == 0)
		;                   /* wait for lock */

	delay_us(20);

	/* PLL output enable */
	wr32(0x2001000, rd32(0x2001000) | 0x08000000);

	/* DRAM clock: DDR PLL source, N = M = 1, gate on */
	val  = rd32(0x2001800);
	val &= 0xfcfffcfc;
	val |= 0x80000000;
	wr32(0x2001800, val);

	return n * 24;
}

/* Clocks and resets for MBUS and DRAM controller */
static void mctl_sys_init(dram_para_t *para)
{
	uint32_t val;

	/* assert MBUS reset */
	wr32(0x2001540, rd32(0x2001540) & 0xbfffffff);

	/* DRAM bus gate off, assert DRAM reset */
	val  = rd32(0x200180c);
	val &= 0xfffffffe;
	wr32(0x200180c, val);
	val &= 0xfffefffe;
	wr32(0x200180c, val);

	/* DRAM clock off + update */
	val = rd32(0x2001800);
	wr32(0x2001800, val & 0xbfffffff);
	val &= 0x7fffffff;
	wr32(0x2001800, val);
	val |= 0x08000000;
	wr32(0x2001800, val);
	delay_us(10);

	/* DDR PLL */
	para->dram_clk = ccm_set_pll_ddr_clk(para) >> 1;
	delay_us(100);
	dram_disable_all_master();

	/* release DRAM reset, MBUS reset */
	wr32(0x200180c, rd32(0x200180c) | 0x00010000);
	wr32(0x2001540, rd32(0x2001540) | 0x40000000);

	wr32(0x2001800, rd32(0x2001800) | 0x40000000);
	delay_us(5);

	/* DRAM bus gate on */
	wr32(0x200180c, rd32(0x200180c) | 0x1);

	/* DRAM clock on + update */
	val  = rd32(0x2001800);
	val |= 0x80000000;
	wr32(0x2001800, val);
	val |= 0x88000000;
	wr32(0x2001800, val);
	delay_us(5);

	/* controller clock enable */
	wr32(0x310300c, 0x00008000);
	delay_us(10);
}

/* DRAM type, DQ width, ranks/banks/rows/page size into MC_WORK_MODE0/1 */
static void mctl_com_init(dram_para_t *para)
{
	uint32_t val, end, ptr;
	int i;

	val = rd32(0x3102008) & 0xffffc0ff;
	val |= 0x2000;
	wr32(0x3102008, val);

	/* DRAM type and DQ width */
	val  = rd32(0x3102000) & 0xff000fff;
	val |= (para->dram_type & 0x7) << 16;
	val |= (~para->dram_para2 & 0x1) << 12;
	val |= ((para->dram_tpr13 >> 5) & 0x1) << 19;       /* 2T / 1T */
	val |= 0x400000;
	wr32(0x3102000, val);

	/* rank / bank / row / page for one or two (different) ranks */
	val = para->dram_para2;
	end = ((val & 0x100) && (((val >> 12) & 0xf) != 1)) ? 32 : 16;
	ptr = 0x3102000;

	for (i = 0; i != (int)end; i += 16) {
		val  = rd32(ptr) & 0xfffff000;
		val |=  (para->dram_para2 >> 12) & 0x3;                     /* rank */
		val |= ((para->dram_para1 >> (i + 12)) << 2) & 0x4;         /* bank - 2 */
		val |= (((para->dram_para1 >> (i + 4)) - 1) << 4) & 0xff;   /* row - 1 */

		switch ((para->dram_para1 >> i) & 0xf) {                    /* page size */
		case 8:  val |= 0xa00; break;
		case 4:  val |= 0x900; break;
		case 2:  val |= 0x800; break;
		case 1:  val |= 0x700; break;
		default: val |= 0x600; break;
		}
		wr32(ptr, val);
		ptr += 4;
	}

	/* ODTMAP by rank count */
	wr32(0x3103120, (rd32(0x3102000) & 0x1) ? 0x303 : 0x201);

	/* half DQ */
	if (para->dram_para2 & (1 << 0))
		wr32(0x31033c4, 0);

	if (para->dram_tpr4) {
		wr32(0x3102000, rd32(0x3102000) | ((para->dram_tpr4 << 25) & 0x06000000));
		wr32(0x3102004, rd32(0x3102004) | (((para->dram_tpr4 >> 2) << 12) & 0x001ff000));
	}
}

/* Address/command line remapping. Reference: table by efuse
 * ((SID 0x228 >> 8) & 0x4, only 0 or 4 -> always its default table 1),
 * table 7 if tpr13 bits 18-19 set, and DDR2 always table 6. */
static void mctl_phy_ac_remapping(dram_para_t *para)
{
	static const uint8_t cfg1[22] = {  1,  9,  3,  7,  8, 18,  4, 13,  5,  6, 10,
	                                   2, 14, 12,  0,  0, 21, 17, 20, 19, 11, 22 };
	static const uint8_t cfg6[22] = {  3, 10,  7, 13,  9, 11,  1,  2,  4,  6,  8,
	                                   5, 12,  0,  0,  0, 20,  1,  0, 21, 22, 17 };
	static const uint8_t cfg7[22] = {  3,  2,  4,  7,  9,  1, 17, 12, 18, 14, 13,
	                                   8, 15,  6, 10,  5, 19, 22, 16, 21, 20, 11 };
	const uint8_t *c;

	if (para->dram_type == 2)
		c = cfg6;
	else if ((para->dram_tpr13 >> 18) & 0x3)
		c = cfg7;
	else
		c = cfg1;

	wr32(0x3102500, (c[ 4] << 25) | (c[ 3] << 20) | (c[ 2] << 15) | (c[ 1] << 10) | (c[ 0] << 5));
	wr32(0x3102504, (c[10] << 25) | (c[ 9] << 20) | (c[ 8] << 15) | (c[ 7] << 10) | (c[ 6] << 5) | c[ 5]);
	wr32(0x3102508,                 (c[15] << 20) | (c[14] << 15) | (c[13] << 10) | (c[12] << 5) | c[11]);
	wr32(0x310250c, (c[21] << 25) | (c[20] << 20) | (c[19] << 15) | (c[18] << 10) | (c[17] << 5) | c[16]);
	wr32(0x3102500, (c[ 4] << 25) | (c[ 3] << 20) | (c[ 2] << 15) | (c[ 1] << 10) | (c[ 0] << 5) | 1);
}

/* PHY init + training: commands in PIR (0x3103000), status in PGSR0 (0x3103010) */
static uint32_t mctl_channel_init(dram_para_t *para)
{
	uint32_t val, dqs_gating_mode;

	dqs_gating_mode = (para->dram_tpr13 >> 2) & 0x3;

	/* DDR clock = half of CPU clock */
	val  = rd32(0x310200c) & 0xfffff000;
	val |= (para->dram_clk >> 1) - 1;
	wr32(0x310200c, val);

	val  = rd32(0x3103108) & 0xfffff0ff;
	val |= 0x300;
	wr32(0x3103108, val);

	/* DX0GCR0, DX1GCR0 */
	for (uint32_t r = 0x3103344; r <= 0x31033c4; r += 0x80) {
		val  = rd32(r) & 0xffffffcf;
		val |= ((~para->dram_odt_en) << 5) & 0x20;
		if (para->dram_clk > 672) {
			val &= 0xffff09f1;
			val |= 0x00000400;
		} else {
			val &= 0xffff0ff1;
		}
		wr32(r, val);
	}

	wr32(0x3103208, rd32(0x3103208) | 0x2);

	eye_delay_compensation(para);

	val = rd32(0x3103108);
	if (dqs_gating_mode == 1) {
		val &= ~0xc0;
		wr32(0x3103108, val);
		wr32(0x31030bc, rd32(0x31030bc) & 0xfffffef8);
	} else if (dqs_gating_mode == 2) {
		val &= ~0xc0;
		val |= 0x80;
		wr32(0x3103108, val);

		val  = rd32(0x31030bc);
		val &= 0xfffffef8;
		val |= ((para->dram_tpr13 >> 16) & 0x1f) - 2;
		val |= 0x100;
		wr32(0x31030bc, val);

		val  = rd32(0x310311c) & 0x7fffffff;
		val |= 0x08000000;
		wr32(0x310311c, val);
	} else {
		val &= ~0x40;
		wr32(0x3103108, val);
		delay_us(10);
		wr32(0x3103108, rd32(0x3103108) | 0xc0);
	}

	val  = rd32(0x31030c0);
	val &= 0xf0000000;
	val |= (para->dram_para2 & (1 << 12)) ? 0x03000001 : 0x01000007;
	wr32(0x31030c0, val);

	/* resume from super standby (RTC flag) */
	if (rd32(0x70005d4) & (1 << 16)) {
		wr32(0x7010250, rd32(0x7010250) & 0xfffffffd);
		delay_us(10);
	}

	/* ZQ config */
	val  = rd32(0x3103140) & 0xfc000000;
	val |= para->dram_zq & 0x00ffffff;
	val |= 0x02000000;
	wr32(0x3103140, val);

	/* Initialise PHY / DRAM */
	if (dqs_gating_mode == 1) {
		wr32(0x3103000, 0x52);      /* PHY reset + PLL init + z-cal */
		wr32(0x3103000, 0x53);      /* go */
		while ((rd32(0x3103010) & 0x1) == 0)
			;                   /* IDONE */
		delay_us(10);
		val = (para->dram_type == 3) ? 0x5a0 : 0x520;    /* DQS gating + DRAM init + d-cal (+ DRAM reset) */
	} else {
		if ((rd32(0x70005d4) & (1 << 16)) == 0)
			val = (para->dram_type == 3) ? 0x1f2 : 0x172; /* DRAM init + PHY reset + d-cal + PLL + z-cal */
		else
			val = 0x62;                                    /* PHY reset + d-cal + z-cal */
	}

	wr32(0x3103000, val);
	val |= 1;
	wr32(0x3103000, val);           /* go */

	delay_us(10);
	while ((rd32(0x3103010) & 0x1) == 0)
		;                           /* IDONE */

	if (rd32(0x70005d4) & (1 << 16)) {
		val  = rd32(0x310310c);
		val &= 0xf9ffffff;
		val |= 0x04000000;
		wr32(0x310310c, val);
		delay_us(10);

		wr32(0x3103004, rd32(0x3103004) | 0x1);
		while ((rd32(0x3103018) & 0x7) != 0x3)
			;

		wr32(0x7010250, rd32(0x7010250) & 0xfffffffe);
		delay_us(10);

		wr32(0x3103004, rd32(0x3103004) & 0xfffffffe);
		while ((rd32(0x3103018) & 0x7) != 0x1)
			;
		delay_us(15);

		if (dqs_gating_mode == 1) {
			wr32(0x3103108, rd32(0x3103108) & 0xffffff3f);

			val  = rd32(0x310310c);
			val &= 0xf9ffffff;
			val |= 0x02000000;
			wr32(0x310310c, val);

			delay_us(1);
			wr32(0x3103000, 0x401);
			while ((rd32(0x3103010) & 0x1) == 0)
				;
		}
	}

	/* training error */
	val = rd32(0x3103010);
	if (((val >> 20) & 0xff) && (val & 0x100000)) {
		LOG_E("dram: ZQ calibration error, check external 240 ohm resistor");
		return 0;
	}

	while ((rd32(0x3103018) & 0x1) == 0)
		;                           /* status normal */

	wr32(0x310308c, rd32(0x310308c) | 0x80000000);
	delay_us(10);
	wr32(0x310308c, rd32(0x310308c) & 0x7fffffff);
	delay_us(10);
	wr32(0x3102014, rd32(0x3102014) | 0x80000000);
	delay_us(10);
	wr32(0x310310c, rd32(0x310310c) & 0xf9ffffff);

	if (dqs_gating_mode == 1) {
		val  = rd32(0x310311c);
		val &= 0xffffff3f;
		val |= 0x00000040;
		wr32(0x310311c, val);
	}
	return 1;
}

/* Size in MB from MC_WORK_MODE0/1 */
static uint32_t dramc_get_dram_size(void)
{
	uint32_t rval, temp, size0, size1;

	rval  = rd32(0x3102000);
	temp  = (rval >> 8) & 0xf;      /* page size - 3 */
	temp += (rval >> 4) & 0xf;      /* row width - 1 */
	temp += (rval >> 2) & 0x3;      /* bank count - 2 */
	temp -= 14;                     /* 1 MB = 20 bits */
	size0 = 1 << temp;

	if ((rval & 0x3) == 0)          /* single rank */
		return size0;

	rval = rd32(0x3102004);
	if ((rval & 0x3) == 0)          /* two identical ranks */
		return 2 * size0;

	temp  = (rval >> 8) & 0xf;
	temp += (rval >> 4) & 0xf;
	temp += (rval >> 2) & 0x3;
	temp -= 14;
	size1 = 1 << temp;

	return size0 + size1;
}

/* After DQS training: ranks and DQ width into dram_para2 */
static int dqs_gate_detect(dram_para_t *para)
{
	uint32_t rval, dx0, dx1;

	if ((rd32(0x3103010) & (1 << 22)) == 0) {
		para->dram_para2 = (para->dram_para2 & 0xfffffff0) | 0x00001000;
		LOG_D("dram: two rank and full DQ");
		return 1;
	}

	dx0 = (rd32(0x3103348) >> 24) & 0x3;
	dx1 = (rd32(0x31033c8) >> 24) & 0x3;

	if (dx0 == 2) {
		rval = para->dram_para2 & 0xffff0ff0;
		if (dx0 != dx1) {
			para->dram_para2 = rval | 0x1;
			LOG_D("dram: single rank and half DQ");
			return 1;
		}
		para->dram_para2 = rval;
		LOG_D("dram: single rank and full DQ");
		return 1;
	}
	if (dx0 == 0) {
		para->dram_para2 = (para->dram_para2 & 0xfffffff0) | 0x00001001;
		LOG_D("dram: dual rank and half DQ");
		return 1;
	}
	if (para->dram_tpr13 & (1 << 29))
		LOG_D("dram: DX0 state %u, DX1 state %u", dx0, dx1);
	return 0;
}

/* Write/read pattern at start and middle of memory */
static int dramc_simple_wr_test(uint32_t mem_mb, uint32_t len)
{
	volatile uint32_t *addr = (volatile uint32_t *)RAM_BASE;
	uint32_t offs  = (mem_mb >> 1) << 18;   /* half of memory, in words */
	uint32_t patt1 = 0x01234567;
	uint32_t patt2 = 0xfedcba98;
	uint32_t i, v;

	for (i = 0; i != len; i++) {
		addr[i]        = patt1 + i;
		addr[offs + i] = patt2 + i;
	}

	for (i = 0; i != len; i++) {
		if ((v = addr[i]) != patt1 + i) {
			LOG_E("dram: simple test FAIL, %08x != %08x at %p", v, patt1 + i, &addr[i]);
			return 1;
		}
		if ((v = addr[offs + i]) != patt2 + i) {
			LOG_E("dram: simple test FAIL, %08x != %08x at %p", v, patt2 + i, &addr[offs + i]);
			return 1;
		}
	}
	LOG_D("dram: simple test OK");
	return 0;
}

/* Vref for the controller */
static void mctl_vrefzq_init(dram_para_t *para)
{
	if ((para->dram_tpr13 & (1 << 17)) == 0) {
		wr32(0x3103110, (rd32(0x3103110) & 0x80808080) | para->dram_tpr5);       /* IOCVR0 */
		if ((para->dram_tpr13 & (1 << 16)) == 0)
			wr32(0x3103114, (rd32(0x3103114) & 0xffffff80) | (para->dram_tpr6 & 0x7f)); /* IOCVR1 */
	}
}

/* One full controller init (done up to 3 times: ranks/width, size, final) */
static uint32_t mctl_core_init(dram_para_t *para)
{
	mctl_sys_init(para);
	mctl_vrefzq_init(para);
	mctl_com_init(para);
	mctl_phy_ac_remapping(para);
	auto_set_timing_para(para);
	return mctl_channel_init(para);
}

/* Probe address lines for mirrors: rows, BA2, page size per rank -> dram_para1/2 */
static int auto_scan_dram_size(dram_para_t *para)
{
	uint32_t rval, i, j, rank, maxrank, offs, mc_work_mode;
	uint32_t chk, ptr, shft;

	if (mctl_core_init(para) == 0) {
		LOG_E("dram: init error 0");
		return 0;
	}

	maxrank = (para->dram_para2 & 0xf000) ? 2 : 1;
	mc_work_mode = 0x3102000;
	offs = 0;

	/* test pattern */
	for (i = 0, ptr = RAM_BASE; i < 64; i++, ptr += 4)
		wr32(ptr, (i & 1) ? ptr : ~ptr);

	for (rank = 0; rank < maxrank; ) {
		/* row mode */
		rval  = rd32(mc_work_mode);
		rval &= 0xfffff0f3;
		rval |= 0x000006f0;
		wr32(mc_work_mode, rval);
		while (rd32(mc_work_mode) != rval)
			;

		for (i = 11; i < 17; i++) {
			chk = RAM_BASE + (1 << (i + 11));
			ptr = RAM_BASE;
			for (j = 0; j < 64; j++) {
				if (rd32(chk) != ((j & 1) ? ptr : ~ptr))
					break;
				ptr += 4;
				chk += 4;
			}
			if (j == 64)        /* mirror found */
				break;
		}
		if (i > 16) i = 16;
		LOG_D("dram: rank %u row = %u", rank, i);

		shft = 4 + offs;
		rval = para->dram_para1;
		rval &= ~(0xff << shft);
		rval |= i << shft;
		para->dram_para1 = rval;

		if (rank == 1) {        /* bank mode for rank 0 */
			rval  = rd32(0x3102000);
			rval &= 0xfffff003;
			rval |= 0x000006a4;
			wr32(0x3102000, rval);
		}

		/* bank mode for current rank */
		rval  = rd32(mc_work_mode);
		rval &= 0xfffff003;
		rval |= 0x000006a4;
		wr32(mc_work_mode, rval);
		while (rd32(mc_work_mode) != rval)
			;

		/* BA2 or mirror? */
		chk = RAM_BASE + (1 << 22);
		ptr = RAM_BASE;
		for (i = 0, j = 0; i < 64; i++) {
			if (rd32(chk) != ((i & 1) ? ptr : ~ptr)) {
				j = 1;
				break;
			}
			ptr += 4;
			chk += 4;
		}
		LOG_D("dram: rank %u bank = %u", rank, (j + 1) << 2);

		shft = 12 + offs;
		rval  = para->dram_para1;
		rval &= ~(0xf << shft);
		rval |= j << shft;
		para->dram_para1 = rval;

		if (rank == 1) {        /* page mode for rank 0 */
			rval  = rd32(0x3102000);
			rval &= 0xfffff003;
			rval |= 0x00000aa0;
			wr32(0x3102000, rval);
		}

		/* page mode for current rank */
		rval  = rd32(mc_work_mode);
		rval &= 0xfffff003;
		rval |= 0x00000aa0;
		wr32(mc_work_mode, rval);
		while (rd32(mc_work_mode) != rval)
			;

		for (i = 9; i < 14; i++) {
			chk = RAM_BASE + (1 << i);
			ptr = RAM_BASE;
			for (j = 0; j < 64; j++) {
				if (rd32(chk) != ((j & 1) ? ptr : ~ptr))
					break;
				ptr += 4;
				chk += 4;
			}
			if (j == 64)
				break;
		}
		if (i > 13) i = 13;
		uint32_t pgsize = (i == 9) ? 0 : (1 << (i - 10));
		LOG_D("dram: rank %u page size = %u KB", rank, pgsize);

		shft = offs;
		rval  = para->dram_para1;
		rval &= ~(0xf << shft);
		rval |= pgsize << shft;
		para->dram_para1 = rval;

		rank++;
		if (rank != maxrank) {
			if (rank == 1) {
				/* XXX reference: 0x3202000/4, likely meant 0x3102000/4 */
				rval  = rd32(0x3202000);
				rval &= 0xfffff003;
				rval |= 0x000006f0;
				wr32(0x3202000, rval);

				rval  = rd32(0x3202004);
				rval &= 0xfffff003;
				rval |= 0x000006f0;
				wr32(0x3202004, rval);
			}
			offs += 16;             /* rank 1 config in upper half of para1 */
			mc_work_mode += 4;      /* MC_WORK_MODE1 */
		}
	}

	if (maxrank == 2) {
		para->dram_para2 &= 0xfffff0ff;
		if ((rval & 0xffff) == ((rval >> 16) & 0xffff)) {
			LOG_D("dram: rank1 config same as rank0");
		} else {
			para->dram_para2 |= 0x00000100;
			LOG_D("dram: rank1 config different from rank0");
		}
	}
	return 1;
}

/* Init with DQS probe mode and two ranks, read back ranks and DQ width */
static int auto_scan_dram_rank_width(dram_para_t *para)
{
	uint32_t s1 = para->dram_tpr13;
	uint32_t s2 = para->dram_para1;

	para->dram_para1 = 0x00b000b0;
	para->dram_para2 = (para->dram_para2 & 0xfffffff0) | 0x1000;
	para->dram_tpr13 = (s1 & 0xfffffff7) | 0x5;     /* DQS probe mode */

	mctl_core_init(para);
	if (rd32(0x3103010) & (1 << 20))
		return 0;
	if (dqs_gate_detect(para) == 0)
		return 0;

	para->dram_tpr13 = s1;
	para->dram_para1 = s2;
	return 1;
}

/* Find topology: ranks/width (unless tpr13 bit 14), size (unless bit 0) */
static int auto_scan_dram_config(dram_para_t *para)
{
	if ((para->dram_tpr13 & (1 << 14)) == 0 && auto_scan_dram_rank_width(para) == 0) {
		LOG_E("dram: auto scan rank & width failed");
		return 0;
	}
	if ((para->dram_tpr13 & (1 << 0)) == 0 && auto_scan_dram_size(para) == 0) {
		LOG_E("dram: auto scan size failed");
		return 0;
	}
	if ((para->dram_tpr13 & (1 << 15)) == 0)
		para->dram_tpr13 |= 0x6003;
	return 1;
}

static uint32_t init_dram(dram_para_t *para)
{
	uint32_t rc, mem_size;

	if (para->dram_type != 2 && para->dram_type != 3) {
		LOG_E("dram: type %u not supported (DDR2 = 2, DDR3 = 3)", para->dram_type);
		return 0;
	}

	/* ZQ */
	if (para->dram_tpr13 & (1 << 16)) {
		LOG_D("dram: internal ZQ only");
		wr32(0x3000160, rd32(0x3000160) | 0x100);
		wr32(0x3000168, 0);
		delay_us(10);
	} else {
		wr32(0x7010254, 0);
		wr32(0x3000160, rd32(0x3000160) & ~0x003);
		delay_us(10);
		wr32(0x3000160, rd32(0x3000160) & ~0x108);
		delay_us(10);
		wr32(0x3000160, rd32(0x3000160) | 0x001);
		delay_us(20);
		LOG_D("dram: ZQ reg 0x3000170 = 0x%08x", rd32(0x3000170));
	}

	/* No PMU control here: internal DRAM supply setting */
	dram_vol_set(para);

	/* topology auto detection */
	if ((para->dram_tpr13 & 0x1) == 0) {
		if (auto_scan_dram_config(para) == 0)
			return 0;
	}

	LOG_D("dram: clk %u MHz, type %u (2 DDR2, 3 DDR3), ODT %s, MR1 0x%x",
	      para->dram_clk, para->dram_type,
	      (para->dram_odt_en & 0x1) ? "on" : "off", para->dram_mr1);

	/* final init */
	if (mctl_core_init(para) == 0) {
		LOG_E("dram: init error 1");
		return 0;
	}

	/* size: preset in dram_para2 bit 31 + bits 16-30, else from controller */
	if (para->dram_para2 & 0x80000000) {
		mem_size = (para->dram_para2 & 0x7fff0000) >> 16;
	} else {
		mem_size = dramc_get_dram_size();
		para->dram_para2 = (para->dram_para2 & 0xffff) | (mem_size << 16);
	}

	/* auto self refresh */
	if (para->dram_tpr13 & (1 << 30)) {
		rc = para->dram_tpr8 ? para->dram_tpr8 : 0x10000200;
		wr32(0x31030a0, rc);
		wr32(0x310309c, 0x40a);
		wr32(0x3103004, rd32(0x3103004) | 1);
		LOG_D("dram: auto self refresh on");
	} else {
		wr32(0x31030a0, rd32(0x31030a0) & 0xffff0000);
		wr32(0x3103004, rd32(0x3103004) & ~0x1);
	}

	rc = rd32(0x3103100) & ~0xf000;
	wr32(0x3103100, (para->dram_tpr13 & 0x200) ? rc | 0x5000 : rc);

	wr32(0x3103140, rd32(0x3103140) | (1U << 31));
	if (para->dram_tpr13 & (1 << 8))
		wr32(0x31030b8, rd32(0x3103140) | 0x300);  /* XXX reference: reads 0x3103140 */

	rc = rd32(0x3103108);
	if (para->dram_tpr13 & (1 << 16))
		rc &= 0xffffdfff;
	else
		rc |= 0x00002000;
	wr32(0x3103108, rc);

	dram_enable_all_master();

	if (para->dram_tpr13 & (1 << 28)) {
		if ((rd32(0x70005d4) & (1 << 16)) || dramc_simple_wr_test(mem_size, 4096))
			return 0;
	}

	return mem_size;
}

unsigned int dram_init(void)
{
	dram_para_t para = dram_para_default;
	uint32_t size = init_dram(&para);

	if (size)
		LOG_I("dram: %u MB, %u MHz", size, para.dram_clk);
	else
		LOG_E("dram: init failed");
	return size;
}
