// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: timer.h
 * Author: ylyamin
 */
#ifndef TIMER_H_
#define TIMER_H_

#include "platform.h"

#define TIMER_CHANNELS  2

typedef void (*timer_handler_t)(int ch);

/* Periodic interrupt every period_us, handler called from IRQ. Return 0 / -1 */
int  timer_init(int ch, uint32_t period_us, timer_handler_t fn);
void timer_stop(int ch);
void timer_test(void);

#endif
