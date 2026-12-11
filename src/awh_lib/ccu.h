/*
 * File: ccu.h
 */
#ifndef CCU_H_
#define CCU_H_

#include "platform.h"

void delay_us(unsigned long us);
void delay_ms(unsigned long ms);
unsigned long  get_time_us(void);
unsigned long  get_time_ms(void);

void ccu_init(void);

void ccu_de_set_peripx2_div(uint32_t div);
void ccu_de_enable(void);

void ccu_g2d_set_peripx2_div(uint32_t div);
void ccu_g2d_enable(void);

void ccu_dsi_enable(void);
void ccu_lvds_enable(void);

void ccu_tcon_set_video0x4_div(uint32_t div);
void ccu_tcon_lcd_enable(void);
void ccu_dpss_top_enable(void);
uint32_t ccu_tcon_get_clk(void);

void ccu_uart_enable(UART_TypeDef *uart);
void ccu_twi_enable(TWI_TypeDef *twi);
void ccu_ths_enable(void);
void ccu_pwm_enable(void);
void ccu_spi_enable(SPI_TypeDef *spi, uint32_t clk_cfg);
void ccu_audio_enable(void);

void ccu_video0_pll_set(uint8_t n, uint8_t m);
void ccu_video1_pll_set(uint8_t n, uint8_t m);

uint32_t ccu_clk_hosc_get(void);
uint32_t ccu_perip_x1_clk_get(void);
uint32_t ccu_perip_x1_to_clk(void);
uint32_t ccu_video0_x4_clk_get(void);
uint32_t ccu_apb1_clk_get(void);
uint32_t ccu_apb0_clk_get(void);
uint32_t ccu_ahb_clk_get(void);
uint32_t ccu_cpu_clk_get(void);

#endif
