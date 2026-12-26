/*
 * File: smhc.c
 * SD card driver, SMHC0. Data by internal DMA (multi-block, DRAM) or CPU FIFO.
 */
#include <string.h>
#include "platform.h"
#include "ccu.h"
#include "gpio.h"
#include "log.h"
#include "cache.h"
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
#define CTRL_DMA_ENB       BV(5)
#define CTRL_FIFO_AHB      BV(31)   /* FIFO accessed by CPU */

/* SMHC_IDMAC */
#define IDMAC_SOFT_RST     BV(0)
#define IDMAC_FIX_BURST    BV(1)
#define IDMAC_ON           BV(7)

/* SMHC_IDST / SMHC_IDIE */
#define IDST_TX            BV(0)
#define IDST_RX            BV(1)
#define IDST_ERRORS        (BV(2) | BV(4) | BV(5) | BV(9))  /* bus, descriptor, summary, abnormal */

/* SMHC_FIFOTH: burst 16, RX/TX trigger level 15/240 */
#define FIFOTH_DMA         ((3U << 28) | (15 << 16) | 240)

/* IDMA descriptor config */
#define DES_DIC            BV(1)    /* no interrupt on completion */
#define DES_LAST           BV(2)
#define DES_FIRST          BV(3)
#define DES_CHAIN          BV(4)    /* next = next descriptor */
#define DES_END_RING       BV(5)
#define DES_OWN            BV(31)   /* owned by DMA */

#define DES_BUF_MAX        4096
#define DES_NUM            64       /* 256 KB per transfer */
#define DMA_MAX_BLOCKS     (DES_NUM * DES_BUF_MAX / SMHC_BLOCK_SIZE)
#define DRAM_BASE          0x40000000UL

/* Response types */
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
#define XFER_TRIES  3       /* read/write attempts */

static struct gpio_t smhc_gpio[] = {
	{ .gpio = GPIOF, .pin = BV(6), .mode = GPIO_MODE_INPUT, .pupd = GPIO_PUPD_UP },   /* card detect */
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
static uint32_t card_freq;
static uint32_t resp[4];
static uint32_t err_rint, err_status;  /* RINTSTS / STATUS at the last failed command */
static uint8_t  buf64[64] __attribute__((aligned(4)));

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

/*
 * Card clock in "new timing mode" (timing mode 1), as the Allwinner D1 SPL
 * (sun20iw1p1 mmc_bsp.c) and Linux (sun20i_d1_cfg: needs_new_timings) do:
 *   - SMHC_NTSR bit 31 = 1, sample delay (bits 5:4) = 0, DRV_DL bits 16/17 = 0
 *   - module clock (CCU) = 2 x card clock, internal divider CLKDIV[7:0] = 0
 * In the old timing mode (NTSR = 0) reads worked, but the card's CRC status
 * after a write was sampled wrong: every write failed with a data CRC error.
 * CCU SMHC0_CLK_REG: gate 31, source 26:24, N (2^N) 9:8, M (M+1) 3:0.
 */
static int smhc_clock_set(uint32_t freq)
{
	uint32_t mod = 2 * freq;
	uint32_t src_clk, src, div, n = 0;

	if (mod <= 4000000) { src = 0; src_clk = ccu_clk_hosc_get(); }       /* 24 MHz */
	else                { src = 1; src_clk = ccu_perip_x1_clk_get(); }   /* 600 MHz */

	div = (src_clk + mod - 1) / mod;                 /* round up: not faster than asked */
	if (div == 0) div = 1;
	while (div > 16 && n < 3) {                      /* M is 1..16, then pre-divide 2^N */
		n++;
		div = (div + 1) / 2;
	}
	if (div > 16) div = 16;

	SMHC0->SMHC_CLKDIV &= ~BV(16);                   /* card clock off */
	if (smhc_clock_update()) return SMHC_ERR;

	CCU->SMHC0_CLK_REG = (src << 24) | (n << 8) | (div - 1);   /* module clock off, set */
	SMHC0->SMHC_NTSR = BV(31);                       /* new timing mode, sample delay 0 */
	SMHC0->SMHC_DRV_DL &= ~(BV(16) | BV(17));        /* output delay 0 */
	CCU->SMHC0_CLK_REG |= BV(31);                    /* module clock on */
	delay_us(10);

	SMHC0->SMHC_CLKDIV &= ~0xff;                     /* internal divider: 1 */
	if (smhc_clock_update()) return SMHC_ERR;

	SMHC0->SMHC_CLKDIV |= BV(16);                    /* card clock on */
	if (smhc_clock_update()) return SMHC_ERR;

	card_freq = src_clk / (1U << n) / div / 2;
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

/*
 * Internal DMA (IDMA): chained descriptors, up to DES_BUF_MAX bytes each.
 * Buffer and descriptor addresses are written >> 2. Used for transfers of
 * more than one block into DRAM, else the CPU moves data through the FIFO.
 */
struct smhc_des {
	uint32_t config;
	uint32_t size;
	uint32_t buf;           /* >> 2 */
	uint32_t next;          /* >> 2, chain mode */
};

#ifdef BOOTLOADER
/* bootloader runs from SRAM, DMA only in DRAM: descriptors at 63 MB, after
 * all application areas (link_app.ld: up to 62 MB), inside the 64 MB of D1s */
#define des_table ((struct smhc_des *)0x43F00000UL)
#else
static struct smhc_des des_table[DES_NUM] __attribute__((aligned(64)));
#endif

/* DMA for multi-block transfers, and for ALL writes: the controller starts
 * sending data right after the command response; fed by the CPU (FIFO) the
 * FIFO is still empty then, the block goes out broken and the card answers
 * with a data CRC error (rint 0x94). With DMA the data is ready before the
 * command. Single-block reads (and 8/64 byte register reads) use the FIFO. */
static int smhc_dma_ok(const uint8_t *buf, uint32_t bytes, int write)
{
	return (uintptr_t)buf >= DRAM_BASE && !((uintptr_t)buf & 3) &&
	       (bytes > SMHC_BLOCK_SIZE || (write && bytes == SMHC_BLOCK_SIZE)) &&
	       bytes <= DES_NUM * DES_BUF_MAX;
}

static int smhc_wait_clear(volatile uint32_t *reg, uint32_t bits)
{
	unsigned long t = get_time_us();

	while (*reg & bits)
		if (get_time_us() - t > TIMEOUT_US)
			return SMHC_ERR;
	return SMHC_OK;
}

/* Before the command: descriptors, cache, DMA on */
static int smhc_dma_start(uint8_t *buf, uint32_t bytes, int write)
{
	uint32_t n = (bytes + DES_BUF_MAX - 1) / DES_BUF_MAX;

	for (uint32_t i = 0; i < n; i++) {
		int last = (i == n - 1);

		des_table[i].config = DES_OWN | DES_CHAIN | (i ? 0 : DES_FIRST) |
		                      (last ? DES_LAST | DES_END_RING : DES_DIC);
		des_table[i].size = last ? bytes - i * DES_BUF_MAX : DES_BUF_MAX;
		des_table[i].buf  = (uint32_t)(uintptr_t)(buf + i * DES_BUF_MAX) >> 2;
		des_table[i].next = last ? 0 : (uint32_t)(uintptr_t)&des_table[i + 1] >> 2;
	}
	dcache_clean(des_table, n * sizeof(struct smhc_des));
	if (write)
		dcache_clean(buf, bytes);
	else
		dcache_flush(buf, bytes);

	SMHC0->SMHC_CTRL = (SMHC0->SMHC_CTRL & ~CTRL_FIFO_AHB) | CTRL_DMA_ENB | CTRL_DMA_RST;
	if (smhc_wait_clear(&SMHC0->SMHC_CTRL, CTRL_DMA_RST))
		return SMHC_ERR;
	SMHC0->SMHC_IDMAC = IDMAC_SOFT_RST;
	if (smhc_wait_clear(&SMHC0->SMHC_IDMAC, IDMAC_SOFT_RST))
		return SMHC_ERR;
	SMHC0->SMHC_IDMAC = IDMAC_FIX_BURST | IDMAC_ON;
	SMHC0->SMHC_IDIE = write ? IDST_TX : IDST_RX;
	SMHC0->SMHC_DLBA = (uint32_t)(uintptr_t)des_table >> 2;
	SMHC0->SMHC_FIFOTH = FIFOTH_DMA;
	return SMHC_OK;
}

/* Read: wait until the DMA has written the last data to memory */
static int smhc_dma_wait_rx(void)
{
	unsigned long t = get_time_us();
	uint32_t st;

	while (!((st = SMHC0->SMHC_IDST) & (IDST_RX | IDST_ERRORS)))
		if (get_time_us() - t > TIMEOUT_US)
			return SMHC_ERR;
	return (st & IDST_ERRORS) ? SMHC_ERR : SMHC_OK;
}

/* After the transfer: DMA off, FIFO back to the CPU, fresh data for the CPU */
static void smhc_dma_stop(uint8_t *buf, uint32_t bytes, int write)
{
	SMHC0->SMHC_IDST = SMHC0->SMHC_IDST;
	SMHC0->SMHC_IDIE = 0;
	SMHC0->SMHC_IDMAC = 0;
	SMHC0->SMHC_CTRL = (SMHC0->SMHC_CTRL & ~CTRL_DMA_ENB) | CTRL_FIFO_AHB;
	if (!write)
		dcache_invalidate(buf, bytes);
}

/* Send a command, optionally with a data phase of blocks * blk_sz bytes */
static int smhc_cmd(uint32_t idx, uint32_t arg, uint32_t rtype,
					uint8_t *data, uint32_t blocks, uint32_t blk_sz, int write)
{
	uint32_t c = CMD_START | CMD_WAIT_PRE_OVER | idx;
	int dma = data && smhc_dma_ok(data, blocks * blk_sz, write);
	int ret = SMHC_OK;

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
	if (dma)
		ret = smhc_dma_start(data, blocks * blk_sz, write);
	if (ret == SMHC_OK) {
		SMHC0->SMHC_CMD = c;
		ret = smhc_wait_rint(RINT_CMD_DONE);
	}
	if (ret == SMHC_OK && data) {
		if (!dma)
			ret = smhc_fifo_xfer(data, blocks * blk_sz, write);
		if (ret == SMHC_OK)
			ret = smhc_wait_rint(blocks > 1 ? RINT_AUTO_CMD_DONE : RINT_DATA_OVER);
		if (ret == SMHC_OK && dma && !write)
			ret = smhc_dma_wait_rx();
	}
	if (dma)
		smhc_dma_stop(data, blocks * blk_sz, write);

	if (ret == SMHC_OK && (rtype & RESP_BUSY)) {
		unsigned long t = get_time_us();
		while (SMHC0->SMHC_STATUS & STATUS_CARD_BUSY)
			if (get_time_us() - t > TIMEOUT_US) { ret = SMHC_ERR; break; }
	}

	if (ret != SMHC_OK) {
		err_rint = SMHC0->SMHC_RINTSTS;     /* which error, before the reset clears it */
		err_status = SMHC0->SMHC_STATUS;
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

/* High speed 50 MHz if card supports it, else 25 MHz */
static void smhc_set_speed(void)
{
	uint32_t freq = 25000000;

	/* SCR: SD_SPEC */
	if (smhc_acmd(51, 0, R1, buf64, 8) == SMHC_OK && (buf64[0] & 0x0f) >= 1) {
		/* CMD6 check: high speed supported */
		if (smhc_cmd(6, 0x00fffff1, R1, buf64, 1, 64, 0) == SMHC_OK && (buf64[13] & BV(1))) {
			/* CMD6 switch */
			if (smhc_cmd(6, 0x80fffff1, R1, buf64, 1, 64, 0) == SMHC_OK && (buf64[16] & 0x0f) == 1)
				freq = 50000000;
		}
	}

	smhc_clock_set(freq);

	/* verify 50 MHz with a multi-block read */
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
	CCU->SMHC0_CLK_REG = BV(31);   /* module clock */
	delay_us(10);
	gpio_init(smhc_gpio, ARRAY_SIZE(smhc_gpio));

	if (!smhc_card_present())
		LOG_D("smhc: card detect pin says no card, trying anyway");

	smhc_reset();
	SMHC0->SMHC_TMOUT = 0xffffff40;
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
	} while (!(resp[0] & BV(31)));

	card_type = (resp[0] & BV(30)) ? SMHC_CARD_SDHC : SMHC_CARD_SDSC;

	if (smhc_cmd(2, 0, R2, 0, 0, 0, 0)) return SMHC_ERR;                 /* CID */
	if (smhc_cmd(3, 0, R6, 0, 0, 0, 0)) return SMHC_ERR;                 /* RCA */
	card_rca = resp[0] & 0xffff0000;

	if (smhc_cmd(9, card_rca, R2, 0, 0, 0, 0)) return SMHC_ERR;          /* CSD */
	uint32_t csd[4] = { resp[3], resp[2], resp[1], resp[0] };

	if ((csd[0] >> 30) == 0) {   /* CSD v1 (SDSC) */
		uint32_t c_size = ((csd[1] & 0x3ff) << 2) | (csd[2] >> 30);
		uint32_t mult   = (csd[2] >> 15) & 7;
		uint32_t bl_len = (csd[1] >> 16) & 0xf;
		card_sectors = ((c_size + 1) << (mult + 2) << bl_len) >> 9;
	} else {                     /* CSD v2 (SDHC/SDXC) */
		uint32_t c_size = ((csd[1] & 0x3f) << 16) | (csd[2] >> 16);
		card_sectors = (c_size + 1) * 1024;
	}

	/* select, 4 bit, 512 byte blocks, speed */
	if (smhc_cmd(7, card_rca, R1B, 0, 0, 0, 0)) return SMHC_ERR;
	if (smhc_acmd(6, 2, R1, 0, 0)) return SMHC_ERR;                      /* 4 bit */
	SMHC0->SMHC_CTYPE = 1;
	if (smhc_cmd(16, SMHC_BLOCK_SIZE, R1, 0, 0, 0, 0)) return SMHC_ERR;
	smhc_set_speed();

	LOG_I("smhc: %s card, %u MB", card_type == SMHC_CARD_SDHC ? "SDHC/SDXC" : "SDSC",
		  card_sectors / 2048);
	return SMHC_OK;
}

/* Read/write, XFER_TRIES attempts: after an error at 50 MHz the next ones at 25 MHz */
static int smhc_xfer_part(uint32_t sect, uint32_t blocks, uint8_t *buf, int write)
{
	if (card_type == SMHC_CARD_NONE || blocks == 0) return SMHC_ERR;
	uint32_t addr = (card_type == SMHC_CARD_SDHC) ? sect : sect * SMHC_BLOCK_SIZE;
	uint32_t idx  = write ? (blocks > 1 ? 25 : 24) : (blocks > 1 ? 18 : 17);
	uint32_t rt   = write ? R1B : R1;
	int ret = SMHC_ERR;

	for (int i = 0; i < XFER_TRIES && ret != SMHC_OK; i++) {
		if (i) {
			/* rint bits: 1 resp err, 6 resp crc, 7 data crc, 8 resp timeout,
			 * 9 data timeout, 13 start bit, 15 end bit (write: no crc status) */
			LOG_W("smhc: CMD%u error at %u Hz (rint 0x%x status 0x%x), retry %d",
			      idx, card_freq, err_rint, err_status, i);
			if (card_freq > 25000000)
				smhc_clock_set(25000000);
		}
		ret = smhc_cmd(idx, addr, rt, buf, blocks, SMHC_BLOCK_SIZE, write);
	}
	if (ret != SMHC_OK)
		LOG_E("smhc: CMD%u sector %u failed (rint 0x%x status 0x%x)",
		      idx, sect, err_rint, err_status);
	return ret;
}

/* In parts of DMA_MAX_BLOCKS: one descriptor table per command */
static int smhc_xfer(uint32_t sect, uint32_t blocks, uint8_t *buf, int write)
{
	if (card_type == SMHC_CARD_NONE || blocks == 0) return SMHC_ERR;

	while (blocks) {
		uint32_t n = MIN(blocks, (uint32_t)DMA_MAX_BLOCKS);

		if (smhc_xfer_part(sect, n, buf, write) != SMHC_OK)
			return SMHC_ERR;
		sect += n;
		buf += n * SMHC_BLOCK_SIZE;
		blocks -= n;
	}
	return SMHC_OK;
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

/* Console command "sd": 16 blocks by DMA, first block again by FIFO, compare */
void smhc_test(void)
{
	static uint8_t blocks[16 * SMHC_BLOCK_SIZE] __attribute__((aligned(64)));
	static uint8_t block[SMHC_BLOCK_SIZE] __attribute__((aligned(4)));
	uint32_t block_num = 100000;

	if (smhc_init() != SMHC_OK) {
		small_printf("sd: init failed\n");
		return;
	}
	small_printf("sd: %u sectors (%u MB)\n", card_sectors, card_sectors / 2048);

	unsigned long t = get_time_us();
	if (smhc_read(block_num, 16, blocks) != SMHC_OK) {
		small_printf("sd: DMA read of 16 sectors failed\n");
		return;
	}
	t = get_time_us() - t;
	if (smhc_read(block_num, 1, block) != SMHC_OK) {
		small_printf("sd: FIFO read of sector %u failed\n", block_num);
		return;
	}

	small_printf("sd: sector %u:", block_num);
	for (int i = 0; i < 10; i++)
		small_printf(" %02x", blocks[i]);
	small_printf("\nsd: 8 KB by DMA in %u us, %s\n", (unsigned)t,
	             memcmp(blocks, block, SMHC_BLOCK_SIZE) ? "MISMATCH with FIFO" : "same as FIFO, ok");
}
