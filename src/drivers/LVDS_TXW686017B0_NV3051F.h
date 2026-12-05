/*
 * File: LVDS_TXW686017B0_NV3051F.h
 */
/*
 *
 */

#ifndef LVDS_TXW686017B0_NV3051F_H_
#define  LVDS_TXW686017B0_NV3051F_H_
#include "tcon_lcd.h"

timing_t LCD_get_param(void);
void LCD_gpio_init(void);
void LCD_bl_open(void);
void LCD_bl_close(void);
void LCD_panel_init(void);

#endif /* LVDS_TXW686017B0_NV3051F_H_ */
