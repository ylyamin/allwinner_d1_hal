#include <platform.h>
#include <command.h>
#include <console_task.h>
#include <log.h>
#include <ccu.h>
#include <string.h>
#include <gpio.h>
#ifdef CONFIG_USE_SMHC
#include <smhc.h>
#endif

void cmd_help(void);
extern void logo(void);
extern void doom_task_run(void);
void cmd_fan(void);
void cmd_sd(void);

commands_t commands[] = {
    {.cmd = "help",     .hlp = "show commands", .func = cmd_help,       },
    {.cmd = "version",  .hlp = "show version",  .func = logo,           },
#ifdef CONFIG_USE_DOOM
    {.cmd = "doom",     .hlp = "doom game",     .func = doom_task_run,  },
#endif
    {.cmd = "fan",      .hlp = "turn on fan",   .func = cmd_fan,        },
#ifdef CONFIG_USE_SMHC
    {.cmd = "sd",       .hlp = "init SD card, show partitions", .func = cmd_sd, },
#endif
};

#ifdef CONFIG_USE_SMHC
/* Init the card, read sector 0 (MBR) and print the partition table */
void cmd_sd(void)
{
    static uint8_t mbr[512] __attribute__((aligned(4)));

    if (smhc_init() != SMHC_OK) {
        small_printf("sd: init failed\n");
        return;
    }
    small_printf("sd: %u sectors (%u MB)\n", (unsigned)smhc_card_get_sectors(),
                 (unsigned)(smhc_card_get_sectors() / 2048));

    if (smhc_read(0, 1, mbr) != SMHC_OK) {
        small_printf("sd: read sector 0 failed\n");
        return;
    }
    if (mbr[510] != 0x55 || mbr[511] != 0xaa) {
        small_printf("sd: no MBR signature (%02x %02x)\n", mbr[510], mbr[511]);
        return;
    }
    for (int i = 0; i < 4; i++) {
        uint8_t *p = &mbr[446 + 16 * i];
        uint32_t lba  = p[8]  | p[9]  << 8 | p[10] << 16 | (uint32_t)p[11] << 24;
        uint32_t size = p[12] | p[13] << 8 | p[14] << 16 | (uint32_t)p[15] << 24;
        if (p[4])
            small_printf("sd: part %d type 0x%02x start %u size %u MB\n",
                         i + 1, p[4], (unsigned)lba, (unsigned)(size / 2048));
    }
}
#endif

void cmd_help(void)
{
    small_printf("List of commands:\n");
    for(int i = 0; i < ARRAY_SIZE(commands); i++)
        small_printf("%10s - %s\n",commands[i].cmd,commands[i].hlp);
}

void run_command(const char *str)
{
    for(int i = 0; i < ARRAY_SIZE(str); i++)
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
    int cmd_found, cmd_num;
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
            console_find_command(command_string, command_string_num);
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