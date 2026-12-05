/*
 * File: smhc.h
 */
#ifndef SMHC_H_
#define SMHC_H_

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
void   smhc_test(void);

#endif
