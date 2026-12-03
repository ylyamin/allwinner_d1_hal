#ifndef __RISCV64_CACHE_H__
#define __RISCV64_CACHE_H__

#include <config.h>

#ifdef CONFIG_USE_DCACHE

void dcache_enable(void);

/* Turn D-cache off (write back + invalidate all first), return previous state.
 * Use around code that shares memory with DMA masters lacking cache
 * maintenance (USB EHCI/OHCI):
 *     unsigned long s = dcache_disable();  ...  dcache_restore(s);
 * Nesting is fine (ISR inside a disabled region). */
unsigned long dcache_disable(void);
void dcache_restore(unsigned long state);

/* Range maintenance before/after DMA */
void dcache_clean(void *addr, unsigned long size);      /* CPU -> memory, before DMA reads  */
void dcache_invalidate(void *addr, unsigned long size); /* drop lines, before CPU reads DMA data */
void dcache_flush(void *addr, unsigned long size);      /* clean + invalidate */

#else /* no D-cache: nothing to do */

static inline void dcache_enable(void) {}
static inline unsigned long dcache_disable(void) { return 0; }
static inline void dcache_restore(unsigned long state) { (void)state; }
static inline void dcache_clean(void *addr, unsigned long size) { (void)addr; (void)size; }
static inline void dcache_invalidate(void *addr, unsigned long size) { (void)addr; (void)size; }
static inline void dcache_flush(void *addr, unsigned long size) { (void)addr; (void)size; }

#endif

#endif /* __RISCV64_CACHE_H__ */
