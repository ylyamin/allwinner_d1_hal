/*
 * Allwinner D1/F133 bare-metal linker script.
 * No libc, no libgcc, no C++ (no ctors/dtors, no exception tables).
 *
 * The image is loaded straight to RAM (xfel or boot0), so there is no
 * ROM -> RAM copy: .data is used where it was loaded.
 *
 * Symbols used by code:
 *   Reset_Handler                    entry point (.startup0, must be first)
 *   __stack                          initial sp (top of RAM)
 *   __bss_start__, __bss_end__       zeroed by board_start.s
 *   __ramnc_start__, __ramnc_end__   zeroed by board_start.s
 *   __HeapBase, __HeapLimit          tlsf pool (main.c)
 *
 * Note: __global_pointer$ is not defined, so the linker does no gp
 * relaxation (board_start.s sets gp = 0).
 */

MEMORY
{
	RAM  : ORIGIN = 0x40000000, LENGTH = 16M  /* boot0 can't load more than ~16.7M */
	USB  : ORIGIN = 0x41000000, LENGTH = 10M  /* tinyusb DMA buffers (.ramnc) */
	HEAP : ORIGIN = 0x42000000, LENGTH = 30M
}

ENTRY(Reset_Handler)

/* Minimum free space required between end of .noinit and top of RAM */
__stack_size = 64K;

SECTIONS
{
	.text :
	{
		KEEP(*(.startup0))
		*(.text .text.*)
	} > RAM

	.rodata : ALIGN(8)
	{
		*(.rodata .rodata.* .srodata .srodata.*)
	} > RAM

	.data : ALIGN(64)
	{
		*(.data .data.* .sdata .sdata.*)
	} > RAM

	/* bytes the bootloader has to load (image header in board_start.s) */
	__image_size = . - ORIGIN(RAM);

	.bss (NOLOAD) : ALIGN(64)
	{
		__bss_start__ = .;
		*(.bss .bss.* .sbss .sbss.*)
		*(COMMON)
		. = ALIGN(8);
		__bss_end__ = .;
	} > RAM

	.noinit (NOLOAD) : ALIGN(64)
	{
		*(.noinit .noinit.*)
	} > RAM

	__stack = ORIGIN(RAM) + LENGTH(RAM);
	ASSERT(. + __stack_size <= __stack, "RAM overflow: not enough space for stack")

	.ramnc (NOLOAD) : ALIGN(64)
	{
		__ramnc_start__ = .;
		*(.ramnc .ramnc.*)
		. = ALIGN(8);
		__ramnc_end__ = .;
	} > USB

	__HeapBase  = ORIGIN(HEAP);
	__HeapLimit = ORIGIN(HEAP) + LENGTH(HEAP);

	/DISCARD/ :
	{
		*(.eh_frame .eh_frame_hdr)
	}
}
