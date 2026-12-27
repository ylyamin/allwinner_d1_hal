#ifndef RENDER_TASK_H_
#define RENDER_TASK_H_

/* D1 backend of the 3D renderer (src/external/render): model from the SD
 * card or built in, frames on the display layer that Doom uses */
int  render_task_start(void);   /* load the model, layer on; 0: error */
int  render_task_exec(void);    /* one frame; 0 after a key was pressed (stopped) */
void render_task_run(void);     /* "render" command: scheduler: task "render",
                                 * superloop: the loop until a key */

#endif /* RENDER_TASK_H_ */
