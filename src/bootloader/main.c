// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: main.c
 * Author: ylyamin
 * Bootloader: init DRAM, load application from SD, jump
 */
#include <string.h>
#include <platform.h>
#include <log.h>
#include <smhc.h>

#define APP_ADDR       0x40000000UL
#define APP_SECTOR     32800
#define APP_MAGIC      "AWHL"

extern unsigned int dram_init(void);

static void halt(const char *msg)
{
	LOG_E("boot: %s, halt", msg);
	for (;;)
		__asm__ volatile("wfi");
}

void main(void)
{
	uint8_t *app = (uint8_t *)APP_ADDR;
	uint32_t size, dram_mb;

	dram_mb = dram_init();
	if (dram_mb == 0)
		halt("DRAM init failed");

	if (smhc_init() != SMHC_OK)
		halt("SD init failed");

	/* image header */
	if (smhc_read(APP_SECTOR, 1, app) != SMHC_OK)
		halt("SD read failed");

	if (memcmp(app + 4, APP_MAGIC, 4) != 0)
		halt("no application image on SD");

	memcpy(&size, app + 8, 4);
	if (size == 0 || size > dram_mb * 1024UL * 1024UL)
		halt("bad application size");

	LOG_I("boot: loading %u KB from sector %u", size / 1024, APP_SECTOR);
	if (smhc_read(APP_SECTOR, (size + SMHC_BLOCK_SIZE - 1) / SMHC_BLOCK_SIZE, app) != SMHC_OK)
		halt("SD read failed");

	LOG_I("boot: jump to 0x%08x", (uint32_t)APP_ADDR);

	__asm__ volatile(".4byte 0x0000100f" ::: "memory");	/* fence.i */

	((void (*)(void))APP_ADDR)();
}
