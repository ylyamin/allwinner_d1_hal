// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: doom_music.c
 * Author: ylyamin
 *
 * Simple MIDI synthesizer for Doom music, integer only.
 *
 * Doom gives MIDI messages (doom_tick_midi), not sound. Here:
 *   - channels: 16 MIDI channels, each has instrument, volume, pan, pitch bend
 *   - voices:   playing notes. Note On takes a free voice, Note Off releases it
 *   - render:   every sample each voice makes one value of its waveform,
 *               multiplied by envelope and volume, all voices are added
 *
 * Waveform by instrument group: square, saw, triangle. Channel 9 is drums:
 * noise (snare, hats, cymbals) or low triangle (kick, toms).
 *
 * Voice pitch: phase is a 32 bit counter, one waveform period = 2^32.
 * Each sample phase += step, step = frequency * 2^32 / sample rate.
 *
 * Envelope (loudness over time, 0..65535):
 *   attack  - fast rise to max on Note On (no click)
 *   hold    - stay at max while key is pressed
 *   release - fall to 0 after Note Off, then voice is free
 * Drums have no hold: they fall right after attack.
 */
#include <platform.h>
#include "DOOM.h"
#include "doom_music.h"

#define VOICES          24
#define DRUM_CHANNEL    9

#define ENV_MAX         65535
#define ENV_ATTACK      1200    /* ~5 ms   */
#define ENV_RELEASE     120     /* ~50 ms  */

enum { WAVE_SQUARE, WAVE_SAW, WAVE_TRIANGLE, WAVE_NOISE };

struct channel {
    uint8_t program;
    uint8_t volume;         /* CC7, Doom puts music volume here */
    uint8_t expression;     /* CC11 */
    uint8_t pan;            /* CC10: 0 left, 64 center, 127 right */
    int16_t bend;           /* -8192..8191, +-2 semitones */
};

struct voice {
    uint8_t  on;
    uint8_t  chan;
    uint8_t  note;
    uint8_t  vel;
    uint8_t  wave;
    uint8_t  released;
    uint32_t phase;
    uint32_t step;
    int32_t  env;
    int32_t  decay;         /* env step after attack, 0 = hold until Note Off */
    uint8_t  attack_done;
    uint16_t lfsr;          /* noise generator */
};

static struct channel channels[16];
static struct voice voices[VOICES];
static int tick_acc;

/* step = 440 * 2^((note - 69) / 12) * 2^32 / 11025 */
static const uint32_t note_step[128] = {
    0x00309977, 0x00337d46, 0x00368d12, 0x0039cb7a, 0x003d3b43, 0x0040df5d,
    0x0044bae3, 0x0048d122, 0x004d2598, 0x0051bbf7, 0x0056982b, 0x005bbe5b,
    0x006132ee, 0x0066fa8b, 0x006d1a25, 0x007396f5, 0x007a7687, 0x0081beba,
    0x008975c6, 0x0091a245, 0x009a4b30, 0x00a377ee, 0x00ad3057, 0x00b77cb7,
    0x00c265db, 0x00cdf517, 0x00da3449, 0x00e72de9, 0x00f4ed0d, 0x01037d73,
    0x0112eb8d, 0x01234489, 0x01349660, 0x0146efdd, 0x015a60ad, 0x016ef96e,
    0x0184cbb7, 0x019bea2e, 0x01b46893, 0x01ce5bd3, 0x01e9da1a, 0x0206fae6,
    0x0225d71a, 0x02468913, 0x02692cc0, 0x028ddfb9, 0x02b4c15b, 0x02ddf2dc,
    0x0309976e, 0x0337d45b, 0x0368d125, 0x039cb7a6, 0x03d3b434, 0x040df5cd,
    0x044bae34, 0x048d1225, 0x04d2597f, 0x051bbf73, 0x056982b5, 0x05bbe5b7,
    0x06132edc, 0x066fa8b7, 0x06d1a24a, 0x07396f4b, 0x07a76869, 0x081beb99,
    0x08975c67, 0x091a244a, 0x09a4b2ff, 0x0a377ee6, 0x0ad3056b, 0x0b77cb6e,
    0x0c265db8, 0x0cdf516e, 0x0da34494, 0x0e72de96, 0x0f4ed0d2, 0x1037d732,
    0x112eb8cf, 0x12344895, 0x134965fd, 0x146efdcb, 0x15a60ad5, 0x16ef96dd,
    0x184cbb70, 0x19bea2db, 0x1b468929, 0x1ce5bd2c, 0x1e9da1a4, 0x206fae65,
    0x225d719d, 0x24689129, 0x2692cbfb, 0x28ddfb97, 0x2b4c15ab, 0x2ddf2db9,
    0x309976df, 0x337d45b6, 0x368d1251, 0x39cb7a59, 0x3d3b4348, 0x40df5cc9,
    0x44bae33a, 0x48d12253, 0x4d2597f5, 0x51bbf72d, 0x56982b55, 0x5bbe5b72,
    0x6132edbe, 0x66fa8b6c, 0x6d1a24a2, 0x7396f4b2, 0x7a768690, 0x81beb993,
    0x8975c675, 0x91a244a5, 0x9a4b2fea, 0xa377ee5a, 0xad3056ab, 0xb77cb6e4,
    0xc265db7d, 0xcdf516d9, 0xda344944, 0xe72de963, 0xf4ed0d20, 0xffffffff,
    0xffffffff, 0xffffffff,
};

/* General MIDI instrument groups of 8 -> waveform */
static uint8_t program_wave(uint8_t program)
{
    switch (program / 8) {
    case 3:  return WAVE_SAW;       /* guitars (Doom: distortion guitar) */
    case 4:  return WAVE_TRIANGLE;  /* bass */
    case 5:
    case 6:  return WAVE_TRIANGLE;  /* strings, ensemble */
    case 7:  return WAVE_SAW;       /* brass */
    case 11: return WAVE_TRIANGLE;  /* synth pad */
    default: return WAVE_SQUARE;    /* piano, organ, reed, pipe, lead ... */
    }
}

/* General MIDI drum note -> sound */
static void drum_setup(struct voice *v, uint8_t note)
{
    switch (note) {
    case 35: case 36:                               /* kick */
        v->wave = WAVE_TRIANGLE; v->step = note_step[33]; v->decay = 30; break;
    case 41: case 43: case 45: case 47: case 48: case 50:  /* toms */
        v->wave = WAVE_TRIANGLE; v->step = note_step[note]; v->decay = 30; break;
    case 42: case 44:                               /* closed hi-hat */
        v->wave = WAVE_NOISE; v->decay = 150; break;
    case 49: case 51: case 52: case 55: case 57: case 59:  /* cymbals */
        v->wave = WAVE_NOISE; v->decay = 15; break;
    default:                                        /* snare, open hat, others */
        v->wave = WAVE_NOISE; v->decay = 40; break;
    }
}

/* Free voice, or steal the quietest one */
static struct voice *voice_get(void)
{
    struct voice *best = &voices[0];
    for (int i = 0; i < VOICES; i++) {
        if (!voices[i].on)
            return &voices[i];
        if (voices[i].env < best->env)
            best = &voices[i];
    }
    return best;
}

static void note_on(uint8_t ch, uint8_t note, uint8_t vel)
{
    struct voice *v = voice_get();

    v->on = 1;
    v->chan = ch;
    v->note = note;
    v->vel = vel;
    v->released = 0;
    v->attack_done = 0;
    v->env = 0;
    v->phase = 0;
    v->lfsr = 0xACE1;

    if (ch == DRUM_CHANNEL) {
        drum_setup(v, note);
    } else {
        v->wave = program_wave(channels[ch].program);
        v->step = note_step[note];
        v->decay = 0;
    }
}

static void note_off(uint8_t ch, uint8_t note)
{
    for (int i = 0; i < VOICES; i++)
        if (voices[i].on && voices[i].chan == ch && voices[i].note == note && !voices[i].released)
            voices[i].released = 1;
}

/* CC120 all sounds off: stop now. CC123 all notes off: release */
static void channel_off(uint8_t ch, int now)
{
    for (int i = 0; i < VOICES; i++) {
        if (voices[i].on && voices[i].chan == ch) {
            voices[i].released = 1;
            if (now)
                voices[i].on = 0;
        }
    }
}

void music_midi(uint32_t msg)
{
    uint8_t status = msg & 0xF0;
    uint8_t ch = msg & 0x0F;
    uint8_t d1 = (msg >> 8) & 0x7F;
    uint8_t d2 = (msg >> 16) & 0x7F;
    struct channel *c = &channels[ch];

    switch (status) {
    case 0x90:                          /* Note On, velocity 0 = Note Off */
        if (d2)
            note_on(ch, d1, d2);
        else
            note_off(ch, d1);
        break;
    case 0x80:                          /* Note Off */
        note_off(ch, d1);
        break;
    case 0xC0:                          /* Program Change */
        c->program = d1;
        break;
    case 0xE0:                          /* Pitch Bend, 14 bit */
        c->bend = (int16_t)((d1 | (d2 << 7)) - 8192);
        break;
    case 0xB0:                          /* Control Change */
        switch (d1) {
        case 7:   c->volume = d2; break;
        case 10:  c->pan = d2; break;
        case 11:  c->expression = d2; break;
        case 120: channel_off(ch, 1); break;
        case 121: c->expression = 127; c->bend = 0; break;
        case 123: channel_off(ch, 0); break;
        }
        break;
    }
}

/* One waveform value of a voice, -2048..2047 */
static int32_t voice_wave(struct voice *v, uint32_t step)
{
    int32_t w;

    switch (v->wave) {
    case WAVE_SAW:
        w = (int32_t)(v->phase >> 20) - 2048;
        break;
    case WAVE_TRIANGLE: {
        int32_t p = v->phase >> 19;                 /* 0..8191 */
        w = (p < 4096 ? p : 8191 - p) - 2048;       /* up, then down */
        break;
    }
    case WAVE_NOISE:
        /* 16 bit LFSR: pseudo random bits */
        v->lfsr = (v->lfsr >> 1) ^ (-(v->lfsr & 1) & 0xB400);
        w = (v->lfsr & 1) ? 2047 : -2048;
        break;
    default:
        w = (v->phase & 0x80000000) ? 1200 : -1200;  /* square is loud: smaller */
        break;
    }
    v->phase += step;
    return w;
}

/* Envelope step, returns 0 when voice is finished */
static int voice_env(struct voice *v)
{
    if (!v->attack_done) {
        v->env += ENV_ATTACK;
        if (v->env >= ENV_MAX) {
            v->env = ENV_MAX;
            v->attack_done = 1;
        }
    } else if (v->released) {
        v->env -= ENV_RELEASE;
    } else if (v->decay) {
        v->env -= v->decay;
    }
    return v->env > 0;
}

static int16_t clip16(int32_t x)
{
    return x > 32767 ? 32767 : (x < -32768 ? -32768 : x);
}

void music_render(int16_t *buf, int frames)
{
    for (int i = 0; i < frames; i++) {
        /* Doom MIDI player: 140 ticks per second, counted in samples */
        tick_acc += DOOM_MIDI_RATE;
        if (tick_acc >= DOOM_SAMPLERATE) {
            unsigned long msg;
            tick_acc -= DOOM_SAMPLERATE;
            while ((msg = doom_tick_midi()) != 0)
                music_midi(msg);
        }

        int32_t left = 0, right = 0;

        for (int n = 0; n < VOICES; n++) {
            struct voice *v = &voices[n];
            if (!v->on)
                continue;
            if (!voice_env(v)) {
                v->on = 0;
                continue;
            }

            struct channel *c = &channels[v->chan];

            /* pitch bend +-2 semitones: step * (1 + bend / 8192 * 0.12) */
            uint32_t step = v->step + (int32_t)((int64_t)v->step * c->bend * 123 >> 23);

            /* loudness: velocity * volume * expression, 0..~123 */
            int32_t gain = (v->vel * c->volume * c->expression) >> 14;

            /* wave (12 bit) * gain (7 bit) * env (16 bit) -> ~10 bit,
             * last shift sets music level against sound effects */
            int32_t s = (voice_wave(v, step) * gain >> 4) * (v->env >> 4) >> 16;

            left  += s * (127 - c->pan) >> 6;
            right += s * c->pan >> 6;
        }

        buf[2 * i]     = clip16(buf[2 * i] + left);
        buf[2 * i + 1] = clip16(buf[2 * i + 1] + right);
    }
}

/* All voices off, MIDI defaults: volume 100, expression 127, pan center */
void music_reset(void)
{
    for (int i = 0; i < 16; i++) {
        channels[i].program = 0;
        channels[i].volume = 100;
        channels[i].expression = 127;
        channels[i].pan = 64;
        channels[i].bend = 0;
    }
    for (int i = 0; i < VOICES; i++)
        voices[i].on = 0;
    tick_acc = 0;
}
