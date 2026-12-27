// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: de.h
 * Author: ylyamin
 */
#ifndef DE_H_
#define DE_H_

#include "de_priv.h"

struct blender_t {
	uint32_t lcd_w;
	uint32_t lcd_h;
	uint32_t lcd_offset_w;
	uint32_t lcd_offset_h;
	// pipes
	struct {
		uint8_t  pipe_enable : 1;
		uint32_t pipe_w;
		uint32_t pipe_h;
		uint32_t pipe_offset_w;
		uint32_t pipe_offset_h;
	} pipe[4];
};

struct layer_t {
	struct {
	// fb info
	uint16_t w;
	uint16_t h;
	uint32_t offset_w;
	uint32_t offset_h;
	void *fb;
	uint32_t fmt;
	uint8_t  alpha;
	} layer[4];     /* main, statusbar, doom, renderer */
};

void de_config(struct layer_t new_layers, struct blender_t new_blender);
void de_init(void);
void de_commit(void);
int  de_commit_wait(void);              /* 0 / -1 timeout */
int  de_commit_busy(void);              /* last commit not applied yet */
uint32_t fmt_to_pitch(uint8_t fmt);

void de_layer_set(void);
uint32_t de_layer_get_h(void);
uint32_t de_layer_get_w(void);
void de_layer_addr(void *fb0, void *fb1, void *fb2, void *fb3);  /* main, statusbar, doom, renderer; NULL: keep */
void de_pipe(uint8_t pipe_0_enable, uint8_t pipe_1_enable);     /* pipe 1: doom layer */
void de_layer3_show(uint8_t enable);                            /* renderer layer, off at start */

#endif /* DE_H_ */
