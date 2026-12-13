// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: heap.c
 * Author: ylyamin
 * Heap: C allocation functions on TLSF over the HEAP region (link_app.ld).
 * With a libc (CONFIG_NO_LIBC not set) also newlib's reentrant hooks, so
 * newlib's own functions (printf, strdup ...) use the same allocator.
 */
#include <config.h>
#include "platform.h"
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

/* Interrupts off around TLSF: tasks (scheduler) may allocate at the same time */
static inline uint64_t heap_lock(void)
{
	return csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;
}

static inline void heap_unlock(uint64_t mie)
{
	csr_set_bits_mstatus(mie);
}

void *malloc(size_t size)
{
	uint64_t mie = heap_lock();
	void *p = tlsf_malloc(pool, size);
	heap_unlock(mie);
	return p;
}

void free(void *ptr)
{
	uint64_t mie = heap_lock();
	tlsf_free(pool, ptr);
	heap_unlock(mie);
}

void *calloc(size_t n, size_t size)
{
	if (size && n > (size_t)-1 / size)
		return NULL;

	void *ptr = malloc(n * size);
	if (ptr)
		memset(ptr, 0, n * size);
	return ptr;
}

void *realloc(void *ptr, size_t size)
{
	uint64_t mie = heap_lock();
	void *p = tlsf_realloc(pool, ptr, size);
	heap_unlock(mie);
	return p;
}

/* align: power of 2 (DMA, G2D, DE buffers: 64 = cache line) */
void *aligned_alloc(size_t align, size_t size)
{
	uint64_t mie = heap_lock();
	void *p = tlsf_memalign(pool, align, size);
	heap_unlock(mie);
	return p;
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
