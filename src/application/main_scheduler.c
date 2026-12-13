// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: main_scheduler.c
 * Author: ylyamin
 * main() for CONFIG_USE_SCHEDULER=y, used instead of main_superloop.c:
 * every part of the main loop is its own task, with its init.
 *
 *   task 0 "main"   start the tasks, then idle
 *   "console"       console_task_init  | console_render: text -> console framebuffer
 *   "statusbar"     statusbar_init     | statusbar: status line every 100 ms
 *   "display"       wallpaper_init,    | display_task_exec: layers -> G2D -> LCD
 *                   display_task_init  |
 *   "command"       inputs init        | console_command_handler: keys -> commands
 *                                      | (also "doom", which runs in this task)
 *   "usb"           usb_task_init      | usb_task_exec: USB host, keys -> FIFOs
 *
 * Start: no tick until all inits are done, tasks switch only when they yield,
 * so the inits run one after another in creation order (the order of
 * main_superloop.c: display_task_init after console, statusbar, wallpaper).
 * Then the CLINT tick starts (scheduler_start).
 *
 * Shared between tasks:
 *   - G2D + display engine: display_mutex (console, statusbar, display, Doom)
 *   - keyboard, joystick, console text FIFOs and the heap: interrupts off
 *     for one write/allocation (console_task.c, heap.c)
 */
#include <config.h>
#include <platform.h>
#include <log.h>
#include <ccu.h>
#include <usb_task.h>
#include <display_task.h>
#include <console_task.h>
#include <command.h>
#include <doom_task.h>
#include <heap.h>
#include <wallpaper.h>
#include <scheduler.h>

struct mutex display_mutex;

static volatile int tasks_ready;        /* tasks done with their init */

#define LOOP_MS  TICK_MS                 /* loops run about every tick (10 ms) */

static void console_task(void *arg);
static void statusbar_task(void *arg);
static void display_task(void *arg);
static void command_task(void *arg);
#ifdef CONFIG_USE_USB
static void usb_task(void *arg);
#endif

int main(void)
{
	int tasks = 0;

	heap_init();
	scheduler_init();               /* this code is task 0 "main" */

	/* creation order = init order */
	tasks += create_task("console", console_task, NULL) > 0;
	tasks += create_task("statusbar", statusbar_task, NULL) > 0;
	tasks += create_task("display", display_task, NULL) > 0;
	tasks += create_task("command", command_task, NULL) > 0;
#ifdef CONFIG_USE_USB
	tasks += create_task("usb", usb_task, NULL) > 0;
#endif

	while (tasks_ready < tasks)     /* let each task run its init */
		task_yield();

	scheduler_start();              /* preemption on, this task becomes "idle": never returns */
	return 0;
}

/*
 * Tasks: init, then loop. Each loop round sleeps LOOP_MS, so the CPU sleeps
 * in the idle task when there is nothing to do (CPU load in the status bar);
 * the tick only takes the CPU from a task that does not sleep or yield.
 */

static void console_task(void *arg)
{
	(void)arg;
	console_task_init();
	tasks_ready++;

	while (1) {
		mutex_lock(&display_mutex);
		console_render();           /* G2D fill when scrolling */
		mutex_unlock(&display_mutex);
		task_sleep_ms(LOOP_MS);
	}
}

static void statusbar_task(void *arg)
{
	(void)arg;
	mutex_lock(&display_mutex);
	statusbar_init();               /* G2D fill */
	mutex_unlock(&display_mutex);
	tasks_ready++;

	while (1) {
		mutex_lock(&display_mutex);
		statusbar();
		mutex_unlock(&display_mutex);
		task_sleep_ms(100);         /* statusbar() redraws at most every 100 ms */
	}
}

static void display_task(void *arg)
{
	(void)arg;
	mutex_lock(&display_mutex);
	wallpaper_init();               /* G2D blit */
	display_task_init();            /* after console, statusbar, wallpaper: first frame complete */
	mutex_unlock(&display_mutex);
	tasks_ready++;

	while (1) {
		mutex_lock(&display_mutex);
		display_task_exec();        /* G2D compose/rotate, display engine commit */
		mutex_unlock(&display_mutex);
		task_sleep_ms(LOOP_MS);
	}
}

static void command_task(void *arg)
{
	(void)arg;
	console_task_inputs_init();     /* keyboard, joystick FIFOs */
	tasks_ready++;

#ifdef CONFIG_USE_DOOM
	int i = 0;
#endif
	while (1) {
		console_command_handler();  /* runs commands, "doom" returns when it ends */
#ifdef CONFIG_USE_DOOM
		if (i++ == 100)
			run_command("doom");
#endif
		task_sleep_ms(LOOP_MS);
	}
}

#ifdef CONFIG_USE_USB
static void usb_task(void *arg)
{
	(void)arg;
	usb_task_init();
	tasks_ready++;

	while (1) {
		usb_task_exec();
		task_sleep_ms(LOOP_MS);
	}
}
#endif
