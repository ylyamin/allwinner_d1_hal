/*
 * File: de.c
 */
#include "platform.h"
#include "ccu.h"
#include "uart.h"
#include "log.h"
#include "de.h"
#include "de_priv.h"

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

uint8_t fmtpitch[] = {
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

struct layer_t layers = {
	.layer[0] = {},
};

uint32_t fmt_to_pitch(uint8_t fmt)
{
	return fmtpitch[fmt];
}

void de_config(struct layer_t new_layers, struct blender_t new_blender)
{
	blender = new_blender;
	layers = new_layers;
}

void de_init(void)
{
	ccu_de_set_peripx2_div(4); // (1.2Gz / 4)
	ccu_de_enable();

	// enable core0
	DE_TOP->GATE_CFG |= BV(0);
	DE_TOP->BUS_CFG |= BV(0);
	DE_TOP->RST_CFG |= BV(0);
	// route core0 to tcon0
	DE_TOP->SEL_CFG = 0;

	// enable mixer
	DE_MUX_GLB->CTL = BV(0); //enable
	DE_MUX_GLB->STS = 0;
	DE_MUX_GLB->DBUFFER = 1; //register value be ready for update  
	DE_MUX_GLB->SIZE = ((blender.lcd_h-1) << 16) | (blender.lcd_w-1);

	// disable all overlay units (and all layers)
	for (uint32_t i = 0; i < 4; i ++) {
		DE_MUX_OVL_V->LAYER[i].ATTCTL = 0;
		DE_MUX_OVL_UI1->LAYER[i].ATTCTL = 0;
		DE_MUX_OVL_UI2->LAYER[i].ATTCTL = 0;
		DE_MUX_OVL_UI3->LAYER[i].ATTCTL = 0;
	}

	// put all processing on bypass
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
	
	// setup blender
	DE_MUX_BLD->FILLCOLOR_CTL = (blender.pipe[1].pipe_enable << 9) | // 0x0303 enable pipe 0,1 and pipe 0,1 fill color
								(blender.pipe[0].pipe_enable << 8) | 
								(blender.pipe[1].pipe_enable << 1) | 
								(blender.pipe[0].pipe_enable << 0); 

	DE_MUX_BLD->CH_RTCTL = 0x0010; // route channel 0(V) to pipe 0 
								   // route channel 1(UI1) to pipe 1 
								   // seems D1 have only one UI channel and one V channel 'de_feat.h')

	DE_MUX_BLD->PREMUL_CTL = 0; //all alpha data is no-pre-multiply alpha
	DE_MUX_BLD->BK_COLOR = 0xFF00FF; // RGB no alpha
	DE_MUX_BLD->SIZE = ((blender.lcd_h-1) << 16) | (blender.lcd_w-1); // lcd size

	// no color keying 
	DE_MUX_BLD->KEY_CTL = 0;
	DE_MUX_BLD->OUT_COLOR = 0;
	DE_MUX_BLD->CTL[0] = 0x03010301;

	//DE_MUX_BLD->PIPE[0].FILL_COLOR = 0xFF00FF00;
	DE_MUX_BLD->PIPE[0].CH_ISIZE = ((blender.pipe[0].pipe_h-1) << 16) | (blender.pipe[0].pipe_w-1);
	DE_MUX_BLD->PIPE[0].CH_OFFSET = ((blender.lcd_offset_h + blender.pipe[0].pipe_offset_h) << 16) | (blender.lcd_offset_w + blender.pipe[0].pipe_offset_w);
	
	//DE_MUX_BLD->PIPE[1].FILL_COLOR = 0xFFFF0000;
	DE_MUX_BLD->PIPE[1].CH_ISIZE = ((blender.pipe[1].pipe_h-1) << 16) | (blender.pipe[1].pipe_w-1);
	DE_MUX_BLD->PIPE[1].CH_OFFSET = ((blender.lcd_offset_h + blender.pipe[1].pipe_offset_h) << 16) | (blender.lcd_offset_w + blender.pipe[1].pipe_offset_w);
	
	de_commit();
}

void de_pipe(uint8_t pipe_0_enable, uint8_t pipe_1_enable)
{
	DE_MUX_GLB->CTL = (uint32_t)~BV(0); //disable
	DE_MUX_BLD->FILLCOLOR_CTL = (pipe_1_enable << 9) | // 0x0303 enable pipe 0,1 and pipe 0,1 fill color
								(pipe_0_enable << 8) | 
								(pipe_1_enable << 1) | 
								(pipe_0_enable << 0); 
	DE_MUX_GLB->CTL = BV(0); //enable
}

static void de_commit_wait(void)
{
	while (DE_MUX_GLB->DBUFFER & 1);
}

void de_commit(void)
{
	DE_MUX_GLB->DBUFFER = 1;
}

void de_layer_set(void *fb0, void *fb1, void *fb2)
{
	de_commit_wait();

	layers.layer[0].fb[0] = fb0;
	layers.layer[1].fb[0] = fb1;
	layers.layer[2].fb[0] = fb2;

/* 	layers.layer[0].fb[1] = fb1;
	layers.layer[0].fb_idx = 0;
	layers.layer[0].fb_dbl = fb1 != 0; */

	LOG_D("de: set layer, fmt = %d", layers.layer[0].fmt);
	uint32_t p = fmt_to_pitch(layers.layer[0].fmt);

	DE_MUX_OVL_V->LAYER[0].ATTCTL = BV(0) | (layers.layer[0].fmt << 8) | BV(15);
	DE_MUX_OVL_V->LAYER[0].MBSIZE = ((layers.layer[0].h-1) << 16) | (layers.layer[0].w-1); //layers heigh width
	DE_MUX_OVL_V->LAYER[0].COOR = ((layers.layer[0].offset_h) << 16) | (layers.layer[0].offset_w); //coor layer on overlay window
	DE_MUX_OVL_V->LAYER[0].PITCH0 = p * layers.layer[0].w; //layer memmory
	DE_MUX_OVL_V->LAYER[0].TOP_LADD0 = (uint32_t)(uintptr_t)layers.layer[0].fb[0];
	DE_MUX_OVL_V->SIZE = ((layers.layer[0].h-1) << 16) | (layers.layer[0].w-1); //overlay heigh width

	DE_MUX_OVL_V->LAYER[1].ATTCTL = BV(0) | (layers.layer[2].fmt << 8) | BV(15);
	DE_MUX_OVL_V->LAYER[1].MBSIZE = ((layers.layer[2].h-1) << 16) | (layers.layer[2].w-1); //layers heigh width
	DE_MUX_OVL_V->LAYER[1].COOR = ((layers.layer[2].offset_h) << 16) | (layers.layer[2].offset_w); //coor layer on overlay window
	DE_MUX_OVL_V->LAYER[1].PITCH0 = p * layers.layer[2].w; //layer memmory
	DE_MUX_OVL_V->LAYER[1].TOP_LADD0 = (uint32_t)(uintptr_t)layers.layer[2].fb[0];

	DE_MUX_OVL_UI1->LAYER[0].ATTCTL = BV(0) | (layers.layer[1].fmt << 8) | BV(1) | (layers.layer[1].alpha << 24); 
	DE_MUX_OVL_UI1->LAYER[0].MBSIZE = ((layers.layer[1].h-1) << 16) | (layers.layer[1].w-1); //layers heigh width
	DE_MUX_OVL_UI1->LAYER[0].COOR = ((layers.layer[1].offset_h) << 16) | (layers.layer[1].offset_w); //coor layer on overlay window
	DE_MUX_OVL_UI1->LAYER[0].PITCH = p * layers.layer[1].w; //layer memmory
	DE_MUX_OVL_UI1->LAYER[0].TOP_LADD = (uint32_t)(uintptr_t)layers.layer[1].fb[0];
	DE_MUX_OVL_UI1->SIZE = ((layers.layer[1].h-1) << 16) | (layers.layer[1].w-1); //overlay heigh width 

	uint32_t src_w = layers.layer[1].w;
	uint32_t src_h = layers.layer[1].h;
	uint32_t dst_w = blender.pipe[1].pipe_w;
	uint32_t dst_h = blender.pipe[1].pipe_h;

#if 1
		uint64_t tmp = 0;
		uint64_t vstep = 0;
		// enable GSU (scaler unit)
		LOG_D("de: enable scaler");

		// set input resolution and output resolution
		DE_MUX_GSU1->OUTSIZE_REG = ((dst_h-1) << 16) | (dst_w - 1);
		DE_MUX_GSU1->INSIZE_REG = ((src_h-1) << 16) | (src_w - 1);

		// calculate fractional hstep
		tmp = src_w << GSU_PHASE_FRAC_BITWIDTH;
		tmp = tmp / dst_w;

		DE_MUX_GSU1->HSTEP_REG = tmp << GSU_PHASE_FRAC_REG_SHIFT;

		// calculate fractional vstep
		vstep = src_h << GSU_PHASE_FRAC_BITWIDTH;
		vstep = vstep / dst_h;

		DE_MUX_GSU1->VSTEP_REG = vstep << GSU_PHASE_FRAC_REG_SHIFT;

		// calculate hphase (its always zero for our purpose)
		tmp = (0 & 0xFFFFFFFF) >> (32 - GSU_PHASE_FRAC_BITWIDTH);
		DE_MUX_GSU1->HPHASE_REG = tmp << GSU_PHASE_FRAC_REG_SHIFT;

		// calculate vphase (its always zero for our purpose)
		tmp = (0 & 0xFFFFFFFF) >> (32 - GSU_PHASE_FRAC_BITWIDTH);
		DE_MUX_GSU1->VPHASE0_REG = tmp << GSU_PHASE_FRAC_REG_SHIFT;

		uint32_t pt_coef = 0;
		uint32_t scale_ratio, int_part, float_part, fir_coef_ofst;
		scale_ratio = vstep >> (GSU_PHASE_FRAC_BITWIDTH - 3);
		int_part = scale_ratio >> 3;
		float_part = scale_ratio & 0x7;
		/* filter group by scale: 1 (<= 1x), 1..8 (1x..2x), 9..12 (2x..3x), 13 (3x), 14 (4x), 15 (>= 5x) */
		fir_coef_ofst = (int_part == 0) ? 1 :
				(int_part == 1) ? 1 + float_part :
				(int_part == 2) ? 9 + (float_part >> 1) :
				(int_part == 3) ? 13 :
				(int_part == 4) ? 14 : 15;

		pt_coef = fir_coef_ofst * GSU_PHASE_NUM;

		// copy fir table
		for (size_t i = 0; i < GSU_PHASE_NUM; i++) {
			DE_MUX_GSU1->HCOEF_REG[i] = lanczos2_coef[pt_coef + i];
		}
		DE_MUX_GSU1->CTRL_REG = 1 | 0x10;
#endif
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
	uint8_t idx = layers.layer[0].fb_idx;

	return layers.layer[0].fb[idx];
}

int de_layer_swap_done(void)
{
	if (layers.layer[0].fb_dbl == 0)
		return 1;

	uint32_t sp;

	//!portENTER_CRITICAL();
	sp = layers.layer[0].swap_pending == 0;
	//!portEXIT_CRITICAL();

	return sp;
}

void de_layer_swap(void)
{
	//!portENTER_CRITICAL();
	layers.layer[0].swap_pending = 1;
	//!portEXIT_CRITICAL();
}

void de_layer_register_semaphore() //! SemaphoreHandle_t s)
{
	//layers.layer[0].semaphore = s;
}

void de_int_vblank(void)
{
	uint32_t changed = 0;

	for (uint32_t i = 0; i < ARRAY_SIZE(layers.layer); i++) {
		if (layers.layer[i].fb_dbl == 0) continue;

		if (layers.layer[i].swap_pending) {
			uint8_t idx = layers.layer[i].fb_idx;

			DE_MUX_OVL_UI1->LAYER[i].TOP_LADD = (uint32_t)(uintptr_t)layers.layer[0].fb[idx];

			idx = !idx;

			layers.layer[i].fb_idx = idx;
			layers.layer[i].swap_pending = 0;
			changed = 1;
		}

/*		if (layers.layer[i].semaphore != NULL) {
			BaseType_t xHigherPriorityTaskWoken;
			xSemaphoreGiveFromISR(layers.layer[i].semaphore, &xHigherPriorityTaskWoken);
		} */
	}

	if (changed) {
		de_commit();
	}
}
