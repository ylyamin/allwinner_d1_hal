// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: gr.c
 * Author: ylyamin
 * Software drawing on 32 bit per pixel framebuffers
 */
#include "platform.h"
#include "log.h"
#include "gr.h"

static inline uint32_t *pixel(void *fb, uint32_t w, int x, int y)
{
	return (uint32_t *)fb + (uint32_t)y * w + (uint32_t)x;
}

static inline int inside(uint32_t w, uint32_t h, int x, int y)
{
	return x >= 0 && y >= 0 && (uint32_t)x < w && (uint32_t)y < h;
}

void gr_fill(void *fb, uint32_t w, uint32_t h, uint32_t c)
{
	uint32_t *p = fb;

	for (uint32_t i = 0; i < w * h; i++)
		p[i] = c;
}

uint32_t gr_get_pixel(void *fb, uint32_t w, uint32_t h, int16_t x, int16_t y)
{
	return inside(w, h, x, y) ? *pixel(fb, w, x, y) : 0;
}

void gr_draw_pixel(void *fb, uint32_t w, uint32_t h, int16_t x, int16_t y, uint32_t c)
{
	if (inside(w, h, x, y))
		*pixel(fb, w, x, y) = c;
}

/* Midpoint circle */
void gr_draw_circle(void *fb, uint32_t w, uint32_t h, int16_t xx, int16_t yy, int16_t r, uint32_t color)
{
	int x = ABS(r), y = 0, err = 1 - x;

	while (x >= y) {
		gr_draw_pixel(fb, w, h, xx + x, yy + y, color);
		gr_draw_pixel(fb, w, h, xx - x, yy + y, color);
		gr_draw_pixel(fb, w, h, xx + x, yy - y, color);
		gr_draw_pixel(fb, w, h, xx - x, yy - y, color);
		gr_draw_pixel(fb, w, h, xx + y, yy + x, color);
		gr_draw_pixel(fb, w, h, xx - y, yy + x, color);
		gr_draw_pixel(fb, w, h, xx + y, yy - x, color);
		gr_draw_pixel(fb, w, h, xx - y, yy - x, color);
		y++;
		if (err < 0) {
			err += 2 * y + 1;
		} else {
			x--;
			err += 2 * (y - x) + 1;
		}
	}
}

/* Vertical line from (x, y), hh pixels down */
void gr_draw_vline_xyh(void *fb, uint32_t w, uint32_t h, int16_t x, int16_t y, int16_t hh, uint32_t color)
{
	for (int i = 0; i < hh; i++)
		gr_draw_pixel(fb, w, h, x, y + i, color);
}

/* Vertical line from y0 to y1, both included */
void gr_draw_vline_xyy(void *fb, uint32_t w, uint32_t h, int16_t x, int16_t y0, int16_t y1, uint32_t color)
{
	gr_draw_vline_xyh(fb, w, h, x, MIN(y0, y1), ABS(y1 - y0) + 1, color);
}

/* Horizontal line from (x, y), ww pixels right */
void gr_draw_hline_xyw(void *fb, uint32_t w, uint32_t h, int16_t x, int16_t y, int16_t ww, uint32_t color)
{
	for (int i = 0; i < ww; i++)
		gr_draw_pixel(fb, w, h, x + i, y, color);
}

/* Horizontal line from x0 to x1, both included */
void gr_draw_hline_xxy(void *fb, uint32_t w, uint32_t h, int16_t x0, int16_t x1, int16_t y, uint32_t color)
{
	gr_draw_hline_xyw(fb, w, h, MIN(x0, x1), y, ABS(x1 - x0) + 1, color);
}

/* Bresenham, both end points included */
void gr_draw_line(void *fb, uint32_t w, uint32_t h, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint32_t color)
{
	int dx = ABS(x1 - x0), sx = x0 < x1 ? 1 : -1;
	int dy = -ABS(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	int x = x0, y = y0;

	for (;;) {
		gr_draw_pixel(fb, w, h, x, y, color);
		if (x == x1 && y == y1)
			break;
		int e2 = 2 * err;
		if (e2 >= dy) {
			err += dy;
			x += sx;
		}
		if (e2 <= dx) {
			err += dx;
			y += sy;
		}
	}
}

/* Console command "gr": draw on 16x16 buffer, count pixels */
void gr_test(void)
{
	static uint32_t fb[16 * 16];
	int n;

	gr_fill(fb, 16, 16, 0);
	gr_draw_line(fb, 16, 16, 0, 0, 15, 15, 1);         /* diagonal: 16 */
	gr_draw_hline_xyw(fb, 16, 16, 0, 15, 20, 1);       /* clipped: 16, 1 shared */
	gr_draw_vline_xyy(fb, 16, 16, 0, 15, 0, 1);        /* 16, 2 shared */

	n = 0;
	for (int i = 0; i < 16 * 16; i++)
		n += fb[i];
	LOG_I("gr: %d pixels (expected 45) %s", n, n == 45 ? "ok" : "FAIL");
}
