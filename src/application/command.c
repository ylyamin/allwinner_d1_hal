#include <platform.h>
#include <command.h>
#include <console_task.h>
#include <log.h>
#include <ccu.h>
#include <string.h>
#include <gpio.h>
#include <uart.h>
#include <timer.h>
#include <led.h>
#include <twi.h>
#include <watchdog.h>
#ifdef CONFIG_USE_SMHC
#include <smhc.h>
#endif
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#endif
#ifdef CONFIG_USE_FAT32
#include <fs.h>
#endif
#ifdef CONFIG_USE_SCHEDULER
#include <scheduler.h>
#endif
#ifdef CONFIG_USE_RENDER
#include <render_task.h>
#endif
#ifdef CONFIG_USE_XV6
#include <xv6_task.h>
#endif
#ifdef CONFIG_USE_NES
#include <nes_task.h>
#endif

void cmd_help(void);
extern void logo(void);
extern void doom_run(void);
void cmd_fan(void);
void cmd_reset(void);

commands_t commands[] = {
    {.cmd = "help",     .hlp = "show commands", .func = cmd_help,       },
    {.cmd = "version",  .hlp = "show version",  .func = logo,           },
#ifdef CONFIG_USE_DOOM
    {.cmd = "doom",     .hlp = "doom game",     .func = doom_run,       },
#endif
#ifdef CONFIG_USE_RENDER
    {.cmd = "render",   .hlp = "3D renderer, any key quits", .func = render_task_run, },
#endif
#ifdef CONFIG_USE_NES
    {.cmd = "nes",      .hlp = "NES game: nes <file.nes>, Esc quits", .func = nes_run, },
#endif
#ifdef CONFIG_USE_XV6
    {.cmd = "xv6",      .hlp = "start xv6 (no way back, reset)", .func = xv6_run, },
#endif
    {.cmd = "fan",      .hlp = "fan on/off",    .func = cmd_fan,        },
    {.cmd = "reset",    .hlp = "system reset",  .func = cmd_reset,      },
    {.cmd = "timer",    .hlp = "TIMER0 1 kHz interrupts", .func = timer_test, },
    {.cmd = "led",      .hlp = "blink status LED", .func = led_test, },
    {.cmd = "twi",      .hlp = "TWI0 bus scan", .func = twi_test, },
#ifdef CONFIG_USE_SMHC
    {.cmd = "sd",       .hlp = "SD card init + read test", .func = smhc_test, },
#endif
#ifdef CONFIG_USE_FAT32
    {.cmd = "ls",       .hlp = "list folder: ls [path]", .func = cmd_ls, },
    {.cmd = "cat",      .hlp = "print file: cat <file>", .func = cmd_cat, },
#endif
#ifdef CONFIG_USE_SCHEDULER
    {.cmd = "ps",       .hlp = "task list", .func = scheduler_ps, },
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

/* Whole system reset, UART output sent before */
void cmd_reset(void)
{
    small_printf("reset\n");
    uart_flush();
    watchdog_reset();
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
    static int fan_on;

    fan_on = !fan_on;
    gpio_init(fan_gpio, ARRAY_SIZE(fan_gpio));
    gpio_set(&fan_gpio[0], fan_on ? GPIO_SET : GPIO_RESET);
    small_printf("fan %s\n", fan_on ? "on" : "off");
}


/* Text after the command word, e.g. "games" for "ls games"; "" if none */
const char *cmd_args = "";

void console_find_command(const char *str, size_t n)
{
    int cmd_found = 0, cmd_num = 0;
    size_t word = 0;

    while(word < n && str[word] != ' ')     /* command = first word */
        word++;
    cmd_args = str + word;
    while(*cmd_args == ' ')
        cmd_args++;

    if(str[0])
    {
        for(int i = 0; i < ARRAY_SIZE(commands); i++)
        {
            if(strncmp(commands[i].cmd, str, word) == 0)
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

/* Serial terminal typed like the keyboard: Enter (CR, LF or CR LF) -> '\r',
 * Backspace (DEL) -> '\b', Esc and escape sequences (arrows, F-keys) dropped */
static void console_uart_input(void)
{
    static int prev, esc;   /* esc: 1 after ESC, 2 inside ESC [ or ESC O */
    int c;

    while ((c = uart_getc()) >= 0)
    {
        int last = prev;
        prev = c;

        if (esc == 1 && (c == '[' || c == 'O')) { esc = 2; continue; }
        if (esc == 2) { if (c >= 0x40 && c <= 0x7e) esc = 0; continue; }
        esc = 0;

        if (c == 0x1b)                  { esc = 1; continue; }
        if (c == '\n' && last == '\r')  continue;
        if (c == '\n')                  c = '\r';
        if (c == 0x7f)                  c = '\b';
        keyboard_write(c);
    }
}

void console_inputs_exec(void)
{
    console_uart_input();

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
        else if(symbol == '\b') //backspace, empty line: nothing
        {
            if(command_string_num)
            {
                command_string_num--;
                command_string[command_string_num] = 0;
                small_printf("%c",symbol);
            }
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