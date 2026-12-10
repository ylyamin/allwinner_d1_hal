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

/* Trap frame: integer regs 0..232, FP regs 240..392, fcsr 400 */
.equ TRAP_FRAME, 416

trap_func:
	addi	sp, sp, -TRAP_FRAME

	sd	ra,    0(sp)
	sd	gp,    8(sp)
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

	fsd	ft0,  240(sp)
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
	frcsr	t0
	sd	t0,   400(sp)

	call	handle_trap

	ld	t0,   400(sp)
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

	addi	sp, sp, TRAP_FRAME
	mret

.global Reset_Handler
.section .startup0
.align 2

/* Image header: jump, magic, image size, checksum (set by mkappsum) */
image_header:
	j	Reset_Handler
	.ascii	"AWHL"
	.4byte	__image_size
	.4byte	0

Reset_Handler:
	/* invalidate I/D cache, BTB, BHT */
	li	t0, 0x30013
	csrs	0x7c2, t0

	la	sp, __stack

	la	t0, trap_func
	csrw	mtvec, t0

	/* FPU on */
	li	t0, (1 << 13)
	csrs	mstatus, t0
	fscsr	zero

	/* clear .bss */
	la	t0, __bss_start__
	la	t1, __bss_end__
clear_bss_loop:
	bgeu	t0, t1, clear_bss_done
	sw	zero, 0(t0)
	addi	t0, t0, 4
	j	clear_bss_loop
clear_bss_done:

	/* clear .ramnc */
	la	t0, __ramnc_start__
	la	t1, __ramnc_end__
clear_ramnc_loop:
	bgeu	t0, t1, clear_ramnc_done
	sd	zero, 0(t0)
	addi	t0, t0, 8
	j	clear_ramnc_loop
clear_ramnc_done:

	call	board_start
