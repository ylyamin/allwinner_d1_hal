#pragma once
/* Heap: src/awh_lib/heap.c (TLSF), setup heap_init() in heap.h */
#include <stddef.h>

void *malloc(size_t size);
void  free(void *ptr);
void *calloc(size_t n, size_t size);
void *realloc(void *ptr, size_t size);
void *aligned_alloc(size_t align, size_t size);
