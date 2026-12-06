#include <platform.h>
#include <command.h>
#include <console_task.h>
#include <log.h>
#include <ccu.h>
#include <string.h>
#include <gpio.h>
#include <uart.h>
#include <timer.h>
#include <thermal.h>
#include <led.h>
#include <gr.h>
#include <g2d.h>
#include <de.h>
#include <tcon_lcd.h>
#ifdef CONFIG_USE_TWI
#include <twi.h>
#endif
#ifdef CONFIG_USE_SMHC
#include <smhc.h>
#endif
#ifdef CONFIG_USE_DMAC
#include <dmac.h>
#endif
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#endif

void cmd_help(void);
extern void logo(void);
extern void doom_task_run(void);
void cmd_fan(void);

commands_t commands[] = {
    {.cmd = "help",     .hlp = "show commands", .func = cmd_help,       },
    {.cmd = "version",  .hlp = "show version",  .func = logo,           },
#ifdef CONFIG_USE_DOOM
    {.cmd = "doom",     .hlp = "doom game",     .func = doom_task_run,  },
#endif
    {.cmd = "fan",      .hlp = "turn on fan",   .func = cmd_fan,        },
    {.cmd = "gpio",     .hlp = "GPIO port registers", .func = gpio_test, },
    {.cmd = "uart",     .hlp = "UART settings + characters", .func = uart_test, },
    {.cmd = "timer",    .hlp = "TIMER0 1 kHz interrupts", .func = timer_test, },
    {.cmd = "thermal",  .hlp = "temperature + calibration", .func = thermal_test, },
    {.cmd = "led",      .hlp = "blink status LED", .func = led_test, },
    {.cmd = "gr",       .hlp = "drawing self check", .func = gr_test, },
    {.cmd = "g2d",      .hlp = "G2D rotate 90 check", .func = g2d_test, },
    {.cmd = "de",       .hlp = "display mixer state", .func = de_test, },
    {.cmd = "tcon",     .hlp = "LCD timing controller state", .func = tcon_lcd_test, },
#ifdef CONFIG_USE_TWI
    {.cmd = "twi",      .hlp = "TWI0 bus scan", .func = twi_test, },
#endif
#ifdef CONFIG_USE_SMHC
    {.cmd = "sd",       .hlp = "SD card init + read test", .func = smhc_test, },
#endif
#ifdef CONFIG_USE_DMAC
    {.cmd = "dma",      .hlp = "DMA memcpy test", .func = dmac_test, },
#endif
#ifdef CONFIG_USE_AUDIO
    {.cmd = "beep",     .hlp = "audio 1 kHz test", .func = audio_test, },
#endif
};

void cmd_help(void)
{
    small_printf("List of commands:\n");
    for(int i = 0; i < ARRAY_SIZE(commands); i++)
        small_printf("%10s - %s\n",commands[i].cmd,commands[i].hlp);
}

void run_command(const char *str)
{
    for(int i = 0; str[i]; i++)
        keyboard_write(str[i]);
    keyboard_write('\r');
}

void cmd_fan(void)
{
    struct gpio_t fan_gpio[] = {
        {
            .gpio = GPIOD,
            .pin = BV(10),  //FAN
            .mode = GPIO_MODE_OUTPUT,
            .pupd = GPIO_PUPD_UP,
            .drv =  GPIO_DRV_3,
            .state = GPIO_RESET,
        },
    };
    gpio_init(fan_gpio, ARRAY_SIZE(fan_gpio));
    gpio_set(&fan_gpio[0], GPIO_SET);
}


void console_find_command(const char *str, size_t n)
{
    int cmd_found = 0, cmd_num = 0;
    if(str[0])
    {
        for(int i = 0; i < ARRAY_SIZE(commands); i++)
        {
            if(strncmp(commands[i].cmd, str, n) == 0)
            { cmd_found = 1; cmd_num = i; }
        }

        if(cmd_found)
        {
            small_printf("\n");
            commands[cmd_num].func();
        }
        else
            small_printf("\nCommand: '%s' not found. Use 'help'", str);
    }
}

uint8_t command_string[BUFF_SIZE];
int command_string_num = 0;
int command_welcome = 1;

void console_command_handler(void)
{

    if(command_welcome)
    {
        small_printf(WELCOME);
        command_welcome = 0;
    }

    while(fifo_get_available(&keyboard_fifo))
    {
        uint8_t symbol = keyboard_read();
        
        if (symbol == '\x1b') symbol = '\0'; //Esc ignore
        
        if (symbol == '\r') //Enter 
        {   
            console_find_command((const char *)command_string, command_string_num);
            small_printf("\n");
            small_printf(WELCOME);

            //flush command
            for(int i = 0; i < BUFF_SIZE; i++) command_string[i] = 0;
            command_string_num = 0;
        }
        else if((symbol == '\b') && command_string_num) //backspace
        {
            command_string_num--;
            command_string[command_string_num] = 0;
            small_printf("%c",symbol);
        }
        else
        {
            if(command_string_num < BUFF_SIZE)
            {
                command_string[command_string_num] = symbol;
                command_string_num++;
            }
            small_printf("%c",symbol);
        }
    }
}