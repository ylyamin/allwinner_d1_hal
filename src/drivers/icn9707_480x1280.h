/*
 * File: icn9707_480x1280.h
 */
#ifndef ICN9707_480X1280_H_
#define ICN9707_480X1280_H_
#include "tcon_lcd.h"

timing_t LCD_get_param(void);
void LCD_gpio_init(void);
void LCD_gpio_set(void);
void LCD_bl_open(void);
void LCD_bl_close(void);
void LCD_panel_init(void);

#endif
