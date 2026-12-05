/* Allwinner D1 bootloader linker script: SRAM A1 + C, after 0x30 eGON header */

MEMORY
{
	SRAM : ORIGIN = 0x20030, LENGTH = 0x48000 - 0x20030
}

ENTRY(Reset_Handler)

__image_max  = 0xC000 - 0x30;
__stack_size = 16K;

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

	__ramnc_start__ = .;
	__ramnc_end__   = .;

	__stack = ORIGIN(SRAM) + LENGTH(SRAM);
	ASSERT(. + __stack_size <= __stack, "bootloader bss + stack do not fit in SRAM")

	/DISCARD/ :
	{
		*(.eh_frame .eh_frame_hdr)
	}
}
