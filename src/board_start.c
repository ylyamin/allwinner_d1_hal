// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: board_start.c
 * Author: ylyamin
 */
#include <config.h>
#include <platform.h>
#include <log.h>
#include <ccu.h>
#include <uart.h>
#include <irq.h>
#include <twi.h>
#include <cache.h>
#include <dmac.h>
#include <audio.h>
#include <g2d.h>

extern int main(void);

void logo(void)
{
	char * soc = "NA";
	char * platform = "NA";
	char * lcd = "NA";
#ifdef BOOTLOADER
	char * image = "Bootloader";
#else
	char * image = "Application";
#endif

#if defined(CONFIG_SOC_D1H)
	soc = "D1H";
#elif defined(CONFIG_SOC_D1S)
	soc = "D1s";
#endif
#if defined(CONFIG_PLATFORM_SIPEED)
	platform = "Sipeed Lichee RV";
#elif defined(CONFIG_PLATFORM_DEVTERM)
	platform = "ClockworkPi Devterm R-01";
#elif defined(CONFIG_PLATFORM_UCONSOLE)
	platform = "ClockworkPi uConsole R-01";
#endif
#if defined(CONFIG_LCD_LVDS)
	lcd = "LVDS";
#elif defined(CONFIG_LCD_MIPI)
	lcd = "MIPI DSI";
#elif defined(CONFIG_LCD_RGB)
	lcd = "RGB";
#endif

	LOG_I("	\\ | /");
	LOG_I("	- Allwinner D1 HAL [ver: %s]",VERSION_GIT);
	LOG_I("	/ | \\");
	LOG_I("	Image: %s",image);
	LOG_I("	SoC: %s",soc);
	LOG_I("	Platform: %s",platform);
	LOG_I("	LCD: %s", lcd);
}

void board_start(void)
{
	ccu_init();
	uart_init(CONFIG_UART_NUM, CONFIG_UART_BAUDRATE);
	init_printf(NULL,uart_putc);
	logo();

/* Bootloader: only ccu, uart, logo */
#ifndef BOOTLOADER
	irq_init();

#ifdef CONFIG_USE_PMP
	csr_write_pmpaddr0((0x40000000 >> 2) | 0b011111111111111111);  //1M
	csr_write_pmpaddr1((0x40100000 >> 2) | 0b0111111111111111111); //2M
	csr_write_pmpcfg0(0x00009f9f); // LOCK | NAPOT | X | W | R
#endif

#ifdef CONFIG_USE_MMU
	csr_write_satp(0x00000000);
#endif

#ifdef CONFIG_USE_DCACHE
	dcache_enable();
#endif

#ifdef CONFIG_USE_DMAC
	dmac_init();
#endif

	uart_tx_init();     /* TX buffered: after irq and DMA init */

	twi_init(TWI0, 400000);

	g2d_init();

#ifdef CONFIG_USE_AUDIO
	audio_init();
#endif

#endif /* BOOTLOADER */

	main();
}