// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: led.c
 * Author: ylyamin
 * Status LED. DevTerm / uConsole have none (PD20 is the backlight).
 */
#include "platform.h"
#include "gpio.h"
#include "ccu.h"
#include "log.h"
#include "led.h"

#if defined(CONFIG_PLATFORM_SIPEED)
#define LED_PRESENT
static struct gpio_t led_gpio[] = {
	{ .gpio = GPIOC, .pin = BV(1), .mode = GPIO_MODE_OUTPUT, .drv = GPIO_DRV_1, .state = GPIO_RESET },
};
#endif

int led_init(void)
{
#ifdef LED_PRESENT
	gpio_init(led_gpio, ARRAY_SIZE(led_gpio));
	return 0;
#else
	return -1;
#endif
}

int led_set(int on)
{
#ifdef LED_PRESENT
	gpio_set(&led_gpio[0], on ? GPIO_SET : GPIO_RESET);
	return 0;
#else
	(void)on;
	return -1;
#endif
}

/* Console command "led": blink 3 times */
void led_test(void)
{
	if (led_init()) {
		LOG_W("led: no status LED on this board");
		return;
	}
	for (int i = 0; i < 3; i++) {
		led_set(1);
		delay_ms(200);
		led_set(0);
		delay_ms(200);
	}
	LOG_I("led: ok");
}
