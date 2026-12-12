// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: g2d.c
 * Author: ylyamin
 * G2D: rotate / flip engine (interrupt on finish),
 * mixer: fill, blit with scaling (Lanczos-2), alpha blend (polling, ARGB8888).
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
#define VS_COEFS        32              /* phases */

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

/* rotate framebuffer */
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

/*
 * VSU horizontal FIR: Lanczos-2, 4 taps (x-1, x, x+1, x+2), 32 phases, taps sum 64.
 * 16 groups by downscale ratio s: kernel L(x / s), L(x) = sinc(x) * sinc(x / 2).
 * One byte per tap, x-1 in bits 7..0. Same filter as the DE scaler (de.c).
 */
static const uint32_t lanczos2_coef32[16 * VS_COEFS] = {
	0x00004000, 0x000140ff, 0x00033ffe, 0x00053efd, 0x00063efc, 0x00083cfc, 0xff0a3cfb, 0xff0d39fb,
	0xff0f37fb, 0xff1135fb, 0xfe1433fb, 0xfe1631fb, 0xfe192efb, 0xfd1c2cfb, 0xfd1f29fb, 0xfc2127fc,
	0xfc2424fc, 0xfc2721fc, 0xfb291ffd, 0xfb2c1cfd, 0xfb2e19fe, 0xfb3116fe, 0xfb3314fe, 0xfb3511ff,
	0xfb370fff, 0xfb390dff, 0xfb3c0aff, 0xfc3c0800, 0xfc3e0600, 0xfd3e0500, 0xfe3f0300, 0xff400100,
	0x00004000, 0x000140ff, 0x00033ffe, 0x00053efd, 0x00063efc, 0x00083cfc, 0xff0a3cfb, 0xff0d39fb,
	0xff0f37fb, 0xff1135fb, 0xfe1433fb, 0xfe1631fb, 0xfe192efb, 0xfd1c2cfb, 0xfd1f29fb, 0xfc2127fc,
	0xfc2424fc, 0xfc2721fc, 0xfb291ffd, 0xfb2c1cfd, 0xfb2e19fe, 0xfb3116fe, 0xfb3314fe, 0xfb3511ff,
	0xfb370fff, 0xfb390dff, 0xfb3c0aff, 0xfc3c0800, 0xfc3e0600, 0xfd3e0500, 0xfe3f0300, 0xff400100,
	0xff053705, 0xff063803, 0xff083702, 0xff0a3601, 0xfe0b3700, 0xfe0d36ff, 0xfe0f35fe, 0xfd1134fe,
	0xfd1333fd, 0xfd1532fc, 0xfc1830fc, 0xfc1a2efc, 0xfc1c2dfb, 0xfc1e2bfb, 0xfb2129fb, 0xfb2327fb,
	0xfb2525fb, 0xfb2723fb, 0xfb2921fb, 0xfb2b1efc, 0xfb2d1cfc, 0xfc2e1afc, 0xfc3018fc, 0xfc3215fd,
	0xfd3313fd, 0xfe3411fd, 0xfe350ffe, 0xff360dfe, 0x00370bfe, 0x01360aff, 0x023708ff, 0x033806ff,
	0xfe093009, 0xfe0a3107, 0xfd0c3106, 0xfd0d3105, 0xfd0f3004, 0xfd103003, 0xfc123002, 0xfc142f01,
	0xfc162e00, 0xfc182dff, 0xfc192cff, 0xfc1b2bfe, 0xfc1d2afd, 0xfc1f28fd, 0xfc2126fd, 0xfc2226fc,
	0xfc2424fc, 0xfc2622fc, 0xfd2621fc, 0xfd281ffc, 0xfd2a1dfc, 0xfe2b1bfc, 0xff2c19fc, 0xff2d18fc,
	0x002e16fc, 0x012f14fc, 0x023012fc, 0x033010fd, 0x04300ffd, 0x05310dfd, 0x06310cfd, 0x07310afe,
	0xfd0c2b0c, 0xfd0d2c0a, 0xfd0e2c09, 0xfc102c08, 0xfc112c07, 0xfc122c06, 0xfc142b05, 0xfc152b04,
	0xfc172a03, 0xfc182a02, 0xfc1a2901, 0xfc1b2801, 0xfd1d2600, 0xfd1e26ff, 0xfd2024ff, 0xfd2124fe,
	0xfe2222fe, 0xfe2421fd, 0xff2420fd, 0xff261efd, 0x00261dfd, 0x01281bfc, 0x01291afc, 0x022a18fc,
	0x032a17fc, 0x042b15fc, 0x052b14fc, 0x062c12fc, 0x072c11fc, 0x082c10fc, 0x092c0efd, 0x0a2c0dfd,
	0xfd0e270e, 0xfd0f270d, 0xfd10270c, 0xfd11280a, 0xfd122809, 0xfd142708, 0xfd152608, 0xfd162607,
	0xfd172606, 0xfd182605, 0xfe192504, 0xfe1b2403, 0xfe1c2303, 0xff1d2202, 0xff1e2201, 0xff1f2101,
	0x00202000, 0x01211fff, 0x01221eff, 0x02221dff, 0x03231cfe, 0x03241bfe, 0x042519fe, 0x052618fd,
	0x062617fd, 0x072616fd, 0x082615fd, 0x082714fd, 0x092812fd, 0x0a2811fd, 0x0c2710fd, 0x0d270ffd,
	0xfd0f250f, 0xfd10250e, 0xfd11250d, 0xfd12250c, 0xfd13250b, 0xfe14240a, 0xfe152409, 0xfe162309,
	0xfe172308, 0xff182207, 0xff192206, 0x001a2105, 0x001b2005, 0x001b2104, 0x011c2003, 0x011d1f03,
	0x021e1e02, 0x031f1d01, 0x03201c01, 0x04211b00, 0x05201b00, 0x05211a00, 0x062219ff, 0x072218ff,
	0x082317fe, 0x092316fe, 0x092415fe, 0x0a2414fe, 0x0b2513fd, 0x0c2512fd, 0x0d2511fd, 0x0e2510fd,
	0xfe102210, 0xfe11220f, 0xfe12220e, 0xfe13220d, 0xff13210d, 0xff14210c, 0xff15210b, 0x0016200a,
	0x00162109, 0x00172009, 0x01181f08, 0x01191f07, 0x02191f06, 0x021a1e06, 0x031b1d05, 0x031b1e04,
	0x041c1c04, 0x041e1b03, 0x051d1b03, 0x061e1a02, 0x061f1902, 0x071f1901, 0x081f1801, 0x09201700,
	0x09211600, 0x0a201600, 0x0b2115ff, 0x0c2114ff, 0x0d2113ff, 0x0d2213fe, 0x0e2212fe, 0x0f2211fe,
	0xff111f11, 0xff112010, 0xff12200f, 0x00131f0e, 0x00131f0e, 0x00141f0d, 0x01151e0c, 0x01151f0b,
	0x01161e0b, 0x02171d0a, 0x02171e09, 0x03181c09, 0x03181d08, 0x04191c07, 0x04191c07, 0x051a1b06,
	0x051b1b05, 0x061b1a05, 0x071c1904, 0x071c1904, 0x081d1803, 0x091c1803, 0x091e1702, 0x0a1d1702,
	0x0b1e1601, 0x0b1f1501, 0x0c1e1501, 0x0d1f1400, 0x0e1f1300, 0x0e1f1300, 0x0f2012ff, 0x102011ff,
	0x00111e11, 0x00121e10, 0x01121d10, 0x01131d0f, 0x01131e0e, 0x02141c0e, 0x02141d0d, 0x02151d0c,
	0x03151c0c, 0x03161c0b, 0x04161c0a, 0x04171b0a, 0x05171b09, 0x05181b08, 0x06181a08, 0x06191a07,
	0x07191907, 0x071a1906, 0x081a1806, 0x081b1805, 0x091b1705, 0x0a1b1704, 0x0a1c1604, 0x0b1c1603,
	0x0c1c1503, 0x0c1d1502, 0x0d1d1402, 0x0e1c1402, 0x0e1e1301, 0x0f1d1301, 0x101d1201, 0x101e1200,
	0x02111c11, 0x03121a11, 0x03121b10, 0x03131a10, 0x04131a0f, 0x04131a0f, 0x04141a0e, 0x05141a0d,
	0x0515190d, 0x0615190c, 0x0615190c, 0x0716180b, 0x0716180b, 0x0716190a, 0x0817170a, 0x08171809,
	0x09171709, 0x09181708, 0x0a171708, 0x0a191607, 0x0b181607, 0x0b181607, 0x0c191506, 0x0c191506,
	0x0d191505, 0x0d1a1405, 0x0e1a1404, 0x0f1a1304, 0x0f1a1304, 0x101a1303, 0x101b1203, 0x111a1203,
	0x04111a11, 0x05121811, 0x05121811, 0x05121910, 0x06131710, 0x0613180f, 0x0613180f, 0x0713180e,
	0x0714170e, 0x0714180d, 0x0814170d, 0x0815170c, 0x0915160c, 0x0915170b, 0x0915170b, 0x0a16150b,
	0x0a16160a, 0x0b15160a, 0x0b171509, 0x0b171509, 0x0c161509, 0x0c171508, 0x0d171408, 0x0d181407,
	0x0e171407, 0x0e181307, 0x0f181306, 0x0f181306, 0x10171306, 0x10191205, 0x11181205, 0x11181205,
	0x06111811, 0x06121711, 0x07121611, 0x07121710, 0x07121710, 0x0813160f, 0x0813160f, 0x0813160f,
	0x0913160e, 0x0913160e, 0x0914160d, 0x0a14150d, 0x0a14150d, 0x0a14160c, 0x0b14150c, 0x0b15140c,
	0x0b15150b, 0x0c14150b, 0x0c15140b, 0x0c16140a, 0x0d15140a, 0x0d15140a, 0x0d161409, 0x0e161309,
	0x0e161309, 0x0f161308, 0x0f161308, 0x0f161308, 0x10171207, 0x10171207, 0x11161207, 0x11171206,
	0x07111711, 0x08111611, 0x08121511, 0x08121610, 0x09121510, 0x09121510, 0x0912160f, 0x0913150f,
	0x0a13140f, 0x0a13150e, 0x0a13150e, 0x0b13140e, 0x0b13150d, 0x0b13150d, 0x0b14140d, 0x0c14140c,
	0x0c14140c, 0x0c14140c, 0x0d14140b, 0x0d15130b, 0x0d15130b, 0x0e14130b, 0x0e15130a, 0x0e15130a,
	0x0f14130a, 0x0f151309, 0x0f161209, 0x10151209, 0x10151209, 0x10161208, 0x11151208, 0x11161108,
	0x0b111311, 0x0b111311, 0x0b111410, 0x0c111310, 0x0c111310, 0x0c111310, 0x0c111310, 0x0c111310,
	0x0c12130f, 0x0d12120f, 0x0d12120f, 0x0d12120f, 0x0d12120f, 0x0d12130e, 0x0d12130e, 0x0e12120e,
	0x0e12120e, 0x0e12120e, 0x0e13120d, 0x0e13120d, 0x0f12120d, 0x0f12120d, 0x0f12120d, 0x0f12120d,
	0x0f13120c, 0x1013110c, 0x1013110c, 0x1013110c, 0x1013110c, 0x1013110c, 0x1014110b, 0x1113110b,
	0x0d111111, 0x0d111210, 0x0d111210, 0x0d111210, 0x0d111210, 0x0d111210, 0x0d111210, 0x0e111110,
	0x0e111110, 0x0e11120f, 0x0e11120f, 0x0e11120f, 0x0e11120f, 0x0e11120f, 0x0e11120f, 0x0f11110f,
	0x0f11110f, 0x0f11110f, 0x0f12110e, 0x0f12110e, 0x0f12110e, 0x0f12110e, 0x0f12110e, 0x0f12110e,
	0x1011110e, 0x1011110e, 0x1012110d, 0x1012110d, 0x1012110d, 0x1012110d, 0x1012110d, 0x1012110d,
};

/* Horizontal: Lanczos-2 group by scale, as de_scaler_set():
 * 1 (<= 1x), 1..8 (1x..2x), 9..12 (2x..3x), 13 (3x), 14 (4x), 15 (>= 5x) */
static void vsu_coef_lanczos(volatile uint32_t *c, uint32_t step)
{
	uint32_t ratio = step >> (VS_FRAC_BITS - 3);   /* scale * 8 */
	uint32_t int_part = ratio >> 3;
	uint32_t frac = ratio & 7;
	uint32_t group = (int_part == 0) ? 1 :
	                 (int_part == 1) ? 1 + frac :
	                 (int_part == 2) ? 9 + (frac >> 1) :
	                 (int_part == 3) ? 13 :
	                 (int_part == 4) ? 14 : 15;

	for (int i = 0; i < 2 * VS_COEFS; i++)
		c[i] = (i < VS_COEFS) ? lanczos2_coef32[group * VS_COEFS + i] : 0;
}

/* Vertical: linear, phase i weights (64 - 2i, 2i), as the Allwinner driver */
static void vsu_coef_linear(volatile uint32_t *c)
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
	vsu_coef_lanczos(G2D_VSU->VS_Y_HCOEF, hstep);
	vsu_coef_linear(G2D_VSU->VS_Y_VCOEF);
	vsu_coef_lanczos(G2D_VSU->VS_C_HCOEF, hstep);
	G2D_VSU->VS_CTRL &= ~VS_COEF_WR;
}

/* fill framebuffer */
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

/* copy and scale framebuffer */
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

/* Framebuffers Alpha blending, bg (pipe 0) and fg (pipe 1) read, result written to dst by WB */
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
