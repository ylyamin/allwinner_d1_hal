// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: nes_task.c
 * Author: ylyamin
 * D1 backend of the NES emulator PICnes (src/external/picnes, built with
 * PICNES_PORT: emulator core only):
 *   - ROM: "nes <file>" reads the .nes file from the SD card (your own dump)
 *   - picture: the core draws 256x240 RGB332 into screen_buffer; each frame
 *     is scaled here to the height of display layer 3 (DevTerm 490x460 in
 *     the 1000x460 layer), ARGB
 *   - sound: the core makes ~61542 samples/s (1024 per frame), a ring
 *     buffer takes them to the audio IRQ, resampled to 48 kHz
 *   - buttons: joystick and keyboard, held state; Esc quits
 *       D-pad  joystick, arrows or WSAD
 *       A / B  joystick A / B, K / J
 *       Start  joystick Y, Enter
 *       Select joystick X, Backspace
 *   - speed: the core calls nes_wait() once a frame, 60.0988 Hz
 */
#include <platform.h>
#include <log.h>
#include <stdlib.h>
#include <string.h>
#include <ccu.h>
#include <fifo.h>
#include <display_task.h>
#include <console_task.h>
#include <command.h>
#include <hid_app.h>
#include <fs.h>
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#endif
#ifdef CONFIG_USE_SCHEDULER
#include <scheduler.h>
#endif
#include "nes_task.h"

/* PICnes core (PICnes.c) */
#define NES_W   256
#define NES_H   240
extern unsigned char *cart_rom;
extern unsigned short screen_buffer[NES_W * NES_H];
extern unsigned char sys_ram[8192], cart_ram[32768], ext_ram[32768];
extern unsigned char nes_ready_to_draw;
extern unsigned long ctl_value_1, ctl_value_2;
extern unsigned long cpu_reg_pc, cpu_reg_a, cpu_reg_x, cpu_reg_y;
void nes_init(void);
void nes_loop(void);

/* All core variables (PICnes.c .data and .bss), placed together by
 * link_app.ld: the core has no power-on reset, so for every game .data
 * gets its start values back (copy taken before the first game) and .bss
 * is zeroed. Else the 2nd game starts with CPU/PPU/APU/mapper state of the 1st */
extern char __picnes_data_start[], __picnes_data_end[];
extern char __picnes_bss_start[], __picnes_bss_end[];
static char *core_data;             /* start values of the core's .data */

static int nes_core_reset(void)
{
	size_t n = __picnes_data_end - __picnes_data_start;

	if (!core_data) {
		core_data = malloc(n ? n : 1);
		if (!core_data)
			return 0;
		memcpy(core_data, __picnes_data_start, n);
	}
	memcpy(__picnes_data_start, core_data, n);
	memset(__picnes_bss_start, 0, __picnes_bss_end - __picnes_bss_start);
	return 1;
}

/* NES controller bits in ctl_value_1 */
#define BTN_A       0x01
#define BTN_B       0x02
#define BTN_SELECT  0x04
#define BTN_START   0x08
#define BTN_UP      0x10
#define BTN_DOWN    0x20
#define BTN_LEFT    0x40
#define BTN_RIGHT   0x80

#define NES_FRAME_US    16639   /* 1 / 60.0988 Hz */

extern struct fifo_t joystick_fifo;

static uint32_t *frame;             /* layer 3 source, ARGB */
static uint32_t frame_w, frame_h;
static uint32_t pic_w, pic_h, pic_x;    /* scaled picture in frame */
static uint16_t *xmap, *ymap;       /* frame pixel -> NES pixel */
static uint32_t lut[256];           /* RGB332 -> ARGB */
static uint8_t joystick;            /* last joystick_out_t */
static volatile int quit;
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

/*
 * Sound: core (main loop / task) --> ring --> audio IRQ
 *
 * Same idea as Doom (doom_task.c): nes_audio_insert() writes 8-bit samples
 * at the NES rate, the IRQ reads them 48000 times a second with a fixed
 * point step 61542/48000 and interpolates. wr/rd only grow; fill level =
 * wr - rd. Full: new samples dropped; empty: silence.
 */
#ifdef CONFIG_USE_AUDIO
#define SND_RING    4096                /* power of 2, 4 frames */
#define SND_RATE    61542               /* 1024 * 60.0988 */
#define SND_STEP    (((uint32_t)SND_RATE << 16) / AUDIO_RATE)

static int16_t snd_ring[SND_RING];
static volatile uint32_t snd_wr, snd_rd;
static uint32_t snd_frac;
static int32_t snd_lp1, snd_lp2, snd_dc;    /* filter states */
#endif

/*
 * Core: one sample (0..~42, the mixer output) at ~61542 Hz.
 * Filters like the analog part of a real NES, without them the square
 * waves sound sharp:
 *   - low-pass, 2 x one pole a = 1/2: y += (x - y) / 2 (~4.5 kHz together)
 *   - high-pass, removes the DC (samples are all positive): dc follows
 *     the signal slowly (a = 1/128, ~75 Hz), out = signal - dc
 */
void nes_audio_insert(unsigned char sample)
{
#ifdef CONFIG_USE_AUDIO
	int32_t x = (int32_t)sample << 8;

	snd_lp1 += (x - snd_lp1) >> 1;
	snd_lp2 += (snd_lp1 - snd_lp2) >> 1;
	snd_dc  += (snd_lp2 - snd_dc) >> 7;

	if (snd_wr - snd_rd >= SND_RING)
		return;
	snd_ring[snd_wr & (SND_RING - 1)] = (int16_t)(snd_lp2 - snd_dc);
	__asm__ volatile("" ::: "memory");  /* sample in the ring before wr */
	snd_wr++;
#else
	(void)sample;
#endif
}

#ifdef CONFIG_USE_AUDIO
static void nes_sound_fill(int16_t *b, int frames)
{
	for (int i = 0; i < frames; i++) {
		if (snd_wr - snd_rd < 2) {
			b[2 * i] = b[2 * i + 1] = 0;
			continue;
		}
		int32_t s0 = snd_ring[snd_rd & (SND_RING - 1)];
		int32_t s1 = snd_ring[(snd_rd + 1) & (SND_RING - 1)];
		int16_t s = (int16_t)(s0 + ((s1 - s0) * (int32_t)(snd_frac >> 4) >> 12));
		b[2 * i] = b[2 * i + 1] = s;

		snd_frac += SND_STEP;
		snd_rd   += snd_frac >> 16;
		snd_frac &= 0xFFFF;
	}
}
#endif

/* Core: once a frame, sound is already streamed by nes_audio_insert() */
void nes_audio_play(void)
{
}

/* Core: once a frame, keep 60.0988 Hz. More than 100 ms off (slow frame,
 * start): start counting again from now instead of catching up */
void nes_wait(void)
{
	static unsigned long next;
	unsigned long now = get_time_us();

	if (now > next + 100000 || next > now + 100000)
		next = now;
	while (get_time_us() < next) {
#ifdef CONFIG_USE_SCHEDULER
		task_yield();
#endif
	}
	next += NES_FRAME_US;
}

void nes_error(unsigned char code)
{
	small_printf("nes: error %02X, PC=%04X, A=%02X, X=%02X, Y=%02X\n", code,
	             (unsigned)cpu_reg_pc, (unsigned)cpu_reg_a,
	             (unsigned)cpu_reg_x, (unsigned)cpu_reg_y);
}

/* Core: once a frame, controller state */
void nes_buttons(void)
{
	unsigned long b = 0;
	joystick_out_t j;

	while (!fifo_empty(&joystick_fifo))     /* a report on every change: keep the last */
		joystick = joystick_read();
	while (!fifo_empty(&keyboard_fifo))     /* presses: not for the console */
		keyboard_read();
	j.byte = joystick;

	if (j.bit.y_up    || hid_key_held(HID_KEY_ARROW_UP)    || hid_key_held(HID_KEY_W)) b |= BTN_UP;
	if (j.bit.y_down  || hid_key_held(HID_KEY_ARROW_DOWN)  || hid_key_held(HID_KEY_S)) b |= BTN_DOWN;
	if (j.bit.x_left  || hid_key_held(HID_KEY_ARROW_LEFT)  || hid_key_held(HID_KEY_A)) b |= BTN_LEFT;
	if (j.bit.x_right || hid_key_held(HID_KEY_ARROW_RIGHT) || hid_key_held(HID_KEY_D)) b |= BTN_RIGHT;
	if (j.bit.button_a || hid_key_held(HID_KEY_K))         b |= BTN_A;
	if (j.bit.button_b || hid_key_held(HID_KEY_J))         b |= BTN_B;
	if (j.bit.button_y || hid_key_held(HID_KEY_ENTER))     b |= BTN_START;
	if (j.bit.button_x || hid_key_held(HID_KEY_BACKSPACE)) b |= BTN_SELECT;

	ctl_value_1 = 0xFF080000 | b;
	ctl_value_2 = 0xFF040000;

	if (hid_key_held(HID_KEY_ESCAPE))
		quit = 1;
}

/* Scaled picture: as high as layer 3 (or as wide, if it is narrower),
 * centered, black around it */
static int nes_frame_alloc(void)
{
	display_layer3_size(&frame_w, &frame_h);

	pic_h = frame_h;
	pic_w = NES_W * frame_h / NES_H;
	if (pic_w > frame_w) {
		pic_w = frame_w;
		pic_h = NES_H * frame_w / NES_W;
	}
	pic_x = (frame_w - pic_w) / 2;

	frame = aligned_alloc(64, sizeof(*frame) * frame_w * frame_h);
	xmap = malloc(sizeof(*xmap) * pic_w);
	ymap = malloc(sizeof(*ymap) * pic_h);
	if (!frame || !xmap || !ymap)
		return 0;

	memset(frame, 0, sizeof(*frame) * frame_w * frame_h);
	for (uint32_t x = 0; x < pic_w; x++)
		xmap[x] = x * NES_W / pic_w;
	for (uint32_t y = 0; y < pic_h; y++)
		ymap[y] = y * NES_H / pic_h;

	/* RRRGGGBB: 3 bits to 0..255 is *255/7, 2 bits *255/3 */
	for (int c = 0; c < 256; c++) {
		uint32_t r = ((c >> 5) & 7) * 255 / 7;
		uint32_t g = ((c >> 2) & 7) * 255 / 7;
		uint32_t b = (c & 3) * 255 / 3;
		lut[c] = 0xFF000000 | (r << 16) | (g << 8) | b;
	}
	return 1;
}

static void nes_frame_free(void)
{
	free(frame);
	free(xmap);
	free(ymap);
	frame = NULL;
	xmap = ymap = NULL;
}

/* screen_buffer (256x240 RGB332) scaled into frame (nearest pixel) */
static void nes_frame_draw(void)
{
	int last = -1;
	uint32_t *prev = NULL;

	for (uint32_t y = 0; y < pic_h; y++) {
		uint32_t *d = frame + (frame_h - pic_h) / 2 * frame_w + y * frame_w + pic_x;

		if (ymap[y] == last) {          /* same NES line again: copy */
			memcpy(d, prev, sizeof(*d) * pic_w);
			continue;
		}
		const unsigned short *s = screen_buffer + ymap[y] * NES_W;
		for (uint32_t x = 0; x < pic_w; x++)
			d[x] = lut[s[xmap[x]] & 0xFF];
		last = ymap[y];
		prev = d;
	}
}

static void nes_stop(void)
{
#ifdef CONFIG_USE_AUDIO
	audio_stop();
#endif
	display_lock();
	display_layer3_off();           /* console visible again */
	display_unlock();

	nes_frame_free();
	free(cart_rom);
	cart_rom = NULL;
	running = 0;
	small_printf("nes: stopped\n");
}

/* iNES header: "NES" 0x1A, 16 KB PRG banks, 8 KB CHR banks, mapper */
static int nes_rom_ok(const unsigned char *rom, size_t length)
{
	if (length < 16 || memcmp(rom, "NES\x1A", 4)) {
		small_printf("nes: not an iNES (.nes) file\n");
		return 0;
	}
	if (rom[4] == 0 || length < 16 + rom[4] * 16384 + rom[5] * 8192) {
		small_printf("nes: file too short for %u PRG / %u CHR banks\n", rom[4], rom[5]);
		return 0;
	}
	return 1;
}

int nes_start(const char *name)
{
	size_t length;

	if (running) {
		small_printf("nes: already running\n");
		return 0;
	}

	unsigned char *rom = fs_read_file(name, &length);
	if (!rom)
		return 0;
	if (!nes_rom_ok(rom, length)) {
		free(rom);
		return 0;
	}

	if (!nes_frame_alloc() || !nes_core_reset()) {
		small_printf("nes: out of memory\n");
		nes_frame_free();
		free(rom);
		return 0;
	}

	/* power on: RAM with noise like the real one (xorshift, no libc rand),
	 * core state from the ROM */
	uint32_t r = (uint32_t)get_time_us() | 1;
	for (int i = 0; i < 32768; i++) {
		r ^= r << 13; r ^= r >> 17; r ^= r << 5;
		if (i < 8192)
			sys_ram[i] = (unsigned char)r;
		cart_ram[i] = (unsigned char)(r >> 8);
		ext_ram[i] = (unsigned char)(r >> 16);
	}
	cart_rom = rom;
	nes_init();

	small_printf("nes: %s, mapper %u, %u KB PRG, %u KB CHR, Esc quits\n", name,
	             rom[6] >> 4, rom[4] * 16, rom[5] * 8);

	joystick = 0;
	quit = 0;
#ifdef CONFIG_USE_AUDIO
	snd_wr = snd_rd = snd_frac = 0;
	snd_lp1 = snd_lp2 = snd_dc = 0;
	audio_start(nes_sound_fill);
#endif
	running = 1;
	return 1;
}

/* One NES frame: the core runs until the picture is done (it calls
 * nes_buttons() and nes_wait() at its end), then the picture to layer 3 */
int nes_exec(void)
{
	if (!running)
		return 0;

	while (!nes_ready_to_draw)
		nes_loop();
	nes_ready_to_draw = 0;

	if (quit) {
		nes_stop();
		return 0;
	}

	nes_frame_draw();

	display_lock();
	display_layer3_frame(frame);
	display_unlock();
	return 1;
}

#ifdef CONFIG_USE_SCHEDULER
/* Own task "nes": the command returns once the ROM is loaded. input_mutex
 * for the whole game: the keys are the game's, the command task waits. */
static void nes_task(void *arg)
{
	(void)arg;
	mutex_lock(&input_mutex);
	while (nes_exec())
		task_yield();
	mutex_unlock(&input_mutex);
}

void nes_run(void)
{
	if (!*cmd_args) {
		small_printf("usage: nes <file.nes>\n");
		return;
	}
	if (nes_start(cmd_args))
		create_task("nes", nes_task, NULL, 16 * 1024);
}
#else
extern void usb_exec(void);

/* "nes" command: the game is the main loop until Esc */
void nes_run(void)
{
	if (!*cmd_args) {
		small_printf("usage: nes <file.nes>\n");
		return;
	}
	if (!nes_start(cmd_args))
		return;

	while (nes_exec())
	{
		usb_exec();
		console_exec();
		statusbar_exec();
		display_exec();
	}
}
#endif
