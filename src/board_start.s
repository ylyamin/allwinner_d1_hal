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

/*
 * Startup code, shared by the application and the bootloader.
 *
 * Quick RISC-V reminders:
 *   sd/ld   rX, off(sp)   store/load 64-bit integer register to/from memory
 *   fsd/fld fX, off(sp)   the same for a 64-bit floating point register
 *   csrw/csrs CSR, rX     write / set bits in a Control and Status Register
 *   la rX, symbol         load the address of a symbol (from the linker)
 *   li rX, value          load a constant
 * Register names are the ABI names (ra, sp, t0, a0, ...); the raw number
 * is in the comment, e.g. ra = x1.
 */

/* ---------------------------------------------------------------------
 * Trap handler: every interrupt and exception jumps here (mtvec).
 *
 * The interrupted code did not expect to be stopped, so all registers it
 * may use are saved on the stack, the C function handle_trap() runs, then
 * everything is restored and "mret" returns to the interrupted code.
 *
 * Saved: all integer registers except zero (x0, always 0) and sp (x2, the
 * stack pointer itself), the floating point registers a C function may
 * change without restoring them (ft0-ft11, fa0-fa7), and fcsr (FP status).
 *
 * Stack frame, 416 bytes (the RISC-V ABI wants a multiple of 16):
 *     0 ..232   30 integer registers, 8 bytes each
 *   240 ..392   20 floating point registers
 *   400         fcsr
 * ------------------------------------------------------------------- */
.equ TRAP_FRAME, 416

trap_func:
	addi	sp, sp, -TRAP_FRAME	/* make room on the stack */

	sd	ra,    0(sp)		/* x1  return address */
	sd	gp,    8(sp)		/* x3  global pointer */
	sd	tp,   16(sp)		/* x4  thread pointer */
	sd	t0,   24(sp)		/* x5  temporaries t0-t2 */
	sd	t1,   32(sp)		/* x6 */
	sd	t2,   40(sp)		/* x7 */
	sd	s0,   48(sp)		/* x8  saved registers s0-s1 */
	sd	s1,   56(sp)		/* x9 */
	sd	a0,   64(sp)		/* x10 arguments a0-a7 */
	sd	a1,   72(sp)		/* x11 */
	sd	a2,   80(sp)		/* x12 */
	sd	a3,   88(sp)		/* x13 */
	sd	a4,   96(sp)		/* x14 */
	sd	a5,  104(sp)		/* x15 */
	sd	a6,  112(sp)		/* x16 */
	sd	a7,  120(sp)		/* x17 */
	sd	s2,  128(sp)		/* x18 saved registers s2-s11 */
	sd	s3,  136(sp)		/* x19 */
	sd	s4,  144(sp)		/* x20 */
	sd	s5,  152(sp)		/* x21 */
	sd	s6,  160(sp)		/* x22 */
	sd	s7,  168(sp)		/* x23 */
	sd	s8,  176(sp)		/* x24 */
	sd	s9,  184(sp)		/* x25 */
	sd	s10, 192(sp)		/* x26 */
	sd	s11, 200(sp)		/* x27 */
	sd	t3,  208(sp)		/* x28 temporaries t3-t6 */
	sd	t4,  216(sp)		/* x29 */
	sd	t5,  224(sp)		/* x30 */
	sd	t6,  232(sp)		/* x31 */

	fsd	ft0,  240(sp)		/* f0  FP temporaries ft0-ft7 */
	fsd	ft1,  248(sp)		/* f1 */
	fsd	ft2,  256(sp)		/* f2 */
	fsd	ft3,  264(sp)		/* f3 */
	fsd	ft4,  272(sp)		/* f4 */
	fsd	ft5,  280(sp)		/* f5 */
	fsd	ft6,  288(sp)		/* f6 */
	fsd	ft7,  296(sp)		/* f7 */
	fsd	fa0,  304(sp)		/* f10 FP arguments fa0-fa7 */
	fsd	fa1,  312(sp)		/* f11 */
	fsd	fa2,  320(sp)		/* f12 */
	fsd	fa3,  328(sp)		/* f13 */
	fsd	fa4,  336(sp)		/* f14 */
	fsd	fa5,  344(sp)		/* f15 */
	fsd	fa6,  352(sp)		/* f16 */
	fsd	fa7,  360(sp)		/* f17 */
	fsd	ft8,  368(sp)		/* f28 FP temporaries ft8-ft11 */
	fsd	ft9,  376(sp)		/* f29 */
	fsd	ft10, 384(sp)		/* f30 */
	fsd	ft11, 392(sp)		/* f31 */
	frcsr	t0			/* FP status register -> t0 ... */
	sd	t0,   400(sp)		/* ... -> stack */

	call	handle_trap		/* C code: src/awh_lib/irq.c */

	ld	t0,   400(sp)		/* restore everything in reverse */
	fscsr	t0
	fld	ft0,  240(sp)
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

	ld	ra,    0(sp)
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

	addi	sp, sp, TRAP_FRAME	/* free the stack space */
	mret				/* return to the interrupted code */

/* ---------------------------------------------------------------------
 * Entry point. The linker puts section .startup0 first in the image, so
 * this is the first code that runs:
 *   bootloader:  BROM jumps here (0x20030, after the eGON header)
 *   application: the bootloader jumps here (0x40000000)
 * ------------------------------------------------------------------- */
.global Reset_Handler
.section .startup0
.align 2		/* 4-byte alignment only: the bootloader starts at 0x20030 */

/* Image header, read by the bootloader before it loads the application:
 *   offset 0: jump over the header to Reset_Handler
 *   offset 4: magic "AWHL"
 *   offset 8: image size in bytes (__image_size comes from the linker script) */
image_header:
	j	Reset_Handler
	.ascii	"AWHL"
	.4byte	__image_size

Reset_Handler:
	/* 1. Invalidate caches and branch predictor (T-Head CSR mcor = 0x7c2).
	 *    BROM leaves the I-cache on; old entries must not be used. */
	li	t0, 0x30013
	csrs	0x7c2, t0

	/* 2. Stack: sp = top of RAM (__stack from the linker script) */
	la	sp, __stack

	/* 3. Trap vector: interrupts and exceptions jump to trap_func */
	la	t0, trap_func
	csrw	mtvec, t0

	/* 4. FPU on: mstatus.FS (bits 13-14) = 1 "Initial". BROM leaves it
	 *    off, then any floating point instruction would trap. */
	li	t0, (1 << 13)
	csrs	mstatus, t0
	fscsr	zero			/* FP status = 0 */

	/* 5. Zero .bss: C expects uninitialized globals to be 0 */
	la	t0, __bss_start__
	la	t1, __bss_end__
clear_bss_loop:
	bgeu	t0, t1, clear_bss_done	/* t0 >= end: done */
	sw	zero, 0(t0)		/* store 4 zero bytes */
	addi	t0, t0, 4
	j	clear_bss_loop
clear_bss_done:

	/* 6. Zero .ramnc (USB DMA buffers, also uninitialized globals) */
	la	t0, __ramnc_start__
	la	t1, __ramnc_end__
clear_ramnc_loop:
	bgeu	t0, t1, clear_ramnc_done
	sd	zero, 0(t0)		/* store 8 zero bytes */
	addi	t0, t0, 8
	j	clear_ramnc_loop
clear_ramnc_done:

	/* 7. C code: board init, then main() (src/board_start.c) */
	call	board_start
