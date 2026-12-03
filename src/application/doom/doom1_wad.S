/*
 * Embed doom1.wad (from the puredoom submodule) at build time.
 * Provides:
 *   const unsigned char doom1_wad[];
 *   const unsigned int  doom1_wad_len;
 */
	.section .rodata.doom1_wad, "a"
	.balign 8
	.global doom1_wad
doom1_wad:
	.incbin "src/external/puredoom/doom1.wad"
doom1_wad_end:

	.balign 4
	.global doom1_wad_len
doom1_wad_len:
	.4byte doom1_wad_end - doom1_wad
