// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: led.h
 * Author: ylyamin
 */
#ifndef LED_H_
#define LED_H_

#include "platform.h"

/* Status LED: Lichee RV PC1. Return -1 on boards without LED */
int  led_init(void);
int  led_set(int on);
void led_test(void);

#endif
