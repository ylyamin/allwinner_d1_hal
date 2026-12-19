// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: irq.h
 * Author: ylyamin
 */
#ifndef IRQ_H_
#define IRQ_H_

/* irq < 16: CPU-local interrupt (mcause code / mie bit), irq >= 16: PLIC source */
#define IRQ_M_SOFT   3      /* machine software interrupt (CLINT msip) */
#define IRQ_M_TIMER  7      /* machine timer interrupt (CLINT mtimecmp) */
#define IRQ_M_EXT    11     /* machine external interrupt: PLIC, dispatched in irq.c */

#include <stdint.h>

void irq_enable(int irq);
void irq_disable(int irq);
void irq_assign(int irq, void (*func)(void));
void irq_init(void);

/*
 * Trap frame: everything trap_func (board_start.s) saves on the stack of
 * the interrupted code, in the same order. mret resumes from it.
 */
struct trap_frame {
	uint64_t ra, gp, tp;            /*   0 */
	uint64_t t0, t1, t2;            /*  24 */
	uint64_t s0, s1;                /*  48 */
	uint64_t a[8];                  /*  64: a0..a7 */
	uint64_t s2_11[10];             /* 128: s2..s11 */
	uint64_t t3_6[4];               /* 208: t3..t6 */
	uint64_t ft0_7[8];              /* 240 */
	uint64_t fa[8];                 /* 304: fa0..fa7 */
	uint64_t ft8_11[4];             /* 368 */
	uint64_t fcsr;                  /* 400 */
	uint64_t mepc;                  /* 408: mret jumps here */
	uint64_t mstatus;               /* 416: MPIE/MPP become MIE/mode at mret */
	uint64_t fs[12];                /* 424: fs0..fs11 */
	uint64_t pad;                   /* 520: size multiple of 16 */
};
_Static_assert(sizeof(struct trap_frame) == 528, "must match TRAP_FRAME in board_start.s");

/*
 * Trap callbacks: get the frame of the interrupted code, return the frame
 * to resume. Returning the same frame continues the interrupted code;
 * returning another frame (saved by an earlier trap, or built by hand)
 * switches to that code. irq.c does not know who uses this (scheduler).
 *
 * Not irq_assign(): a device handler is void (*)(void) and always returns
 * to the interrupted code; only these two can resume another frame.
 */
enum trap_event {
	TRAP_ECALL,     /* "ecall" in M-mode (mcause 11). mepc is already moved
	                 * past the ecall, so the caller continues after it */
	TRAP_TIMER,     /* CLINT machine timer interrupt (mcause 7); the callback
	                 * must move mtimecmp. Used instead of irq_assign(IRQ_M_TIMER) */
	TRAP_EVENTS
};

typedef struct trap_frame *(*trap_callback_t)(struct trap_frame *frame);

/* fn NULL: back to default (ecall: exception report, timer: irq_assign handler) */
void trap_assign(enum trap_event event, trap_callback_t fn);

#endif /*IRQ_H_*/