// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: scheduler.c
 * Author: ylyamin
 * Simple preemptive round-robin scheduler, all tasks in M-mode.
 *
 * One way in, one way out: a task stops only in a trap, and runs again only
 * by mret from its trap frame (struct trap_frame, irq.h).
 *   - preempted: CLINT machine timer every TICK_MS (mtime 24 MHz, mtimecmp)
 *   - gives up the CPU: task_yield / task_sleep_ms / task_exit do "ecall"
 * Both callbacks are given to irq.c (trap_assign: TRAP_TIMER, TRAP_ECALL);
 * irq.c knows nothing about tasks.
 *
 *   task A running ──timer / ecall──► trap_func: all regs + mepc/mstatus
 *                                      on A's stack = A's frame
 *                                      handle_trap(A frame) → scheduler_*
 *                                        A->sp = A frame, pick B
 *                                        return B->sp (B's frame)
 *                                      trap_func: sp = B frame, regs back, mret
 *   task B continues where its own trap stopped it
 *
 * A new task gets a hand-made frame at the top of its stack: mepc =
 * task_entry, a0/a1 = function/argument, MPIE = 1. Its first "resume"
 * starts it.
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
#include <uart.h>
#include "scheduler.h"

/*
 * Stack overflow check. Unused stack is filled with STACK_FILL; the lowest
 * STACK_GUARD bytes of every stack must keep it:
 * at every tick and every yield/sleep/exit, for the task leaving the CPU:
 *   - its trap frame above the guard zone? (an overflow that is happening)
 *   - guard zone intact? (an overflow that happened)
 * The ISR stack (board_start.s: C trap handlers run there, trap frames stay
 * on the task stacks) is checked the same way at every tick and yield, with
 * the sp of the handler.
 * Either fails: report and stop, before the overflow corrupts the memory
 * below the stack. "ps" shows the deepest use (high-water mark) per task
 * and for "isr".
 */
#define STACK_FILL          0xDEADBEEFU
#define STACK_GUARD         256         /* bytes */

extern char __stack[], __stack_size[]; /* boot stack of task 0 (link_app.ld) */
extern char __isr_stack[], __isr_stack_top[];  /* board_start.s */

#define TIMER_HZ            24000000UL              /* CLINT mtime clock */
#define TICK                (TIMER_HZ / 1000 * TICK_MS)

#define LOAD_TICKS          (1000 / TICK_MS)        /* CPU load period: 1 s */

enum { TASK_UNUSED, TASK_READY, TASK_SLEEPING, TASK_DEAD };

struct task {
	struct trap_frame *sp;  /* stopped task: its trap frame (= its sp), the only handle to it */
	int state;
	const char *name;
	uint8_t *stack;         /* its heap block, stack_size bytes (NULL for task 0: boot stack) */
	uint32_t runs;          /* times switched in */
	uint64_t wake_at;       /* SLEEPING: mtime to become READY */
	uintptr_t stack_lo;     /* lowest stack address (overflow side) */
	uint32_t stack_size;    /* 0: not checked */
};

static struct task tasks[TASKS_MAX];	/* in .bss → all zero = all UNUSED at boot */
static struct task *current;            /* the running task */
static struct task *idle;               /* task 0 after scheduler_start(), NULL before */
static struct task isr = { .name = "isr" };    /* not a task: only its stack, for the check and ps */
static volatile uint32_t ticks;
static uint64_t next_tick;              /* mtime of the next tick */

/* CPU load: idle time (mtime units) per LOAD_TICKS ticks */
static volatile uint64_t idle_time;     /* idle time in the current period */
static uint64_t load_start;             /* mtime the current period started */
static volatile int cpu_load = -1;      /* % of the last period, -1: not measured yet */

static struct trap_frame *schedule(struct trap_frame *frame);
static void task_entry(void (*fn)(void *), void *arg);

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

/* Machine timer interrupt (trap_assign TRAP_TIMER): next tick, then switch
 * compare: mtime >= mtimecmp
 * mip.MTIP = 1 (timer interrupt pending) and mie.MTIE = 1 and mstatus.MIE = 1
 * The interrupt stays pending until mtimecmp is moved into the future. That's why the tick handler always writes a new mtimecmp.
*/
static struct trap_frame *scheduler_tick(struct trap_frame *frame)
{
	uint64_t now = csr_read_time();

	ticks++;
	next_tick += TICK;
	if (next_tick <= now)           /* ticks missed (long interrupt): skip them */
		next_tick = now + TICK;
	mtimecmp_set(next_tick);        /* also clears the pending interrupt */

	if (ticks % LOAD_TICKS == 0) {  /* every second: load = not idle */
		uint64_t period = now - load_start;
		cpu_load = 100 - (int)(idle_time * 100 / period);
		idle_time = 0;
		load_start = now;
	}
	return schedule(frame);         /* time slice over; also wakes sleepers */
}

/* ecall from task_yield / task_sleep_ms / task_exit (trap_assign TRAP_ECALL):
 * mepc already points after the ecall */
static struct trap_frame *scheduler_ecall(struct trap_frame *frame)
{
	return schedule(frame);
}

/*
 * Stack check
 */

static inline uintptr_t sp_get(void)
{
	uintptr_t sp;
	__asm__ __volatile__("mv %0, sp" : "=r"(sp));
	return sp;
}

static void stack_fill(uintptr_t lo, uintptr_t hi)
{
	for (uint32_t *p = (uint32_t *)lo; (uintptr_t)p < hi; p++)
		*p = STACK_FILL;
}

/* Bytes ever used: from the top down to the deepest word not STACK_FILL */
static uint32_t stack_used(const struct task *t)
{
	const uint32_t *p = (const uint32_t *)t->stack_lo;
	const uint32_t *end = (const uint32_t *)(t->stack_lo + t->stack_size);

	while (p < end && *p == STACK_FILL)
		p++;
	return (uint32_t)((uintptr_t)end - (uintptr_t)p);
}

/* Report on the UART by polling and stop: memory below may be damaged */
static void __attribute__((noreturn)) stack_overflow(const struct task *t, const char *how, uintptr_t sp)
{
	csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
	uart_flush();
	tfp_printf("\nstack overflow: task \"%s\", %s, sp 0x%x, stack 0x%x..0x%x\n",
		   t->name, how, (unsigned)sp, (unsigned)t->stack_lo,
		   (unsigned)(t->stack_lo + t->stack_size));
	while (1)
		;
}

/* sp: the task's current stack pointer */
static void stack_check(const struct task *t, uintptr_t sp)
{
	const uint32_t *guard = (const uint32_t *)t->stack_lo;

	if (!t->stack_size)
		return;
	if (sp < t->stack_lo + STACK_GUARD)
		stack_overflow(t, "sp in guard zone", sp);
	for (int i = 0; i < STACK_GUARD / 4; i++)
		if (guard[i] != STACK_FILL)
			stack_overflow(t, "guard zone overwritten", sp);
}

/*
 * Scheduler
 */

/* In a trap only (interrupts off). frame: the current task's trap frame.
 * Next READY task after the current one (round robin); returns its frame,
 * trap_func resumes it. Sleepers whose time came become READY. The idle
 * task only when no other task is READY. */
static struct trap_frame *schedule(struct trap_frame *frame)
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
	/* the frame is the lowest point of prev's stack right now */
	stack_check(prev, (uintptr_t)frame);
	stack_check(&isr, sp_get());    /* this code runs on the ISR stack */

	if (!next)
		next = idle;                /* nothing to do (NULL before start) */
	if (!next || next == prev)
		return frame;               /* prev continues */

	prev->sp = frame;               /* prev resumes from here when picked again */
	current = next;
	next->runs++;
	return next->sp;
}

/* Current code becomes task 0. Tasks switch only when they yield (no tick
 * yet): created tasks run in creation order, e.g. their inits in sequence */
void scheduler_init(void)
{
	current = &tasks[0];	// (main) becomes task 0
	current->name = "main";
	current->state = TASK_READY;
	current->runs = 1;

	/* boot stack: fill its free part below sp (minus a margin for this
	 * function), interrupts off so no trap frame is there meanwhile */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;
	current->stack_size = (uint32_t)(uintptr_t)__stack_size;
	current->stack_lo = (uintptr_t)__stack - current->stack_size;
	stack_fill(current->stack_lo, sp_get() - 256);

	/* ISR stack: not in a trap now, so all of it is free */
	isr.stack_lo = (uintptr_t)__isr_stack;
	isr.stack_size = (uint32_t)(__isr_stack_top - __isr_stack);
	stack_fill(isr.stack_lo, (uintptr_t)__isr_stack_top);
	csr_set_bits_mstatus(mie);

	trap_assign(TRAP_TIMER, scheduler_tick);    /* timer off until scheduler_start() */
	trap_assign(TRAP_ECALL, scheduler_ecall);
}

/* Body of every table task: run() rounds, with its lock, period_ms apart */
static void task_loop(void *arg)
{
	const struct task_desc *d = arg;

	while (1) {
		if (d->lock)
			mutex_lock(d->lock);
		d->run();
		if (d->lock)
			mutex_unlock(d->lock);
		if (d->period_ms)
			task_sleep_ms(d->period_ms);
	}
}

/* Inits, tasks, preemption on (CLINT tick every TICK_MS), then task 0
 * becomes the idle task: runs only when no other task is READY, sleeps in
 * wfi. Never returns. */
void scheduler_start(const struct task_desc *table, int n)
{
	/* inits in table order: one after another on this task, no other task
	 * exists yet, so no locks and no ready counter are needed */
	for (int i = 0; i < n; i++)
		if (table[i].init)
			table[i].init();

	for (int i = 0; i < n; i++)
		if (table[i].run)               /* init-only line: no task */
			create_task(table[i].name, task_loop, (void *)&table[i], table[i].stack);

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

int create_task(const char *name, void (*fn)(void *), void *arg, uint32_t stack_size)
{
	struct task *t = NULL;
	int id;

	if (stack_size < TASK_STACK_MIN)
		stack_size = TASK_STACK_MIN;
	stack_size = (stack_size + 15) & ~15U;     /* sp must stay 16-byte aligned */

	/* interrupts off: the task table and the heap are shared */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	for (id = 1; id < TASKS_MAX; id++) {
		if (tasks[id].state == TASK_UNUSED || tasks[id].state == TASK_DEAD) {
			t = &tasks[id];
			break;
		}
	}
	if (t) {
		free(t->stack);             /* dead task: its stack is free now */
		t->stack = aligned_alloc(16, stack_size);
	}
	if (!t || !t->stack) {
		csr_set_bits_mstatus(mie);
		LOG_E("create_task %s: no free slot or memory", name);
		return -1;
	}

	/* hand-made trap frame at the top of the new stack, as if the task had
	 * been stopped by a trap just before task_entry(fn, arg). The first
	 * resume restores it, mret jumps to task_entry, the stack is empty. */
	struct trap_frame *f = (struct trap_frame *)(t->stack + stack_size) - 1;
	t->stack_lo = (uintptr_t)t->stack;
	t->stack_size = stack_size;
	stack_fill(t->stack_lo, (uintptr_t)f);      /* unused stack: pattern */
	memset(f, 0, sizeof(*f));
	f->mepc = (uintptr_t)task_entry;
	f->a[0] = (uintptr_t)fn;
	f->a[1] = (uintptr_t)arg;
	__asm__ __volatile__("mv %0, gp" : "=r"(f->gp));   /* same globals for all */
	__asm__ __volatile__("mv %0, tp" : "=r"(f->tp));
	/* mret: M-mode (MPP = 3), interrupts on (MPIE = 1), FPU state (FS) as now */
	f->mstatus = (csr_read_mstatus() & ~(uint64_t)MSTATUS_MIE_BIT_MASK) |
		     MSTATUS_MPIE_BIT_MASK | MSTATUS_MPP_BIT_MASK;

	t->sp = f;
	t->name = name;
	t->runs = 0;
	t->state = TASK_READY;          /* picked from the next switch on */

	csr_set_bits_mstatus(mie);
	return id;
}

/* ecall: trap into scheduler_ecall, which may run other tasks. The trap
 * saves mstatus.MIE (as MPIE) and mret restores it: when this task runs
 * again, interrupts are as they were before the ecall. */
static inline void trap_schedule(void)
{
	__asm__ __volatile__("ecall" ::: "memory");
}

void task_yield(void)
{
	trap_schedule();
}

/* SLEEPING until mtime reaches wake_at: not picked until then. Woken by the
 * next schedule() after that time, at the latest by the next tick. */
void task_sleep_ms(unsigned long ms)
{
	/* interrupts off: no tick between the state change and the ecall */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	if (current != idle) {
		current->wake_at = csr_read_time() + (uint64_t)ms * (TIMER_HZ / 1000);
		current->state = TASK_SLEEPING;
	}
	trap_schedule();
	csr_set_bits_mstatus(mie);
}

void task_exit(void)
{
	csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
	if (current != &tasks[0])
		current->state = TASK_DEAD;     /* stack freed when the slot is reused */
	trap_schedule();                    /* a dead task is never picked again */
	while (1)
		;
}

/* First code of every created task (mret from its hand-made frame):
 * fn, arg arrive in a0, a1. A task that returns ends. */
static void task_entry(void (*fn)(void *), void *arg)
{
	fn(arg);
	task_exit();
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
	small_printf(" id      name  state   runs  stack used\n");
	for (int i = 0; i < TASKS_MAX; i++) {
		if (tasks[i].state == TASK_UNUSED)
			continue;
		small_printf("%3d %9s %6s %6d  %5d of %d KB\n", i, tasks[i].name,
			     state_names[tasks[i].state], (int)tasks[i].runs,
			     (int)(stack_used(&tasks[i]) + 1023) / 1024,
			     (int)tasks[i].stack_size / 1024);
	}
	small_printf("  - %9s      -      -  %5d of %d KB\n", isr.name,
		     (int)(stack_used(&isr) + 1023) / 1024,
		     (int)isr.stack_size / 1024);
}
