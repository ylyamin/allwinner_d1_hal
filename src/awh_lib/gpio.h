// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: gpio.h
 * Author: ylyamin
 */
#ifndef GPIO_H_
#define GPIO_H_

#include "platform.h"

enum gpio_state_t {
	GPIO_RESET,
	GPIO_SET,
};

/* Pin function, Px_CFG */
enum gpio_mode_t {
	GPIO_MODE_INPUT = 0,
	GPIO_MODE_OUTPUT,
	GPIO_MODE_FNC2,
	GPIO_MODE_FNC3,
	GPIO_MODE_FNC4,
	GPIO_MODE_FNC5,
	GPIO_MODE_FNC6,
	GPIO_MODE_FNC7,
	GPIO_MODE_FNC8,
	GPIO_MODE_EINT = 14,
	GPIO_MODE_DISABLED = 15,
};

/* Pull, Px_PULL */
enum gpio_pupd_t {
	GPIO_PUPD_OFF = 0,
	GPIO_PUPD_UP,
	GPIO_PUPD_DOWN,
};

/* Drive strength, Px_DRV */
enum gpio_drv_t {
	GPIO_DRV_0 = 0,
	GPIO_DRV_1,
	GPIO_DRV_2,
	GPIO_DRV_3,
};

/* Pins of one port with the same settings, pin = bit mask */
struct gpio_t {
	GPIO_TypeDef *gpio;
	uint32_t pin;
	enum gpio_mode_t mode;
	enum gpio_pupd_t pupd;
	enum gpio_drv_t drv;
	enum gpio_state_t state;    /* initial output level */
};

void gpio_init(struct gpio_t *tab, size_t count);
void gpio_set(struct gpio_t *gpio, enum gpio_state_t state);
enum gpio_state_t gpio_get(struct gpio_t *gpio);
void gpio_jtag_init(void);
void gpio_test(void);

#endif
