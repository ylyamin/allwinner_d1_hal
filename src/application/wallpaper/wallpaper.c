// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: wallpaper.c
 * Author: ylyamin
 * Wallpaper: picture prepared once at console size by G2D, shown as
 * display background under console and statusbar.
 */
#include <platform.h>
#include <log.h>
#include <g2d.h>
#include <tlsf.h>
#include <lcd.h>
#include <display_task.h>
#include "wallpaper.h"

extern tlsf_t mem_pool;

/* Picture at w x h: new buffer, NULL if failed */
static void *wallpaper_prepare(uint32_t w, uint32_t h)
{
	void *fb = tlsf_memalign(mem_pool, 64, w * h * 4);
	struct g2d_rect_t src = { (void *)wallpaper, WALLPAPER_W, 0, 0, WALLPAPER_W, WALLPAPER_H };
	struct g2d_rect_t dst = { fb, w, 0, 0, w, h };

	/* centre crop 1:1 if big enough (uConsole 1280x720 whole, DevTerm 1280x470
	 * middle), else the whole picture scaled up */
	if (WALLPAPER_W >= w && WALLPAPER_H >= h) {
		src.x = (WALLPAPER_W - w) / 2;
		src.y = (WALLPAPER_H - h) / 2;
		src.w = w;
		src.h = h;
	}

	if (!fb || g2d_blit(&dst, &src)) {
		LOG_E("wallpaper: off");
		tlsf_free(mem_pool, fb);
		return NULL;
	}
	return fb;
}

void wallpaper_init(void)
{
	timing_t timing = LCD_get_param();
	/* console size, landscape before rotation */
	void *fb = wallpaper_prepare(timing.lcd_scale_h, timing.lcd_scale_w);

	if (fb)
		display_set_background(fb);
}
