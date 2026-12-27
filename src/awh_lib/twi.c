// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: twi.c
 * Author: ylyamin
 * TWI (I2C) master, polling, 7 bit address
 */
#include "platform.h"
#include "gpio.h"
#include "ccu.h"
#include "log.h"
#include "twi.h"

/* TWI_CNTR */
#define CNTR_A_ACK      BV(2)
#define CNTR_INT_FLAG   BV(3)   /* write 1 to clear: next bus step */
#define CNTR_M_STP      BV(4)
#define CNTR_M_STA      BV(5)
#define CNTR_BUS_EN     BV(6)

/* TWI_STAT, master states */
#define STAT_START      0x08
#define STAT_RSTART     0x10
#define STAT_AW_ACK     0x18    /* address + write sent, ACK */
#define STAT_TXD_ACK    0x28    /* data sent, ACK */
#define STAT_AR_ACK     0x40    /* address + read sent, ACK */
#define STAT_RXD_ACK    0x50    /* data received, ACK sent */
#define STAT_RXD_NAK    0x58    /* data received, NAK sent */

#define TIMEOUT_US      1000

/* SCL/SDA: TWI0 PB10/11, TWI1 PB4/5, TWI2 PB0/1, TWI3 PB6/7, function 4 */
static struct gpio_t twi_gpio[] = {
	{ .gpio = GPIOB, .mode = GPIO_MODE_FNC4, .pupd = GPIO_PUPD_UP, .drv = GPIO_DRV_3 },
};

/* SCL = APB1 / (10 * (M + 1) * 2^N): highest not above freq */
static void twi_set_clock(TWI_TypeDef *twi, uint32_t freq)
{
	uint32_t apb = ccu_apb1_clk_get();
	uint32_t best = 0, best_m = 15, best_n = 7;

	for (uint32_t n = 0; n < 8; n++) {
		for (uint32_t m = 0; m < 16; m++) {
			uint32_t f = apb / (10 * (m + 1) * (1U << n));
			if (f <= freq && f > best) {
				best = f;
				best_m = m;
				best_n = n;
			}
		}
	}
	twi->TWI_CCR = (best_m << 3) | best_n;
}

/* When the time is up, look once more: this code may have been paused
 * (preempted by another task, a long interrupt) while the bus finished */
static int twi_wait(TWI_TypeDef *twi, uint32_t mask, uint32_t val)
{
	unsigned long t = get_time_us();

	while ((twi->TWI_CNTR & mask) != val)
		if (get_time_us() - t > TIMEOUT_US)
			return ((twi->TWI_CNTR & mask) == val) ? 0 : -1;
	return 0;
}

/* One bus step: set control bits, clear INT_FLAG, wait next state */
static int twi_step(TWI_TypeDef *twi, uint32_t bits, uint32_t stat)
{
	twi->TWI_CNTR = CNTR_BUS_EN | CNTR_INT_FLAG | bits;
	if (twi_wait(twi, CNTR_INT_FLAG, CNTR_INT_FLAG))
		return -1;
	return (twi->TWI_STAT == stat) ? 0 : -1;
}

static int twi_send(TWI_TypeDef *twi, uint8_t byte, uint32_t stat)
{
	twi->TWI_DATA = byte;
	return twi_step(twi, 0, stat);
}

static void twi_stop(TWI_TypeDef *twi)
{
	/* no INT_FLAG after STOP: wait for M_STP to clear */
	twi->TWI_CNTR = CNTR_BUS_EN | CNTR_INT_FLAG | CNTR_M_STP;
	twi_wait(twi, CNTR_M_STP, 0);
}

int twi_init(TWI_TypeDef *twi, uint32_t freq)
{
	LOG_D("twi_init");

	uint32_t pins = (twi == TWI0) ? BV(10) | BV(11) :
			(twi == TWI1) ? BV(4)  | BV(5)  :
			(twi == TWI2) ? BV(0)  | BV(1)  : BV(6) | BV(7);
	twi_gpio[0].pin = pins;
	gpio_init(twi_gpio, ARRAY_SIZE(twi_gpio));

	ccu_twi_enable(twi);

	twi->TWI_SRST = BV(0);
	for (int i = 0; i < 1000 && (twi->TWI_SRST & BV(0)); i++)
		;
	twi_set_clock(twi, freq);
	twi->TWI_CNTR = CNTR_BUS_EN;
	return 0;
}

/* Write wlen bytes, then (repeated START) read rlen bytes */
int twi_xfer(TWI_TypeDef *twi, uint8_t addr, const uint8_t *wbuf, size_t wlen, uint8_t *rbuf, size_t rlen)
{
	int ret = -1;

	if (twi_step(twi, CNTR_M_STA, STAT_START))
		goto stop;

	if (wlen) {
		if (twi_send(twi, addr << 1, STAT_AW_ACK))
			goto stop;
		for (size_t i = 0; i < wlen; i++)
			if (twi_send(twi, wbuf[i], STAT_TXD_ACK))
				goto stop;
		if (rlen && twi_step(twi, CNTR_M_STA, STAT_RSTART))
			goto stop;
	}

	if (rlen) {
		if (twi_send(twi, (addr << 1) | 1, STAT_AR_ACK))
			goto stop;
		for (size_t i = 0; i < rlen; i++) {
			int last = (i == rlen - 1);
			/* ACK every byte, NAK the last one */
			if (twi_step(twi, last ? 0 : CNTR_A_ACK, last ? STAT_RXD_NAK : STAT_RXD_ACK))
				goto stop;
			rbuf[i] = twi->TWI_DATA;
		}
	}
	ret = 0;
stop:
	twi_stop(twi);
	return ret;
}

int twi_write_reg(TWI_TypeDef *twi, uint8_t addr, uint8_t reg, uint8_t val)
{
	uint8_t buf[2] = { reg, val };
	return twi_xfer(twi, addr, buf, 2, NULL, 0);
}

int twi_read_reg(TWI_TypeDef *twi, uint8_t addr, uint8_t reg, uint8_t *val)
{
	return twi_xfer(twi, addr, &reg, 1, val, 1);
}

/* Console command "twi": scan TWI0, AXP228 answers at 0x34 */
void twi_test(void)
{
	int found = 0;

	for (uint8_t addr = 0x08; addr < 0x78; addr++) {
		uint8_t val;
		if (twi_xfer(TWI0, addr, NULL, 0, &val, 1) == 0) {
			LOG_I("twi: device at 0x%x", addr);
			found++;
		}
	}
	LOG_I("twi: %d devices", found);
}
