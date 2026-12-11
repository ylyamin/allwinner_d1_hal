// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: spi.h
 * Author: ylyamin
 */
#ifndef SPI_H_
#define SPI_H_

#include "platform.h"

/* spi_init() flags: mode = CPOL | CPHA */
#define SPI_CPHA        BV(0)
#define SPI_CPOL        BV(1)
#define SPI_MODE_0      0
#define SPI_MODE_1      SPI_CPHA
#define SPI_MODE_2      SPI_CPOL
#define SPI_MODE_3      (SPI_CPOL | SPI_CPHA)
#define SPI_LSB_FIRST   BV(2)
#define SPI_MISO        BV(3)   /* also MISO pin (SPI1: PD13, DevTerm CAM_EN) */

int spi_init(SPI_TypeDef *spi, uint32_t hz, uint32_t flags);   /* real Hz / -1 */
int spi_xfer(SPI_TypeDef *spi, const uint8_t *tx, uint8_t *rx, uint32_t len);  /* 0 / -1 */

#endif /* SPI_H_ */
