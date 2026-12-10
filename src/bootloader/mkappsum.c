// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: mkappsum.c
 * Author: ylyamin
 * Host tool: write the application image checksum.
 * Header (board_start.s): 0 jump, 4 "AWHL", 8 image size, 12 checksum.
 * Checksum makes the 32-bit sum of all little-endian words of the image 0
 * (last word zero padded), checked by the bootloader.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HDR_MAGIC   4
#define HDR_SIZE    8
#define HDR_SUM     12

static uint32_t le32(const uint8_t *p, uint32_t n)
{
	uint32_t v = 0;

	for (uint32_t i = 0; i < n && i < 4; i++)
		v |= (uint32_t)p[i] << (8 * i);
	return v;
}

int main(int argc, char **argv)
{
	FILE *f;
	long len;
	uint8_t *img;

	if (argc != 2) {
		fprintf(stderr, "usage: %s application.bin\n", argv[0]);
		return 1;
	}
	f = fopen(argv[1], "r+b");
	if (!f || fseek(f, 0, SEEK_END) || (len = ftell(f)) < 16 || fseek(f, 0, SEEK_SET)) {
		fprintf(stderr, "%s: cannot open\n", argv[1]);
		return 1;
	}
	img = malloc(len);
	if (!img || fread(img, 1, len, f) != (size_t)len) {
		fprintf(stderr, "%s: cannot read\n", argv[1]);
		return 1;
	}

	uint32_t size = le32(img + HDR_SIZE, 4);
	if (memcmp(img + HDR_MAGIC, "AWHL", 4) || size < 16 || size > (uint32_t)len) {
		fprintf(stderr, "%s: no AWHL header or bad size\n", argv[1]);
		return 1;
	}

	uint32_t sum = 0;
	memset(img + HDR_SUM, 0, 4);
	for (uint32_t i = 0; i < size; i += 4)
		sum += le32(img + i, size - i);
	sum = -sum;

	uint8_t b[4] = { sum, sum >> 8, sum >> 16, sum >> 24 };
	if (fseek(f, HDR_SUM, SEEK_SET) || fwrite(b, 1, 4, f) != 4 || fclose(f)) {
		fprintf(stderr, "%s: cannot write\n", argv[1]);
		return 1;
	}
	printf("SUM %s 0x%08x\n", argv[1], sum);
	return 0;
}
