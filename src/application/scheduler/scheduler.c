// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: scheduler.c
 * Author: ylyamin
 * Simple preemptive round-robin scheduler, all tasks in M-mode.
 *
 * ============================================================================
 *  BEGINNER'S GUIDE: what is a task, a context, a scheduler?
 * ============================================================================
 *
 * The D1 has ONE CPU core. It can run only one piece of code at a time. Still
 * we want several "programs" at once: draw the console, read the USB
 * keyboard, play Doom... A scheduler gives the illusion that they all run at
 * the same time by switching between them very often (every 10 ms here).
 *
 * TASK: one of those "programs". It is just a C function (usually an endless
 * loop) plus its OWN STACK. The stack is where a function keeps its local
 * variables and the return addresses of the functions that called it. Two
 * tasks can never share a stack: each one is in the middle of its own chain
 * of function calls.
 *
 * CONTEXT: everything the CPU needs to continue a task exactly where it
 * stopped:
 *   - the 31 integer registers x1..x31 (ra, sp, gp, tp, t0-t6, s0-s11, a0-a7)
 *   - the 32 floating point registers f0..f31 and fcsr
 *   - mepc: the address of the next instruction to run
 *   - mstatus: e.g. were interrupts on
 * If we save all of that to memory and later load it back, the task never
 * notices it was stopped. Saving one task's context and loading another's is
 * a CONTEXT SWITCH.
 *
 * TRAP: the RISC-V way to leave normal code and jump to a handler. Two kinds:
 *   - interrupt: from hardware, e.g. the timer says "10 ms passed"
 *   - exception: from the instruction itself, e.g. "ecall" (a call to the OS)
 * On a trap the CPU itself: stores the interrupted address in mepc, turns
 * interrupts off (mstatus.MIE = 0, old value kept in mstatus.MPIE) and jumps
 * to mtvec = trap_func (board_start.s). trap_func saves the whole context on
 * the stack: that block of memory is the TRAP FRAME (struct trap_frame,
 * irq.h). At the end trap_func loads a context back and executes "mret":
 * jump to mepc, interrupts back as they were (MIE = MPIE).
 *
 * THE TRICK of this scheduler: trap_func asks C "which frame shall I load
 * back?". Normally the answer is "the same one" (the interrupted code just
 * continues). The scheduler can answer "the frame of ANOTHER task": then
 * trap_func loads that task's registers and mret jumps into that task. That
 * is the whole context switch. So:
 *
 * One way in, one way out: a task stops only in a trap, and runs again only
 * by mret from its trap frame (struct trap_frame, irq.h).
 *   - preempted: CLINT machine timer every TICK_MS (mtime 24 MHz, mtimecmp)
 *     ("preemptive": the task is stopped even if it does not want to)
 *   - gives up the CPU: task_yield / task_sleep_ms / task_exit do "ecall"
 *     ("cooperative": the task itself says "someone else can run now")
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
 * A stopped task is therefore nothing more than a pointer to its trap frame
 * (struct task.sp). Its registers are in that frame, on its own stack.
 *
 * A new task gets a hand-made frame at the top of its stack: mepc =
 * task_entry, a0/a1 = function/argument, MPIE = 1. Its first "resume"
 * starts it. (It looks to trap_func like a task that was stopped just before
 * its first instruction.)
 *
 * ROUND ROBIN: the tasks take turns in a circle: 1, 2, 3, ..., 7, 0, 1, ...
 * A task that sleeps is skipped until its wake-up time.
 *
 * IDLE TASK: when every task sleeps, the CPU must still run something. The
 * idle task (task 0 after scheduler_start) runs "wfi" (wait for interrupt):
 * the CPU sleeps until the next interrupt. The time spent there is the idle
 * time; CPU load = 100% - idle %.
 *
 * Task 0 "main" is the code that called scheduler_init(), it keeps the boot
 * stack. Other tasks get a stack from the heap. The tick (preemption) runs
 * from scheduler_start() on.
 */
#include <config.h>     /* CONFIG_xxx switches from config.mk */
#include <platform.h>   /* registers (CLINT), CSR access functions (csr_read_...) */
#include <stdlib.h>     /* aligned_alloc, free: task stacks come from the heap */
#include <string.h>     /* memset */
#include <log.h>        /* LOG_I, LOG_E, small_printf */
#include <ccu.h>        /* clocks */
#include <irq.h>        /* struct trap_frame, trap_assign, irq_enable */
#include <uart.h>       /* uart_flush: report a stack overflow */
#include "scheduler.h"  /* our own API: struct task_desc, TASKS_MAX, TICK_MS ... */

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
 *
 * Why: a stack grows DOWN (from a high address to a low one). If a task
 * calls too deep or has too big local arrays, it goes below the bottom of
 * its stack and silently overwrites whatever lies there (another task's
 * stack, heap data). Such bugs look random. The pattern makes them visible.
 */
#define STACK_FILL          0xDEADBEEFU /* a value that real data rarely has */
#define STACK_GUARD         256         /* bytes */

/* Symbols made by the linker script (link_app.ld), not real variables: only
 * their ADDRESS means something, so they are declared as arrays */
extern char __stack[], __stack_size[]; /* boot stack of task 0 (link_app.ld) */
extern char __isr_stack[], __isr_stack_top[];  /* board_start.s */

#define TIMER_HZ            24000000UL              /* CLINT mtime clock: 24 million counts per second */
#define TICK                (TIMER_HZ / 1000 * TICK_MS)     /* mtime counts in one tick: 240000 for 10 ms */

#define LOAD_TICKS          (1000 / TICK_MS)        /* CPU load period: 1 s = 100 ticks */

/* Life of a task slot:
 *   UNUSED --create_task--> READY <--> SLEEPING
 *                             |
 *                         task_exit
 *                             v
 *                           DEAD --create_task (slot reused)--> READY */
enum { TASK_UNUSED, TASK_READY, TASK_SLEEPING, TASK_DEAD };

/* Everything the scheduler knows about one task (a "task control block") */
struct task {
	struct trap_frame *sp;  /* stopped task: its trap frame (= its sp), the only handle to it */
	int state;              /* TASK_UNUSED / READY / SLEEPING / DEAD */
	const char *name;       /* for "ps" and error messages */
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
/* volatile: changed in an interrupt, read by normal code; tells the compiler
 * "read it from memory every time, it can change behind your back" */
static volatile uint32_t ticks;         /* number of ticks since scheduler_start */
static uint64_t next_tick;              /* mtime of the next tick */

/* CPU load: idle time (mtime units) per LOAD_TICKS ticks */
static volatile uint64_t idle_time;     /* idle time in the current period */
static uint64_t load_start;             /* mtime the current period started */
static volatile int cpu_load = -1;      /* % of the last period, -1: not measured yet */

/* Declared here, defined below: used before their definition */
static struct trap_frame *schedule(struct trap_frame *frame);
static void task_entry(void (*fn)(void *), void *arg);

/*
 * CLINT timer
 *
 * CLINT = Core Local INTerruptor, a small block next to the CPU with:
 *   mtime:    a 64-bit counter, +1 every 1/24000000 s, never stops
 *   mtimecmp: a 64-bit compare value; while mtime >= mtimecmp the CPU gets
 *             the machine timer interrupt (mcause 7)
 * So "interrupt in 10 ms" = mtimecmp = mtime + 240000.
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
 *
 * Called from handle_trap (irq.c) with the trap frame of the task that was
 * running when the timer fired. Returns the frame to resume (maybe another
 * task's): this is where PREEMPTION happens.
*/
static struct trap_frame *scheduler_tick(struct trap_frame *frame)
{
	uint64_t now = csr_read_time();     /* read mtime (the "time" CSR mirrors it) */

	ticks++;                            /* one more tick */
	next_tick += TICK;                  /* next one 10 ms after the planned time (no drift) */
	if (next_tick <= now)           /* ticks missed (long interrupt): skip them */
		next_tick = now + TICK;
	mtimecmp_set(next_tick);        /* also clears the pending interrupt */

	if (ticks % LOAD_TICKS == 0) {  /* every second: load = not idle */
		uint64_t period = now - load_start;             /* length of this period, mtime counts */
		cpu_load = 100 - (int)(idle_time * 100 / period);   /* busy % = 100 - idle % */
		idle_time = 0;                                  /* start a new period */
		load_start = now;
	}
	return schedule(frame);         /* time slice over; also wakes sleepers */
}

/* ecall from task_yield / task_sleep_ms / task_exit (trap_assign TRAP_ECALL):
 * mepc already points after the ecall
 * (irq.c moved it: otherwise mret would run the ecall again, forever) */
static struct trap_frame *scheduler_ecall(struct trap_frame *frame)
{
	return schedule(frame);             /* the task asked for a switch: do it */
}

/*
 * Stack check
 */

/* Current stack pointer: C cannot read the sp register, one assembler
 * instruction does ("mv" = copy register; %0 = the C variable sp) */
static inline uintptr_t sp_get(void)
{
	uintptr_t sp;
	__asm__ __volatile__("mv %0, sp" : "=r"(sp));
	return sp;
}

/* Write the pattern into every 32-bit word from lo up to (not including) hi */
static void stack_fill(uintptr_t lo, uintptr_t hi)
{
	for (uint32_t *p = (uint32_t *)lo; (uintptr_t)p < hi; p++)
		*p = STACK_FILL;
}

/* Bytes ever used: from the top down to the deepest word not STACK_FILL */
static uint32_t stack_used(const struct task *t)
{
	const uint32_t *p = (const uint32_t *)t->stack_lo;          /* bottom of the stack */
	const uint32_t *end = (const uint32_t *)(t->stack_lo + t->stack_size);  /* top */

	while (p < end && *p == STACK_FILL)     /* walk up while the pattern is untouched */
		p++;
	return (uint32_t)((uintptr_t)end - (uintptr_t)p);  /* from top down to the first used word */
}

/* Report on the UART by polling and stop: memory below may be damaged */
static void __attribute__((noreturn)) stack_overflow(const struct task *t, const char *how, uintptr_t sp)
{
	csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);     /* interrupts off: nothing else runs any more */
	uart_flush();                                   /* UART back to simple polling, no DMA/IRQ needed */
	tfp_printf("\nstack overflow: task \"%s\", %s, sp 0x%x, stack 0x%x..0x%x\n",
		   t->name, how, (unsigned)sp, (unsigned)t->stack_lo,
		   (unsigned)(t->stack_lo + t->stack_size));
	while (1)                                       /* stop here forever */
		;
}

/* sp: the task's current stack pointer */
static void stack_check(const struct task *t, uintptr_t sp)
{
	const uint32_t *guard = (const uint32_t *)t->stack_lo;  /* the guard zone = lowest 256 bytes */

	if (!t->stack_size)                     /* stack not known: no check */
		return;
	if (sp < t->stack_lo + STACK_GUARD)     /* sp already inside the guard zone */
		stack_overflow(t, "sp in guard zone", sp);
	for (int i = 0; i < STACK_GUARD / 4; i++)   /* 64 words of the guard zone */
		if (guard[i] != STACK_FILL)         /* someone wrote there: the stack was that deep */
			stack_overflow(t, "guard zone overwritten", sp);
}

/*
 * Scheduler
 */

/* In a trap only (interrupts off). frame: the current task's trap frame.
 * Next READY task after the current one (round robin); returns its frame,
 * trap_func resumes it. Sleepers whose time came become READY. The idle
 * task only when no other task is READY.
 *
 * This is the heart of the scheduler. It does not "jump" anywhere itself:
 * it only decides which frame trap_func loads back. The switch happens when
 * trap_func restores the registers from that frame and runs mret. */
static struct trap_frame *schedule(struct trap_frame *frame)
{
	struct task *prev = current, *next = NULL;  /* prev: the task that was running */
	uint64_t now = csr_read_time();             /* for the sleepers' wake-up times */
	int i = prev - tasks;                       /* index of prev in tasks[] (pointer difference) */

	for (int n = 1; n <= TASKS_MAX; n++) {      /* prev itself is checked last */
		struct task *t = &tasks[(i + n) % TASKS_MAX]; // % wraps around: 7 → 0
		if (t == idle)                          /* idle only when nobody else wants the CPU */
			continue;
		if (t->state == TASK_SLEEPING && (int64_t)(now - t->wake_at) >= 0) //means "now is at or after wake_at". The subtraction-then-signed form stays correct even if the counter ever wraps.
			t->state = TASK_READY;              /* its sleep is over */
		if (t->state == TASK_READY) {           /* first READY task after prev: our choice */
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
	current = next;                 /* from now on "next" is the running task */
	next->runs++;                   /* statistics for "ps" */
	return next->sp;                /* trap_func: load next's registers, mret into next */
}

/* Current code becomes task 0. Tasks switch only when they yield (no tick
 * yet): created tasks run in creation order, e.g. their inits in sequence
 *
 * Task 0 needs no hand-made frame: it is already running. Its frame is made
 * by its first real trap (the first ecall or tick), like for any task. */
void scheduler_init(void)
{
	current = &tasks[0];	// (main) becomes task 0
	current->name = "main";
	current->state = TASK_READY;    /* running counts as READY (it may be picked again) */
	current->runs = 1;

	/* boot stack: fill its free part below sp (minus a margin for this
	 * function), interrupts off so no trap frame is there meanwhile */
	/* csr_read_clr_bits: clear MIE and return the old mstatus in one step;
	 * "& MIE" keeps only the old MIE bit, to put it back later exactly */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;
	current->stack_size = (uint32_t)(uintptr_t)__stack_size;   /* 64 KB (link_app.ld) */
	current->stack_lo = (uintptr_t)__stack - current->stack_size;  /* __stack is the TOP */
	stack_fill(current->stack_lo, sp_get() - 256);  /* only below us: above is in use */

	/* ISR stack: not in a trap now, so all of it is free */
	isr.stack_lo = (uintptr_t)__isr_stack;
	isr.stack_size = (uint32_t)(__isr_stack_top - __isr_stack);   /* 16 KB */
	stack_fill(isr.stack_lo, (uintptr_t)__isr_stack_top);
	csr_set_bits_mstatus(mie);      /* interrupts back on if they were on */

	trap_assign(TRAP_TIMER, scheduler_tick);    /* timer off until scheduler_start() */
	trap_assign(TRAP_ECALL, scheduler_ecall);   /* from now on "ecall" = switch task */
}

/* Body of every table task: run() rounds, with its lock, period_ms apart */
static void task_loop(void *arg)
{
	const struct task_desc *d = arg;    /* the table line of this task (main_scheduler.c) */

	while (1) {                         /* a task normally never ends */
		if (d->lock)
			mutex_lock(d->lock);        /* e.g. display_mutex: one user of G2D at a time */
		d->run();                       /* one round of the work, e.g. console_exec() */
		if (d->lock)
			mutex_unlock(d->lock);
		if (d->period_ms)
			task_sleep_ms(d->period_ms);    /* give the CPU away until the next round */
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

	next_tick = csr_read_time() + TICK;     /* first tick 10 ms from now */
	load_start = csr_read_time();           /* first CPU load period starts now */
	mtimecmp_set(next_tick);
	irq_enable(IRQ_M_TIMER);                /* mie.MTIE = 1: machine timer interrupt on */
	LOG_I("scheduler: %d tasks max, tick %d ms", TASKS_MAX, TICK_MS);

	current->name = "idle";
	idle = current;                         /* task 0 is the idle task from now on */
	task_yield();                           /* others first */

	/* We get here only when no other task is READY (schedule picks idle
	 * only then) */
	while (1) {
		/* interrupts off around wfi: wfi still wakes on a pending interrupt,
		 * and the time is measured before the interrupt runs other tasks */
		csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
		uint64_t t = csr_read_time();       /* start of the sleep */
		__asm__ __volatile__("wfi");        /* CPU sleeps until an interrupt */
		idle_time += csr_read_time() - t;   /* how long it slept */
		csr_set_bits_mstatus(MSTATUS_MIE_BIT_MASK);   /* the interrupt runs now */
		task_yield();                       /* maybe the interrupt made a task READY */
	}
}

/* For the status bar: busy % of the last second */
int scheduler_cpu_load(void)
{
	return cpu_load;
}

/* Make a new task: find a free slot, give it a stack, prepare a frame so
 * that the first switch to it starts fn(arg). It does NOT run yet: it is
 * just READY and gets the CPU at a later switch. */
int create_task(const char *name, void (*fn)(void *), void *arg, uint32_t stack_size)
{
	struct task *t = NULL;
	int id;

	if (stack_size < TASK_STACK_MIN)
		stack_size = TASK_STACK_MIN;    /* at least room for a trap frame + guard zone */
	stack_size = (stack_size + 15) & ~15U;     /* sp must stay 16-byte aligned */

	/* interrupts off: the task table and the heap are shared */
	uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

	for (id = 1; id < TASKS_MAX; id++) {    /* slot 0 is task 0, never reused */
		if (tasks[id].state == TASK_UNUSED || tasks[id].state == TASK_DEAD) {
			t = &tasks[id];
			break;
		}
	}
	if (t) {
		free(t->stack);             /* dead task: its stack is free now */
		t->stack = aligned_alloc(16, stack_size);   /* new stack, 16-byte aligned */
	}
	if (!t || !t->stack) {          /* table full or heap empty */
		csr_set_bits_mstatus(mie);
		LOG_E("create_task %s: no free slot or memory", name);
		return -1;
	}

	/* hand-made trap frame at the top of the new stack, as if the task had
	 * been stopped by a trap just before task_entry(fn, arg). The first
	 * resume restores it, mret jumps to task_entry, the stack is empty. */
	/* (stack + size) = top of the stack; "- 1" = one struct trap_frame below
	 * it (pointer arithmetic counts in whole structs, 528 bytes) */
	struct trap_frame *f = (struct trap_frame *)(t->stack + stack_size) - 1;
	t->stack_lo = (uintptr_t)t->stack;
	t->stack_size = stack_size;
	stack_fill(t->stack_lo, (uintptr_t)f);      /* unused stack: pattern */
	memset(f, 0, sizeof(*f));           /* all registers start as 0 */
	f->mepc = (uintptr_t)task_entry;    /* mret jumps here */
	f->a[0] = (uintptr_t)fn;            /* a0 = 1st argument of task_entry */
	f->a[1] = (uintptr_t)arg;           /* a1 = 2nd argument */
	__asm__ __volatile__("mv %0, gp" : "=r"(f->gp));   /* same globals for all */
	__asm__ __volatile__("mv %0, tp" : "=r"(f->tp));
	/* mret: M-mode (MPP = 3), interrupts on (MPIE = 1), FPU state (FS) as now */
	f->mstatus = (csr_read_mstatus() & ~(uint64_t)MSTATUS_MIE_BIT_MASK) |
		     MSTATUS_MPIE_BIT_MASK | MSTATUS_MPP_BIT_MASK;
	/* sp is not in the frame: trap_func computes it as "frame + 528", which
	 * is exactly the top of the new stack */

	t->sp = f;                      /* the task "is stopped" at this frame */
	t->name = name;
	t->runs = 0;
	t->state = TASK_READY;          /* picked from the next switch on */

	csr_set_bits_mstatus(mie);
	return id;
}

/* ecall: trap into scheduler_ecall, which may run other tasks. The trap
 * saves mstatus.MIE (as MPIE) and mret restores it: when this task runs
 * again, interrupts are as they were before the ecall.
 * From the task's point of view this "function call" takes a long time:
 * other tasks run in between, then it returns as if nothing happened.
 * "memory" tells the compiler: memory may change here, do not keep
 * variables in registers across it. */
static inline void trap_schedule(void)
{
	__asm__ __volatile__("ecall" ::: "memory");
}

/* Give the CPU to the next READY task now; this task stays READY and gets
 * the CPU back in its turn */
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

	if (current != idle) {          /* the idle task must never sleep */
		current->wake_at = csr_read_time() + (uint64_t)ms * (TIMER_HZ / 1000);  /* ms -> mtime counts */
		current->state = TASK_SLEEPING;
	}
	trap_schedule();                /* switch away; we come back here after the sleep */
	csr_set_bits_mstatus(mie);      /* interrupts as before the call */
}

/* End the current task: it is never picked again */
void task_exit(void)
{
	csr_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK);
	if (current != &tasks[0])
		current->state = TASK_DEAD;     /* stack freed when the slot is reused */
	trap_schedule();                    /* a dead task is never picked again */
	while (1)                           /* not reached (only task 0 could get here) */
		;
}

/* First code of every created task (mret from its hand-made frame):
 * fn, arg arrive in a0, a1. A task that returns ends.
 * (RISC-V calling convention: the first arguments of a function are in the
 * registers a0, a1, ... That is why the frame sets a0/a1.) */
static void task_entry(void (*fn)(void *), void *arg)
{
	fn(arg);            /* the task's own code, usually never returns */
	task_exit();        /* it returned: end the task cleanly */
}

/* Test and set with interrupts off: on one CPU no other task can run between
 * reading "free" and writing "locked"
 *
 * MUTEX (mutual exclusion): a lock so only one task at a time uses a shared
 * thing (e.g. the G2D graphics engine). Without interrupts off, this could
 * happen: task A reads "free", the tick switches to task B, B reads "free"
 * and locks, then A continues and also locks: both inside. */
void mutex_lock(struct mutex *m)
{
	while (1) {
		uint64_t mie = csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;

		if (!m->locked) {           /* free: take it */
			m->locked = 1;
			csr_set_bits_mstatus(mie);
			return;
		}
		csr_set_bits_mstatus(mie);
		task_yield();               /* let the owner run and unlock */
	}
}

/* Free the lock (one write: no need for interrupts off) */
void mutex_unlock(struct mutex *m)
{
	m->locked = 0;
}

/* Console command "ps": list the tasks */
void scheduler_ps(void)
{
	static const char *state_names[] = { "unused", "ready", "sleep", "dead" };  /* index = state */

	small_printf("tick %d ms, ticks %d, CPU load %d%%, running: %s\n",
		     TICK_MS, (int)ticks, cpu_load, current->name);
	small_printf(" id      name  state   runs  stack used\n");
	for (int i = 0; i < TASKS_MAX; i++) {
		if (tasks[i].state == TASK_UNUSED)  /* empty slot: skip */
			continue;
		small_printf("%3d %9s %6s %6d  %5d of %d KB\n", i, tasks[i].name,
			     state_names[tasks[i].state], (int)tasks[i].runs,
			     (int)(stack_used(&tasks[i]) + 1023) / 1024,   /* bytes -> KB, rounded up */
			     (int)tasks[i].stack_size / 1024);
	}
	small_printf("  - %9s      -      -  %5d of %d KB\n", isr.name,
		     (int)(stack_used(&isr) + 1023) / 1024,
		     (int)isr.stack_size / 1024);
}
