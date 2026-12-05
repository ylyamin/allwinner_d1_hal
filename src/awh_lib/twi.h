// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: twi.h
 * Author: ylyamin
 */
#ifndef TWI_H_
#define TWI_H_

#include "platform.h"

/* Return 0 on success, -1 on error (no ACK, bus error, timeout) */
int twi_init(TWI_TypeDef *twi, uint32_t freq);
int twi_xfer(TWI_TypeDef *twi, uint8_t addr, const uint8_t *wbuf, size_t wlen, uint8_t *rbuf, size_t rlen);
int twi_write_reg(TWI_TypeDef *twi, uint8_t addr, uint8_t reg, uint8_t val);
int twi_read_reg(TWI_TypeDef *twi, uint8_t addr, uint8_t reg, uint8_t *val);
void twi_test(void);

#endif
