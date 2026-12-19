// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: irq.c
 * Author: ylyamin
 */
#include "platform.h"
#include "log.h"
#include "uart.h"
#include "irq.h"

#define IRQ_NUM_MIN 16
#define IRQ_NUM_MAX 223

static const char * interrupt_names[] = {
	"User software interrupt",			//0
	"Supervisor software interrupt",	//1
	"Hypervisor software interrupt",	//2
	"Machine software interrupt",		//3
	"User timer interrupt",				//4
	"Supervisor timer interrupt",		//5
	"Hypervisor timer interrupt",		//6
	"Machine timer interrupt",			//7
	"User external interrupt",			//8
	"Supervisor external interrupt",	//9
	"Hypervisor external interrupt",	//10
	"Machine external interrupt",		//11
	"Reserved (12)",					//12
	"Reserved (13)",					//13
	"Reserved (14)",					//14
	"Reserved (15)",					//15
	"Reserved (16)",					//16
	"A performance monitoring overflo",	//17
};

static const char * exception_names[] = {
	"Instruction address misaligned",	//0
	"Instruction access fault",			//1
	"Illegal instruction",				//2
	"Breakpoint",						//3
	"Load address misaligned",			//4
	"Load access fault",				//5
	"Store address misaligned",			//6
	"Store access fault",				//7
	"Environment call from U-mode",		//8
	"Environment call from S-mode",		//9
	"Reserved (10)",					//10
	"Environment call from M-mode",		//11
	"Instruction page fault",			//12
	"Load page fault",					//13
	"Reserved (14)",					//14
	"Store page fault",					//15
};

static void (*irq_handlers_array[IRQ_NUM_MAX])(void) = {0};

void handle_interrupt(uint64_t mcause);
void dummy_irq_handler(void);

#define MCAUSE_INT          (1UL << 63)
#define EXC_ECALL_M         11

static trap_callback_t trap_callbacks[TRAP_EVENTS];

void trap_assign(enum trap_event event, trap_callback_t fn)
{
	if (event >= 0 && event < TRAP_EVENTS)
		trap_callbacks[event] = fn;
	else
		tfp_printf("Unknown trap event: %d\n", (int)event);
}

/* Exception report without printf: tfp_format may itself be what trapped,
 * so write straight to the UART */
static void report_exception(uint64_t mcause, uint64_t mepc)
{
	uart_flush();
	uart_puts("\nException ");
	uart_puthex(mcause);
	if (mcause < ARRAY_SIZE(exception_names)) {
		uart_puts(" ");
		uart_puts(exception_names[mcause]);
	}
	uart_puts("\n  mepc  ");
	uart_puthex(mepc);
	uart_puts("\n  mtval ");
	uart_puthex(csr_read_mtval());
	uart_puts("\n  halt\n");
	while (1)
		;
}

/* Length of the instruction at addr: 4, or 2 for a compressed one */
static uint64_t insn_len(uint64_t addr)
{
	return ((*(volatile uint16_t *)addr & 3) == 3) ? 4 : 2;
}

/*
 * Called by trap_func with the frame it saved. Returns the frame trap_func
 * restores and mret's to: this frame, or another one from a callback.
 */
struct trap_frame *handle_trap(struct trap_frame *frame)
{
	static volatile int in_trap;
	uint64_t mcause = csr_read_mcause();
	uint64_t cause  = mcause & ~MCAUSE_INT;

	/* trap while handling a trap: report raw and stop, no recursion */
	if (in_trap)
		report_exception(mcause, frame->mepc);
	in_trap = 1;

	if (mcause & MCAUSE_INT) {
		if (cause == IRQ_M_TIMER && trap_callbacks[TRAP_TIMER])
		{
			frame = trap_callbacks[TRAP_TIMER](frame);
		}
		else if (cause < ARRAY_SIZE(interrupt_names))
		{
			//LOG_D("Interrupt %d: %s", cause, interrupt_names[cause]);
			handle_interrupt(mcause);
		}
		else
		{
			uart_flush();
			tfp_printf("Unknown interrupt %d\n", (int)cause);
			while(1)
				;
		}
	} else if (cause == EXC_ECALL_M && trap_callbacks[TRAP_ECALL]) {
		/* return after the ecall, not to it (else it runs forever) */
		frame->mepc += insn_len(frame->mepc);
		frame = trap_callbacks[TRAP_ECALL](frame);
	} else {
		/* other exceptions always stop */
		report_exception(mcause, frame->mepc);
	}

	in_trap = 0;
	return frame;
}

void handle_interrupt(uint64_t mcause) {
	uint64_t cause = mcause & ~(1UL << 63);

	if (cause != IRQ_M_EXT && cause < IRQ_NUM_MIN)	// CPU-local: timer, software
	{
		if (irq_handlers_array[cause] != dummy_irq_handler)
			irq_handlers_array[cause]();	// timer handler must move mtimecmp
		else
			csr_clr_bits_mie(BV(cause));	// no handler: off, or it fires forever
	}
	else if(cause == IRQ_M_EXT) 	// An external HW interrupt in M-mode (PLIC)
	{
		uint64_t val = csr_read_mip();
		csr_write_mip(val & (uint64_t)(mcause & ~(1UL << 63)));

		uint32_t irq = PLIC->PLIC_MCLAIM_REG;
		if(irq > IRQ_NUM_MIN && irq < IRQ_NUM_MAX)
		{
			//LOG_D("Handle irq: %d",irq);
			(irq_handlers_array[irq])();
		}else{
			uart_flush();
			tfp_printf("Unknown irq: %d\n",irq);
			while(1)
				;
		}
		PLIC->PLIC_MCLAIM_REG = irq;
	}
}

/*
 * irq < 16: CPU-local interrupt (mcause code, bit in mie), e.g. IRQ_M_TIMER
 * irq >= 16: PLIC source (device)
 */

void irq_enable(int irq)
{
	tfp_printf("irq_enable %d\n", irq);
	if (irq < IRQ_NUM_MIN) {
		csr_set_bits_mie(BV(irq));
		return;
	}
	PLIC->PLIC_IP_REGn[irq / 32] |= (1 << (irq % 32));
	PLIC->PLIC_PRIO_REGn[irq] = 1;
	PLIC->PLIC_MIE_REGn[irq / 32] |= (1 << (irq % 32));
}

void irq_disable(int irq)
{
	tfp_printf("irq_disable %d\n", irq);
	if (irq < IRQ_NUM_MIN) {
		csr_clr_bits_mie(BV(irq));
		return;
	}
	PLIC->PLIC_MIE_REGn[irq / 32] &= ~(1 << (irq % 32));
}

void irq_assign(int irq, void (*func)(void))
{
	if((irq >= 0 && irq < IRQ_NUM_MIN && irq != IRQ_M_EXT) ||
	   (irq > IRQ_NUM_MIN && irq < IRQ_NUM_MAX))
		irq_handlers_array[irq] = func;
	else
		tfp_printf("Unknown irq: %d\n",irq);
}

void dummy_irq_handler(void)
{
	tfp_printf("dummy_irq_handler\n");
}

void init_irq_handlers(void)
{
	for(int i = 0; i < ARRAY_SIZE(irq_handlers_array); i++)
	{
		irq_handlers_array[i] = dummy_irq_handler;
	}	
}

static void plic_init()
{
	for(int irq = IRQ_NUM_MIN; irq < IRQ_NUM_MAX; irq++)
	{
		PLIC->PLIC_IP_REGn[irq / 32] &= ~(1 << (irq % 32));
		PLIC->PLIC_PRIO_REGn[irq] = 0;
		PLIC->PLIC_MIE_REGn[irq / 32] &= ~(1 << (irq % 32));
	}
}

void irq_init(void)
{
	tfp_printf("irq_init\n");
	init_irq_handlers();
	plic_init();
	csr_set_bits_mie(MIE_MEI_BIT_MASK);	
	csr_set_bits_mstatus(MSTATUS_MIE_BIT_MASK);
}
