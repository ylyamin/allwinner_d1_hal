/*
 * File: smhc.h
 * SD card on SMHC0 (PF0-PF5, detect PF6), CPU FIFO transfers (no DMA)
 */
#ifndef SMHC_h_
#define SMHC_h_

#include "platform.h"

#define SMHC_BLOCK_SIZE 512

enum {
	SMHC_OK = 0,
	SMHC_ERR,
};

int    smhc_init(void);
int    smhc_card_present(void);
int    smhc_read(uint32_t sect, uint32_t blocks, uint8_t *buf);
int    smhc_write(uint32_t sect, uint32_t blocks, const uint8_t *buf);
size_t smhc_card_get_sectors(void);
void   smhc_test(void);      /* init + read test, console command "sd" */

#endif
