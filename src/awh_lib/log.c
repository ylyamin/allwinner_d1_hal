/*
 * File: log.c
 * Author: ylyamin
 */
#include <log.h>
#include <tinyprintf.h>
#ifndef BOOTLOADER
#include <console_task.h>
#endif

extern putcf stdout_putf;
extern void *stdout_putp;

int small_printf(const char *fmt, ...)
{
    va_list va;
    va_start(va, fmt);

#ifndef BOOTLOADER
    va_list va2;
    va_copy(va2, va);   /* tfp_format consumes va, the display needs its own copy */
#endif

    tfp_format(stdout_putp, stdout_putf, fmt, va); //print to uart

#ifndef BOOTLOADER
    if(console_task_init_finish()) //print to dispaly
    {
        char str_out[200];
        int retval = tfp_vsnprintf(str_out, 200, fmt, va2);

        for(int j = 0; j < retval; j++)
        {
            console_string_buf_write(str_out[j]);
        }

    }
    va_end(va2);
#endif
    va_end(va);
    return 0;
}