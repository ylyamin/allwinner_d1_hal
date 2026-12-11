// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: watchdog.h
 * Author: ylyamin
 */
#ifndef WATCHDOG_H_
#define WATCHDOG_H_

#include "platform.h"

int  watchdog_start(uint32_t timeout_ms);  /* reset if not fed, 0.5..16 s: returns timeout used */
void watchdog_feed(void);
void watchdog_stop(void);
void watchdog_reset(void);                 /* system reset now, does not return */

#endif /* WATCHDOG_H_ */
