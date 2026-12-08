#include <platform.h>
#include <platform.h>
#include <log.h>
#include <gr.h>
#include <de.h>
#include <g2d.h>
#include <tcon_lcd.h>
#include <ccu.h>
#include <mipi_dsi.h>
#include <tlsf.h>
#include <console_task.h>
#ifdef CONFIG_USE_WALLPAPER
#include <wallpaper.h>
#endif

extern timing_t LCD_get_param(void);
extern void LCD_gpio_init(void);
extern void LCD_bl_open(void);
extern void LCD_bl_close(void);
extern void LCD_panel_init(void);

extern tlsf_t mem_pool;
extern uint8_t *console_framebuffer; 
extern uint8_t *gui_framebuffer; 
#ifdef CONFIG_USE_DOOM
extern uint32_t *doom_framebuffer;
#endif
/* Double buffered: G2D draws into the back buffer, DE shows the other one */
uint8_t *framebuffer1[2];
uint8_t *framebuffer2[2];
uint8_t *framebuffer3[2];
static int back1 = 1, back3 = 1, doom_back = 1;

/* Wallpaper (CONFIG_USE_WALLPAPER), landscape before rotation: scaled picture
 * (console size) and compose buffers; NULL = off. Status bar is rotated to the
 * right screen edge = top rows of the wallpaper. */
static uint8_t *wall_fb, *comp_fb, *comp_gui_fb;

static void layer_rotate(struct g2d_rot_t cfg, void *comp, void *dst);

struct g2d_rot_t g2d_rot_config;
struct g2d_rot_t g2d_rot_doom_config;
struct g2d_rot_t g2d_rot_config_gui;

#define BG_COLOR_1 0xff00004f
#define BG_COLOR_2 0xff004f00
#define LINE_COLOR_1 0xff4f4f4f

void display_task_init(void)
{
	LOG_D("display_task_init");
	timing_t timing = LCD_get_param();

	uint32_t w, h;
	uint32_t doom_w = 200;
	uint32_t doom_h = 320;
	uint32_t scaled_doom_w = timing.lcd_scale_w; //480
	uint32_t scaled_doom_h = timing.lcd_scale_w * doom_h / doom_w; //768

	/* landscape panel (Sipeed 480x272): fit height instead of width */
	if (scaled_doom_h > timing.lcd_scale_h) {
		scaled_doom_h = timing.lcd_scale_h;
		scaled_doom_w = timing.lcd_scale_h * doom_w / doom_h;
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
        framebuffer1[i] = tlsf_memalign(mem_pool, 16, timing.lcd_scale_w * timing.lcd_scale_h * 4);
        framebuffer2[i] = tlsf_memalign(mem_pool, 16, doom_w * doom_h * 4);
        framebuffer3[i] = tlsf_memalign(mem_pool, 16, timing.lcd_scale_h * 20 * 4);
    }

	struct layer_t layers = {
		.layer = {
			{ //main screen
				.w = timing.lcd_scale_w,
				.h = timing.lcd_scale_h,
				.offset_w = 0,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},	
			{ //doom screen
				.w = doom_w,
				.h = doom_h,
				.offset_w = 0,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888, //    DE_FORMAT_8bpp_palette_LE = 0x1b,
				.alpha = 0xff,
			},	
			{ //gui screen
				.w = 20,
				.h = timing.lcd_scale_h,
				.offset_w = timing.lcd_scale_w - 20,
				.offset_h = 0,
				.fmt = LAY_FBFMT_ARGB_8888,
				.alpha = 0xff,
			},	
		}
	};

 	de_config(layers,blender);

//debug lines in framebuffer1 for pipe 0
	h = timing.lcd_scale_h;  //1280
 	w = timing.lcd_scale_w;  //480 
	gr_fill(framebuffer1[0],w,h, 0xFFFFFFFF);

#if 1
	gr_draw_hline_xyw(framebuffer1[0], w, h, /*x*/ 10,		/*y*/ 10,		/*ww*/ w - 20, LINE_COLOR_1);
	gr_draw_hline_xyw(framebuffer1[0], w, h, /*x*/ 10,		/*y*/ h - 10,	/*ww*/ w - 20, LINE_COLOR_1);
	gr_draw_vline_xyh(framebuffer1[0], w, h, /*x*/ 10,		/*y*/ 10,		/*hh*/ h - 20, LINE_COLOR_1);
	gr_draw_vline_xyh(framebuffer1[0], w, h, /*x*/ w - 10,  /*y*/ 10,		/*hh*/ h - 20, LINE_COLOR_1);
 	gr_draw_line(framebuffer1[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
	gr_draw_line(framebuffer1[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1);
#endif

//debug lines in framebuffer3 for pipe 1
	w = doom_w;
 	h = doom_h;

	gr_fill(framebuffer2[0],w,h, 0xFF00FF00);
 	gr_draw_line(framebuffer2[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
	gr_draw_line(framebuffer2[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1); 

//debug lines in framebuffer3 for pipe 0
	h = timing.lcd_scale_h;  //1280
 	w = 20;  //480 
	gr_fill(framebuffer3[0], w, h, 0xFFFFFF00);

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

    g2d_rot_config.src_fb = console_framebuffer; //framebuffer;
    g2d_rot_config.dst_fb = framebuffer1[0];
    g2d_rot_config.src_w = timing.lcd_scale_h;//1280
    g2d_rot_config.src_h = timing.lcd_scale_w;//480
    g2d_rot_config.dst_w = timing.lcd_scale_w;//480
    g2d_rot_config.dst_h = timing.lcd_scale_h;//1280
	g2d_rot_config.rot_angle = CW_90;
    g2d_rot_config.fmt = LAY_FBFMT_ARGB_8888;

#ifdef CONFIG_USE_WALLPAPER
	/* picture to console size once: centre crop 1:1 if big enough
	 * (uConsole 1280x720 whole, DevTerm 1280x480 middle), else scaled up */
	uint32_t cw = g2d_rot_config.src_w, ch = g2d_rot_config.src_h;
	wall_fb = tlsf_memalign(mem_pool, 64, cw * ch * 4);
	comp_fb = tlsf_memalign(mem_pool, 64, cw * ch * 4);
	comp_gui_fb = tlsf_memalign(mem_pool, 64, cw * 20 * 4);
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
	layer_rotate(g2d_rot_config, comp_fb, framebuffer1[0]);
	
#ifdef CONFIG_USE_DOOM
    g2d_rot_doom_config.src_fb = doom_framebuffer;
#endif
    g2d_rot_doom_config.dst_fb = framebuffer2[0];
    g2d_rot_doom_config.src_w = 320;
    g2d_rot_doom_config.src_h = 200;
    g2d_rot_doom_config.dst_w = 200;
    g2d_rot_doom_config.dst_h = 320;
    g2d_rot_doom_config.rot_angle = CW_90;
    g2d_rot_doom_config.fmt = LAY_FBFMT_ARGB_8888;

    g2d_rot_config_gui.src_fb = gui_framebuffer;
    g2d_rot_config_gui.dst_fb = framebuffer3[0];
    g2d_rot_config_gui.src_w = timing.lcd_scale_h;//1280
    g2d_rot_config_gui.src_h = 20;//480
    g2d_rot_config_gui.dst_w = 20;//480
    g2d_rot_config_gui.dst_h = timing.lcd_scale_h;//1280
	g2d_rot_config_gui.rot_angle = CW_90;
    g2d_rot_config_gui.fmt = LAY_FBFMT_ARGB_8888;

	layer_rotate(g2d_rot_config_gui, comp_gui_fb, framebuffer3[0]);

	de_layer_set(framebuffer1[0], framebuffer2[0], framebuffer3[0]);

	//7
	LCD_bl_open();
}

/* Layer (console or status bar, landscape cfg.src_fb) to its rotated buffer dst:
 * over the top cfg.src_h rows of the wallpaper via comp, if wallpaper is on */
static void layer_rotate(struct g2d_rot_t cfg, void *comp, void *dst)
{
	struct g2d_rect_t wall = { wall_fb, cfg.src_w, 0, 0, cfg.src_w, cfg.src_h };
	struct g2d_rect_t c    = { comp, cfg.src_w, 0, 0, cfg.src_w, cfg.src_h };
	struct g2d_rect_t src  = { cfg.src_fb, cfg.src_w, 0, 0, cfg.src_w, cfg.src_h };

	if (wall_fb && comp && !g2d_blit(&c, &wall) && !g2d_blend(&c, &src, 0xFF))
		cfg.src_fb = comp;
	cfg.dst_fb = dst;
	g2d_rotate(&cfg);
	g2d_wait();
}

uint32_t line_x = 0;
uint32_t line_y = 0;
unsigned long ms;

void display_task_exec(void)
{
#if 0
	//debug lines in framebuffer for pipe 0
 	uint32_t h = de_layer_get_h();
	uint32_t w = de_layer_get_w();
	timing_t timing = LCD_get_param();

    if (get_time_ms() > ms + 5)
	{
		ms = get_time_ms();

		gr_draw_line(framebuffer1[0], w, h, line_x, 0, line_x, h-1, 0xFFFFFFFF);	// clean previous
		gr_draw_line(framebuffer1[0], w, h, 0, line_y, w-1, line_y, 0xFFFFFFFF);	// clean previous

		gr_draw_line(framebuffer1[0],w,h, 0, 0, w-1, h-1, LINE_COLOR_1);
		gr_draw_line(framebuffer1[0],w,h, w-1, 0, 0, h-1, LINE_COLOR_1);

		line_x += w / 20;
		line_y += h / 20;

		gr_draw_line(framebuffer1[0], w, h, line_x, 0, line_x, h-1, LINE_COLOR_1);	// draw new
		gr_draw_line(framebuffer1[0], w, h, 0, line_y, w-1, line_y, LINE_COLOR_1);	// draw new

		if (line_x > w) line_x = 0; 									//reset in the end
		if (line_y > h) line_y = 0; 									//reset in the end
	} 
#endif
	void *fb1 = NULL, *fb3 = NULL;

	/* nothing new, or last flip not done yet (old buffers may still be on screen) */
	if ((!console_changed && !gui_changed) || de_commit_busy())
		return;

	if (console_changed) {
		console_changed = 0;
		fb1 = framebuffer1[back1];
		layer_rotate(g2d_rot_config, comp_fb, fb1);
		back1 = !back1;
	}

	if (gui_changed) {
		gui_changed = 0;
		fb3 = framebuffer3[back3];
		layer_rotate(g2d_rot_config_gui, comp_gui_fb, fb3);
		back3 = !back3;
	}

	de_layer_addr(fb1, NULL, fb3);
	de_commit();
}

/* Doom frame to its back buffer, shown at next vsync */
void display_doom_frame(void)
{
	if (de_commit_wait())
		LOG_E("de: commit timeout");

	g2d_rot_doom_config.dst_fb = framebuffer2[doom_back];
	g2d_rotate(&g2d_rot_doom_config);
	g2d_wait();

	de_layer_addr(NULL, framebuffer2[doom_back], NULL);
	de_commit();
	doom_back = !doom_back;
}