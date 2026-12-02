/*
 * File: tlsf_port.c
 * Author: ylyamin
 *
 * Builds the tlsf submodule without libc / libgcc, without patching it:
 *  - printf      -> small_printf
 *  - tlsf_assert -> log + halt (instead of libc assert/abort)
 *  - ffs/fls     -> tlsf's generic C fallback. The C906 has no Zbb, so the
 *                   gcc builtins would become calls to libc ffs() and
 *                   libgcc __clzdi2. tlsf selects its gcc branch only when
 *                   __GNUC_PATCHLEVEL__ is defined; undefining it here
 *                   makes it use the generic implementation.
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
