// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: de.c
 * Author: ylyamin
 * Display Engine 2.0 mixer: 1 video channel (pipe 0), 1 UI channel with GSU scaler (pipe 1)
 */
#include "platform.h"
#include "ccu.h"
#include "log.h"
#include "de.h"
#include "de_priv.h"

/* DE_TOP: core 0 */
#define TOP_CORE0           BV(0)

/* GLB_CTL, GLB_DBUFFER */
#define GLB_RT_EN           BV(0)
#define GLB_DBUFFER_RDY     BV(0)   /* registers take effect at next vsync, self clear */

/* Layer ATTCTL */
#define LAY_EN              BV(0)
#define LAY_ALPHA_GLOBAL    (1 << 1)
#define LAY_FBFMT(x)        ((x) << 8)
#define LAY_VIDEO_UI_SEL    BV(15)  /* video channel uses UI (RGB) formats */
#define LAY_GLBALPHA(x)     ((uint32_t)(x) << 24)

/* BLD_FILL_COLOR_CTL */
#define BLD_P_EN(p)         BV(8 + (p))
#define BLD_P_FCEN(p)       BV(p)

/* BLD_CH_RTCTL: pipe 0 from channel 0 (video), pipe 1 from channel 1 (UI) */
#define BLD_RT_P0_CH0_P1_CH1  ((1 << 4) | (0 << 0))

/* BLD_CTL: source over, Fs = 1, Fd = 1 - As, same for alpha */
#define BLD_CTL_SRC_OVER    0x03010301

/* GSU_CTRL */
#define GSU_EN              BV(0)
#define GSU_COEF_SWITCH_RDY BV(4)

#define SIZE(w, h)          ((((h) - 1) << 16) | ((w) - 1))
#define COORD(x, y)         (((y) << 16) | (x))

#define COMMIT_TIMEOUT_MS   100

/*
 * GSU scaler FIR: Lanczos-2, 4 taps (x-1, x, x+1, x+2), 16 phases, taps sum 64.
 * 16 groups by downscale ratio s: kernel L(x / s), L(x) = sinc(x) * sinc(x / 2).
 * One byte per tap, x-1 in bits 7..0.
 */
static const uint32_t lanczos2_coef[16 * GSU_PHASE_NUM] = {
	0x00004000, 0x00033ffe, 0x00063efc, 0xff0a3cfb, 0xff0f37fb, 0xfe1433fb, 0xfe192efb, 0xfd1f29fb,
	0xfc2424fc, 0xfb291ffd, 0xfb2e19fe, 0xfb3314fe, 0xfb370fff, 0xfb3c0aff, 0xfc3e0600, 0xfe3f0300,
	0x00004000, 0x00033ffe, 0x00063efc, 0xff0a3cfb, 0xff0f37fb, 0xfe1433fb, 0xfe192efb, 0xfd1f29fb,
	0xfc2424fc, 0xfb291ffd, 0xfb2e19fe, 0xfb3314fe, 0xfb370fff, 0xfb3c0aff, 0xfc3e0600, 0xfe3f0300,
	0xff053705, 0xff083702, 0xfe0b3700, 0xfe0f35fe, 0xfd1333fd, 0xfc1830fc, 0xfc1c2dfb, 0xfb2129fb,
	0xfb2525fb, 0xfb2921fb, 0xfb2d1cfc, 0xfc3018fc, 0xfd3313fd, 0xfe350ffe, 0x00370bfe, 0x023708ff,
	0xfe093009, 0xfd0c3106, 0xfd0f3004, 0xfc123002, 0xfc162e00, 0xfc192cff, 0xfc1d2afd, 0xfc2126fd,
	0xfc2424fc, 0xfd2621fc, 0xfd2a1dfc, 0xff2c19fc, 0x002e16fc, 0x023012fc, 0x04300ffd, 0x06310cfd,
	0xfd0c2b0c, 0xfd0e2c09, 0xfc112c07, 0xfc142b05, 0xfc172a03, 0xfc1a2901, 0xfd1d2600, 0xfd2024ff,
	0xfe2222fe, 0xff2420fd, 0x00261dfd, 0x01291afc, 0x032a17fc, 0x052b14fc, 0x072c11fc, 0x092c0efd,
	0xfd0e270e, 0xfd10270c, 0xfd122809, 0xfd152608, 0xfd172606, 0xfe192504, 0xfe1c2303, 0xff1e2201,
	0x00202000, 0x01221eff, 0x03231cfe, 0x042519fe, 0x062617fd, 0x082615fd, 0x092812fd, 0x0c2710fd,
	0xfd0f250f, 0xfd11250d, 0xfd13250b, 0xfe152409, 0xfe172308, 0xff192206, 0x001b2005, 0x011c2003,
	0x021e1e02, 0x03201c01, 0x05201b00, 0x062219ff, 0x082317fe, 0x092415fe, 0x0b2513fd, 0x0d2511fd,
	0xfe102210, 0xfe12220e, 0xff13210d, 0xff15210b, 0x00162109, 0x01181f08, 0x02191f06, 0x031b1d05,
	0x041c1c04, 0x051d1b03, 0x061f1902, 0x081f1801, 0x09211600, 0x0b2115ff, 0x0d2113ff, 0x0e2212fe,
	0xff111f11, 0xff12200f, 0x00131f0e, 0x01151e0c, 0x01161e0b, 0x02171e09, 0x03181d08, 0x04191c07,
	0x051b1b05, 0x071c1904, 0x081d1803, 0x091e1702, 0x0b1e1601, 0x0c1e1501, 0x0e1f1300, 0x0f2012ff,
	0x00111e11, 0x01121d10, 0x01131e0e, 0x02141d0d, 0x03151c0c, 0x04161c0a, 0x05171b09, 0x06181a08,
	0x07191907, 0x081a1806, 0x091b1705, 0x0a1c1604, 0x0c1c1503, 0x0d1d1402, 0x0e1e1301, 0x101d1201,
	0x02111c11, 0x03121b10, 0x04131a0f, 0x04141a0e, 0x0515190d, 0x0615190c, 0x0716180b, 0x0817170a,
	0x09171709, 0x0a171708, 0x0b181607, 0x0c191506, 0x0d191505, 0x0e1a1404, 0x0f1a1304, 0x101b1203,
	0x04111a11, 0x05121811, 0x06131710, 0x0613180f, 0x0714170e, 0x0814170d, 0x0915160c, 0x0915170b,
	0x0a16160a, 0x0b171509, 0x0c161509, 0x0d171408, 0x0e171407, 0x0f181306, 0x10171306, 0x11181205,
	0x06111811, 0x07121611, 0x07121710, 0x0813160f, 0x0913160e, 0x0914160d, 0x0a14150d, 0x0b14150c,
	0x0b15150b, 0x0c15140b, 0x0d15140a, 0x0d161409, 0x0e161309, 0x0f161308, 0x10171207, 0x11161207,
	0x07111711, 0x08121511, 0x09121510, 0x0912160f, 0x0a13140f, 0x0a13150e, 0x0b13150d, 0x0b14140d,
	0x0c14140c, 0x0d14140b, 0x0d15130b, 0x0e15130a, 0x0f14130a, 0x0f161209, 0x10151209, 0x11151208,
	0x0b111311, 0x0b111410, 0x0c111310, 0x0c111310, 0x0c12130f, 0x0d12120f, 0x0d12120f, 0x0d12130e,
	0x0e12120e, 0x0e13120d, 0x0f12120d, 0x0f12120d, 0x0f13120c, 0x1013110c, 0x1013110c, 0x1014110b,
	0x0d111111, 0x0d111210, 0x0d111210, 0x0d111210, 0x0e111110, 0x0e11120f, 0x0e11120f, 0x0e11120f,
	0x0f11110f, 0x0f12110e, 0x0f12110e, 0x0f12110e, 0x1011110e, 0x1012110d, 0x1012110d, 0x1012110d,
};

static const uint8_t fmtpitch[] = {
	[LAY_FBFMT_ARGB_8888] = 4,
	[LAY_FBFMT_ABGR_8888] = 4,
	[LAY_FBFMT_RGBA_8888] = 4,
	[LAY_FBFMT_BGRA_8888] = 4,
	[LAY_FBFMT_XRGB_8888] = 4,
	[LAY_FBFMT_XBRG_8888] = 4,
	[LAY_FBFMT_RGBX_8888] = 4,
	[LAY_FBFMT_BGRX_8888] = 4,
	[LAY_FBFMT_RGB_888] = 3,
	[LAY_FBFMT_BGR_888] = 3,
	[LAY_FBFMT_RGB_565] = 2,
	[LAY_FBFMT_BGR_565] = 2,
	[LAY_FBFMT_ARGB_4444] = 2,
	[LAY_FBFMT_ABGR_4444] = 2,
	[LAY_FBFMT_RGBA_4444] = 2,
	[LAY_FBFMT_BGRA_4444] = 2,
	[LAY_FBFMT_ARGB_1555] = 2,
	[LAY_FBFMT_ABGR_1555] = 2,
	[LAY_FBFMT_RGBA_5551] = 2,
	[LAY_FBFMT_BGRA_5551] = 2,
};

struct blender_t blender = {
	.lcd_w = 600,
	.lcd_h = 1280,
	.lcd_offset_w = 60,
	.lcd_offset_h = 0,
	.pipe[0] = {
		.pipe_w = 480,
		.pipe_h = 768,
		.pipe_offset_w = 0,
		.pipe_offset_h = 256,
	},
};

struct layer_t layers;

/* Bytes per pixel, 0 for unknown format */
uint32_t fmt_to_pitch(uint8_t fmt)
{
	return (fmt < ARRAY_SIZE(fmtpitch)) ? fmtpitch[fmt] : 0;
}

void de_config(struct layer_t new_layers, struct blender_t new_blender)
{
	blender = new_blender;
	layers = new_layers;
}

static void de_pipe_ctl(uint8_t pipe0, uint8_t pipe1)
{
	DE_MUX_BLD->FILLCOLOR_CTL = (pipe0 ? BLD_P_EN(0) | BLD_P_FCEN(0) : 0) |
	                            (pipe1 ? BLD_P_EN(1) | BLD_P_FCEN(1) : 0);
}

void de_init(void)
{
	ccu_de_set_peripx2_div(4);  /* 1.2 GHz / 4 */
	ccu_de_enable();

	DE_TOP->GATE_CFG |= TOP_CORE0;
	DE_TOP->BUS_CFG |= TOP_CORE0;
	DE_TOP->RST_CFG |= TOP_CORE0;
	DE_TOP->SEL_CFG = 0;            /* core 0 -> TCON LCD0 */

	DE_MUX_GLB->CTL = GLB_RT_EN;
	DE_MUX_GLB->STS = 0;
	DE_MUX_GLB->DBUFFER = GLB_DBUFFER_RDY;
	DE_MUX_GLB->SIZE = SIZE(blender.lcd_w, blender.lcd_h);

	/* all layers off */
	for (uint32_t i = 0; i < 4; i++) {
		DE_MUX_OVL_V->LAYER[i].ATTCTL = 0;
		DE_MUX_OVL_UI1->LAYER[i].ATTCTL = 0;
		DE_MUX_OVL_UI2->LAYER[i].ATTCTL = 0;
		DE_MUX_OVL_UI3->LAYER[i].ATTCTL = 0;
	}

	/* all post processing bypassed */
	DE_MUX_VSU->CTRL_REG = 0;
	DE_MUX_GSU1->CTRL_REG = 0;
	DE_MUX_GSU2->CTRL_REG = 0;
	DE_MUX_GSU3->CTRL_REG = 0;
	DE_MUX_FCE->GCTRL_REG = 0;
	DE_MUX_BWS->GCTRL_REG = 0;
	DE_MUX_LTI->EN = 0;
	DE_MUX_PEAK->CTRL_REG = 0;
	DE_MUX_ASE->CTRL_REG = 0;
	DE_MUX_FCC->FCC_CTL_REG = 0;
	DE_MUX_DCSC->BYPASS_REG = 0;

	/* blender */
	de_pipe_ctl(blender.pipe[0].pipe_enable, blender.pipe[1].pipe_enable);
	DE_MUX_BLD->CH_RTCTL = BLD_RT_P0_CH0_P1_CH1;
	DE_MUX_BLD->PREMUL_CTL = 0;             /* no pre-multiplied alpha */
	DE_MUX_BLD->BK_COLOR = 0xFF00FF;
	DE_MUX_BLD->SIZE = SIZE(blender.lcd_w, blender.lcd_h);
	DE_MUX_BLD->KEY_CTL = 0;                /* no color key */
	DE_MUX_BLD->OUT_COLOR = 0;
	DE_MUX_BLD->CTL[0] = BLD_CTL_SRC_OVER;

	for (int p = 0; p < 2; p++) {
		DE_MUX_BLD->PIPE[p].CH_ISIZE = SIZE(blender.pipe[p].pipe_w, blender.pipe[p].pipe_h);
		DE_MUX_BLD->PIPE[p].CH_OFFSET = COORD(blender.lcd_offset_w + blender.pipe[p].pipe_offset_w,
		                                      blender.lcd_offset_h + blender.pipe[p].pipe_offset_h);
	}

	de_commit();
}

void de_pipe(uint8_t pipe_0_enable, uint8_t pipe_1_enable)
{
	DE_MUX_GLB->CTL = 0;
	de_pipe_ctl(pipe_0_enable, pipe_1_enable);
	DE_MUX_GLB->CTL = GLB_RT_EN;
}

/* Registers are double buffered: apply at next vsync */
void de_commit(void)
{
	DE_MUX_GLB->DBUFFER = GLB_DBUFFER_RDY;
}

static int de_commit_wait(void)
{
	unsigned long t = get_time_ms();

	while (DE_MUX_GLB->DBUFFER & GLB_DBUFFER_RDY)
		if (get_time_ms() - t > COMMIT_TIMEOUT_MS)
			return -1;
	return 0;
}

/* GSU1 scales UI layer to pipe 1 size */
static void de_scaler_set(uint32_t src_w, uint32_t src_h, uint32_t dst_w, uint32_t dst_h)
{
	uint64_t hstep = ((uint64_t)src_w << GSU_PHASE_FRAC_BITWIDTH) / dst_w;
	uint64_t vstep = ((uint64_t)src_h << GSU_PHASE_FRAC_BITWIDTH) / dst_h;

	LOG_D("de: enable scaler");
	DE_MUX_GSU1->OUTSIZE_REG = SIZE(dst_w, dst_h);
	DE_MUX_GSU1->INSIZE_REG = SIZE(src_w, src_h);
	DE_MUX_GSU1->HSTEP_REG = hstep << GSU_PHASE_FRAC_REG_SHIFT;
	DE_MUX_GSU1->VSTEP_REG = vstep << GSU_PHASE_FRAC_REG_SHIFT;
	DE_MUX_GSU1->HPHASE_REG = 0;
	DE_MUX_GSU1->VPHASE0_REG = 0;

	/* filter group by scale: 1 (<= 1x), 1..8 (1x..2x), 9..12 (2x..3x), 13 (3x), 14 (4x), 15 (>= 5x) */
	uint32_t ratio = vstep >> (GSU_PHASE_FRAC_BITWIDTH - 3);   /* scale * 8 */
	uint32_t int_part = ratio >> 3;
	uint32_t frac = ratio & 7;
	uint32_t group = (int_part == 0) ? 1 :
	                 (int_part == 1) ? 1 + frac :
	                 (int_part == 2) ? 9 + (frac >> 1) :
	                 (int_part == 3) ? 13 :
	                 (int_part == 4) ? 14 : 15;

	for (uint32_t i = 0; i < GSU_PHASE_NUM; i++)
		DE_MUX_GSU1->HCOEF_REG[i] = lanczos2_coef[group * GSU_PHASE_NUM + i];

	DE_MUX_GSU1->CTRL_REG = GSU_EN | GSU_COEF_SWITCH_RDY;
}

/*
 * Layers: 0 video channel layer 0, 2 video channel layer 1,
 *         1 UI channel layer 0 (global alpha, scaled to pipe 1)
 */
void de_layer_set(void *fb0, void *fb1, void *fb2)
{
	if (de_commit_wait())
		LOG_E("de: commit timeout");

	layers.layer[0].fb[0] = fb0;
	layers.layer[1].fb[0] = fb1;
	layers.layer[2].fb[0] = fb2;

	LOG_D("de: set layer, fmt = %d", layers.layer[0].fmt);
	uint32_t bpp = fmt_to_pitch(layers.layer[0].fmt);

	for (int i = 0; i < 2; i++) {
		int l = i ? 2 : 0;
		DE_MUX_OVL_V->LAYER[i].ATTCTL = LAY_EN | LAY_FBFMT(layers.layer[l].fmt) | LAY_VIDEO_UI_SEL;
		DE_MUX_OVL_V->LAYER[i].MBSIZE = SIZE(layers.layer[l].w, layers.layer[l].h);
		DE_MUX_OVL_V->LAYER[i].COOR = COORD(layers.layer[l].offset_w, layers.layer[l].offset_h);
		DE_MUX_OVL_V->LAYER[i].PITCH0 = bpp * layers.layer[l].w;
		DE_MUX_OVL_V->LAYER[i].TOP_LADD0 = (uint32_t)(uintptr_t)layers.layer[l].fb[0];
	}
	DE_MUX_OVL_V->SIZE = SIZE(layers.layer[0].w, layers.layer[0].h);

	DE_MUX_OVL_UI1->LAYER[0].ATTCTL = LAY_EN | LAY_ALPHA_GLOBAL | LAY_FBFMT(layers.layer[1].fmt) |
	                                  LAY_GLBALPHA(layers.layer[1].alpha);
	DE_MUX_OVL_UI1->LAYER[0].MBSIZE = SIZE(layers.layer[1].w, layers.layer[1].h);
	DE_MUX_OVL_UI1->LAYER[0].COOR = COORD(layers.layer[1].offset_w, layers.layer[1].offset_h);
	DE_MUX_OVL_UI1->LAYER[0].PITCH = bpp * layers.layer[1].w;
	DE_MUX_OVL_UI1->LAYER[0].TOP_LADD = (uint32_t)(uintptr_t)layers.layer[1].fb[0];
	DE_MUX_OVL_UI1->SIZE = SIZE(layers.layer[1].w, layers.layer[1].h);

	de_scaler_set(layers.layer[1].w, layers.layer[1].h, blender.pipe[1].pipe_w, blender.pipe[1].pipe_h);

	LOG_D("de: commiting");
	de_commit();
}

uint32_t de_layer_get_h(void)
{
	return layers.layer[0].h;
}

uint32_t de_layer_get_w(void)
{
	return layers.layer[0].w;
}

void *de_layer_get_fb(void)
{
	return layers.layer[0].fb[layers.layer[0].fb_idx];
}

/* Double buffering (fb_dbl): request swap, done at next vblank */
int de_layer_swap_done(void)
{
	return !layers.layer[0].fb_dbl || !layers.layer[0].swap_pending;
}

void de_layer_swap(void)
{
	layers.layer[0].swap_pending = 1;
}

/* Placeholder for an RTOS semaphore given at vblank */
void de_layer_register_semaphore(void)
{
}

/* Called from TCON vblank interrupt */
void de_int_vblank(void)
{
	int changed = 0;

	for (uint32_t i = 0; i < ARRAY_SIZE(layers.layer); i++) {
		if (!layers.layer[i].fb_dbl || !layers.layer[i].swap_pending)
			continue;

		uint32_t idx = layers.layer[i].fb_idx;
		DE_MUX_OVL_UI1->LAYER[i].TOP_LADD = (uint32_t)(uintptr_t)layers.layer[i].fb[idx];
		layers.layer[i].fb_idx = !idx;
		layers.layer[i].swap_pending = 0;
		changed = 1;
	}

	if (changed)
		de_commit();
}

/* Console command "de": mixer state */
void de_test(void)
{
	LOG_I("de: GLB CTL 0x%x STS 0x%x SIZE 0x%08x", DE_MUX_GLB->CTL, DE_MUX_GLB->STS, DE_MUX_GLB->SIZE);
	LOG_I("de: BLD FILL 0x%x RT 0x%x SIZE 0x%08x", DE_MUX_BLD->FILLCOLOR_CTL, DE_MUX_BLD->CH_RTCTL, DE_MUX_BLD->SIZE);
	for (int p = 0; p < 2; p++)
		LOG_I("de: pipe %d size 0x%08x offset 0x%08x", p, DE_MUX_BLD->PIPE[p].CH_ISIZE, DE_MUX_BLD->PIPE[p].CH_OFFSET);
	LOG_I("de: V ATTCTL 0x%08x addr 0x%08x, UI ATTCTL 0x%08x addr 0x%08x, GSU 0x%x",
	      DE_MUX_OVL_V->LAYER[0].ATTCTL, DE_MUX_OVL_V->LAYER[0].TOP_LADD0,
	      DE_MUX_OVL_UI1->LAYER[0].ATTCTL, DE_MUX_OVL_UI1->LAYER[0].TOP_LADD, DE_MUX_GSU1->CTRL_REG);
	LOG_I("de: commit %s", de_commit_wait() ? "pending (no vsync?)" : "ok");
}
