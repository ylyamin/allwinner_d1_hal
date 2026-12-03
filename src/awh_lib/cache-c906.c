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
#define CSR_MHCR        0x7c1
#define MHCR_DE         (1UL << 1)    /* D-cache enable */
#define MSTATUS_MIE     (1UL << 3)

#define L1_DCACHE_SIZE  (32 * 1024)

/* Range larger than the cache: one pass over all 512 lines is cheaper
 * than one op per 64 bytes of range. ciall also serves invalidate:
 * writing back other dirty lines is harmless. */
#define DCACHE_RANGE_OP(insn, addr, size) do {                        \
	if ((size) >= L1_DCACHE_SIZE) {                                    \
		__asm__ volatile(".long 0x0030000b\n .long 0x0190000b"         \
			::: "memory");                                             \
		break;                                                         \
	}                                                                  \
	unsigned long a = (unsigned long)(addr) & ~(L1_CACHE_BYTES - 1UL); \
	unsigned long e = (unsigned long)(addr) + (size);                  \
	for (; a < e; a += L1_CACHE_BYTES)                                 \
		__asm__ volatile("mv a0, %0\n .long " insn                     \
			:: "r"(a) : "a0", "memory");                               \
	__asm__ volatile(".long 0x0190000b" ::: "memory");                 \
} while (0)

void dcache_clean(void *addr, unsigned long size)
{
	DCACHE_RANGE_OP("0x0295000b", addr, size);
}

void dcache_invalidate(void *addr, unsigned long size)
{
	DCACHE_RANGE_OP("0x02a5000b", addr, size);
}

void dcache_flush(void *addr, unsigned long size)
{
	DCACHE_RANGE_OP("0x02b5000b", addr, size);
}

void dcache_enable(void)
{
	LOG_D("dcache_enable");
	csr_write_mcor(0x70013);          /* invalidate I/D caches, BHT, BTB */
	csr_write_mhcr(0x11ff);           /* enable I/D cache, write-back, write-allocate, branch prediction */
	csr_set_bits_mxstatus(0x638000);  /* MAEE, THEADISAEE, MM, UCME, CLINTEE */
	csr_write_mhint(0x16e30c);        /* D-cache prefetch, L1 write burst */
}

unsigned long dcache_disable(void)
{
	unsigned long mie;

	if (!(csr_read_mhcr() & MHCR_DE))
		return 0;

	/* One asm block with interrupts masked: nothing may dirty a cache
	 * line between "clean + invalidate all" and clearing DE */
	__asm__ volatile(
		"csrrc %0, mstatus, %1\n"
		".long 0x0030000b\n"          /* th.dcache.ciall */
		".long 0x0190000b\n"          /* th.sync.s */
		"csrc %2, %3\n"               /* mhcr.DE = 0 */
		".long 0x0190000b\n"          /* th.sync.s */
		"and %0, %0, %1\n"
		"csrs mstatus, %0\n"          /* restore MIE */
		: "=&r"(mie)
		: "r"(MSTATUS_MIE), "i"(CSR_MHCR), "r"(MHCR_DE)
		: "memory");

	return MHCR_DE;
}

void dcache_restore(unsigned long state)
{
	if (!(state & MHCR_DE))
		return;

	__asm__ volatile(
		".long 0x0020000b\n"          /* th.dcache.iall: no stale lines */
		".long 0x0190000b\n"          /* th.sync.s */
		"csrs %0, %1\n"               /* mhcr.DE = 1 */
		:: "i"(CSR_MHCR), "r"(MHCR_DE)
		: "memory");
}
