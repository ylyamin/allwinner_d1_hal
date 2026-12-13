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

void irq_enable(int irq);
void irq_disable(int irq);
void irq_assign(int irq, void (*func)(void));
void irq_init(void);

/* Called after every interrupt is handled, before trap_func returns: a
 * scheduler may switch tasks here */
void irq_exit_assign(void (*func)(void));

#endif /*IRQ_H_*/