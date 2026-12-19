#ifndef DOOM_TASK_H_
#define DOOM_TASK_H_

void doom_task_init(void);
int  doom_task_exec(void);
void doom_task_run(void);
void doom_start(void);      /* "doom" command: scheduler: new task "doom", superloop: runs it */

#endif /*  DOOM_TASK_H_ */