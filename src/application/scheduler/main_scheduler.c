// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: main_scheduler.c
 * Author: ylyamin
 * main() for CONFIG_USE_SCHEDULER=y, used instead of application/main.c:
 * the same start and main loop, the main loop runs as task 0 "main" next to
 * example tasks. Console command "ps" lists the tasks.
 *
 * Only task 0 uses console, LCD, USB, printf/LOG and malloc: these drivers
 * are not protected against two tasks at once.
 */
#include <config.h>
#include <platform.h>
#include <log.h>
#include <ccu.h>
#include <led.h>
#include <usb_task.h>
#include <display_task.h>
#include <console_task.h>
#include <command.h>
#include <doom_task.h>
#include <heap.h>
#include <wallpaper.h>
#include "scheduler.h"

/*
 * Example tasks
 */

/* Never yields: only the timer tick takes the CPU away from it. Its "runs"
 * in ps grows while the console still answers: preemption works.
 * Costs half the CPU, remove it when not needed. */
static void spin_task(void *arg)
{
	volatile uint32_t *count = arg;

	while (1)
		(*count)++;
}

/* Status LED every 500 ms (Lichee RV; no LED on other boards) */
static void blink_task(void *arg)
{
	int on = 0;

	(void)arg;
	led_init();
	while (1) {
		led_set(on ^= 1);
		task_sleep_ms(500);
	}
}

static volatile uint32_t spin_count;

int main(void)
{
	heap_init();

	console_task_init();

	statusbar_init();

	wallpaper_init();

	display_task_init();

	console_task_inputs_init();

#ifdef CONFIG_USE_USB
	usb_task_init();
#endif

	scheduler_start();      /* from here this main loop is task 0 "main" */
	create_task("spin", spin_task, (void *)&spin_count);
	create_task("blink", blink_task, NULL);

#ifdef CONFIG_USE_DOOM
	int i = 0;
#endif

	while(1)
	{
#ifdef CONFIG_USE_USB
		usb_task_exec();
#endif
		console_command_handler();

		console_render();

		statusbar();

		display_task_exec();

#ifdef CONFIG_USE_DOOM
		if(i++ == 100) run_command("doom");
#endif
	}
}
