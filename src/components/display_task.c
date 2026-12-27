#include <platform.h>
#include <log.h>
#include <gr.h>
#include <de.h>
#include <g2d.h>
#include <lcd.h>
#include <ccu.h>
#include <mipi_dsi.h>
#include <stdlib.h>
#include <display_task.h>

/* Sources set by display_set_framebuffer(), landscape before rotation,
 * changedN: new content to show */
static void *input_framebuffer0;    /* console (scroll position) */
static void *input_framebuffer1;    /* statusbar */
static void *input_framebuffer2;    /* doom */
static int changed0, changed1;

/* Double buffered: G2D draws into the back buffer, DE shows the other one */
uint8_t *framebuffer0[2];   /* main (console) */
uint8_t *framebuffer1[2];   /* statusbar */
uint8_t *framebuffer2[2];   /* doom */
uint8_t *framebuffer3[2];   /* renderer */
static int back0 = 1, back1 = 1, back2 = 1, back3 = 1;   /* back buffer index */

/* Background picture under framebuffer0/1 (e.g. wallpaper), landscape at
 * framebuffer0 source size, NULL = none; compose buffers: source over background */
static void *background;
static void *comp_fb0, *comp_fb1;

static void *layer_compose(const struct g2d_rot_t *cfg, void *src, void **comp);
static void layer_rotate(struct g2d_rot_t cfg, void *src, void *dst);
static void framebuffer0_draw(void *dst);
static void framebuffer1_draw(void *dst);

static struct g2d_rot_t g2d_rot_config_framebuffer0;
static struct g2d_rot_t g2d_rot_config_framebuffer1;
static struct g2d_rot_t g2d_rot_config_framebuffer2;
static struct g2d_rot_t g2d_rot_config_framebuffer3;

/* framebuffer0: panel size; framebuffer1: FRAMEBUFFER1_W x panel height;
 * framebuffer2: fixed, scaled up by DE; framebuffer3: left of the status
 * bar, FRAMEBUFFER3_H long (centered), not scaled */
#define FRAMEBUFFER1_W  20       /* status bar width (rotated) */
#define FRAMEBUFFER2_W  200      /* Doom 320x200 rotated */
#define FRAMEBUFFER2_H  320
#define FRAMEBUFFER3_H  1000     /* renderer length (rotated), at most the panel's */

/* framebuffer3 rotated size: width left of the status bar x length */
static uint32_t layer3_w(void) { return LCD_get_param().lcd_scale_w - FRAMEBUFFER1_W; }
static uint32_t layer3_h(void) { return MIN((uint32_t)FRAMEBUFFER3_H, LCD_get_param().lcd_scale_h); }

#define BG_COLOR_1 0xff00004f
#define BG_COLOR_2 0xff004f00
#define LINE_COLOR_1 0xff4f4f4f

/* Buffers, DE blender and layers, G2D rotation of framebuffer0..3
 * (console, status bar, Doom, renderer) */
void display_configure(void)
{
	timing_t timing = LCD_get_param();

	/* framebuffer2 (Doom) scaled to the width left of framebuffer1 (status bar,
	 * right edge = top when the device is held), status bar stays visible */
	uint32_t free_w = timing.lcd_scale_w - FRAMEBUFFER1_W; //450
	uint32_t scaled2_w = free_w;
	uint32_t scaled2_h = free_w * FRAMEBUFFER2_H / FRAMEBUFFER2_W; //720

	/* landscape panel (Sipeed 480x272): fit height instead of width */
	if (scaled2_h > timing.lcd_scale_h) {
		scaled2_h = timing.lcd_scale_h;
		scaled2_w = timing.lcd_scale_h * FRAMEBUFFER2_W / FRAMEBUFFER2_H;
	}

	struct blender_t blender = {
		.lcd_w = timing.lcd_w, //600
		.lcd_h = timing.lcd_h, //1280
		.lcd_offset_w = (timing.lcd_w - timing.lcd_scale_w)/2, //60
		.lcd_offset_h = (timing.lcd_h - timing.lcd_scale_h)/2, //0
		.pipe = {
			{ //main screen
				.pipe_enable = 1,
				.pipe_w = timing.lcd_scale_w, //480
				.pipe_h = timing.lcd_scale_h, //1280
				.pipe_offset_w = 0,
				.pipe_offset_h = 0,
			},
			{ //doom screen
				.pipe_enable = 0,
				.pipe_w = scaled2_w, //450
				.pipe_h = scaled2_h, //720
				.pipe_offset_w = (free_w - scaled2_w) / 2, //0
				.pipe_offset_h = (timing.lcd_scale_h - scaled2_h) / 2, //280
			},
		},
	};

    for (int i = 0; i < 2; i++) {
        framebuffer0[i] = aligned_alloc(16, timing.lcd_scale_w * timing.lcd_scale_h * 4);
        framebuffer1[i] = aligned_alloc(16, timing.lcd_scale_h * FRAMEBUFFER1_W * 4);
        framebuffer2[i] = aligned_alloc(16, FRAMEBUFFER2_W * FRAMEBUFFER2_H * 4);
        framebuffer3[i] = aligned_alloc(16, layer3_w() * layer3_h() * 4);
    }

	struct layer_t layers = {
		.layer = {
			{ //main screen
				.fb = framebuffer0[0],
				.w = timing.lcd_scale_w,
				.h = timing.lcd_scale_h,
				.offset_w = 0,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},
			{ //statusbar screen
				.fb = framebuffer1[0],
				.w = FRAMEBUFFER1_W,
				.h = timing.lcd_scale_h,
				.offset_w = timing.lcd_scale_w - FRAMEBUFFER1_W,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},
			{ //doom screen
				.fb = framebuffer2[0],
				.w = FRAMEBUFFER2_W,
				.h = FRAMEBUFFER2_H,
				.offset_w = 0,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},
			{ //renderer screen
				.fb = framebuffer3[0],
				.w = layer3_w(), //460
				.h = layer3_h(), //1000
				.offset_w = 0,
				.offset_h = (timing.lcd_scale_h - layer3_h()) / 2, //140
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},
		}
	};

 	de_config(layers,blender);

    g2d_rot_config_framebuffer0.dst_fb = framebuffer0[0];
    g2d_rot_config_framebuffer0.src_w = timing.lcd_scale_h;//1280
    g2d_rot_config_framebuffer0.src_h = timing.lcd_scale_w;//480
    g2d_rot_config_framebuffer0.dst_w = timing.lcd_scale_w;//480
    g2d_rot_config_framebuffer0.dst_h = timing.lcd_scale_h;//1280
	g2d_rot_config_framebuffer0.rot_angle = CW_90;
    g2d_rot_config_framebuffer0.fmt = LAY_FBFMT_ARGB_8888;

    g2d_rot_config_framebuffer1.dst_fb = framebuffer1[0];
    g2d_rot_config_framebuffer1.src_w = timing.lcd_scale_h;//1280
    g2d_rot_config_framebuffer1.src_h = FRAMEBUFFER1_W;
    g2d_rot_config_framebuffer1.dst_w = FRAMEBUFFER1_W;
    g2d_rot_config_framebuffer1.dst_h = timing.lcd_scale_h;//1280
	g2d_rot_config_framebuffer1.rot_angle = CW_90;
    g2d_rot_config_framebuffer1.fmt = LAY_FBFMT_ARGB_8888;

    g2d_rot_config_framebuffer2.dst_fb = framebuffer2[0];
    g2d_rot_config_framebuffer2.src_w = FRAMEBUFFER2_H;
    g2d_rot_config_framebuffer2.src_h = FRAMEBUFFER2_W;
    g2d_rot_config_framebuffer2.dst_w = FRAMEBUFFER2_W;
    g2d_rot_config_framebuffer2.dst_h = FRAMEBUFFER2_H;
    g2d_rot_config_framebuffer2.rot_angle = CW_90;
    g2d_rot_config_framebuffer2.fmt = LAY_FBFMT_ARGB_8888;

    g2d_rot_config_framebuffer3.dst_fb = framebuffer3[0];
    g2d_rot_config_framebuffer3.src_w = layer3_h();//1000
    g2d_rot_config_framebuffer3.src_h = layer3_w();//460
    g2d_rot_config_framebuffer3.dst_w = layer3_w();//460
    g2d_rot_config_framebuffer3.dst_h = layer3_h();//1000
    g2d_rot_config_framebuffer3.rot_angle = CW_90;
    g2d_rot_config_framebuffer3.fmt = LAY_FBFMT_ARGB_8888;
}

/* Source buffers (landscape, before rotation), NULL: keep. Non-NULL also means
 * new content: framebuffer0/1 redrawn by display_exec(), framebuffer2 by
 * display_force_frame(). E.g. console passes its scroll position after printing */
void display_set_framebuffer(void *fb0, void *fb1, void *fb2)
{
	if (fb0) {
		input_framebuffer0 = fb0;
		changed0 = 1;
	}
	if (fb1) {
		input_framebuffer1 = fb1;
		changed1 = 1;
	}
	if (fb2)
		input_framebuffer2 = fb2;
}

/* Background picture under framebuffer0/1: landscape, framebuffer0 source size
 * (= console), NULL: none. Any time, also before display_init() */
void display_set_background(void *fb)
{
	background = fb;
	changed0 = changed1 = 1;    /* redraw over the new background */
}

void display_init(void)
{
	LOG_D("display_init");
	timing_t timing = LCD_get_param();

	display_configure();

	display_test_static();

	//1 pins, backlight stays off until there is a picture
	LCD_gpio_init();

	//2 mixer has to run before TCON starts to pull pixels
	de_init();

	//3
	tcon_lcd_init(timing);

	//4
	tcon_lcd_enable();

	//5 panel power, reset and init commands, start of video stream
	LCD_panel_init();

	/* first picture of the sources set so far, before backlight on; sources set
	 * later are drawn by display_exec() */
	if (input_framebuffer0) {
		framebuffer0_draw(framebuffer0[0]);
		changed0 = 0;
	}
	if (input_framebuffer1) {
		framebuffer1_draw(framebuffer1[0]);
		changed1 = 0;
	}
	de_layer_set();

	//6
	LCD_bl_open();
}

/* Source (cfg size, landscape) over the top cfg->src_h rows of the background
 * into *comp, one G2D pass. Returns the buffer to rotate: *comp, or src if no
 * background or failed. Status bar is rotated to the right screen edge = top
 * rows of the background. */
static void *layer_compose(const struct g2d_rot_t *cfg, void *src, void **comp)
{
	if (!background)
		return src;

	/* compose buffer on first use: display is configured by then */
	if (!*comp && !(*comp = aligned_alloc(64, cfg->src_w * cfg->src_h * 4))) {
		LOG_E("display: no memory for background");
		background = NULL;
		return src;
	}

	struct g2d_rect_t bg = { background, cfg->src_w, 0, 0, cfg->src_w, cfg->src_h };
	struct g2d_rect_t fg = { src, cfg->src_w, 0, 0, cfg->src_w, cfg->src_h };
	struct g2d_rect_t d  = { *comp, cfg->src_w, 0, 0, cfg->src_w, cfg->src_h };

	return g2d_blend(&d, &bg, &fg, 0xFF) ? src : *comp;
}

/* Source (cfg size, landscape) rotated into dst */
static void layer_rotate(struct g2d_rot_t cfg, void *src, void *dst)
{
	cfg.src_fb = src;
	cfg.dst_fb = dst;
	g2d_rotate(&cfg);
	g2d_wait();
}

/* Source of framebuffer0/1 over the background, rotated into dst */
static void framebuffer0_draw(void *dst)
{
	void *src = layer_compose(&g2d_rot_config_framebuffer0, input_framebuffer0, &comp_fb0);

	layer_rotate(g2d_rot_config_framebuffer0, src, dst);
}

static void framebuffer1_draw(void *dst)
{
	void *src = layer_compose(&g2d_rot_config_framebuffer1, input_framebuffer1, &comp_fb1);

	layer_rotate(g2d_rot_config_framebuffer1, src, dst);
}

void display_exec(void)
{
#if 0
	display_test_dynamic();
#endif
	void *fb0 = NULL, *fb1 = NULL;

	/* nothing new, or last flip not done yet (old buffers may still be on screen) */
	if ((!changed0 && !changed1) || de_commit_busy())
		return;

	if (changed0) {
		changed0 = 0;
		fb0 = framebuffer0[back0];
		framebuffer0_draw(fb0);
		back0 = !back0;
	}

	if (changed1) {
		changed1 = 0;
		fb1 = framebuffer1[back1];
		framebuffer1_draw(fb1);
		back1 = !back1;
	}

	de_layer_addr(fb0, fb1, NULL, NULL);
	de_commit();
}

/* Doom layer frame to its back buffer, shown at next vsync. Forced: waits for
 * the last flip instead of skipping like display_exec(), no frame lost */
void display_force_frame(void)
{
	if (de_commit_wait())
		LOG_E("de: commit timeout");

	g2d_rot_config_framebuffer2.src_fb = input_framebuffer2;
	g2d_rot_config_framebuffer2.dst_fb = framebuffer2[back2];
	g2d_rotate(&g2d_rot_config_framebuffer2);
	g2d_wait();

	de_layer_addr(NULL, NULL, framebuffer2[back2], NULL);
	de_commit();
	back2 = !back2;
}

/* Renderer layer source size (landscape, before rotation), e.g. DevTerm 1000x460 */
void display_layer3_size(uint32_t *w, uint32_t *h)
{
	*w = layer3_h();    /* landscape: rotated length is the width */
	*h = layer3_w();
}

/* Renderer frame (src: display_layer3_size) to its back buffer, layer on,
 * shown at next vsync */
void display_layer3_frame(void *src)
{
	if (de_commit_wait())
		LOG_E("de: commit timeout");

	g2d_rot_config_framebuffer3.src_fb = src;
	g2d_rot_config_framebuffer3.dst_fb = framebuffer3[back3];
	g2d_rotate(&g2d_rot_config_framebuffer3);
	g2d_wait();

	de_layer_addr(NULL, NULL, NULL, framebuffer3[back3]);
	de_layer3_show(1);
	de_commit();
	back3 = !back3;
}

/* Renderer layer off, console visible again */
void display_layer3_off(void)
{
	if (de_commit_wait())
		LOG_E("de: commit timeout");
	de_layer3_show(0);
	de_commit();
}

/* Whole w x h buffer to one colour by G2D */
static void display_fill(void *fb, uint32_t w, uint32_t h, uint32_t argb)
{
	struct g2d_rect_t r = { fb, w, 0, 0, w, h };

	if (g2d_fill(&r, argb))
		LOG_E("display: fill failed");
}

/* Test: patterns in the first buffers of all layers, before the first picture */
void display_test_static(void)
{
	timing_t timing = LCD_get_param();
	uint32_t w, h;

//debug lines in framebuffer0 for pipe 0
	h = timing.lcd_scale_h;  //1280
 	w = timing.lcd_scale_w;  //480
	display_fill(framebuffer0[0], w, h, 0xFFFFFFFF);
	gr_draw_hline_xyw(framebuffer0[0], w, h, /*x*/ 10,		/*y*/ 10,		/*ww*/ w - 20, LINE_COLOR_1);
	gr_draw_hline_xyw(framebuffer0[0], w, h, /*x*/ 10,		/*y*/ h - 10,	/*ww*/ w - 20, LINE_COLOR_1);
	gr_draw_vline_xyh(framebuffer0[0], w, h, /*x*/ 10,		/*y*/ 10,		/*hh*/ h - 20, LINE_COLOR_1);
	gr_draw_vline_xyh(framebuffer0[0], w, h, /*x*/ w - 10,  /*y*/ 10,		/*hh*/ h - 20, LINE_COLOR_1);
 	gr_draw_line(framebuffer0[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
	gr_draw_line(framebuffer0[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1);

//debug lines in framebuffer1 for pipe 0
	h = timing.lcd_scale_h;  //1280
 	w = FRAMEBUFFER1_W;
	display_fill(framebuffer1[0], w, h, 0xFFFFFF00);

//debug lines in framebuffer2 for pipe 1
	w = FRAMEBUFFER2_W;
 	h = FRAMEBUFFER2_H;

	display_fill(framebuffer2[0], w, h, 0xFF00FF00);
 	gr_draw_line(framebuffer2[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
	gr_draw_line(framebuffer2[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1);
}

uint32_t line_x = 0;
uint32_t line_y = 0;
unsigned long ms;

/* Test: moving lines in the console buffer, call from display_exec() */
void display_test_dynamic(void)
{
	//debug lines in framebuffer for pipe 0
 	uint32_t h = de_layer_get_h();
	uint32_t w = de_layer_get_w();

    if (get_time_ms() > ms + 5)
	{
		ms = get_time_ms();

		gr_draw_line(framebuffer0[0], w, h, line_x, 0, line_x, h-1, 0xFFFFFFFF);	// clean previous
		gr_draw_line(framebuffer0[0], w, h, 0, line_y, w-1, line_y, 0xFFFFFFFF);	// clean previous

		gr_draw_line(framebuffer0[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
		gr_draw_line(framebuffer0[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1);

		line_x += w / 20;
		line_y += h / 20;

		gr_draw_line(framebuffer0[0], w, h, line_x, 0, line_x, h-1, LINE_COLOR_1);	// draw new
		gr_draw_line(framebuffer0[0], w, h, 0, line_y, w-1, line_y, LINE_COLOR_1);	// draw new

		if (line_x > w) line_x = 0; 									//reset in the end
		if (line_y > h) line_y = 0; 									//reset in the end
	}
}
