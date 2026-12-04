/*
 * cache-c906.c - XuanTie C906 L1 D-cache control (M-mode, no MMU)
 *
 * dcache_enable() register values from xboot (cache-c906.c):
 * Copyright(c) 2007-2023 Jianjun Jiang <8192542@qq.com>, MIT license
 *
 * T-Head cache instructions are emitted as .long, so no xthead -march is
 * needed (encodings as in Linux arch/riscv/include/asm/errata_list.h):
 *   th.dcache.cpa  a0  0x0295000b   clean line by physical address
 *   th.dcache.ipa  a0  0x02a5000b   invalidate line
 *   th.dcache.cipa a0  0x02b5000b   clean + invalidate line
 *   th.dcache.iall     0x0020000b   invalidate all
 *   th.dcache.ciall    0x0030000b   clean + invalidate all
 *   th.sync.s          0x0190000b   wait for cache operations
 */
#include <cache.h>
#include <platform.h>
#include <log.h>

#define L1_CACHE_BYTES  64
#define L1_DCACHE_SIZE  (32 * 1024)

/* One op per 64-byte line of the range, then th.sync.s */
#define DCACHE_RANGE_OP(insn, addr, size) do {                        \
	unsigned long a = (unsigned long)(addr) & ~(L1_CACHE_BYTES - 1UL); \
	unsigned long e = (unsigned long)(addr) + (size);                  \
	for (; a < e; a += L1_CACHE_BYTES)                                 \
		__asm__ volatile("mv a0, %0\n .long " insn                     \
			:: "r"(a) : "a0", "memory");                               \
	__asm__ volatile(".long 0x0190000b" ::: "memory");                 \
} while (0)

/* Range larger than the cache: one "clean + invalidate all" (512 lines) is
 * cheaper. Fine for clean/flush (writing back other dirty lines is harmless),
 * never for invalidate: it would write stale lines over DMA data. */
#define DCACHE_ALL_CIALL() \
	__asm__ volatile(".long 0x0030000b\n .long 0x0190000b" ::: "memory")

void dcache_clean(void *addr, unsigned long size)
{
	if (size >= L1_DCACHE_SIZE) DCACHE_ALL_CIALL();
	else DCACHE_RANGE_OP("0x0295000b", addr, size);
}

void dcache_invalidate(void *addr, unsigned long size)
{
	DCACHE_RANGE_OP("0x02a5000b", addr, size);
}

void dcache_flush(void *addr, unsigned long size)
{
	if (size >= L1_DCACHE_SIZE) DCACHE_ALL_CIALL();
	else DCACHE_RANGE_OP("0x02b5000b", addr, size);
}

void dcache_enable(void)
{
	LOG_D("dcache_enable");
	csr_write_mcor(0x70013);          /* invalidate I/D caches, BHT, BTB */
	csr_write_mhcr(0x11ff);           /* enable I/D cache, write-back, write-allocate, branch prediction */
	csr_set_bits_mxstatus(0x638000);  /* MAEE, THEADISAEE, MM, UCME, CLINTEE */
	csr_write_mhint(0x16e30c);        /* D-cache prefetch, L1 write burst */
}
