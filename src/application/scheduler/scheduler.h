// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: scheduler.h
 * Author: ylyamin
 * Simple preemptive round-robin scheduler, M-mode, CLINT timer tick.
 */
#ifndef SCHEDULER_H_
#define SCHEDULER_H_

#include <stdint.h>

#define TASKS_MAX         8				/* at most 8 tasks (task 0 + 7 created) */
#define TASK_STACK_MIN    (2 * 1024)    /* trap frame (528) + guard zone + a little code */
#define TICK_MS           10          	/* time slice */

struct mutex;

/*
 * Task description: one line of a static table, see main_scheduler.c.
 * A task is init once, then run() in a loop:
 *   while (1) { lock; run(); unlock; task_sleep_ms(period_ms); }
 */
struct task_desc {
	const char *name;
	void (*init)(void);         /* run once, in table order, on task 0 before
	                             * preemption starts (NULL: none) */
	void (*run)(void);          /* one loop round (NULL: init only, no task;
	                             * period, stack, lock unused) */
	uint32_t period_ms;         /* sleep between rounds (0: run() blocks/yields itself) */
	int prio;                   /* not used yet */
	uint32_t stack;             /* stack size in bytes (heap), >= TASK_STACK_MIN */
	struct mutex *lock;         /* held around each run() (NULL: none) */
};

/* Current code becomes task 0 "main"; tasks switch only when they yield */
void scheduler_init(void);

/* All inits of the table in order (on task 0, nothing else runs yet), then
 * one task per line, then preemption on (CLINT tick every TICK_MS); task 0
 * becomes the idle task (runs when no other task is ready, sleeps in wfi).
 * Never returns. */
void scheduler_start(const struct task_desc *table, int n);

/* % of the last second the CPU was not idle, -1 before the first second */
int  scheduler_cpu_load(void);

/* New task running fn(arg) on a stack_size stack from the heap; returns
 * task id, -1 if no free slot / memory. Call from task context (not from
 * an interrupt). scheduler_start() uses it for the table. */
int  create_task(const char *name, void (*fn)(void *), void *arg, uint32_t stack_size);

void task_yield(void);                /* give the CPU to the next task */
void task_sleep_ms(unsigned long ms); /* not run for ms (woken at a tick: up to +TICK_MS) */
void task_exit(void);                 /* end the current task */

void scheduler_ps(void);              /* task list, console command "ps" */

/* Mutex: one task at a time in a section (e.g. using G2D). A task that finds
 * it locked yields until it is free. Tasks only, not from interrupts. */
struct mutex {
	volatile int locked;
};

void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

/* application/main_scheduler.c: G2D + display engine users (display task, Doom) */
extern struct mutex display_mutex;
/* application/main_scheduler.c: keyboard FIFO owner (command task, Doom) */
extern struct mutex input_mutex;

#endif /* SCHEDULER_H_ */
