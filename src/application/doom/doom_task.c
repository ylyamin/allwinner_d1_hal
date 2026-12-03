#include <platform.h>
#include <log.h>
#include <tlsf.h>
#include <string.h>
#include <ccu.h>
#include <de.h>
#include <console_task.h>
#include <hid_app.h>

#include "DOOM.h"
#include "doomdef.h"
#include "doomtype.h"
#include <g2d.h>

extern tlsf_t mem_pool;
extern struct fifo_t keyboard_fifo;
extern struct fifo_t joystick_fifo;

extern uint32_t *doom_framebuffer;
extern struct g2d_rot_t g2d_rot_doom_config;

uint8_t doom_inited = 0;
uint8_t doom_run = 0;

void doom_print_fnc(const char* fmt)
{
    small_printf(fmt);
}

void* doom_malloc_fnc(int size) 
{
    return tlsf_memalign(mem_pool, 16, size);
}
void doom_free_fnc(void* ptr) 
{
	tlsf_free(mem_pool, ptr);
}

/* doom1.wad embedded by doom1_wad.S */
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
    *usec = (int)(us % 1000000);   /* fraction of the second only */
}

char* doom_getenv_fnc(const char* var) 
{ 
    return "/home"; 
}

void doom_exit_fnc(int code)
{
    doom_run = 0;
    de_pipe(1,0);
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

    char argv[0]; 
    doom_init(0, *argv, 0);
}

uint8_t key, previous_key, frame_cnt;

extern int I_GetTime(void);   /* Doom time in tics, TICRATE = 35 per second */
static int last_tic;

/* Returns 1 if Doom advanced (new frame to show), 0 if no tic was due yet */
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

    /* Game logic at a fixed 35 tics/s: run every tic that is due
     * (catches up if a frame took longer than one tic) */
    int now = I_GetTime();
    if (now == last_tic)
        return 0;

    while (last_tic != now)
    {
        doom_force_update();
        last_tic++;

        /* Keyboard sends press only: release the key after 2 tics */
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

extern void usb_task_exec(void);

void doom_task_run(void)
{
    doom_run = 1;
    
    if(!doom_inited)
    {
        doom_task_init();
        g2d_rot_doom_config.src_fb = doom_framebuffer;
        doom_inited = 1;
    }
    
    de_pipe(1,1);

    last_tic = I_GetTime();   /* no catch-up burst for time spent in init / outside Doom */

    while(doom_run)
    {   
        usb_task_exec();
        if (doom_task_exec())   /* redraw only when Doom advanced */
        {
            g2d_rot(g2d_rot_doom_config);
            while(!g2d_rot_finish());
        }
    }
}