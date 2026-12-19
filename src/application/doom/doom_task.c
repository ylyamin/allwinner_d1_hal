#include <platform.h>
#include <log.h>
#include <stdlib.h>
#include <string.h>
#include <ccu.h>
#include <de.h>
#include <console_task.h>
#include <hid_app.h>

#include "DOOM.h"
#include "doomdef.h"
#include "doomtype.h"
#include <g2d.h>
#include <display_task.h>
#ifdef CONFIG_USE_SCHEDULER
#include <scheduler.h>
#endif
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#include "doom_music.h"
#endif

extern struct fifo_t keyboard_fifo;
extern struct fifo_t joystick_fifo;

extern uint32_t *doom_framebuffer;

uint8_t doom_inited = 0;
uint8_t doom_run = 0;

void doom_print_fnc(const char* fmt)
{
    small_printf(fmt);
}

void* doom_malloc_fnc(int size)
{
    void *p = aligned_alloc(16, size);

    /* Doom does not check: a NULL here crashes it later at a strange address */
    if (!p)
        LOG_E("doom: out of memory, %d bytes", size);
    return p;
}

/* Doom's zone (mb_used MB, 12 MB on 64 bit) plus its screens and buffers:
 * checked before the first start, so a too small heap is a message, not a
 * crash inside Doom */
extern int mb_used;
#define DOOM_HEAP_MARGIN    (1024 * 1024)

static int doom_heap_ok(void)
{
    size_t need = (size_t)mb_used * 1024 * 1024 + DOOM_HEAP_MARGIN;
    void *p = malloc(need);

    if (!p) {
        LOG_E("doom: needs %u KB of free heap, not available", (unsigned)(need / 1024));
        return 0;
    }
    free(p);
    return 1;
}
void doom_free_fnc(void* ptr) 
{
	free(ptr);
}

extern const unsigned char doom1_wad[];
extern const unsigned int  doom1_wad_len;

int file_counter = 0;

void* doom_open_fnc(const char* filename, const char* mode)
{
    if(strcmp(filename,"/home/doom1.wad") == 0)
    {
        file_counter = 0;
        return (void *)doom1_wad;
    }     
    else
        return 0;
}

void doom_close_fnc(void* handle) 
{
}

int doom_read_fnc(void* handle, void *buf, int count)
{
    if(file_counter <= doom1_wad_len)
    {
        memcpy(buf, handle + file_counter, count);
        file_counter += count;
        return count;
    }
    else    
        return 0;
}

int doom_write_fnc(void* handle, const void *buf, int count)
{
    LOG_W("doom_write_fnc");
    return -1;
}
int doom_seek_fnc(void* handle, int offset, doom_seek_t origin)
{
    if(origin == DOOM_SEEK_SET) file_counter = offset;
    if(origin == DOOM_SEEK_CUR) file_counter += offset;
    if(origin == DOOM_SEEK_END) file_counter = doom1_wad_len + offset;
    return 0;
}
int doom_tell_fnc(void* handle)
{
    return file_counter;
}
int doom_eof_fnc(void* handle)
{
    if(file_counter == doom1_wad_len)
        return 1;
    else
        return 0;
}    

void doom_gettime_fnc(int* sec, int* usec)
{
    unsigned long us = get_time_us();
    *sec  = (int)(us / 1000000);
    *usec = (int)(us % 1000000);
}

char* doom_getenv_fnc(const char* var) 
{ 
    return "/home"; 
}

#ifdef CONFIG_USE_AUDIO
/*
 * Doom sound
 *
 * Doom mixes its sound effects at 11025 Hz, the codec plays 48000 Hz.
 * Two sides meet in a ring buffer:
 *
 *   main loop                      ring                  audio IRQ (every 1024 frames)
 *   doom_sound_pump()  --writes-->  snd_ring  --reads-->  doom_sound_fill()
 *   doom_get_sound_buffer()         11025 Hz              resample to 48000 Hz
 *                                                          -> DMA -> DAC -> speakers
 *
 * - Mixing runs in the main loop, same place as the game logic, so the
 *   sound channels are never changed while they are being mixed.
 * - The pump asks Doom for a new chunk only when the ring has room,
 *   so the speed of the DAC sets the speed of the sound.
 * - snd_wr / snd_rd count frames written / read and only grow.
 *   Fill level = snd_wr - snd_rd, position in ring = counter & (SND_RING - 1).
 *   Only the pump changes snd_wr, only the IRQ changes snd_rd.
 * - Ring size is the delay: 1024 frames = 93 ms max. Bigger ring is safer
 *   against crackle when the main loop is slow, but sound comes later.
 */
#define SND_RING    1024    /* stereo frames, power of 2 */
#define SND_CHUNK   512     /* frames per doom_get_sound_buffer() */

/* Doom frames per one output frame, fixed point 16.16: 11025/48000 = 0.2297 */
#define SND_STEP    ((DOOM_SAMPLERATE << 16) / AUDIO_RATE)

static int16_t snd_ring[SND_RING * 2];      /* L, R, L, R ... */
static volatile uint32_t snd_wr, snd_rd;
static uint32_t snd_frac;                   /* position between two Doom frames, 0..0xFFFF */

/* Main loop: keep the ring full */
static void doom_sound_pump(void)
{
    while (SND_RING - (snd_wr - snd_rd) >= SND_CHUNK)
    {
        /* Doom mixes the next 512 stereo frames of all playing sounds */
        short *s = doom_get_sound_buffer();
        for (int i = 0; i < SND_CHUNK; i++)
        {
            uint32_t w = (snd_wr + i) & (SND_RING - 1);
            snd_ring[2 * w]     = s[2 * i];
            snd_ring[2 * w + 1] = s[2 * i + 1];
        }
        /* add music to the same 512 frames (chunk never wraps in the ring) */
        music_render(&snd_ring[2 * (snd_wr & (SND_RING - 1))], SND_CHUNK);
        /* samples must be in the ring before the IRQ sees the new snd_wr */
        __asm__ volatile("" ::: "memory");
        snd_wr += SND_CHUNK;
    }
}

/* Linear interpolation: a + (b - a) * frac, frac 0..0xFFFF means 0..1 */
static int16_t lerp(int16_t a, int16_t b, uint32_t frac)
{
    return a + (((int32_t)b - a) * (int32_t)(frac >> 4) >> 12);
}

/*
 * Audio IRQ: make 48 kHz frames from 11025 Hz ring.
 * For every output frame take two neighbour Doom frames r0, r1 and
 * a point between them (snd_frac). Each output frame moves 0.2297 Doom
 * frames forward, so one Doom frame is used for about 4.35 output frames.
 */
static void doom_sound_fill(int16_t *b, int frames)
{
    for (int i = 0; i < frames; i++)
    {
        /* ring empty (main loop was too slow): play silence */
        if (snd_wr - snd_rd < 2)
        {
            b[2 * i] = b[2 * i + 1] = 0;
            continue;
        }
        uint32_t r0 = snd_rd & (SND_RING - 1);
        uint32_t r1 = (snd_rd + 1) & (SND_RING - 1);
        b[2 * i]     = lerp(snd_ring[2 * r0],     snd_ring[2 * r1],     snd_frac);
        b[2 * i + 1] = lerp(snd_ring[2 * r0 + 1], snd_ring[2 * r1 + 1], snd_frac);

        /* step forward, integer part moves to the next Doom frame */
        snd_frac += SND_STEP;
        snd_rd   += snd_frac >> 16;
        snd_frac &= 0xFFFF;
    }
}
#endif

void doom_exit_fnc(int code)
{
    doom_run = 0;
    de_pipe(1,0);
#ifdef CONFIG_USE_AUDIO
    audio_stop();
#endif
}

void doom_task_init(void)
{
    doom_set_print(doom_print_fnc);
    doom_set_malloc(doom_malloc_fnc, doom_free_fnc);
    doom_set_file_io( doom_open_fnc,
                      doom_close_fnc,
                      doom_read_fnc,
                      doom_write_fnc,
                      doom_seek_fnc,
                      doom_tell_fnc,
                      doom_eof_fnc);
    doom_set_gettime(doom_gettime_fnc);
    doom_set_exit(doom_exit_fnc);
    doom_set_getenv(doom_getenv_fnc);

    doom_init(0, NULL, 0);
}

uint8_t key, previous_key, frame_cnt;

extern int I_GetTime(void);
static int last_tic;

int doom_task_exec(void)
{

    if(fifo_empty(&keyboard_fifo) != 1)
    {
        key = keyboard_read();
        if(key == HID_KEY_CONTROL_RIGHT  )key = DOOM_KEY_CTRL;
        doom_key_down(key);
    }

    if(fifo_empty(&joystick_fifo) != 1)
    {
        joystick_out_t joystick_out = (joystick_out_t) joystick_read();
        ( joystick_out.bit.button_b) ? doom_key_down(DOOM_KEY_ENTER      ) : doom_key_up(DOOM_KEY_ENTER      );
        ( joystick_out.bit.button_y) ? doom_key_down(DOOM_KEY_SPACE      ) : doom_key_up(DOOM_KEY_SPACE      );
        ( joystick_out.bit.button_a) ? doom_key_down(DOOM_KEY_CTRL       ) : doom_key_up(DOOM_KEY_CTRL       );
        ( joystick_out.bit.x_left  ) ? doom_key_down(DOOM_KEY_LEFT_ARROW ) : doom_key_up(DOOM_KEY_LEFT_ARROW );
        ( joystick_out.bit.x_right ) ? doom_key_down(DOOM_KEY_RIGHT_ARROW) : doom_key_up(DOOM_KEY_RIGHT_ARROW);
        ( joystick_out.bit.y_up  )   ? doom_key_down(DOOM_KEY_UP_ARROW   ) : doom_key_up(DOOM_KEY_UP_ARROW   );
        ( joystick_out.bit.y_down )  ? doom_key_down(DOOM_KEY_DOWN_ARROW ) : doom_key_up(DOOM_KEY_DOWN_ARROW );
    }

    /* 35 tics/s */
    int now = I_GetTime();
    if (now == last_tic)
        return 0;

    while (last_tic != now)
    {
        doom_force_update();
        last_tic++;

        /* key release after 2 tics */
        if (previous_key && (++frame_cnt == 2))
        {
            doom_key_up(previous_key);
            frame_cnt = 0;
        }
        previous_key = key;
    }

    //doom_button_up(doom_button_t button);
    //doom_mouse_move(int delta_x, int delta_y);
    return 1;
}

extern void usb_exec(void);

void doom_task_run(void)
{
    if (!doom_inited && !doom_heap_ok())
        return;                     /* back to the console */

    doom_run = 1;

#ifdef CONFIG_USE_SCHEDULER
    /* display engine is shared with the display task */
    mutex_lock(&display_mutex);
#endif
    if(!doom_inited)
    {
        doom_task_init();
        display_set_framebuffer(NULL, NULL, doom_framebuffer);
        doom_inited = 1;
    }

    de_pipe(1,1);
#ifdef CONFIG_USE_SCHEDULER
    mutex_unlock(&display_mutex);
#endif

    last_tic = I_GetTime();

#ifdef CONFIG_USE_AUDIO
    snd_wr = snd_rd = snd_frac = 0;
    music_reset();
    doom_sound_pump();
    audio_start(doom_sound_fill);
#endif

    while(doom_run)
    {
#ifdef CONFIG_USE_AUDIO
        doom_sound_pump();
#endif
#ifdef CONFIG_USE_SCHEDULER
        /* usb, console, statusbar and display run as their own tasks; a frame
         * (and de_pipe in doom_exit_fnc) uses G2D/DE: under display_mutex */
        mutex_lock(&display_mutex);
        if (doom_task_exec())
            display_force_frame();
        mutex_unlock(&display_mutex);
        task_yield();
#else
#ifdef CONFIG_USE_USB
        usb_exec();
#endif
        if (doom_task_exec())
            display_force_frame();

        console_exec();    
        
        statusbar_exec();

        display_exec();
#endif
    }
}
#ifdef CONFIG_USE_SCHEDULER
/*
 * "doom" command: Doom runs as its own task "doom" (big stack), the command
 * returns at once. The task ends when Doom is quit (doom_exit_fnc), its
 * stack is freed when the slot is reused. It holds input_mutex for the
 * whole game: the keys are Doom's, the command task waits for the mutex.
 */
#define DOOM_STACK  (96 * 1024)

static volatile int doom_task_on;

static void doom_task(void *arg)
{
    (void)arg;
    mutex_lock(&input_mutex);   /* after the command round that started us */
    doom_task_run();            /* until Doom is quit */
    mutex_unlock(&input_mutex);
    doom_task_on = 0;
}                               /* return: task_exit() */

void doom_start(void)
{
    if (doom_task_on) {
        small_printf("doom: already running\n");
        return;
    }
    doom_task_on = 1;
    if (create_task("doom", doom_task, NULL, DOOM_STACK) < 0)
        doom_task_on = 0;
}
#else
/* superloop: Doom runs inside the command until it is quit */
void doom_start(void)
{
    doom_task_run();
}
#endif
