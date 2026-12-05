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

void g2d_init(void);
int  g2d_rotate(const struct g2d_rot_t *cfg);   /* start, returns at once */
int  g2d_wait(void);                            /* 0 done / -1 timeout */
void g2d_test(void);

#endif
