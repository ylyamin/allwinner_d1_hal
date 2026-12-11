// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: pwm.h
 * Author: ylyamin
 */
#ifndef PWM_H_
#define PWM_H_

#include "platform.h"

int  pwm_init(int ch, uint32_t freq_hz);    /* ch 0..7, 2 Hz..12 MHz, starts with duty 0: 0 / -1 */
void pwm_duty(int ch, uint32_t permille);   /* 0..1000 */
void pwm_stop(int ch);

#endif /* PWM_H_ */
