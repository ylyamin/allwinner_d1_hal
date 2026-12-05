// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: tcon_lcd.h
 * Author: ylyamin
 */
#ifndef TCON_LCD_H_
#define TCON_LCD_H_
#include "platform.h"

enum lcd_type
{
	RGB,
	DSI,
	LVDS
};

typedef struct{
	uint32_t lcd_type;
	uint32_t pixclk;
	uint32_t lcd_w;
	uint32_t lcd_h;
	uint32_t lcd_scale_w;
	uint32_t lcd_scale_h;
	uint32_t hbp;
	uint32_t ht;
	uint32_t hspw;
	uint32_t vbp;
	uint32_t vt;
	uint32_t vspw;
	// MIPI DSI only
	uint32_t dsi_lanes;	// number of data lanes: 1..4
	uint32_t dsi_bpp;	// bits per pixel on the link, 24 = RGB888
	uint32_t dsi_burst;	// 0 - video mode with sync pulses, 1 - burst video mode
} timing_t;

void tcon_lcd_init(timing_t timing);
void tcon_lcd_enable(void);
void tcon_lcd_disable(void);
void tcon_lcd_test(void);

/* DSI lane bit rate the D-PHY PLL makes, used by TCON and DSI host */
uint32_t dsi_get_lane_rate(const timing_t *timing, uint32_t *pll_n, uint32_t *pll_div);
#endif
