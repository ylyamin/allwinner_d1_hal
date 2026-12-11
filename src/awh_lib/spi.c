// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: spi.c
 * Author: ylyamin
 * SPI master, polling, 8 bit: modes 0..3, MSB or LSB first. Chip select by
 * the caller (GPIO). SPI clock = CCU module clock (no divider in the D1 SPI).
 * Registers as Linux spi-sun6i (sun50i-r329, used by D1).
 * SPI1 pins: PD11 CLK, PD12 MOSI, PD13 MISO (SPI_MISO), function 4.
 */
#include "platform.h"
#include "ccu.h"
#include "gpio.h"
#include "log.h"
#include "spi.h"

/* SPI_GCR */
#define GCR_EN              BV(0)
#define GCR_MASTER          BV(1)
#define GCR_TP              BV(7)       /* pause transmit while RX FIFO full */
#define GCR_SRST            BV(31)

/* SPI_TCR */
#define TCR_CPHA            BV(0)
#define TCR_CPOL            BV(1)
#define TCR_SS_OWNER        BV(6)       /* chip select by software */
#define TCR_SS_LEVEL        BV(7)
#define TCR_DHB             BV(8)       /* discard received data */
#define TCR_SDC             BV(11)      /* sample one cycle later (>= 80 MHz) */
#define TCR_FBS             BV(12)      /* LSB first */
#define TCR_SDM             BV(13)      /* normal sample (<= 24 MHz) */
#define TCR_XCH             BV(31)      /* start, self clear */

/* SPI_ISR */
#define ISR_TC              BV(12)      /* transfer complete, write 1 to clear */

/* SPI_FCR */
#define FCR_RF_RST          BV(15)
#define FCR_TF_RST          BV(31)

/* SPI_FSR */
#define FSR_RF_CNT(x)       ((x) & 0xff)
#define FSR_TF_CNT(x)       (((x) >> 16) & 0xff)

/* SPIx_CLK_REG (CCU): source, 2^N, M + 1 */
#define CLK_SRC(x)          ((x) << 24)     /* 0 HOSC 24 MHz, 1 PLL_PERI 600 MHz */
#define CLK_N(x)            ((x) << 8)
#define CLK_M(x)            ((x) << 0)

#define FIFO_DEPTH          64
#define XFER_MAX            0xffffff
#define TIMEOUT_MS          1000

static struct gpio_t spi1_gpio[] = {
	{ .gpio = GPIOD, .pin = BV(11) | BV(12), .mode = GPIO_MODE_FNC4, .drv = GPIO_DRV_3 },   /* CLK, MOSI */
	{ .gpio = GPIOD, .pin = BV(13), .mode = GPIO_MODE_FNC4, .pupd = GPIO_PUPD_UP },         /* MISO */
};

static uint32_t tcr_cfg[2];            /* mode bits per bus, from spi_init() */

/* SPI clock = module clock (D1 SPI has no own divider): highest of
 * 24 MHz or 600 MHz / 2^N / (M + 1) <= hz, at least 187.5 kHz */
static uint32_t spi_clk_set(SPI_TypeDef *spi, uint32_t hz)
{
	uint32_t src_hz[2] = { ccu_clk_hosc_get(), ccu_perip_x1_clk_get() };
	uint32_t best = src_hz[0] / 8 / 16;
	uint32_t cfg = CLK_SRC(0) | CLK_N(3) | CLK_M(15);       /* slowest */

	for (uint32_t src = 0; src < 2; src++)
		for (uint32_t n = 0; n < 4; n++)
			for (uint32_t m = 0; m < 16; m++) {
				uint32_t f = (src_hz[src] >> n) / (m + 1);
				if (f <= hz && f > best) {
					best = f;
					cfg = CLK_SRC(src) | CLK_N(n) | CLK_M(m);
				}
			}

	ccu_spi_enable(spi, cfg);
	return best;
}

static int bus_idx(SPI_TypeDef *spi)
{
	return (spi == SPI0) ? 0 : (spi == SPI1) ? 1 : -1;
}

int spi_init(SPI_TypeDef *spi, uint32_t hz, uint32_t flags)
{
	int bus = bus_idx(spi);

	if (bus < 0 || !hz)
		return -1;
	if (spi == SPI1)
		gpio_init(spi1_gpio, (flags & SPI_MISO) ? 2 : 1);

	uint32_t real = spi_clk_set(spi, hz);

	spi->SPI_GCR = GCR_SRST;
	for (int i = 0; i < 1000 && (spi->SPI_GCR & GCR_SRST); i++)
		;
	spi->SPI_GCR = GCR_MASTER | GCR_TP | GCR_EN;

	uint32_t tcr = TCR_SS_OWNER | TCR_SS_LEVEL;
	if (flags & SPI_CPHA)      tcr |= TCR_CPHA;
	if (flags & SPI_CPOL)      tcr |= TCR_CPOL;
	if (flags & SPI_LSB_FIRST) tcr |= TCR_FBS;
	if (real <= 24000000)      tcr |= TCR_SDM;
	else if (real >= 80000000) tcr |= TCR_SDC;
	tcr_cfg[bus] = tcr;
	spi->SPI_TCR = tcr;

	LOG_D("spi%d: %u Hz, mode %u", bus, real, flags & (SPI_CPOL | SPI_CPHA));
	return (int)real;
}

/* len bytes: tx NULL sends 0xff, rx NULL discards */
int spi_xfer(SPI_TypeDef *spi, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
	int bus = bus_idx(spi);
	uint32_t sent = 0, recv = 0, rx_len = rx ? len : 0;

	if (bus < 0 || !len || len > XFER_MAX)
		return -1;

	spi->SPI_FCR = FCR_RF_RST | FCR_TF_RST;
	for (int i = 0; i < 1000 && (spi->SPI_FCR & (FCR_RF_RST | FCR_TF_RST)); i++)
		;
	spi->SPI_ISR = 0xffffffff;
	spi->SPI_TCR = tcr_cfg[bus] | (rx ? 0 : TCR_DHB);
	spi->SPI_BCC = len;             /* single mode transmit count */
	spi->SPI_MBC = len;
	spi->SPI_MTC = len;
	spi->SPI_TCR |= TCR_XCH;

	unsigned long t = get_time_ms();
	while (sent < len || recv < rx_len) {
		uint32_t fsr = spi->SPI_FSR;

		/* with RX: at most a FIFO of bytes in flight, else RX overflows */
		while (sent < len && FSR_TF_CNT(fsr) < FIFO_DEPTH &&
		       (!rx || sent - recv < FIFO_DEPTH)) {
			*(volatile uint8_t *)&spi->SPI_TXD = tx ? tx[sent] : 0xff;
			sent++;
			fsr = spi->SPI_FSR;
		}
		while (recv < rx_len && FSR_RF_CNT(spi->SPI_FSR))
			rx[recv++] = *(volatile uint8_t *)&spi->SPI_RXD;

		if (get_time_ms() - t > TIMEOUT_MS) {
			LOG_E("spi%d: timeout, %u of %u bytes", bus, sent, len);
			return -1;
		}
	}

	while (!(spi->SPI_ISR & ISR_TC))
		if (get_time_ms() - t > TIMEOUT_MS) {
			LOG_E("spi%d: no transfer complete", bus);
			return -1;
		}
	spi->SPI_ISR = ISR_TC;
	return 0;
}
