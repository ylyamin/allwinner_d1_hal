/*
 * File: icn9707_480x1280.c
 */
#include "icn9707_480x1280.h"
#include "ocp8178.h"
#include "gpio.h"
#include "ccu.h"
#include "log.h"
#include "axp228.h"
#include "tcon_lcd.h"
#include "mipi_dsi.h"
#include "sys/types.h"

extern ssize_t mipi_dsi_dcs_write(const uint8_t *data, size_t len);


timing_t timing = {
	.lcd_type = DSI,
	.pixclk = 54465000, //Hz
	.lcd_w = 480,
	.lcd_h = 1280,
	.lcd_scale_w = 470,
	.lcd_scale_h = 1280,

	.hbp = 150, //hsync back porch(pixel) + hsync plus width(pixel)
	.ht = 694,  //hsync total cycle(pixel)
	.hspw = 40, //hsync plus width(pixel)
	
	.vbp = 12,  //vsync back porch(line) + vysnc plus width(line)
	.vt = 1308, //vysnc total cycle(line)
	.vspw = 10, //vysnc plus width(pixel)

	.dsi_lanes = 4,
	.dsi_bpp = 24,  //RGB888
	.dsi_burst = 0, //MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE
};

struct gpio_t lcd_gpio[] = {
	{
		.gpio = GPIOD,
		.pin =  BV(19),  //RST, active low: keep the panel in reset until LCD_panel_init
		.mode = GPIO_MODE_OUTPUT,
		.pupd = GPIO_PUPD_DOWN,
		.drv =  GPIO_DRV_3,
		.state = GPIO_RESET,
	},
	{
		.gpio = GPIOD,
		.pin =  BV(20), //BL
		.pupd = GPIO_PUPD_UP,
		.mode = GPIO_MODE_OUTPUT,
		.drv =  GPIO_DRV_3,
	},
	{
		.gpio = GPIOD,
		.pin =  0x3ff, // D0-D9
		.mode = GPIO_MODE_FNC4,
		.pupd = GPIO_PUPD_OFF,
		.drv =  GPIO_DRV_2, // 30mA, dsi_4lane_pins
	},
};

#define panel_rst_1 gpio_set(&lcd_gpio[0], GPIO_SET)
#define panel_rst_0 gpio_set(&lcd_gpio[0], GPIO_RESET)
#define panel_bl_1  gpio_set(&lcd_gpio[1], GPIO_SET)
#define panel_bl_0  gpio_set(&lcd_gpio[1], GPIO_RESET)

/*
 * cwd686_init_sequence() + exit sleep + display on.
 * data[0] is the DCS command, len counts command + parameters.
 */
struct panel_cmd {
	uint8_t len;
	uint8_t delay_ms;	// delay after the command
	uint8_t data[40];
};

#define DCS(...)			{ .len = sizeof((uint8_t[]){__VA_ARGS__}), .data = {__VA_ARGS__} }
#define DCS_DELAY(ms, ...)	{ .len = sizeof((uint8_t[]){__VA_ARGS__}), .delay_ms = ms, .data = {__VA_ARGS__} }

static const struct panel_cmd panel_init_seq[] = {
	DCS(0xF0,0x5A,0x59),
	DCS(0xF1,0xA5,0xA6),
	DCS(0xB0,0x54,0x32,0x23,0x45,0x44,0x44,0x44,0x44,0x9F,0x00,0x01,0x9F,0x00,0x01),
	DCS(0xB1,0x32,0x84,0x02,0x83,0x29,0x06,0x06,0x72,0x06,0x06),
	DCS(0xB2,0x73),
	DCS(0xB3,0x0B,0x09,0x13,0x11,0x0F,0x0D,0x00,0x00,0x00,0x03,0x00,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x05,0x07),
	DCS(0xB4,0x0A,0x08,0x12,0x10,0x0E,0x0C,0x00,0x00,0x00,0x03,0x00,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x04,0x06),
	DCS(0xB6,0x13,0x13),
	DCS(0xB8,0xB4,0x43,0x02,0xCC),
	DCS(0xB9,0xA5,0x20,0xFF,0xC8),
	DCS(0xBA,0x88,0x23),
	DCS(0xBD,0x43,0x0E,0x0E,0x50,0x50,0x29,0x10,0x03,0x44,0x03),
	DCS(0xC1,0x00,0x0C,0x16,0x04,0x00,0x30,0x10,0x04),
	DCS(0xC2,0x21,0x81),
	DCS(0xC3,0x02,0x30),
	DCS(0xC7,0x25,0x6A),
	DCS(0xC8,0x7C,0x68,0x59,0x4E,0x4B,0x3C,0x41,0x2B,0x44,0x43,0x43,0x60,0x4E,0x55,0x47,0x44,0x38,0x27,0x06,0x7C,0x68,0x59,0x4E,0x4B,0x3C,0x41,0x2B,0x44,0x43,0x43,0x60,0x4E,0x55,0x47,0x44,0x38,0x27,0x06),
	DCS(0xD4,0x00,0x00,0x00,0x32,0x04,0x51),
	DCS(0xF1,0x5A,0x59),
	DCS(0xF0,0xA5,0xA6),
	DCS(0x36,0x14),
	DCS(0x35,0x00),
	DCS_DELAY(120, 0x11),	// exit sleep mode
	DCS_DELAY(20,  0x29),	// display on
};

void panel_init(void)
{
	for (uint32_t i = 0; i < ARRAY_SIZE(panel_init_seq); i++) {
		const struct panel_cmd *cmd = &panel_init_seq[i];

		if (mipi_dsi_dcs_write(cmd->data, cmd->len) < 0)
			LOG_E("panel: DCS 0x%x failed", cmd->data[0]);

		if (cmd->delay_ms)
			delay_ms(cmd->delay_ms);
	}
}

timing_t LCD_get_param(void)
{
	return timing;
}

void LCD_gpio_init(void)
{
	gpio_init(lcd_gpio, ARRAY_SIZE(lcd_gpio));
}

void LCD_gpio_set(void)
{
	gpio_set(&lcd_gpio[2], GPIO_SET);
}


void LCD_bl_open(void)
{
	ocp8178_on();
}

void LCD_bl_close(void)
{
	ocp8178_off();
}

void LCD_bl_set(int percent)
{
	ocp8178_set(percent);
}

int LCD_bl_get(void)
{
	return ocp8178_get();
}

/*
 * sun6i_dsi_encoder_enable() + cwd686_prepare(), TCON is already enabled.
 * iovcc = DCDC3 (sys-1v8) and vci = ALDO2 (disp-3v3) are always-on rails in
 * the device tree: never switch them off here, sys-1v8 is not only for LCD.
 */
void LCD_panel_init(void)
{
	LOG_D("LCD_panel_init icn9707");

	/*DSI host and D-PHY on, lanes in LP-11 before the reset is released*/
	dsi_init();

	/*power on*/
	axp_LCD_control(TWI0,1);
	delay_ms(10);

	/*T2 reset*/
	panel_rst_0;
	delay_ms(50);

	/*T3 release reset*/
	panel_rst_1;
	delay_ms(200);

	/*init sequence, sleep out, display on*/
	panel_init();

	/*HS clock, video stream*/
	dsi_start();
	LOG_D("LCD_panel_init finish");
}
