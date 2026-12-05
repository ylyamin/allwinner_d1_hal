/*
 * File: jd9365_720x1280.h
 */
#ifndef JD9365_720X1280_H_
#define JD9365_720X1280_H_
#include "tcon_lcd.h"

timing_t LCD_get_param(void);
void LCD_gpio_init(void);
void LCD_gpio_set(void);
void LCD_bl_open(void);
void LCD_bl_close(void);
void LCD_panel_init(void);

#endif
