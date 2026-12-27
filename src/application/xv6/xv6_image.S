/* xv6 kernel (submodule xv6-riscv, PLATFORM=d1, fs.img built in), copied
 * to 0x50000000 and started by the "xv6" command (xv6_task.c) */
	.section .rodata.xv6_image, "a"
	.balign 8
	.global xv6_image
xv6_image:
	.incbin XV6_IMAGE       /* path from the Makefile: built in BUILD_DIR/xv6 */
xv6_image_end:

	.balign 4
	.global xv6_image_len
xv6_image_len:
	.4byte xv6_image_end - xv6_image
