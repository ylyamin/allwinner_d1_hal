// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: g2d.h
 * Author: ylyamin
 */
#ifndef G2D_H_
#define G2D_H_

#include "platform.h"

typedef enum {
	CW_0   = 0,
	CW_90  = 1,
	CW_180 = 2,
	CW_270 = 3,
} g2d_rot_angle_t;

struct g2d_rot_t {
	void *src_fb;
	void *dst_fb;
	uint32_t src_w;
	uint32_t src_h;
	uint32_t dst_w;
	uint32_t dst_h;
	g2d_rot_angle_t rot_angle;
	uint8_t vflip;
	uint8_t hflip;
	uint32_t fmt;       /* LAY_FBFMT_* */
};

/* Rectangle in an ARGB8888 buffer, stride in pixels */
struct g2d_rect_t {
	void *fb;
	uint32_t stride;
	uint32_t x, y, w, h;
};

void g2d_init(void);
int  g2d_rotate(const struct g2d_rot_t *cfg);   /* start, returns at once */
int  g2d_wait(void);                            /* 0 done / -1 timeout */

/* Mixer, return when done: 0 / -1 */
int  g2d_fill(const struct g2d_rect_t *dst, uint32_t argb);
int  g2d_blit(const struct g2d_rect_t *dst, const struct g2d_rect_t *src);   /* scaled if sizes differ */
/* fg over bg (pixel alpha * alpha) into dst, one pass, same size; dst may be bg */
int  g2d_blend(const struct g2d_rect_t *dst, const struct g2d_rect_t *bg,
               const struct g2d_rect_t *fg, uint8_t alpha);

#endif
