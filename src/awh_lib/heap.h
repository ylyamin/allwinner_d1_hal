// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: heap.h
 * Author: ylyamin
 * Heap setup; allocation by the standard functions (stdlib.h): malloc, free,
 * calloc, realloc, aligned_alloc (heap.c).
 */
#ifndef HEAP_H_
#define HEAP_H_

void heap_init(void);   /* before the first malloc */

#endif /* HEAP_H_ */
