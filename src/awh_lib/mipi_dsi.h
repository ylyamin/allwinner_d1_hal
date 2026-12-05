/*
 * File: mipi_dsi.h
 */
#ifndef MIPI_DSI_H_
#define MIPI_DSI_H_
#include <stdint.h>
#include "tcon_lcd.h"

void dsi_init(void);
void panel_init(void);
void dsi_start(void);

#endif