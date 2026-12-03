#pragma once
/* RISC-V 64 (LP64) */

typedef unsigned long size_t;
typedef long          ptrdiff_t;
typedef int           wchar_t;

typedef struct {
	long long   ll __attribute__((aligned(__alignof__(long long))));
	long double ld __attribute__((aligned(__alignof__(long double))));
} max_align_t;

#define NULL ((void *)0)
#define offsetof(type, member) __builtin_offsetof(type, member)
