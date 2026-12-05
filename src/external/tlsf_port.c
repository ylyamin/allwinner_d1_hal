/*
 * File: tlsf_port.c
 * Author: ylyamin
 *
 * tlsf without libc / libgcc
 */
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <log.h>

#define printf small_printf

#define tlsf_assert(expr) do { if (!(expr)) { \
	small_printf("tlsf assert: %s (%s:%d)\n", #expr, __FILE__, __LINE__); \
	for (;;); } } while (0)

#if defined (__riscv) && !defined (__riscv_zbb)
#undef __GNUC_PATCHLEVEL__
#endif

#include "tlsf.c"
