#ifndef DOOM_TASK_H_
#define DOOM_TASK_H_

int  doom_start(void);      /* start a game: 0 if it cannot (heap too small) */
int  doom_exec(void);       /* one round: sound, keys, frame; 0 after quit */
void doom_run(void);        /* "doom" command: scheduler: task "doom",
                             * superloop: the game loop until quit */

#endif /*  DOOM_TASK_H_ */
