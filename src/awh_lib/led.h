/*
 * File: led.h
 */
#ifndef LED_H_
#define LED_H_

#include "platform.h"

void led_init(void);
void led_set(uint32_t idx, uint32_t state);

#endif

