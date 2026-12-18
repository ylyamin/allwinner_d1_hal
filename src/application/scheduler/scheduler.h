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
#define TASK_STACK_SIZE   (64 * 1024)   /* Doom runs in a task */
#define TICK_MS           10          	/* time slice */

/* Current code becomes task 0 "main"; tasks switch only when they yield */
void scheduler_init(void);
/* Preemption on (CLINT tick every TICK_MS); task 0 becomes the idle task
 * (runs when no other task is ready, sleeps in wfi). Never returns. */
void scheduler_start(void);

/* % of the last second the CPU was not idle, -1 before the first second */
int  scheduler_cpu_load(void);

/* New task running fn(arg); returns task id, -1 if no free slot / memory.
 * Call from task context (not from an interrupt). */
int  create_task(const char *name, void (*fn)(void *), void *arg);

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

#endif /* SCHEDULER_H_ */
