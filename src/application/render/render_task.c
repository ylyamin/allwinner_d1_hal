// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: render_task.c
 * Author: ylyamin
 * D1 backend of the 3D renderer (src/external/render, portable core):
 *   - model: /sd/VideoShip.obj (with CONFIG_USE_FAT32 and a card), else the
 *     copy built into the image (render_model.S); given to the core as text
 *   - frames: the core draws 320x200 ARGB into a buffer on the CPU; it is
 *     shown on display layer 2 (the Doom layer: G2D rotates, DE scales up)
 *   - any key stops it
 */
#include <platform.h>
#include <log.h>
#include <stdlib.h>
#include <ccu.h>
#include <de.h>
#include <fifo.h>
#include <display_task.h>
#include <console_task.h>
#include <command.h>
#ifdef CONFIG_USE_FAT32
#include <fs.h>
#endif
#include <render.h>
#include "render_task.h"
#ifdef CONFIG_USE_SCHEDULER
#include <scheduler.h>
#endif

#define RENDER_MODEL    "VideoShip.obj"     /* under /sd */
#define RENDER_W        320                 /* size of display layer 2 (Doom) */
#define RENDER_H        200

static uint32_t *frame;
static int running;

/* G2D and the display engine are shared with the display task */
static void display_lock(void)
{
#ifdef CONFIG_USE_SCHEDULER
	mutex_lock(&display_mutex);
#endif
}

static void display_unlock(void)
{
#ifdef CONFIG_USE_SCHEDULER
	mutex_unlock(&display_mutex);
#endif
}

static void render_task_stop(void)
{
	display_lock();
	de_pipe(1, 0);                  /* layer 2 off, console visible again */
	display_unlock();

	render_quit();
	free(frame);
	frame = NULL;
	running = 0;
}

/* Built-in copy of the model (render_model.S) */
extern const char render_model[];
extern const unsigned int render_model_len;

int render_task_start(void)
{
	const char *source = "built-in model";
	const char *obj = render_model;
	size_t length = render_model_len;
	char *file = NULL;

#ifdef CONFIG_USE_FAT32
	/* SD card first: a new model without rebuilding */
	file = fs_read_file(RENDER_MODEL, &length);
	if (file) {
		obj = file;
		source = "/sd/" RENDER_MODEL;
	} else {
		length = render_model_len;
		small_printf("render: using the built-in model\n");
	}
#endif

	int ok = render_init(obj, length, RENDER_W, RENDER_H);
	free(file);
	if (!ok) {
		small_printf("render: no triangles in %s (or out of memory)\n", source);
		return 0;
	}

	frame = aligned_alloc(64, sizeof(*frame) * RENDER_W * RENDER_H);
	if (!frame) {
		small_printf("render: out of memory\n");
		render_quit();
		return 0;
	}
	small_printf("render: %s, %d triangles, any key quits\n", source, render_triangles());

	while (!fifo_empty(&keyboard_fifo))     /* old keys must not stop it at once */
		keyboard_read();

	display_lock();
	display_set_framebuffer(NULL, NULL, frame);
	de_pipe(1, 1);                  /* layer 2 on */
	display_unlock();

	running = 1;
	return 1;
}

int render_task_exec(void)
{
	if (!running)
		return 0;

	if (!fifo_empty(&keyboard_fifo)) {
		keyboard_read();
		render_task_stop();
		return 0;
	}

	/* CPU: draw the frame (no lock needed: own buffer) */
	framebuffer_t fb = { frame, RENDER_W, RENDER_H, RENDER_W };
	render_frame(&fb, (uint32_t)get_time_ms());

	/* G2D rotates it into the layer, shown at the next vsync */
	display_lock();
	display_force_frame();
	display_unlock();
	return 1;
}

#ifdef CONFIG_USE_SCHEDULER
/* Own task "render": the command returns at once. input_mutex for the whole
 * run: the keys are ours, the command task waits. */
static void render_task(void *arg)
{
	(void)arg;
	mutex_lock(&input_mutex);
	if (render_task_start())
		while (render_task_exec())
			task_yield();
	mutex_unlock(&input_mutex);
}

void render_task_run(void)
{
	create_task("render", render_task, NULL, 16 * 1024);
}
#else
extern void usb_exec(void);

/* "render" command: frames are the main loop until a key */
void render_task_run(void)
{
	if (!render_task_start())
		return;

	while (render_task_exec())
	{
#ifdef CONFIG_USE_USB
		usb_exec();
#endif
		console_exec();
		statusbar_exec();
		display_exec();
	}
}
#endif
