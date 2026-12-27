/* Allwinner D1 application linker script */

MEMORY
{
	RAM  : ORIGIN = 0x40000000, LENGTH = 16M
	USB  : ORIGIN = 0x41000000, LENGTH = 10M
	HEAP : ORIGIN = 0x42000000, LENGTH = 128M   /* D1H boards: 512 MB DRAM or more */
}

ENTRY(Reset_Handler)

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
		/* NES emulator state together: nes_task.c resets it for every game */
		__picnes_data_start = .;
		*PICnes.c.o(.data .data.* .sdata .sdata.*)
		__picnes_data_end = .;
		*(.data .data.* .sdata .sdata.*)
	} > RAM

	__image_size = . - ORIGIN(RAM);

	.bss (NOLOAD) : ALIGN(64)
	{
		__bss_start__ = .;
		__picnes_bss_start = .;
		*PICnes.c.o(.bss .bss.* .sbss .sbss.*)
		__picnes_bss_end = .;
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
