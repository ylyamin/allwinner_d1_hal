// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: pwm.c
 * Author: ylyamin
 * PWM channels 0..7, clock 24 MHz (HOSC), active high. Pin function is
 * set by the user. Registers as Linux pwm-sun20i.
 */
#include "platform.h"
#include "ccu.h"
#include "pwm.h"

/* PCCR, one per channel pair */
#define PCCR_SRC_HOSC       (0 << 7)
#define PCCR_DIV_M(x)       ((x) << 0)      /* clock / 2^M */

/* PCGR */
#define PCGR_GATING(ch)     BV(ch)
#define PCGR_BYPASS(ch)     BV(16 + (ch))

/* PCR */
#define PCR_PRESCAL_K(x)    ((x) << 0)      /* clock / (K + 1) */
#define PCR_ACT_HIGH        BV(8)

/* PPR: period cycles - 1, active cycles */
#define PPR_ENTIRE(x)       ((uint32_t)((x) - 1) << 16)
#define PPR_ACT(x)          ((x) << 0)

#define PWM_CLK_HZ          24000000
#define PWM_CHANNELS        8
#define PERIOD_MAX          65536
#define PRESCAL_MAX         256

static uint32_t period[PWM_CHANNELS];      /* cycles per period, 0: channel off */

int pwm_init(int ch, uint32_t freq_hz)
{
	if (ch < 0 || ch >= PWM_CHANNELS || !freq_hz || freq_hz > PWM_CLK_HZ / 2)
		return -1;

	/* prescaler so the period fits 16 bits */
	uint32_t cycles = PWM_CLK_HZ / freq_hz;
	uint32_t k = (cycles + PERIOD_MAX - 1) / PERIOD_MAX;
	if (k > PRESCAL_MAX)
		return -1;
	cycles /= k;

	ccu_pwm_enable();
	PWM->PCCR[ch / 2] = PCCR_SRC_HOSC | PCCR_DIV_M(0);
	PWM->PCGR = (PWM->PCGR & ~PCGR_BYPASS(ch)) | PCGR_GATING(ch);
	PWM->CH[ch].PCR = PCR_PRESCAL_K(k - 1) | PCR_ACT_HIGH;
	PWM->CH[ch].PPR = PPR_ENTIRE(cycles) | PPR_ACT(0);
	period[ch] = cycles;
	PWM->PER |= BV(ch);
	return 0;
}

/* Duty 0..1000 (0.1 %), takes effect at the next period */
void pwm_duty(int ch, uint32_t permille)
{
	if (ch < 0 || ch >= PWM_CHANNELS || !period[ch])
		return;
	if (permille > 1000)
		permille = 1000;
	PWM->CH[ch].PPR = PPR_ENTIRE(period[ch]) | PPR_ACT(period[ch] * permille / 1000);
}

void pwm_stop(int ch)
{
	if (ch < 0 || ch >= PWM_CHANNELS)
		return;
	PWM->PER &= ~BV(ch);
	PWM->PCGR &= ~PCGR_GATING(ch);
	period[ch] = 0;
}
