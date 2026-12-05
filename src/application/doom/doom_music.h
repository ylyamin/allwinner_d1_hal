// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: doom_music.h
 * Author: ylyamin
 */
#ifndef DOOM_MUSIC_H_
#define DOOM_MUSIC_H_

#include <stdint.h>

/* All voices off, MIDI channel defaults */
void music_reset(void);

/* Handle one MIDI message: status | data1 << 8 | data2 << 16 */
void music_midi(uint32_t msg);

/* Tick Doom MIDI at 140 Hz and add music to stereo buffer, DOOM_SAMPLERATE */
void music_render(int16_t *buf, int frames);

#endif
