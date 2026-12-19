/*
 * File: cache-c906.c
 */
/*
 * cache-c906.c
 * dcache_enable() based on xboot cache-c906.c,
 * Copyright(c) 2007-2023 Jianjun Jiang <8192542@qq.com>, MIT license
 *
 *   th.dcache.cpa  a0  0x0295000b //clean the line at physical address in a0
 *   th.dcache.ipa  a0  0x02a5000b //invalidate the line
 *   th.dcache.cipa a0  0x02b5000b //clean + invalidate the line
 *   th.dcache.ciall    0x0030000b //clean + invalidate the whole cache
 *   th.sync.s          0x0190000b //wait until all previous cache operations have finished
 */
#include "cache.h"
#include "platform.h"
#include "log.h"

#define L1_CACHE_BYTES  64
#define L1_DCACHE_SIZE  (32 * 1024)

/* per cache line */
#define DCACHE_RANGE_OP(insn, addr, size) do {                        \
	unsigned long a = (unsigned long)(addr) & ~(L1_CACHE_BYTES - 1UL); \
	unsigned long e = (unsigned long)(addr) + (size);                  \
	for (; a < e; a += L1_CACHE_BYTES)                                 \
		__asm__ volatile("mv a0, %0\n .long " insn                     \
			:: "r"(a) : "a0", "memory");                               \
	__asm__ volatile(".long 0x0190000b" ::: "memory");                 \
} while (0)

/* whole cache, for ranges larger than the cache (not for invalidate) */
#define DCACHE_ALL_CIALL() \
	__asm__ volatile(".long 0x0030000b\n .long 0x0190000b" ::: "memory")

/* Cache → DRAM (before a device READS) */
void dcache_clean(void *addr, unsigned long size)
{
	if (size >= L1_DCACHE_SIZE) DCACHE_ALL_CIALL();
	else DCACHE_RANGE_OP("0x0295000b", addr, size);
}

/* DRAM → cache (before the CPU reads what a device WROTE)
 *
 * Invalidate works on whole 64-byte lines. A buffer that does not start or
 * end on a line boundary shares its first/last line with other data (a
 * variable, a stack frame): a plain invalidate would throw away what the
 * CPU wrote there and not yet wrote back. So the partial edge lines are
 * cleaned + invalidated (written back first), only the lines fully inside
 * the buffer are just invalidated (as Linux dma_inv_range).
 * DMA buffers should still be 64-byte aligned and sized: an edge line
 * written back during the transfer can overwrite what the device wrote. */
void dcache_invalidate(void *addr, unsigned long size)
{
	unsigned long start = (unsigned long)addr;
	unsigned long end = start + size;
	unsigned long mask = L1_CACHE_BYTES - 1;

	if (!size)
		return;

	if (start & mask) {                     /* partial first line */
		DCACHE_RANGE_OP("0x02b5000b", start, 1);
		start = (start | mask) + 1;
	}
	if (end > start && (end & mask)) {      /* partial last line */
		DCACHE_RANGE_OP("0x02b5000b", end - 1, 1);
		end &= ~mask;
	}
	if (end > start)                        /* whole lines inside */
		DCACHE_RANGE_OP("0x02a5000b", start, end - start);
}

/* Cache → DRAM / Clean Cache (before a device READS) */
void dcache_flush(void *addr, unsigned long size)
{
	if (size >= L1_DCACHE_SIZE) DCACHE_ALL_CIALL();
	else DCACHE_RANGE_OP("0x02b5000b", addr, size);
}

void dcache_enable(void)
{
	LOG_D("dcache_enable");
	csr_write_mcor(0x70013);          /* invalidate I/D caches, BHT, BTB */
	csr_write_mhcr(0x11ff);           /* enable I/D cache */
	csr_set_bits_mxstatus(0x638000);  /* MAEE, THEADISAEE, MM, UCME, CLINTEE */
	csr_write_mhint(0x16e30c);        /* D-cache prefetch, L1 write burst */
}
