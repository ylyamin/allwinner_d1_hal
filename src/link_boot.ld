/*
 * Bootloader linker script: runs from SRAM, loaded by the D1 BROM.
 *
 * BROM loads the eGON image (header + code) to 0x20000 and jumps to it.
 * mksunxiboot puts a 0x30 byte header first and its jump lands at 0x30,
 * so the code is linked at 0x20030.
 *
 * SRAM (sun20i_d1_spl include/configs/sun20iw1p1.h):
 *   SRAM A1 0x20000-0x27FFF (32 KB) + SRAM C 0x28000-0x47FFF (128 KB),
 *   contiguous; boot0 puts its stack at 0x48000 too.
 * Loaded image (code + data) max 48 KB: the stock boot0 is 0xC000 bytes,
 * the largest size known to be loaded by BROM. bss and stack use the rest.
 *
 * Symbols needed by the shared startup (board_start.s):
 *   __stack, __bss_start__, __bss_end__, __ramnc_start__, __ramnc_end__,
 *   __image_size
 */

MEMORY
{
	SRAM : ORIGIN = 0x20030, LENGTH = 0x48000 - 0x20030
}

ENTRY(Reset_Handler)

__image_max  = 0xC000 - 0x30;   /* eGON image 48 KB minus header */
__stack_size = 16K;             /* minimum free space for the stack */

SECTIONS
{
	.text :
	{
		KEEP(*(.startup0))
		*(.text .text.*)
	} > SRAM

	.rodata : ALIGN(8)
	{
		*(.rodata .rodata.* .srodata .srodata.*)
	} > SRAM

	.data : ALIGN(8)
	{
		*(.data .data.* .sdata .sdata.*)
	} > SRAM

	__image_size = . - ORIGIN(SRAM);
	ASSERT(__image_size <= __image_max, "bootloader image larger than 48 KB")

	.bss (NOLOAD) : ALIGN(8)
	{
		__bss_start__ = .;
		*(.bss .bss.* .sbss .sbss.*)
		*(COMMON)
		. = ALIGN(8);
		__bss_end__ = .;
	} > SRAM

	/* no USB DMA memory in the bootloader: empty, startup loop does nothing */
	__ramnc_start__ = .;
	__ramnc_end__   = .;

	__stack = ORIGIN(SRAM) + LENGTH(SRAM);   /* 0x48000, top of SRAM C */
	ASSERT(. + __stack_size <= __stack, "bootloader bss + stack do not fit in SRAM")

	/DISCARD/ :
	{
		*(.eh_frame .eh_frame_hdr)
	}
}
