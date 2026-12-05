// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: audio.h
 * Author: ylyamin
 */
#ifndef AUDIO_H_
#define AUDIO_H_

#include "platform.h"

#define AUDIO_RATE      48000
#define AUDIO_FRAMES    1024    /* stereo frames per buffer */

/* Fill buffer with frames of interleaved 16 bit samples: L, R, L, R ... */
typedef void (*audio_fill_t)(int16_t *buf, int frames);

void audio_init(void);
void audio_start(audio_fill_t fill);
void audio_stop(void);
void audio_volume(int percent);
int  audio_volume_get(void);
void audio_test(void);

#endif
