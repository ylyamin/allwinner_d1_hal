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
#include <tlsf.h>
#include <g2d.h>
#include <wallpaper.h>

extern unsigned char __HeapBase; 
extern unsigned char __HeapLimit; 
tlsf_t mem_pool = NULL;

void main(void)
{
    size_t s = (size_t)(&__HeapLimit - &__HeapBase);
	LOG_W("heap: creating mem pool @ %08x size %d\n", &__HeapBase, s);
	mem_pool = tlsf_create_with_pool((void *)&__HeapBase, s);

    g2d_init();     /* first: console, statusbar, wallpaper draw by G2D */

    console_task_init();
    
    statusbar_init();
    
    display_task_init();

    wallpaper_init();   /* background under console and statusbar */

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
        usb_task_exec(); // runs with dcache off, see usb_task.c
#endif
                
        console_render();    
        
        statusbar();
        
        console_command_handler(); 

        display_task_exec();	
        
#ifdef CONFIG_USE_DOOM
        if(i++ == 100) run_command("doom");
#endif
    }
}



