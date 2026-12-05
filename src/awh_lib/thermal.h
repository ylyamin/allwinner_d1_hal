// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: thermal.h
 * Author: ylyamin
 */
#ifndef THERMAL_H_
#define THERMAL_H_

#include "platform.h"

void thermal_init(void);
int  thermal_get_temp(int *temp_c);    /* 0 / -1 if no data yet */
void thermal_test(void);

#endif
