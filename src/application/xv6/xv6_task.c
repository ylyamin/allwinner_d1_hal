// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: xv6_task.c
 * Author: ylyamin
 * "xv6" console command: hand the machine over to xv6 (submodule
 * xv6-riscv, built with PLATFORM=d1). One way: the HAL does not come back,
 * reset to return.
 *
 *   1. HAL quiet: interrupts off (CPU, PLIC), DMA and sound stopped, UART
 *      back to polling. USB and the display engine keep running, but only
 *      in HAL memory below 0x50000000, which xv6 does not use.
 *   2. Kernel image to 0x50000000 (its link address), D-cache written back,
 *      I-cache invalidated (it is code now).
 *   3. Jump in M-mode: xv6 start() sets up S-mode, paging, its own traps.
 *      The UART keeps the HAL's baud rate.
 */
#include <platform.h>
#include <log.h>
#include <string.h>
#include <cache.h>
#include <uart.h>
#include <dmac.h>
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#endif
#include "xv6_task.h"

#define XV6_BASE    0x50000000UL    /* KERNBASE of xv6 PLATFORM=d1 */
#define XV6_SIZE    (128UL << 20)   /* RAM xv6 uses from XV6_BASE (PHYSTOP) */

extern const char xv6_image[];          /* xv6_image.S */
extern const unsigned int xv6_image_len;

void xv6_run(void)
{
	void (*entry)(void) = (void (*)(void))XV6_BASE;

	small_printf("xv6: %u KB kernel to 0x%x, the HAL stops here (reset to return)\n",
	             xv6_image_len / 1024, (unsigned)XV6_BASE);
	uart_flush();                           /* last HAL output out, UART polling */

	/* no more HAL interrupts: CPU and PLIC (xv6 enables its own, in S-mode) */
	csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
	csr_write_mie(0);
	for (int i = 0; i < 9; i++)
		PLIC->PLIC_MIE_REGn[i] = 0;

	/* no more DMA writes anywhere */
#ifdef CONFIG_USE_AUDIO
	audio_stop();
#endif
	for (int ch = 0; ch < DMAC_CHANNELS; ch++)
		dmac_stop(ch);

	memcpy((void *)XV6_BASE, xv6_image, xv6_image_len);
	dcache_flush((void *)XV6_BASE, XV6_SIZE);   /* >= cache size: whole D-cache */
	__asm__ __volatile__(".word 0x0000100f" ::: "memory");   /* fence.i: I-cache */

	entry();                                /* M-mode, does not return */
}
