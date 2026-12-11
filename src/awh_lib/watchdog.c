// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: watchdog.c
 * Author: ylyamin
 * Watchdog in the TIMER block: system reset when not fed in time,
 * immediate system reset. Keys and timeout codes as Linux sunxi_wdt (D1).
 */
#include "platform.h"
#include "watchdog.h"

/* WDOG_CTRL_REG */
#define CTRL_RESTART        BV(0)
#define CTRL_KEY            (0xA57 << 1)

/* WDOG_CFG_REG bits 1..0 */
#define CFG_SYSTEM_RESET    1

/* WDOG_MODE_REG */
#define MODE_EN             BV(0)
#define MODE_INTV(x)        ((x) << 4)

/* WDOG_SOFT_RST_REG */
#define SOFT_RST_EN         BV(0)

/* WDOG_CFG_REG, WDOG_MODE_REG, WDOG_SOFT_RST_REG are written with this key */
#define WDOG_KEY            (0x16AAU << 16)

/* Timeout codes 0..11 */
static const uint16_t intv_ms[] = {
	500, 1000, 2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000, 14000, 16000,
};

int watchdog_start(uint32_t timeout_ms)
{
	uint32_t i = 0;

	/* shortest timeout >= timeout_ms, at most 16 s */
	while (i < ARRAY_SIZE(intv_ms) - 1 && intv_ms[i] < timeout_ms)
		i++;

	TIMER->WDOG_IRQ_EN_REG = 0;
	TIMER->WDOG_CFG_REG = WDOG_KEY | CFG_SYSTEM_RESET;
	TIMER->WDOG_MODE_REG = WDOG_KEY | MODE_INTV(i) | MODE_EN;
	watchdog_feed();
	return intv_ms[i];
}

void watchdog_feed(void)
{
	TIMER->WDOG_CTRL_REG = CTRL_KEY | CTRL_RESTART;
}

void watchdog_stop(void)
{
	TIMER->WDOG_MODE_REG = WDOG_KEY;
}

void watchdog_reset(void)
{
	TIMER->WDOG_SOFT_RST_REG = WDOG_KEY | SOFT_RST_EN;

	/* if the soft reset did nothing: watchdog with the shortest timeout */
	watchdog_start(0);
	for (;;)
		;
}
