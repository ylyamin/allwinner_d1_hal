/*
 * File: smhc.c
 * SD card driver for SMHC0 (Synopsys DesignWare MMC derivative).
 * Data goes through the controller FIFO by CPU (no IDMAC), so D-cache
 * needs no maintenance.
 */
#include <string.h>
#include "platform.h"
#include "ccu.h"
#include "gpio.h"
#include "log.h"
#include "smhc.h"

/* SMHC_CMD */
#define CMD_START          BV(31)
#define CMD_UPDATE_CLK     BV(21)
#define CMD_SEND_INIT_SEQ  BV(15)
#define CMD_WAIT_PRE_OVER  BV(13)
#define CMD_STOP_ABORT     BV(12)   /* auto CMD12 after multi-block */
#define CMD_DATA_WRITE     BV(10)
#define CMD_DATA_TRANS     BV(9)
#define CMD_CHK_RESP_CRC   BV(8)
#define CMD_LONG_RESP      BV(7)
#define CMD_RESP_RCV       BV(6)

/* SMHC_RINTSTS */
#define RINT_RESP_ERR      BV(1)
#define RINT_CMD_DONE      BV(2)
#define RINT_DATA_OVER     BV(3)
#define RINT_RESP_CRC_ERR  BV(6)
#define RINT_DATA_CRC_ERR  BV(7)
#define RINT_RESP_TIMEOUT  BV(8)
#define RINT_DATA_TIMEOUT  BV(9)
#define RINT_START_BIT_ERR BV(13)
#define RINT_AUTO_CMD_DONE BV(14)
#define RINT_END_BIT_ERR   BV(15)
#define RINT_ERRORS        (RINT_RESP_ERR | RINT_RESP_CRC_ERR | RINT_DATA_CRC_ERR | \
                            RINT_RESP_TIMEOUT | RINT_DATA_TIMEOUT | \
                            RINT_START_BIT_ERR | RINT_END_BIT_ERR)

/* SMHC_STATUS */
#define STATUS_FIFO_EMPTY  BV(2)
#define STATUS_FIFO_FULL   BV(3)
#define STATUS_CARD_BUSY   BV(9)

/* SMHC_CTRL */
#define CTRL_SOFT_RST      BV(0)
#define CTRL_FIFO_RST      BV(1)
#define CTRL_DMA_RST       BV(2)
#define CTRL_FIFO_AHB      BV(31)   /* FIFO accessed by CPU */

/* Response types: R1/R6/R7 = SHORT|CRC, R1b = +BUSY, R2 = LONG|CRC, R3 = SHORT */
#define RESP_NONE   0
#define RESP_SHORT  BV(0)
#define RESP_LONG   BV(1)
#define RESP_CRC    BV(2)
#define RESP_BUSY   BV(3)
#define R1          (RESP_SHORT | RESP_CRC)
#define R1B         (R1 | RESP_BUSY)
#define R2          (RESP_LONG | RESP_CRC)
#define R3          (RESP_SHORT)
#define R6          R1
#define R7          R1

#define TIMEOUT_US  500000

static struct gpio_t smhc_gpio[] = {
	{ .gpio = GPIOF, .pin = BV(6), .mode = GPIO_MODE_INPUT, .pupd = GPIO_PUPD_UP },   /* card detect, low = card */
	{ .gpio = GPIOF, .pin = 0x3f,  .mode = GPIO_MODE_FNC2,  .pupd = GPIO_PUPD_UP, .drv = GPIO_DRV_3 }, /* PF0-PF5 */
};

enum smhc_card_t {
	SMHC_CARD_NONE = 0,
	SMHC_CARD_SDSC,     /* <= 2 GB, byte addressed */
	SMHC_CARD_SDHC,     /* SDHC/SDXC, block addressed */
};

static enum smhc_card_t card_type;
static uint32_t card_rca;
static uint32_t card_sectors;
static uint32_t card_freq;      /* requested card clock, Hz */
static uint32_t resp[4];
static uint8_t  buf64[64] __attribute__((aligned(4)));

/* ---------- low level ---------- */

static void smhc_reset(void)
{
	SMHC0->SMHC_CTRL = CTRL_SOFT_RST | CTRL_FIFO_RST | CTRL_DMA_RST;
	unsigned long t = get_time_us();
	while ((SMHC0->SMHC_CTRL & (CTRL_SOFT_RST | CTRL_FIFO_RST | CTRL_DMA_RST)) &&
	       get_time_us() - t < TIMEOUT_US);
	SMHC0->SMHC_CTRL |= CTRL_FIFO_AHB;
	SMHC0->SMHC_RINTSTS = 0xffffffff;
}

static int smhc_clock_update(void)
{
	SMHC0->SMHC_CMD = CMD_START | CMD_UPDATE_CLK | CMD_WAIT_PRE_OVER;
	unsigned long t = get_time_us();
	while (SMHC0->SMHC_CMD & CMD_START) {
		if (get_time_us() - t > TIMEOUT_US) {
			LOG_E("smhc: clock update timeout");
			return SMHC_ERR;
		}
	}
	SMHC0->SMHC_RINTSTS = 0xffffffff;
	return SMHC_OK;
}

/* card clock = module clock / (2 * div) */
static int smhc_clock_set(uint32_t freq)
{
	uint32_t src_clk, src;

	if (freq <= 400000) { src = 0; src_clk = ccu_clk_hosc_get(); }       /* 24 MHz */
	else                { src = 1; src_clk = ccu_perip_x1_clk_get(); }   /* 600 MHz */

	/* Module clock first (source, N = M = 1): the controller executes
	 * "update clock" commands in this clock domain, without it they hang */
	CCU->SMHC0_CLK_REG = BV(31) | (src << 24);
	delay_us(10);

	SMHC0->SMHC_CLKDIV &= ~BV(16);                   /* card clock off */
	if (smhc_clock_update()) return SMHC_ERR;

	uint32_t div = (src_clk + 2 * freq - 1) / (2 * freq);
	if (div > 0xff) div = 0xff;

	SMHC0->SMHC_CLKDIV = div;
	if (smhc_clock_update()) return SMHC_ERR;

	SMHC0->SMHC_CLKDIV |= BV(16);                    /* card clock on */
	if (smhc_clock_update()) return SMHC_ERR;

	card_freq = freq;
	return SMHC_OK;
}

static int smhc_wait_rint(uint32_t done)
{
	unsigned long t = get_time_us();
	uint32_t st;
	while (!((st = SMHC0->SMHC_RINTSTS) & (done | RINT_ERRORS))) {
		if (get_time_us() - t > TIMEOUT_US)
			return SMHC_ERR;
	}
	return (st & RINT_ERRORS) ? SMHC_ERR : SMHC_OK;
}

static int smhc_fifo_xfer(uint8_t *buf, uint32_t bytes, int write)
{
	uint32_t wait_flag = write ? STATUS_FIFO_FULL : STATUS_FIFO_EMPTY;

	for (uint32_t i = 0; i < bytes; i += 4) {
		unsigned long t = get_time_us();
		while (SMHC0->SMHC_STATUS & wait_flag) {
			if ((SMHC0->SMHC_RINTSTS & RINT_ERRORS) || get_time_us() - t > TIMEOUT_US)
				return SMHC_ERR;
		}
		uint32_t w;
		if (write) { memcpy(&w, buf + i, 4); SMHC0->SMHC_FIFO = w; }
		else       { w = SMHC0->SMHC_FIFO; memcpy(buf + i, &w, 4); }
	}
	return SMHC_OK;
}

/* Send a command, optionally with a data phase of blocks * blk_sz bytes */
static int smhc_cmd(uint32_t idx, uint32_t arg, uint32_t rtype,
                    uint8_t *data, uint32_t blocks, uint32_t blk_sz, int write)
{
	uint32_t c = CMD_START | CMD_WAIT_PRE_OVER | idx;

	if (idx == 0)               c |= CMD_SEND_INIT_SEQ;
	if (rtype & (RESP_SHORT | RESP_LONG)) c |= CMD_RESP_RCV;
	if (rtype & RESP_LONG)      c |= CMD_LONG_RESP;
	if (rtype & RESP_CRC)       c |= CMD_CHK_RESP_CRC;

	if (data) {
		c |= CMD_DATA_TRANS;
		if (write)      c |= CMD_DATA_WRITE;
		if (blocks > 1) c |= CMD_STOP_ABORT;
		SMHC0->SMHC_BLKSIZ = blk_sz;
		SMHC0->SMHC_BYTCNT = blocks * blk_sz;
	}

	SMHC0->SMHC_RINTSTS = 0xffffffff;
	SMHC0->SMHC_CMDARG = arg;
	SMHC0->SMHC_CMD = c;

	int ret = smhc_wait_rint(RINT_CMD_DONE);
	if (ret == SMHC_OK && data) {
		ret = smhc_fifo_xfer(data, blocks * blk_sz, write);
		if (ret == SMHC_OK)
			ret = smhc_wait_rint(blocks > 1 ? RINT_AUTO_CMD_DONE : RINT_DATA_OVER);
	}

	if (ret == SMHC_OK && (rtype & RESP_BUSY)) {
		unsigned long t = get_time_us();
		while (SMHC0->SMHC_STATUS & STATUS_CARD_BUSY)
			if (get_time_us() - t > TIMEOUT_US) { ret = SMHC_ERR; break; }
	}

	if (ret != SMHC_OK) {
		smhc_reset();
		smhc_clock_update();
		return SMHC_ERR;
	}

	resp[0] = SMHC0->SMHC_RESP0;
	resp[1] = SMHC0->SMHC_RESP1;
	resp[2] = SMHC0->SMHC_RESP2;
	resp[3] = SMHC0->SMHC_RESP3;
	SMHC0->SMHC_RINTSTS = 0xffffffff;
	return SMHC_OK;
}

static int smhc_acmd(uint32_t idx, uint32_t arg, uint32_t rtype,
                     uint8_t *data, uint32_t blk_sz)
{
	if (smhc_cmd(55, card_rca, R1, 0, 0, 0, 0)) return SMHC_ERR;
	return smhc_cmd(idx, arg, rtype, data, data ? 1 : 0, blk_sz, 0);
}

/* ---------- card setup ---------- */

/* SD high speed (50 MHz) needs CMD6 switch; otherwise 25 MHz max */
static void smhc_set_speed(void)
{
	uint32_t freq = 25000000;

	/* SCR: byte 0 low nibble = SD_SPEC, CMD6 exists since SD 1.10 (spec >= 1) */
	if (smhc_acmd(51, 0, R1, buf64, 8) == SMHC_OK && (buf64[0] & 0x0f) >= 1) {
		/* Check mode: group 1 function 1 (high speed) supported? byte 13 bit 1 */
		if (smhc_cmd(6, 0x00fffff1, R1, buf64, 1, 64, 0) == SMHC_OK && (buf64[13] & BV(1))) {
			/* Switch mode: result in byte 16 low nibble */
			if (smhc_cmd(6, 0x80fffff1, R1, buf64, 1, 64, 0) == SMHC_OK && (buf64[16] & 0x0f) == 1)
				freq = 50000000;
		}
	}

	smhc_clock_set(freq);

	/* 50 MHz may need sample delay tuning: verify with a multi-block read
	 * (single blocks can pass while long transfers get CRC errors) */
	static uint8_t blk[8 * SMHC_BLOCK_SIZE] __attribute__((aligned(4)));
	if (freq > 25000000 && smhc_read(0, 8, blk) != SMHC_OK) {
		LOG_W("smhc: read failed at %u Hz, using 25 MHz", freq);
		smhc_clock_set(25000000);
	}
}

int smhc_card_present(void)
{
	return gpio_get(&smhc_gpio[0]) == GPIO_RESET;
}

int smhc_init(void)
{
	card_type = SMHC_CARD_NONE;
	card_rca = 0;
	card_sectors = 0;

	CCU->SMHC_BGR_REG |= BV(16);   /* de-assert reset */
	CCU->SMHC_BGR_REG |= BV(0);    /* bus clock gate */
	CCU->SMHC0_CLK_REG = BV(31);   /* module clock on (HOSC 24 MHz), needed by soft reset */
	delay_us(10);
	gpio_init(smhc_gpio, ARRAY_SIZE(smhc_gpio));

	if (!smhc_card_present())
		LOG_W("smhc: card detect pin says no card, trying anyway");

	smhc_reset();
	SMHC0->SMHC_TMOUT = 0xffffff40;   /* data timeout max, response timeout 0x40 */
	SMHC0->SMHC_CTYPE = 0;            /* 1 bit */
	if (smhc_clock_set(400000)) return SMHC_ERR;

	/* Identification */
	smhc_cmd(0, 0, RESP_NONE, 0, 0, 0, 0);
	delay_ms(1);

	int v2 = smhc_cmd(8, 0x1aa, R7, 0, 0, 0, 0) == SMHC_OK && (resp[0] & 0xfff) == 0x1aa;

	unsigned long t = get_time_us();
	do {
		if (smhc_acmd(41, v2 ? 0x40ff8000 : 0x00ff8000, R3, 0, 0)) {
			LOG_E("smhc: no SD card (ACMD41 failed)");
			return SMHC_ERR;
		}
		if (get_time_us() - t > 1000000) {
			LOG_E("smhc: card not ready");
			return SMHC_ERR;
		}
	} while (!(resp[0] & BV(31)));     /* OCR busy bit: 1 = ready */

	card_type = (resp[0] & BV(30)) ? SMHC_CARD_SDHC : SMHC_CARD_SDSC;

	if (smhc_cmd(2, 0, R2, 0, 0, 0, 0)) return SMHC_ERR;                 /* CID */
	if (smhc_cmd(3, 0, R6, 0, 0, 0, 0)) return SMHC_ERR;                 /* RCA */
	card_rca = resp[0] & 0xffff0000;

	if (smhc_cmd(9, card_rca, R2, 0, 0, 0, 0)) return SMHC_ERR;          /* CSD */
	uint32_t csd[4] = { resp[3], resp[2], resp[1], resp[0] };            /* csd[0] = bits 127:96 */

	if ((csd[0] >> 30) == 0) {   /* CSD v1 (SDSC) */
		uint32_t c_size = ((csd[1] & 0x3ff) << 2) | (csd[2] >> 30);
		uint32_t mult   = (csd[2] >> 15) & 7;
		uint32_t bl_len = (csd[1] >> 16) & 0xf;
		card_sectors = ((c_size + 1) << (mult + 2) << bl_len) >> 9;
	} else {                     /* CSD v2 (SDHC/SDXC): (C_SIZE + 1) * 512 KB */
		uint32_t c_size = ((csd[1] & 0x3f) << 16) | (csd[2] >> 16);
		card_sectors = (c_size + 1) * 1024;
	}

	/* Transfer state: select, 4 bit bus, 512 byte blocks, max speed */
	if (smhc_cmd(7, card_rca, R1B, 0, 0, 0, 0)) return SMHC_ERR;
	if (smhc_acmd(6, 2, R1, 0, 0)) return SMHC_ERR;                      /* 4 bit */
	SMHC0->SMHC_CTYPE = 1;
	if (smhc_cmd(16, SMHC_BLOCK_SIZE, R1, 0, 0, 0, 0)) return SMHC_ERR;
	smhc_set_speed();

	LOG_I("smhc: %s card, %u MB", card_type == SMHC_CARD_SDHC ? "SDHC/SDXC" : "SDSC",
	      card_sectors / 2048);
	return SMHC_OK;
}

/* ---------- data ---------- */

/* Read/write; on error above 25 MHz drop to 25 MHz (default speed, no
 * timing tuning needed) and retry once */
static int smhc_xfer(uint32_t sect, uint32_t blocks, uint8_t *buf, int write)
{
	if (card_type == SMHC_CARD_NONE || blocks == 0) return SMHC_ERR;
	uint32_t addr = (card_type == SMHC_CARD_SDHC) ? sect : sect * SMHC_BLOCK_SIZE;
	uint32_t idx  = write ? (blocks > 1 ? 25 : 24) : (blocks > 1 ? 18 : 17);
	uint32_t rt   = write ? R1B : R1;   /* R1B: wait until the card finished programming */

	int ret = smhc_cmd(idx, addr, rt, buf, blocks, SMHC_BLOCK_SIZE, write);
	if (ret != SMHC_OK && card_freq > 25000000) {
		LOG_W("smhc: CMD%u error at %u Hz, retry at 25 MHz", idx, card_freq);
		if (smhc_clock_set(25000000) == SMHC_OK)
			ret = smhc_cmd(idx, addr, rt, buf, blocks, SMHC_BLOCK_SIZE, write);
	}
	return ret;
}

int smhc_read(uint32_t sect, uint32_t blocks, uint8_t *buf)
{
	return smhc_xfer(sect, blocks, buf, 0);
}

int smhc_write(uint32_t sect, uint32_t blocks, const uint8_t *buf)
{
	return smhc_xfer(sect, blocks, (uint8_t *)buf, 1);
}

size_t smhc_card_get_sectors(void) { return card_sectors; }

/* ---------- test (console command "sd") ---------- */

/* Init the card, read one sector and print its first bytes */
void smhc_test(void)
{
	static uint8_t block[SMHC_BLOCK_SIZE] __attribute__((aligned(4)));
	uint32_t block_num = 100000;

	if (smhc_init() != SMHC_OK) {
		small_printf("sd: init failed\n");
		return;
	}
	small_printf("sd: %u sectors (%u MB)\n", card_sectors, card_sectors / 2048);

	if (smhc_read(block_num, 1, block) != SMHC_OK) {
		small_printf("sd: read sector %u failed\n", block_num);
		return;
	}
	small_printf("sd: sector %u:", block_num);
	for (int i = 0; i < 10; i++)
		small_printf(" %02x", block[i]);
	small_printf("\n");
}
