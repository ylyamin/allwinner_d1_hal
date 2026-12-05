/*
 * File: mipi_dsi.h
 */
#ifndef MIPI_DSI_H_
#define MIPI_DSI_H_
#include <stdint.h>
#include "tcon_lcd.h"

uint32_t dsi_get_lane_rate(const timing_t *timing, uint32_t *pll_n, uint32_t *pll_div);
void dsi_init(void);
void panel_init(void);
void dsi_start(void);

#endif