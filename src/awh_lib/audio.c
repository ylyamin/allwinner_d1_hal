/*
 * File: audio.c
 * Author: ylyamin
 * Audio codec: DAC -> HPOUT, DMA ring of two buffers.
 * DevTerm/uConsole: HPOUT -> audio switch (PB2) -> amplifier (PE1) -> speakers.
 */
#include "platform.h"
#include "audio.h"
#include "dmac.h"
#include "cache.h"
#include "ccu.h"
#include "gpio.h"
#include "log.h"
#include <string.h>

#ifndef CONFIG_USE_DMAC
#error "audio needs CONFIG_USE_DMAC"
#endif

#if defined(CONFIG_PLATFORM_DEVTERM) || defined(CONFIG_PLATFORM_UCONSOLE)
#define AUDIO_AMP
#include "axp228.h"
#endif

#define AUDIO_DMA_CH    2
#define DRQ_AUDIO_CODEC 7

/* Bandgap trim, efuse */
#define SID_BG_TRIM     (*(volatile uint32_t *)(SID_BASE + 0x228))

/* AC_DAC_FIFOC */
#define FIFOC_FS_48K    (0 << 29)
#define FIFOC_FS_MASK   (7 << 29)
#define FIFOC_MODE_LSB  BV(24)
#define FIFOC_MONO      BV(6)
#define FIFOC_24BIT     BV(5)
#define FIFOC_DRQ_EN    BV(4)
#define FIFOC_FLUSH     BV(0)

static int16_t buf[2][AUDIO_FRAMES * 2] __attribute__((aligned(64)));
static struct dmac_desc desc[2] __attribute__((aligned(64)));
static audio_fill_t fill_fn;
static volatile int next;
static volatile int irq_cnt;
static volatile int stopping;

#ifdef AUDIO_AMP
static struct gpio_t amp_gpio[] = {
	{ .gpio = GPIOB, .pin = BV(2), .mode = GPIO_MODE_OUTPUT, .pupd = GPIO_PUPD_OFF, .drv = GPIO_DRV_1, .state = GPIO_RESET }, /* AUD_SWITCH */
	{ .gpio = GPIOE, .pin = BV(1), .mode = GPIO_MODE_OUTPUT, .pupd = GPIO_PUPD_OFF, .drv = GPIO_DRV_1, .state = GPIO_RESET }, /* PA_EN */
};
#endif

void audio_init(void)
{
#ifdef AUDIO_AMP
	axp_audio_control(TWI0, 1);
	gpio_init(amp_gpio, ARRAY_SIZE(amp_gpio));
#endif

	ccu_audio_enable();

	uint32_t trim = (SID_BG_TRIM >> 16) & 0xFF;
	if (!trim)
		trim = 0x19;

	/* ALDO, HPLDO on, 1.8V */
	AUDIO_CODEC->POWER_REG = BV(31) | BV(30) | (3 << 12) | (3 << 8) | trim;
	AUDIO_CODEC->RAMP_REG = (AUDIO_CODEC->RAMP_REG & ~3) | BV(0);

	/* Digital: 48 kHz, 16 bit, stereo, volume 0 dB */
	AUDIO_CODEC->AC_DAC_FIFOC = (AUDIO_CODEC->AC_DAC_FIFOC & ~(FIFOC_FS_MASK | FIFOC_MONO | FIFOC_24BIT)) |
	                            FIFOC_FS_48K | FIFOC_MODE_LSB;
	AUDIO_CODEC->DAC_VOL_CTRL = BV(16) | (0xA0 << 8) | 0xA0;
	AUDIO_CODEC->AC_DAC_DPC |= BV(31);

	/* Analog: DACL, DACR, headphone driver 0 dB */
	AUDIO_CODEC->DAC_REG |= BV(15) | BV(14);
	AUDIO_CODEC->HP2_REG = (AUDIO_CODEC->HP2_REG & ~(7 << 28)) | BV(21) | BV(20);

#ifdef AUDIO_AMP
	gpio_set(&amp_gpio[0], GPIO_SET);
	gpio_set(&amp_gpio[1], GPIO_SET);
#endif
}

static void fade_out(int16_t *b, int frames)
{
	for (int i = 0; i < frames; i++) {
		b[2 * i]     = (int32_t)b[2 * i]     * (frames - i) / frames;
		b[2 * i + 1] = (int32_t)b[2 * i + 1] * (frames - i) / frames;
	}
}

/* Buffer played: refill it while DMA plays the other one.
 * Stop: one buffer fade out, then silence */
static void audio_irq(int ch, uint32_t flags, void *arg)
{
	(void)ch; (void)flags; (void)arg;
	int16_t *b = buf[next];

	if (stopping < 2) {
		fill_fn(b, AUDIO_FRAMES);
		if (stopping == 1)
			fade_out(b, AUDIO_FRAMES);
	} else {
		memset(b, 0, sizeof(buf[0]));
	}
	if (stopping)
		stopping++;

	dcache_clean(b, sizeof(buf[0]));
	next ^= 1;
	irq_cnt++;
}

void audio_start(audio_fill_t fill)
{
	fill_fn = fill;

	for (int i = 0; i < 2; i++) {
		fill(buf[i], AUDIO_FRAMES);
		dcache_clean(buf[i], sizeof(buf[i]));

		desc[i].cfg  = DMAC_CFG_SRC(DMAC_DRQ_DRAM, DMAC_LINEAR, DMAC_BURST_8, DMAC_WIDTH_16) |
		               DMAC_CFG_DST(DRQ_AUDIO_CODEC, DMAC_IO, DMAC_BURST_8, DMAC_WIDTH_16);
		desc[i].src  = (uint32_t)(uintptr_t)buf[i];
		desc[i].dst  = (uint32_t)(uintptr_t)&AUDIO_CODEC->AC_DAC_TXDATA;
		desc[i].len  = sizeof(buf[i]);
		desc[i].para = DMAC_WAIT_NORMAL;
		desc[i].link = (uint32_t)(uintptr_t)&desc[i ^ 1];
	}

	next = 0;
	irq_cnt = 0;
	stopping = 0;
	dmac_irq(AUDIO_DMA_CH, DMAC_IRQ_PKG, audio_irq, NULL);
	dmac_start(AUDIO_DMA_CH, desc);
	AUDIO_CODEC->AC_DAC_FIFOC |= FIFOC_FLUSH | FIFOC_DRQ_EN;
}

void audio_stop(void)
{
	/* wait: fade out buffer and one silent buffer played */
	unsigned long t = get_time_ms();
	stopping = 1;
	while (stopping < 4 && get_time_ms() - t < 200);

	AUDIO_CODEC->AC_DAC_FIFOC &= ~FIFOC_DRQ_EN;
	dmac_stop(AUDIO_DMA_CH);
	dmac_irq(AUDIO_DMA_CH, 0, NULL, NULL);
}

/* Console command "beep": 1 kHz sine, 1 second */
static const int16_t sine_1k[48] = {
	     0,   1044,   2071,   3061,   4000,   4870,   5657,   6347,
	  6928,   7391,   7727,   7932,   8000,   7932,   7727,   7391,
	  6928,   6347,   5657,   4870,   4000,   3061,   2071,   1044,
	     0,  -1044,  -2071,  -3061,  -4000,  -4870,  -5657,  -6347,
	 -6928,  -7391,  -7727,  -7932,  -8000,  -7932,  -7727,  -7391,
	 -6928,  -6347,  -5657,  -4870,  -4000,  -3061,  -2071,  -1044,
};
static int phase;

static void beep_fill(int16_t *b, int frames)
{
	for (int i = 0; i < frames; i++) {
		b[2 * i]     = sine_1k[phase];
		b[2 * i + 1] = sine_1k[phase];
		if (++phase == ARRAY_SIZE(sine_1k))
			phase = 0;
	}
}

void audio_test(void)
{
	phase = 0;
	audio_start(beep_fill);
	delay_ms(1000);
	int cnt = irq_cnt;
	audio_stop();
	LOG_I("audio: 1 kHz 1 s, %d buffers refilled (expected ~%d)", cnt, AUDIO_RATE / AUDIO_FRAMES);
}
