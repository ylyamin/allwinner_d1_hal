// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: ocp8178.h
 * Author: ylyamin
 */
#ifndef OCP8178_H_
#define OCP8178_H_

void ocp8178_on(void);              /* PWM on CTRL at the last brightness */
void ocp8178_off(void);
void ocp8178_set(int percent);      /* 0..100 */
int  ocp8178_get(void);

#endif /* OCP8178_H_ */
