// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: main_superloop.c
 * Author: ylyamin
 * main() without CONFIG_USE_SCHEDULER: one endless loop (superloop) calls
 * every job in turn. With the scheduler: main_scheduler.c instead.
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



