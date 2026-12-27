#ifndef DISPLAY_TASK_H_
#define DISPLAY_TASK_H_
#include <stdint.h>

void display_configure(void);        /* buffers, DE layers, G2D rotation */
void display_set_framebuffer(void *fb0, void *fb1, void *fb2);  /* sources, new content; NULL: keep */
void display_init(void);
void display_set_background(void *fb);   /* picture under framebuffer0/1, NULL: none */
void display_exec(void);
void display_force_frame(void);

/* Layer 3 (renderer): native size left of the status bar, over the console */
void display_layer3_size(uint32_t *w, uint32_t *h);   /* source size, landscape */
void display_layer3_frame(void *src);   /* show src (layer on), next vsync */
void display_layer3_off(void);

/* Tests */
void display_test_static(void);      /* patterns before the first picture */
void display_test_dynamic(void);     /* moving lines, from display_exec() */

#endif /* DISPLAY_TASK_H_ */
