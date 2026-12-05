// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: timer.c
 * Author: ylyamin
 * TIMER0/1: periodic interrupt from 24 MHz oscillator. No CCU gate.
 */
#include "platform.h"
#include "ccu.h"
#include "irq.h"
#include "log.h"
#include "timer.h"

/* TMRn_CTRL_REG */
#define CTRL_EN         BV(0)
#define CTRL_RELOAD     BV(1)
#define CTRL_SRC_24M    (1 << 2)
#define CTRL_PRES_1     (0 << 4)
#define CTRL_SINGLE     BV(7)

static timer_handler_t handlers[TIMER_CHANNELS];

static volatile uint32_t *timer_ctrl(int ch)
{
	return ch ? &TIMER->TMR1_CTRL_REG : &TIMER->TMR0_CTRL_REG;
}

static void timer_irq_handler(void)
{
	uint32_t sta = TIMER->TMR_IRQ_STA_REG & TIMER->TMR_IRQ_EN_REG;

	TIMER->TMR_IRQ_STA_REG = sta;
	for (int ch = 0; ch < TIMER_CHANNELS; ch++)
		if ((sta & BV(ch)) && handlers[ch])
			handlers[ch](ch);
}

int timer_init(int ch, uint32_t period_us, timer_handler_t fn)
{
	if (ch < 0 || ch >= TIMER_CHANNELS || !period_us)
		return -1;

	uint64_t ticks = (uint64_t)(ccu_clk_hosc_get() / 1000000) * period_us;
	if (ticks > 0xFFFFFFFF)
		return -1;

	volatile uint32_t *ctrl = timer_ctrl(ch);
	*ctrl = 0;
	handlers[ch] = fn;

	if (ch)
		TIMER->TMR1_INTV_VALUE_REG = ticks;
	else
		TIMER->TMR0_INTV_VALUE_REG = ticks;

	/* periodic, 24 MHz /1, load interval */
	*ctrl = CTRL_SRC_24M | CTRL_PRES_1;
	*ctrl |= CTRL_RELOAD;
	for (int i = 0; i < 1000 && (*ctrl & CTRL_RELOAD); i++)
		;

	TIMER->TMR_IRQ_STA_REG = BV(ch);
	TIMER->TMR_IRQ_EN_REG |= BV(ch);
	irq_assign(ch ? TIMER1_IRQn : TIMER0_IRQn, (void *)timer_irq_handler);
	irq_enable(ch ? TIMER1_IRQn : TIMER0_IRQn);

	*ctrl |= CTRL_EN;
	return 0;
}

void timer_stop(int ch)
{
	if (ch < 0 || ch >= TIMER_CHANNELS)
		return;
	*timer_ctrl(ch) &= ~CTRL_EN;
	TIMER->TMR_IRQ_EN_REG &= ~BV(ch);
	handlers[ch] = NULL;
}

/* Console command "timer": TIMER0 at 1 kHz for 1 second */
static volatile int ticks;

static void timer_test_handler(int ch)
{
	(void)ch;
	ticks++;
}

void timer_test(void)
{
	ticks = 0;
	if (timer_init(0, 1000, timer_test_handler)) {
		LOG_E("timer: init failed");
		return;
	}
	delay_ms(1000);
	timer_stop(0);
	LOG_I("timer: %d interrupts in 1 s (expected 1000)", ticks);
}
