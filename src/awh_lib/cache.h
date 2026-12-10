/*
 * File: cache.h
 */
#ifndef CACHE_H_
#define CACHE_H_

#include "config.h"

/* Bootloader runs without D-cache */
#if defined(CONFIG_USE_DCACHE) && !defined(BOOTLOADER)

void dcache_enable(void);

/* Range maintenance before/after DMA */
void dcache_clean(void *addr, unsigned long size);      /* CPU -> memory, before DMA reads  */
void dcache_invalidate(void *addr, unsigned long size); /* drop lines, before CPU reads DMA data */
void dcache_flush(void *addr, unsigned long size);      /* clean + invalidate */

#else /* no D-cache: nothing to do */

static inline void dcache_enable(void) {}
static inline void dcache_clean(void *addr, unsigned long size) { (void)addr; (void)size; }
static inline void dcache_invalidate(void *addr, unsigned long size) { (void)addr; (void)size; }
static inline void dcache_flush(void *addr, unsigned long size) { (void)addr; (void)size; }

#endif

#endif /* CACHE_H_ */
