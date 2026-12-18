// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: scheduler.c
 * Author: ylyamin
 * Simple preemptive round-robin scheduler, all tasks in M-mode.
 *
 * Tick: CLINT machine timer (mtime 24 MHz, mtimecmp), interrupt every
 * TICK_MS. The tick only asks for a switch (need_switch); the switch itself
 * happens when the interrupt is finished (irq_exit_assign hook), still
 * inside the interrupted task's trap:
 *
 *   task A running ──timer──► trap_func: all regs + mepc/mstatus on A's stack
 *                              handle_trap → scheduler_tick (mtimecmp += tick)
 *                              exit hook → schedule → switch_context(A, B)
 *                                 ra, s0-s11, fs0-fs11 on A's stack, A->sp saved
 *                                 sp = B->sp, B's registers back, ret into B
 *   task B continues where it stopped (in its own trap exit or task_yield)
 *
 * Task 0 "main" is the code that called scheduler_init(), it keeps the boot
 * stack. Other tasks get a stack from the heap. The tick (preemption) runs
 * from scheduler_start() on.
 */
#include <config.h>
#include <platform.h>
#include <stdlib.h>
#include <string.h>
#include <log.h>
#include <ccu.h>
#include <irq.h>
#include "scheduler.h"

/* Switch frame of switch.s: 26 words = 208 bytes */
#define SWITCH_FRAME_WORDS  26
#define SF_RA               0       /* where the task continues */
#define SF_S0               1       /* new task: function (task_start calls s0) */
#define SF_S1               2       /* new task: argument */

#define TIMER_HZ            24000000UL              /* CLINT mtime clock */
#define TICK                (TIMER_HZ / 1000 * TICK_MS)

#define LOAD_TICKS          (1000 / TICK_MS)        /* CPU load period: 1 s */

enum { TASK_UNUSED, TASK_READY, TASK_SLEEPING, TASK_DEAD };

struct task {
	uintptr_t sp;           /* saved stack pointer = the ONLY handle to a stopped task's */
	int state;
	const char *name;
	uint8_t *stack;         /* start of its 64 KB heap block (NULL for task 0: boot stack) */
	uint32_t runs;          /* times switched in */
	uint64_t wake_at;       /* SLEEPING: mtime to become READY */
};

static struct task tasks[TASKS_MAX];	/* in .bss → all zero = all UNUSED at boot */
static struct task *current;            /* the running task */
static struct task *idle;               /* task 0 after scheduler_start(), NULL before */
static volatile int need_switch;        /* set by the tick, done at interrupt exit */
static volatile uint32_t ticks;
static uint64_t next_tick;              /* mtime of the next tick */

/* CPU load: idle time (mtime units) per LOAD_TICKS ticks */
static volatile uint64_t idle_time;     /* idle time in the current period */
static uint64_t load_start;             /* mtime the current period started */
static volatile int cpu_load = -1;      /* % of the last period, -1: not measured yet */

void switch_context(uintptr_t *prev_sp, uintptr_t *next_sp);   /* switch.s */
void task_start(void);                                          /* switch.s */

/*
 * CLINT timer
 */

/* 
 The CLINT's 64-bit register is written as two 32-bit halves. 
 Between writes 2 and 3 the value is "half old, half new" and could accidentally be smaller than mtime, 
 firing an interrupt too early. 
 Setting the high half to all ones first makes the intermediate value huge, so that can't happen.
 */
static void mtimecmp_set(uint64_t t)
{
	CLINT->mtimecmphi = 0xFFFFFFFF; // 1. high half = max → compare value huge, no match possible
	CLINT->mtimecmplo = (uint32_t)t; // 2. write the low half
	CLINT->mtimecmphi = (uint32_t)(t >> 32); // 3. write the real high half → the 64-bit value is complete
}

/* Machine timer interrupt: next tick, ask for a switch 
 * compare: mtime >= mtimecmp
 * mip.MTIP = 1 (timer interrupt pending) and mie.MTIE = 1 and mstatus.MIE = 1
 * The interrupt stays pending until mtimecmp is moved into the future. That's why the tick handler always writes a new mtimecmp.
*/
static void scheduler_tick(void)
{
	uint64_t now = csr_read_time();

	ticks++;
	next_tick += TICK;
	if (next_tick <= now)           /* ticks missed (long interrupt): skip them */
		next_tick = now + TICK;
	mtimecmp_set(next_tick);        /* also clears the pending interrupt */
	need_switch = 1;                /* also wakes sleepers whose time came */

	if (ticks % LOAD_TICKS == 0) {  /* every second: load = not idle */
		uint64_t period = now - load_start;
		cpu_load = 100 - (int)(idle_time * 100 / period);
		idle_time = 0;
		load_start = now;
	}
}

/*
 * Scheduler
 */

/* Next READY task after the current one (round robin), switch to it.
 * Sleepers whose time came become READY. The idle task only when no other
 * task is READY. Interrupts must be off. */
static void schedule(void)
{
	struct task *prev = current, *next = NULL;
	uint64_t now = csr_read_time();
	int i = prev - tasks;

	for (int n = 1; n <= TASKS_MAX; n++) {      /* prev itself is checked last */
		struct task *t = &tasks[(i + n) % TASKS_MAX]; // % wraps around: 7 → 0
		if (t == idle)
			continue;
		if (t->state == TASK_SLEEPING && (int64_t)(now - t->wake_at) >= 0) //means "now is at or after wake_at". The subtraction-then-signed form stays correct even if the counter ever wraps.
			t->state = TASK_READY;
		if (t->state == TASK_READY) {
			next = t;
			break;
		}
	}
	if (!next)
		next = idle;                /* nothing to do (NULL before start) */
	if (!next || next == prev)
		return;

	current = next;
	next->runs++;
	switch_context(&prev->sp, &next->sp);
	/* prev continues here when it is picked again */
}

/* End of every interrupt (irq_exit_assign): preempt if the tick asked */
static void scheduler_irq_exit(void)
{
	if (need_switch) {
		need_switch = 0;
		schedule();
	}
}

/* Current code becomes task 0. Tasks switch only when they yield (no tick
 * yet): created tasks run in creation order, e.g. their inits in sequence */
void scheduler_init(void)
{
	current = &tasks[0];	// (main) becomes task 0
	current->name = "main";
	current->state = TASK_READY;
	current->runs = 1;

	irq_assign(IRQ_M_TIMER, scheduler_tick);
	irq_exit_assign(scheduler_irq_exit);
}

/* Preemption on (CLINT tick every TICK_MS), then task 0 becomes the idle
 * task: runs only when no other task is READY, sleeps in wfi. Never returns. */
void scheduler_start(void)
{
	next_tick = csr_read_time() + TICK;
	load_start = csr_read_time();
	mtimecmp_set(next_tick);
	irq_enable(IRQ_M_TIMER);                /* mie.MTIE = 1: machine timer interrupt on */
	LOG_I("scheduler: %d tasks max, tick %d ms", TASKS_MAX, TICK_MS);

	current->name = "idle";
	idle = current;
	task_yield();                           /* others first */

	while (1) {
		/* interrupts off around wfi: wfi still wakes on a pending interrupt,
		 * and the time is measured before the interrupt runs other tasks */
		csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
		uint64_t t = csr_read_time();
		__asm__ __volatile__("wfi");        /* CPU sleeps until an interrupt */
		idle_time += csr_read_time() - t;
		csr_set_bits_mstatus(MSTATUS_MIE_BIT_MASK);   /* the interrupt runs now */
		task_yield();
	}
}

int scheduler_cpu_load(void)
{
	return cpu_load;
}

int create_task(const char *name, void (*fn)(void *), void *arg)
{
	/* interrupts off: the task table and the heap are shared */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;
	struct task *t = NULL;
	int id;

	for (id = 1; id < TASKS_MAX; id++) {
		if (tasks[id].state == TASK_UNUSED || tasks[id].state == TASK_DEAD) {
			t = &tasks[id];
			break;
		}
	}
	if (t) {
		free(t->stack);             /* dead task: its stack is free now */
		t->stack = aligned_alloc(16, TASK_STACK_SIZE);
	}
	if (!t || !t->stack) {
		csr_set_bits_mstatus(mie);
		LOG_E("create_task %s: no free slot or memory", name);
		return -1;
	}

	/* fake switch frame at the top of the new stack: the first switch_context
	 * into this task "restores" it and ret jumps to task_start */
	uintptr_t *sp = (uintptr_t *)(t->stack + TASK_STACK_SIZE) - SWITCH_FRAME_WORDS;
	memset(sp, 0, SWITCH_FRAME_WORDS * sizeof(uintptr_t));
	sp[SF_RA] = (uintptr_t)task_start;
	sp[SF_S0] = (uintptr_t)fn;
	sp[SF_S1] = (uintptr_t)arg;

	t->sp = (uintptr_t)sp;
	t->name = name;
	t->runs = 0;
	t->state = TASK_READY;          /* picked from the next switch on */

	csr_set_bits_mstatus(mie);
	return id;
}

void task_yield(void)
{
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	need_switch = 0;
	schedule();
	csr_set_bits_mstatus(mie);      /* back in this task: interrupts as before */
}

/* SLEEPING until mtime reaches wake_at: not picked until then. Woken by the
 * next schedule() after that time, at the latest by the next tick. */
void task_sleep_ms(unsigned long ms)
{
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	if (current != idle) {
		current->wake_at = csr_read_time() + (uint64_t)ms * (TIMER_HZ / 1000);
		current->state = TASK_SLEEPING;
	}
	need_switch = 0;
	schedule();
	csr_set_bits_mstatus(mie);
}

void task_exit(void)
{
	csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
	if (current != &tasks[0])
		current->state = TASK_DEAD;     /* stack freed when the slot is reused */
	schedule();                         /* a dead task is never picked again */
	while (1)
		;
}

/* Test and set with interrupts off: on one CPU no other task can run between
 * reading "free" and writing "locked" */
void mutex_lock(struct mutex *m)
{
	while (1) {
		uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

		if (!m->locked) {
			m->locked = 1;
			csr_set_bits_mstatus(mie);
			return;
		}
		csr_set_bits_mstatus(mie);
		task_yield();               /* let the owner run and unlock */
	}
}

void mutex_unlock(struct mutex *m)
{
	m->locked = 0;
}

void scheduler_ps(void)
{
	static const char *state_names[] = { "unused", "ready", "sleep", "dead" };

	small_printf("tick %d ms, ticks %d, CPU load %d%%, running: %s\n",
		     TICK_MS, (int)ticks, cpu_load, current->name);
	small_printf(" id      name  state   runs\n");
	for (int i = 0; i < TASKS_MAX; i++) {
		if (tasks[i].state == TASK_UNUSED)
			continue;
		small_printf("%3d %9s %6s %6d\n", i, tasks[i].name,
			     state_names[tasks[i].state], (int)tasks[i].runs);
	}
}
