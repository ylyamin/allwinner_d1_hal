// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: gpio.c
 * Author: ylyamin
 * GPIO ports PB..PG
 */
#include "platform.h"
#include "gpio.h"
#include "log.h"

/*
 * Per pin fields:
 *   Px_CFG  4 bits, 8 pins per register
 *   Px_DRV  4 bits, 8 pins per register
 *   Px_PULL 2 bits, 16 pins per register
 */
static void field_set(volatile uint32_t *reg, uint32_t pin, uint32_t width, uint32_t val)
{
	uint32_t per_reg = 32 / width;
	uint32_t shift = (pin % per_reg) * width;
	uint32_t mask = ((1U << width) - 1) << shift;

	reg += pin / per_reg;
	*reg = (*reg & ~mask) | ((val << shift) & mask);
}

void gpio_init(struct gpio_t *tab, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		GPIO_TypeDef *port = tab[i].gpio;

		/* output level first: no glitch when pin becomes output */
		gpio_set(&tab[i], tab[i].state);

		for (uint32_t pin = 0; pin < 32; pin++) {
			if (!(tab[i].pin & BV(pin)))
				continue;
			field_set(port->CFG,  pin, 4, tab[i].mode);
			field_set(port->DRV,  pin, 4, tab[i].drv);
			field_set(port->PULL, pin, 2, tab[i].pupd);
		}
	}
}

void gpio_set(struct gpio_t *gpio, enum gpio_state_t state)
{
	if (state == GPIO_SET)
		gpio->gpio->DATA |= gpio->pin;
	else
		gpio->gpio->DATA &= ~gpio->pin;
}

enum gpio_state_t gpio_get(struct gpio_t *gpio)
{
	return (gpio->gpio->DATA & gpio->pin) ? GPIO_SET : GPIO_RESET;
}

/* JTAG on SD card pins PF0, PF1, PF3, PF5 */
void gpio_jtag_init(void)
{
	struct gpio_t jtag_gpio[] = {
		{ .gpio = GPIOF, .pin = BV(0) | BV(1) | BV(3) | BV(5), .mode = GPIO_MODE_FNC4,
		  .pupd = GPIO_PUPD_UP, .drv = GPIO_DRV_3, .state = GPIO_SET },
	};
	gpio_init(jtag_gpio, ARRAY_SIZE(jtag_gpio));
}

/* Console command "gpio": registers of ports PB..PG */
void gpio_test(void)
{
	GPIO_TypeDef *ports[] = { GPIOB, GPIOC, GPIOD, GPIOE, GPIOF, GPIOG };

	for (size_t i = 0; i < ARRAY_SIZE(ports); i++) {
		GPIO_TypeDef *p = ports[i];
		LOG_I("P%c CFG %08x %08x %08x %08x DATA %08x PULL %08x %08x", 'B' + (int)i,
		      p->CFG[0], p->CFG[1], p->CFG[2], p->CFG[3], p->DATA, p->PULL[0], p->PULL[1]);
	}
}
