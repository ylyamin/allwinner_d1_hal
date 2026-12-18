/*
 * File: mipi_dsi.h
 */
#ifndef MIPI_DSI_H_
#define MIPI_DSI_H_
#include <stdint.h>
#include "tcon_lcd.h"
#include "sys/types.h"

void dsi_init(void);
void panel_init(void);
void dsi_start(void);

/* DCS commands to the panel, only between dsi_init() and dsi_start() */
ssize_t mipi_dsi_dcs_write(const uint8_t *data, size_t len);
ssize_t mipi_dsi_dcs_read(uint8_t cmd, uint8_t *buf, size_t len);

#endif