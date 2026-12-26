#ifndef COMMAND_H_
#define COMMAND_H_

#define BUFF_SIZE 100
#define WELCOME ">"

typedef struct
{
    char *cmd;
    char *hlp;
    void (*func)(void);    
} commands_t;

extern struct fifo_t keyboard_fifo;
extern const char *cmd_args;   /* arguments of the running command */

void run_command(const char *str);
void console_inputs_exec(void);

#endif /* COMMAND_H_ */