// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: lcd.h
 * Author: ylyamin
 * LCD panel interface: implemented by the panel driver selected in config.mk
 */
#ifndef LCD_H_
#define LCD_H_

#include "tcon_lcd.h"

timing_t LCD_get_param(void);   /* panel timing */
void LCD_gpio_init(void);       /* pins, backlight off */
void LCD_gpio_set(void);        /* MIPI: data pin group high, others: empty */
void LCD_panel_init(void);      /* power, reset, init commands */
void LCD_bl_open(void);
void LCD_bl_close(void);
void LCD_bl_set(int percent);    /* brightness 0..100, on/off only if no dimming */
int  LCD_bl_get(void);

#endif /* LCD_H_ */
