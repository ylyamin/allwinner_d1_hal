// See:
// https://github.com/syntacore/sc-bl/blob/master/src/startup.S
// https://codebrowser.dev/glibc/glibc/sysdeps/riscv/start.S.html

// https://github.com/riscv-non-isa/riscv-asm-manual/blob/master/riscv-asm.md

/**
 * RISC-V bootup test
 * Author: Daniele Lacamera <root@danielinux.net>
 *
 * MIT License
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */


/* Trap frame (struct trap_frame in irq.h): integer regs 0..232,
 * FP temp/arg regs 240..392, fcsr 400, mepc 408, mstatus 416,
 * FP saved regs fs0..fs11 424..512, 520 unused (16-byte alignment).
 *
 * The frame is the full state of the interrupted code. handle_trap(frame)
 * returns the frame to resume: the same one, or (scheduler) the frame of
 * another task saved by its own earlier trap. Everything is restored from
 * the returned frame and mret jumps to its mepc: one resume path for
 * interrupts, exceptions and task switches. */
.equ TRAP_FRAME, 528 # constant: 528 bytes for the saved registers

/* ISR stack: the trap frame goes on the interrupted stack (it belongs to
 * that code), the C handlers run here. So a task stack needs room only for
 * one trap frame, not for the deepest interrupt handler. */
.equ ISR_STACK_SIZE, 16384

.section .bss.isr_stack, "aw", @nobits
.align 4							# 16-byte aligned (sp rule)
.global __isr_stack, __isr_stack_top
__isr_stack:
	.space	ISR_STACK_SIZE
__isr_stack_top:

/* mtvec direct mode: handler address 4-byte aligned (low 2 bits = mode) */
.section .text.trap, "ax", @progbits
.align 2
trap_func:
	addi	sp, sp, -TRAP_FRAME		# sp = sp - 432: reserve 432 bytes on the stack

	sd	ra,    0(sp)		# store doubleword: write 64-bit ra to address sp+0
	sd	gp,    8(sp)		# gp to sp+8
	sd	tp,   16(sp)
	sd	t0,   24(sp)
	sd	t1,   32(sp)
	sd	t2,   40(sp)
	sd	s0,   48(sp)
	sd	s1,   56(sp)
	sd	a0,   64(sp)
	sd	a1,   72(sp)
	sd	a2,   80(sp)
	sd	a3,   88(sp)
	sd	a4,   96(sp)
	sd	a5,  104(sp)
	sd	a6,  112(sp)
	sd	a7,  120(sp)
	sd	s2,  128(sp)
	sd	s3,  136(sp)
	sd	s4,  144(sp)
	sd	s5,  152(sp)
	sd	s6,  160(sp)
	sd	s7,  168(sp)
	sd	s8,  176(sp)
	sd	s9,  184(sp)
	sd	s10, 192(sp)
	sd	s11, 200(sp)
	sd	t3,  208(sp)
	sd	t4,  216(sp)
	sd	t5,  224(sp)
	sd	t6,  232(sp)

	fsd	ft0,  240(sp)		# floating store doubleword: 64-bit FP register to memory
	fsd	ft1,  248(sp)
	fsd	ft2,  256(sp)
	fsd	ft3,  264(sp)
	fsd	ft4,  272(sp)
	fsd	ft5,  280(sp)
	fsd	ft6,  288(sp)
	fsd	ft7,  296(sp)
	fsd	fa0,  304(sp)
	fsd	fa1,  312(sp)
	fsd	fa2,  320(sp)
	fsd	fa3,  328(sp)
	fsd	fa4,  336(sp)
	fsd	fa5,  344(sp)
	fsd	fa6,  352(sp)
	fsd	fa7,  360(sp)
	fsd	ft8,  368(sp)
	fsd	ft9,  376(sp)
	fsd	ft10, 384(sp)
	fsd	ft11, 392(sp)
	frcsr	t0				# read FP control/status register (fcsr) into t0
	sd	t0,   400(sp)
	csrr	t0, mepc		# where this trap returns to
	sd	t0,   408(sp)
	csrr	t0, mstatus		# MPIE/MPP of this trap
	sd	t0,   416(sp)
	fsd	fs0,  424(sp)		# FP saved regs: another task may change them
	fsd	fs1,  432(sp)
	fsd	fs2,  440(sp)
	fsd	fs3,  448(sp)
	fsd	fs4,  456(sp)
	fsd	fs5,  464(sp)
	fsd	fs6,  472(sp)
	fsd	fs7,  480(sp)
	fsd	fs8,  488(sp)
	fsd	fs9,  496(sp)
	fsd	fs10, 504(sp)
	fsd	fs11, 512(sp)

	mv	a0, sp				# argument: address of this frame
	la	t0, __isr_stack		# t0, t1 are saved already: free to use
	la	t1, __isr_stack_top
	bltu	sp, t0, 1f		# below the ISR stack: switch
	bltu	sp, t1, 2f		# already on it (trap inside a handler): stay,
							# a reset to the top would overwrite the outer handler
1:	mv	sp, t1				# C handlers run on the ISR stack
2:	call	handle_trap		# C: a0 = frame to resume (this or another task's)
	mv	sp, a0				# back to the stack of the returned frame

	fld	fs0,  424(sp)
	fld	fs1,  432(sp)
	fld	fs2,  440(sp)
	fld	fs3,  448(sp)
	fld	fs4,  456(sp)
	fld	fs5,  464(sp)
	fld	fs6,  472(sp)
	fld	fs7,  480(sp)
	fld	fs8,  488(sp)
	fld	fs9,  496(sp)
	fld	fs10, 504(sp)
	fld	fs11, 512(sp)
	ld	t0,   416(sp)
	csrw	mstatus, t0		# this trap's MPIE/MPP back (MIE stays 0 until mret)
	ld	t0,   408(sp)
	csrw	mepc, t0			# this trap's return address back
	ld	t0,   400(sp)		# load doubleword from sp+400
	fscsr	t0				# write it back into fcsr
	fld	ft0,  240(sp)		# floating load: FP registers back
	fld	ft1,  248(sp)
	fld	ft2,  256(sp)
	fld	ft3,  264(sp)
	fld	ft4,  272(sp)
	fld	ft5,  280(sp)
	fld	ft6,  288(sp)
	fld	ft7,  296(sp)
	fld	fa0,  304(sp)
	fld	fa1,  312(sp)
	fld	fa2,  320(sp)
	fld	fa3,  328(sp)
	fld	fa4,  336(sp)
	fld	fa5,  344(sp)
	fld	fa6,  352(sp)
	fld	fa7,  360(sp)
	fld	ft8,  368(sp)
	fld	ft9,  376(sp)
	fld	ft10, 384(sp)
	fld	ft11, 392(sp)

	ld	ra,    0(sp)		# integer registers back
	ld	gp,    8(sp)
	ld	tp,   16(sp)
	ld	t0,   24(sp)
	ld	t1,   32(sp)
	ld	t2,   40(sp)
	ld	s0,   48(sp)
	ld	s1,   56(sp)
	ld	a0,   64(sp)
	ld	a1,   72(sp)
	ld	a2,   80(sp)
	ld	a3,   88(sp)
	ld	a4,   96(sp)
	ld	a5,  104(sp)
	ld	a6,  112(sp)
	ld	a7,  120(sp)
	ld	s2,  128(sp)
	ld	s3,  136(sp)
	ld	s4,  144(sp)
	ld	s5,  152(sp)
	ld	s6,  160(sp)
	ld	s7,  168(sp)
	ld	s8,  176(sp)
	ld	s9,  184(sp)
	ld	s10, 192(sp)
	ld	s11, 200(sp)
	ld	t3,  208(sp)
	ld	t4,  216(sp)
	ld	t5,  224(sp)
	ld	t6,  232(sp)

	addi	sp, sp, TRAP_FRAME		# sp = sp + 528: give the stack space back
	mret							# returns

.global Reset_Handler
.section .startup0, "ax", @progbits	# allocated + executable, placed first by the linker script
.align 2

/* Image header: jump, magic, image size, checksum (set by mkappsum) */
image_header:
	j	Reset_Handler
	.ascii	"AWHL"			# 4 bytes of data: magic text, the bootloader checks it is a real app
	.4byte	__image_size	# 4 bytes: image length (the linker fills in the number)
	.4byte	0				# 4 bytes: checksum, written later by the mkappsum tool

Reset_Handler:
	/* interrupts off: entered from the bootloader, not only from reset */
	csrw	mie, zero			# no interrupt source enabled
	csrci	mstatus, 8			# mstatus.MIE = 0: interrupts globally off

	/* invalidate I/D cache, BTB, BHT */
	li	t0, 0x30013
	csrs	0x7c2, t0		# CSR 0x7C2 (mcor), set every bit that is 1 in t0

	/* Set the stack pointer */
	la	sp, __stack			# __stack address from linker

	la	t0, trap_func		# t0 = address of trap_func
	csrw	mtvec, t0		# CSR write: mtvec = t0

	/* FPU on */
	li	t0, (1 << 13)		# t0 set bit 13
	csrs	mstatus, t0		# set bit 13 in mstatus
	fscsr	zero			# floating-point CSR = 0

	/* clear .bss */
	la	t0, __bss_start__	# t0 = start of .bss (pointer)
	la	t1, __bss_end__		# t1 = end of .bss
clear_bss_loop:
	bgeu	t0, t1, clear_bss_done	# if t0 >= t1 (unsigned): done, jump out
	sd	zero, 0(t0)					# store doubleword: 64-bit 0 (start and end 8-byte aligned in the linker scripts)
	addi	t0, t0, 8				# t0 = t0 + 8 (next doubleword)
	j	clear_bss_loop				# jump back to the start of the loop
clear_bss_done:

	/* clear .ramnc */
	la	t0, __ramnc_start__
	la	t1, __ramnc_end__
clear_ramnc_loop:
	bgeu	t0, t1, clear_ramnc_done
	sd	zero, 0(t0)			# store double word .ramnc is 64-byte aligned
	addi	t0, t0, 8
	j	clear_ramnc_loop
clear_ramnc_done:

	call	board_start		# jump to the C function board_start; ra = address of the next instruction; pc = board_start

	/* board_start() / main() must not return: stop here */
1:	wfi						# wait for interrupt: sleep, low power
	j	1b					# and loop forever (1b = label 1 backward)
