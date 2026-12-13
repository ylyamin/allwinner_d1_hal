// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: switch.s
 * Author: ylyamin
 * Context switch between tasks (M-mode, RV64, lp64d).
 *
 * switch_context(&prev->sp, &next->sp) is an ordinary function call, so the
 * calling convention already lets it destroy the caller-saved registers
 * (ra is saved here only because ret needs it later, t0-t6, a0-a7,
 * ft0-ft11, fa0-fa7). Only the callee-saved ones must be kept:
 *   ra, s0-s11, fs0-fs11 -> pushed on the old task's stack (switch frame)
 *   sp                   -> stored in prev->sp
 * Everything else of an interrupted task (all registers, mepc, mstatus) is
 * already in its trap frame, further up its own stack (trap_func).
 *
 * Switch frame, 208 bytes (16-byte aligned), must match scheduler.c:
 *   sp+0 ra | sp+8..96 s0..s11 | sp+104..192 fs0..fs11 | sp+200 unused
 *
 * Called with interrupts off (mstatus.MIE = 0): from the end of an interrupt
 * or from task_yield().
 */
.equ SWITCH_FRAME, 208

.section .text.switch, "ax", @progbits
.align 2

/* void switch_context(uintptr_t *prev_sp, uintptr_t *next_sp)
 * a0 = &prev->sp, a1 = &next->sp */
.global switch_context
switch_context:
	/* 1. save the old task on its own stack */
	addi	sp, sp, -SWITCH_FRAME
	sd	ra,    0(sp)			# where the old task continues later
	sd	s0,    8(sp)
	sd	s1,   16(sp)
	sd	s2,   24(sp)
	sd	s3,   32(sp)
	sd	s4,   40(sp)
	sd	s5,   48(sp)
	sd	s6,   56(sp)
	sd	s7,   64(sp)
	sd	s8,   72(sp)
	sd	s9,   80(sp)
	sd	s10,  88(sp)
	sd	s11,  96(sp)
	fsd	fs0, 104(sp)			# FP callee-saved too (hardware double, lp64d)
	fsd	fs1, 112(sp)
	fsd	fs2, 120(sp)
	fsd	fs3, 128(sp)
	fsd	fs4, 136(sp)
	fsd	fs5, 144(sp)
	fsd	fs6, 152(sp)
	fsd	fs7, 160(sp)
	fsd	fs8, 168(sp)
	fsd	fs9, 176(sp)
	fsd	fs10,184(sp)
	fsd	fs11,192(sp)

	/* 2. switch stacks: this is the actual task switch */
	sd	sp, 0(a0)				# prev->sp = sp   (old task frozen)
	ld	sp, 0(a1)				# sp = next->sp   (now on the new task's stack)

	/* 3. restore the new task from its stack */
	fld	fs0, 104(sp)
	fld	fs1, 112(sp)
	fld	fs2, 120(sp)
	fld	fs3, 128(sp)
	fld	fs4, 136(sp)
	fld	fs5, 144(sp)
	fld	fs6, 152(sp)
	fld	fs7, 160(sp)
	fld	fs8, 168(sp)
	fld	fs9, 176(sp)
	fld	fs10,184(sp)
	fld	fs11,192(sp)
	ld	s0,    8(sp)
	ld	s1,   16(sp)
	ld	s2,   24(sp)
	ld	s3,   32(sp)
	ld	s4,   40(sp)
	ld	s5,   48(sp)
	ld	s6,   56(sp)
	ld	s7,   64(sp)
	ld	s8,   72(sp)
	ld	s9,   80(sp)
	ld	s10,  88(sp)
	ld	s11,  96(sp)
	ld	ra,    0(sp)			# where the new task continues
	addi	sp, sp, SWITCH_FRAME
	ret							# -> into the new task (or task_start)

/* First code of every new task. create_task() puts its address as ra in the
 * fake switch frame, the function in s0, its argument in s1. A new task is
 * not inside a trap, so it never passes mret: it turns interrupts on itself. */
.global task_start
task_start:
	csrsi	mstatus, 8			# mstatus.MIE = 1: interrupts on
	mv	a0, s1					# argument
	jalr	s0					# call the task function
	call	task_exit			# the task function returned: never comes back
1:	j	1b
