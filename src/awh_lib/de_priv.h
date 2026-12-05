/*
 * File: de_priv.h
 */
#ifndef DE_PRIV_H_
#define DE_PRIV_H_

#include "platform.h"

#define N2_POWER(a, power)      (((unsigned long long)a)<<power)

/* GSU configuration */
#define GSU_PHASE_NUM            16
/* bit19 to bit2 is fraction part */
#define GSU_PHASE_FRAC_BITWIDTH  18
/* bit19 to bit2 is fraction part, and bit1 to bit0 is void */
#define GSU_PHASE_FRAC_REG_SHIFT 2
/* frame buffer information fraction part bit width */
#define GSU_FB_FRAC_BITWIDTH     32


typedef enum {
	LAY_FBFMT_ARGB_8888,
	LAY_FBFMT_ABGR_8888,
	LAY_FBFMT_RGBA_8888,
	LAY_FBFMT_BGRA_8888,
	LAY_FBFMT_XRGB_8888,
	LAY_FBFMT_XBRG_8888,
	LAY_FBFMT_RGBX_8888,
	LAY_FBFMT_BGRX_8888,
	LAY_FBFMT_RGB_888,
	LAY_FBFMT_BGR_888,
	LAY_FBFMT_RGB_565,
	LAY_FBFMT_BGR_565,
	LAY_FBFMT_ARGB_4444,
	LAY_FBFMT_ABGR_4444,
	LAY_FBFMT_RGBA_4444,
	LAY_FBFMT_BGRA_4444,
	LAY_FBFMT_ARGB_1555,
	LAY_FBFMT_ABGR_1555,
	LAY_FBFMT_RGBA_5551,
	LAY_FBFMT_BGRA_5551,
} LAY_FBFMT;

#endif
