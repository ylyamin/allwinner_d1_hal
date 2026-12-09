#include <platform.h>
#include <log.h>
#include <gr.h>
#include <de.h>
#include <g2d.h>
#include <lcd.h>
#include <ccu.h>
#include <mipi_dsi.h>
#include <tlsf.h>
#include <console_task.h>
#include <display_task.h>
#ifdef CONFIG_USE_WALLPAPER
#include <wallpaper.h>
#endif

extern tlsf_t mem_pool;
extern uint8_t *console_framebuffer;
extern uint8_t *gui_framebuffer;
#ifdef CONFIG_USE_DOOM
extern uint32_t *doom_framebuffer;
#endif
/* Double buffered: G2D draws into the back buffer, DE shows the other one */
uint8_t *framebuffer0[2];   /* main (console) */
uint8_t *framebuffer1[2];   /* gui (status bar) */
uint8_t *framebuffer2[2];   /* doom */
static int back0 = 1, back1 = 1, doom_back = 1;

/* Wallpaper (CONFIG_USE_WALLPAPER), landscape before rotation: scaled picture
 * (console size) and compose buffers; NULL = off. Status bar is rotated to the
 * right screen edge = top rows of the wallpaper. */
static uint8_t *wall_fb, *comp_fb, *comp_gui_fb;

static void layer_rotate(struct g2d_rot_t cfg, void *comp, void *dst);

struct g2d_rot_t g2d_rot_config_console;
struct g2d_rot_t g2d_rot_config_gui;
struct g2d_rot_t g2d_rot_config_doom;

#define DOOM_W 200      /* Doom 320x200 rotated */
#define DOOM_H 320
#define GUI_W  20       /* status bar width (rotated) */

#define BG_COLOR_1 0xff00004f
#define BG_COLOR_2 0xff004f00
#define LINE_COLOR_1 0xff4f4f4f

/* Buffers, DE blender and layers, G2D rotation of console, Doom, status bar */
void display_task_configure(void)
{
	timing_t timing = LCD_get_param();

	uint32_t scaled_doom_w = timing.lcd_scale_w; //480
	uint32_t scaled_doom_h = timing.lcd_scale_w * DOOM_H / DOOM_W; //768

	/* landscape panel (Sipeed 480x272): fit height instead of width */
	if (scaled_doom_h > timing.lcd_scale_h) {
		scaled_doom_h = timing.lcd_scale_h;
		scaled_doom_w = timing.lcd_scale_h * DOOM_W / DOOM_H;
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
				.pipe_w = scaled_doom_w, //480
				.pipe_h = scaled_doom_h, //768
				.pipe_offset_w = (timing.lcd_scale_w - scaled_doom_w) / 2, //0
				.pipe_offset_h = (timing.lcd_scale_h - scaled_doom_h) / 2, //256
			},
		},
	};

    for (int i = 0; i < 2; i++) {
        framebuffer0[i] = tlsf_memalign(mem_pool, 16, timing.lcd_scale_w * timing.lcd_scale_h * 4);
        framebuffer1[i] = tlsf_memalign(mem_pool, 16, timing.lcd_scale_h * GUI_W * 4);
        framebuffer2[i] = tlsf_memalign(mem_pool, 16, DOOM_W * DOOM_H * 4);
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
			{ //gui screen
				.fb = framebuffer1[0],
				.w = GUI_W,
				.h = timing.lcd_scale_h,
				.offset_w = timing.lcd_scale_w - GUI_W,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},
			{ //doom screen
				.fb = framebuffer2[0],
				.w = DOOM_W,
				.h = DOOM_H,
				.offset_w = 0,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},
		}
	};

 	de_config(layers,blender);

    g2d_rot_config_console.src_fb = console_framebuffer; //framebuffer;
    g2d_rot_config_console.dst_fb = framebuffer0[0];
    g2d_rot_config_console.src_w = timing.lcd_scale_h;//1280
    g2d_rot_config_console.src_h = timing.lcd_scale_w;//480
    g2d_rot_config_console.dst_w = timing.lcd_scale_w;//480
    g2d_rot_config_console.dst_h = timing.lcd_scale_h;//1280
	g2d_rot_config_console.rot_angle = CW_90;
    g2d_rot_config_console.fmt = LAY_FBFMT_ARGB_8888;

    g2d_rot_config_gui.src_fb = gui_framebuffer;
    g2d_rot_config_gui.dst_fb = framebuffer1[0];
    g2d_rot_config_gui.src_w = timing.lcd_scale_h;//1280
    g2d_rot_config_gui.src_h = GUI_W;
    g2d_rot_config_gui.dst_w = GUI_W;
    g2d_rot_config_gui.dst_h = timing.lcd_scale_h;//1280
	g2d_rot_config_gui.rot_angle = CW_90;
    g2d_rot_config_gui.fmt = LAY_FBFMT_ARGB_8888;

#ifdef CONFIG_USE_DOOM
    g2d_rot_config_doom.src_fb = doom_framebuffer;
#endif
    g2d_rot_config_doom.dst_fb = framebuffer2[0];
    g2d_rot_config_doom.src_w = DOOM_H;
    g2d_rot_config_doom.src_h = DOOM_W;
    g2d_rot_config_doom.dst_w = DOOM_W;
    g2d_rot_config_doom.dst_h = DOOM_H;
    g2d_rot_config_doom.rot_angle = CW_90;
    g2d_rot_config_doom.fmt = LAY_FBFMT_ARGB_8888;
}

void display_task_init(void)
{
	LOG_D("display_task_init");
	timing_t timing = LCD_get_param();

	display_task_configure();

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

#ifdef CONFIG_USE_WALLPAPER
	/* picture to console size once: centre crop 1:1 if big enough
	 * (uConsole 1280x720 whole, DevTerm 1280x480 middle), else scaled up */
	uint32_t cw = g2d_rot_config_console.src_w, ch = g2d_rot_config_console.src_h;
	wall_fb = tlsf_memalign(mem_pool, 64, cw * ch * 4);
	comp_fb = tlsf_memalign(mem_pool, 64, cw * ch * 4);
	comp_gui_fb = tlsf_memalign(mem_pool, 64, cw * GUI_W * 4);
	struct g2d_rect_t src = { (void *)wallpaper, WALLPAPER_W, 0, 0, WALLPAPER_W, WALLPAPER_H };
	if (WALLPAPER_W >= cw && WALLPAPER_H >= ch) {
		src.x = (WALLPAPER_W - cw) / 2;
		src.y = (WALLPAPER_H - ch) / 2;
		src.w = cw;
		src.h = ch;
	}
	struct g2d_rect_t dst = { wall_fb, cw, 0, 0, cw, ch };
	if (!wall_fb || !comp_fb || !comp_gui_fb || g2d_blit(&dst, &src)) {
		LOG_E("display: wallpaper off");
		wall_fb = NULL;
	}
#endif

	layer_rotate(g2d_rot_config_console, comp_fb, framebuffer0[0]);
	layer_rotate(g2d_rot_config_gui, comp_gui_fb, framebuffer1[0]);

	de_layer_set();

	//6
	LCD_bl_open();
}

/* Layer (console or status bar, landscape cfg.src_fb) to its rotated buffer dst:
 * over the top cfg.src_h rows of the wallpaper via comp, if wallpaper is on */
static void layer_rotate(struct g2d_rot_t cfg, void *comp, void *dst)
{
	struct g2d_rect_t wall = { wall_fb, cfg.src_w, 0, 0, cfg.src_w, cfg.src_h };
	struct g2d_rect_t c    = { comp, cfg.src_w, 0, 0, cfg.src_w, cfg.src_h };
	struct g2d_rect_t src  = { cfg.src_fb, cfg.src_w, 0, 0, cfg.src_w, cfg.src_h };

	/* one G2D pass: layer over wallpaper into comp */
	if (wall_fb && comp && !g2d_blend(&c, &wall, &src, 0xFF))
		cfg.src_fb = comp;
	cfg.dst_fb = dst;
	g2d_rotate(&cfg);
	g2d_wait();
}

void display_task_exec(void)
{
#if 0
	display_test_dynamic();
#endif
	void *fb0 = NULL, *fb1 = NULL;

	/* nothing new, or last flip not done yet (old buffers may still be on screen) */
	if ((!console_changed && !gui_changed) || de_commit_busy())
		return;

	if (console_changed) {
		console_changed = 0;
		fb0 = framebuffer0[back0];
		layer_rotate(g2d_rot_config_console, comp_fb, fb0);
		back0 = !back0;
	}

	if (gui_changed) {
		gui_changed = 0;
		fb1 = framebuffer1[back1];
		layer_rotate(g2d_rot_config_gui, comp_gui_fb, fb1);
		back1 = !back1;
	}

	de_layer_addr(fb0, fb1, NULL);
	de_commit();
}

/* Doom frame to its back buffer, shown at next vsync */
void display_doom_frame(void)
{
	if (de_commit_wait())
		LOG_E("de: commit timeout");

	g2d_rot_config_doom.dst_fb = framebuffer2[doom_back];
	g2d_rotate(&g2d_rot_config_doom);
	g2d_wait();

	de_layer_addr(NULL, NULL, framebuffer2[doom_back]);
	de_commit();
	doom_back = !doom_back;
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
 	w = GUI_W;
	display_fill(framebuffer1[0], w, h, 0xFFFFFF00);

//debug lines in framebuffer2 for pipe 1
	w = DOOM_W;
 	h = DOOM_H;

	display_fill(framebuffer2[0], w, h, 0xFF00FF00);
 	gr_draw_line(framebuffer2[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
	gr_draw_line(framebuffer2[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1);
}

uint32_t line_x = 0;
uint32_t line_y = 0;
unsigned long ms;

/* Test: moving lines in the console buffer, call from display_task_exec() */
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
