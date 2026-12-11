// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: heap.c
 * Author: ylyamin
 * Heap: C allocation functions on TLSF over the HEAP region (link_app.ld).
 * With a libc (CONFIG_NO_LIBC not set) also newlib's reentrant hooks, so
 * newlib's own functions (printf, strdup ...) use the same allocator.
 */
#include <config.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "tlsf.h"
#include "log.h"
#include "heap.h"

extern unsigned char __HeapBase;
extern unsigned char __HeapLimit;

static tlsf_t pool;

void heap_init(void)
{
	size_t size = (size_t)(&__HeapLimit - &__HeapBase);

	pool = tlsf_create_with_pool((void *)&__HeapBase, size);
	LOG_I("heap: %u KB @ 0x%08x", (unsigned)(size / 1024), (unsigned)(uintptr_t)&__HeapBase);
}

void *malloc(size_t size)
{
	return tlsf_malloc(pool, size);
}

void free(void *ptr)
{
	tlsf_free(pool, ptr);
}

void *calloc(size_t n, size_t size)
{
	if (size && n > (size_t)-1 / size)
		return NULL;

	void *ptr = tlsf_malloc(pool, n * size);
	if (ptr)
		memset(ptr, 0, n * size);
	return ptr;
}

void *realloc(void *ptr, size_t size)
{
	return tlsf_realloc(pool, ptr, size);
}

/* align: power of 2 (DMA, G2D, DE buffers: 64 = cache line) */
void *aligned_alloc(size_t align, size_t size)
{
	return tlsf_memalign(pool, align, size);
}

#ifndef CONFIG_NO_LIBC
/* newlib: replace its allocator, its internal calls go through these */
#include <reent.h>

void *_malloc_r(struct _reent *r, size_t size)
{
	(void)r;
	return malloc(size);
}

void _free_r(struct _reent *r, void *ptr)
{
	(void)r;
	free(ptr);
}

void *_calloc_r(struct _reent *r, size_t n, size_t size)
{
	(void)r;
	return calloc(n, size);
}

void *_realloc_r(struct _reent *r, void *ptr, size_t size)
{
	(void)r;
	return realloc(ptr, size);
}

void *_memalign_r(struct _reent *r, size_t align, size_t size)
{
	(void)r;
	return aligned_alloc(align, size);
}
#endif
