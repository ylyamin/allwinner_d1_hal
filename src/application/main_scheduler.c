// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: main_scheduler.c
 * Author: ylyamin
 * main() for CONFIG_USE_SCHEDULER=y, used instead of main_superloop.c:
 * every part of the main loop is its own task, described by one line of
 * app_tasks[]: init (once), run (one loop round), period, stack, lock.
 * A line with run NULL is init only (wallpaper: drawn once), no task.
 *
 * Start (scheduler_start): all inits in table order on task 0 (the order of
 * main_superloop.c: display init after console, statusbar, wallpaper), then
 * the tasks are created, then the CLINT tick starts and task 0 is "idle".
 * Each task is the same loop (scheduler.c task_loop):
 *   while (1) { lock; run(); unlock; task_sleep_ms(period_ms); }
 * The sleep lets the CPU sleep in the idle task when there is nothing to do
 * (CPU load in the status bar); the tick only takes the CPU from a task that
 * does not sleep or yield.
 *
 * Shared between tasks:
 *   - G2D + display engine: display_mutex (console, statusbar, display, Doom)
 *   - keyboard, joystick, console text FIFOs and the heap: interrupts off
 *     for one write/allocation (console_task.c, heap.c)
 *
 * Stacks: interrupt handlers run on the ISR stack, so a task stack holds
 * only its own calls plus one trap frame. "ps" shows how much each used.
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

/* keys -> commands; "doom" runs here until it ends (locks display_mutex
 * itself per frame), so this task has no lock and the big stack */
static void command_round(void)
{
	console_inputs_exec();      /* runs commands, "doom" returns when it ends */
#ifdef CONFIG_USE_DOOM
	static int i;

	if (i++ == 100)
		run_command("doom");
#endif
}

static const struct task_desc app_tasks[] = {
	/* name        init                 run              period prio stack       lock */
	{ "console",   console_init,        console_exec,        10,  1,  8 * 1024, &display_mutex },
	{ "statusbar", statusbar_init,      statusbar_exec,     100,  1,  8 * 1024, &display_mutex },
	{ "wallpaper", wallpaper_init,      NULL,                 0,  0,  0,        NULL },	/* init only: G2D blit once */
	{ "display",   display_init,        display_exec,        10,  2, 16 * 1024, &display_mutex },	/* init after console, statusbar, wallpaper: first frame complete */
	{ "command",   console_inputs_init, command_round,       10,  1, 96 * 1024, NULL },	/* doom */
#ifdef CONFIG_USE_USB
	{ "usb",       usb_init,            usb_exec,            10,  3,  8 * 1024, NULL },
#endif
};

int main(void)
{
	heap_init();
	scheduler_init();               /* this code is task 0 "main" */
	scheduler_start(app_tasks, ARRAY_SIZE(app_tasks));     /* never returns */
	return 0;
}

