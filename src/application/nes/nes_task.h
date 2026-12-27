#ifndef NES_TASK_H_
#define NES_TASK_H_

/* D1 backend of the NES emulator (src/external/picnes): ROM from the SD
 * card, picture on display layer 3, joystick/keyboard, sound */
int  nes_start(const char *name);   /* load the .nes file under /sd, start; 0: error */
int  nes_exec(void);                /* one frame; 0 after Esc (stopped) */
void nes_run(void);                 /* "nes <file>" command: scheduler: task "nes",
                                     * superloop: the loop until Esc */

#endif /* NES_TASK_H_ */
