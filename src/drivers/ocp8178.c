// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: ocp8178.c
 * Author: ylyamin
 * OCP8178 LED backlight (DevTerm, uConsole): brightness = PWM duty on its
 * CTRL pin, CTRL low = off. CTRL on PD20, function 5 = PWM4.
 */
#include "platform.h"
#include "gpio.h"
#include "pwm.h"
#include "ocp8178.h"

#define BL_PWM_CH       4
#define BL_PWM_HZ       20000       /* above audible, 1200 steps at 24 MHz */
#define BL_DEFAULT      100          /* percent */

static struct gpio_t bl_pwm = {
	.gpio = GPIOD, .pin = BV(20), .mode = GPIO_MODE_FNC5, .drv = GPIO_DRV_3,
};

static struct gpio_t bl_off = {
	.gpio = GPIOD, .pin = BV(20), .mode = GPIO_MODE_OUTPUT, .state = GPIO_RESET,
};

static int level = BL_DEFAULT;
static int on;

void ocp8178_on(void)
{
	if (pwm_init(BL_PWM_CH, BL_PWM_HZ))
		return;
	pwm_duty(BL_PWM_CH, level * 10);
	gpio_init(&bl_pwm, 1);
	on = 1;
}

void ocp8178_off(void)
{
	gpio_init(&bl_off, 1);      /* CTRL low: driver off */
	pwm_stop(BL_PWM_CH);
	on = 0;
}

void ocp8178_set(int percent)
{
	level = percent < 0 ? 0 : percent > 100 ? 100 : percent;
	if (on)
		pwm_duty(BL_PWM_CH, level * 10);
}

int ocp8178_get(void)
{
	return level;
}
