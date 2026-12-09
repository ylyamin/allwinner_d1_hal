#ifndef DISPLAY_TASK_H_
#define DISPLAY_TASK_H_

void display_configure(void);        /* buffers, DE layers, G2D rotation */
void display_set_framebuffer(void *fb0, void *fb1, void *fb2);  /* sources, new content; NULL: keep */
void display_task_init(void);
void display_set_background(void *fb);   /* picture under framebuffer0/1, NULL: none */
void display_task_exec(void);
void display_force_frame(void);

/* Tests */
void display_test_static(void);      /* patterns before the first picture */
void display_test_dynamic(void);     /* moving lines, from display_task_exec() */

#endif /* DISPLAY_TASK_H_ */
