## Reset_Handler
Reset_Handler in file board_start.s has the first instructions of your program to run. Before them, the chip's ROM (BROM) and your bootloader load the image into DRAM and jump to its start. Nothing is set up yet: no stack, no zeroed variables, no FPU. These few instructions prepare the CPU so that C code (board_start(), then main()) can run.

1. interrupts off
2. mcor invalidate I/D cache, BTB, BHT
3. Set the stack pointer
4. Install the trap handler to mtvec
5. Turn on the FPU
6. Zero .bss .ramnc
7. call	board_start

board_start() (in board_start.c) sets up clocks, UART, interrupts, DMA and G2D, then calls main().

## trap_func
1. mepc ← address of the interrupted instruction
2. MPIE ← MIE
3. pc ← mtvec	jump to trap_func
4. saved: ra (return address), gp, tp, t0–t6 (temporaries), s0–s11 (saved registers), a0–a7 (arguments) and fp registers (ft0–ft11, fa0–fa7) 
5. call handle_trap() in irq.c
6. restored: all registers then mret
7. pc ← mepc
8. MIE ← MPIE

Volume I says what instructions compute. Volume II says who is allowed to do what

## RISC-V Unprivileged ISA

Instructions to access Control and Status Register (CSR) - CSRRW (Atomic Read/Write CSR)
integer base.

## RISC-V Pivileged ISA priv-isa-asciidoc_20240411.pdf

RISC-V privilege levels:

0 - User/Application
1 - Supervisor
3 - Machine

Machine Trap Setup
- mstatus - MIE (interrupts on/off)
- mie - which interrupt types are enabled
- mtvec - trap handler address
- mideleg - hand traps down to S-mode

Machine Trap Handling
- mscratch - swap stacks
- mepc - address of the instruction where the trap happened
- mcause - why interrupt

Supervisor Trap Setup
- sstatus
- sie
- stvec

Supervisor Trap Handling
- sscratch
- sepc
- scause

Unprivileged Counter/Timers
- cycle
- time


Mode	Who runs there	Its registers
M (machine)	firmware / your whole project today	mstatus mtvec mepc mcause mtval mie mip mscratch
S (supervisor)	an OS kernel (Linux, xv6)	sstatus stvec sepc scause stval sie sip sscratch satp
U (user)	applications	none; it can only call into the kernel with ecall

What the hardware does on a trap
Trap into M-mode (an interrupt, ecall, or a fault):

mepc        ← pc of the interrupted/faulting instruction
mcause      ← cause (bit 63 = 1 for an interrupt; low bits = number)
mtval       ← bad address or instruction (for faults)
mstatus.MPIE ← mstatus.MIE        (remember whether interrupts were on)
mstatus.MIE  ← 0                  (interrupts off inside the handler)
mstatus.MPP  ← current mode       (U/S/M)
mode        ← M
pc          ← mtvec               → your trap_func

mret reverses it:

mode        ← mstatus.MPP
mstatus.MIE ← mstatus.MPIE
pc          ← mepc


A trap goes to S-mode only if M-mode has delegated it in medeleg (exceptions) or mideleg (interrupts).


mret is also how you enter a lower mode for the first time. No instruction “jumps to U-mode”. You set up the state as if you were returning from a trap:

mstatus.MPP = 0 (U);  mepc = user_entry;  mret;   // → now running user code in U-mode



The whole flow for a user program making a system call (OS with S-mode)
U: app runs ── ecall ──► trap (cause 8, delegated) ──► S: stvec handler
                                                       save regs, read a7 = syscall nr
                                                       sepc += 4  (skip the ecall)
                                                       do the work, a0 = result
U: continues ◄────────────── sret ◄────────────────────┘

timer interrupt (M-mode only on many chips) ─► M: handler ─► set sip.STIP ─► S sees it after mret


a) Make trap_func able to switch tasks. Right now it saves registers on the current stack and returns to the same place. It also doesn’t save mepc or mstatus, which you must keep per task. The classic change, used by most RTOSes:

	csrr	t0, mepc
	sd	t0, 408(sp)		# frame grows to 424 bytes (keep 16-byte alignment → 432)
	csrr	t0, mstatus
	sd	t0, 416(sp)

	mv	a0, sp			# handle_trap(frame)
	call	handle_trap
	mv	sp, a0			# returns the frame of the task to resume (possibly another one!)

	ld	t0, 408(sp)
	csrw	mepc, t0
	ld	t0, 416(sp)
	csrw	mstatus, t0
	... restore regs, mret

## qemu

Trap handles

stvec = kernel_entry

1. Call from S mode
2. CPU checks the medeleg register to determine which operation mode should handle the exception.
3. sscratch = sp: save original stack pointer
4. call handle_trap           # (7) handle_trap(struct trap_frame *f) a0 = address of the trap frame by sp


Process Control Block - context switching
- The kernel stack contains saved CPU registers

switch_context(&prev->sp, &next->sp);  
sw sp, (a0)      # *prev_sp = sp;
lw sp, (a1)      # sp = *next_sp;   switch the stack

the caller already assumes t0–t6 and a0–a7 may be destroyed by any call ("caller-saved"), so they don't need saving;
s0–s11 must survive a call ("callee-saved"), and ra is needed to return. Those 13 must be saved.



## Calling Convention


            CALLER                               CALLEE
     ┌──────────────────┐                ┌──────────────────┐
     │ int f(int x) {   │                │ void g(void) {   │
     │   ...            │   call g  ───► │   ...            │
     │   g();  ─────────┼────────────────┤                  │
     │   ...  ◄─────────┼────────────────┤   return;        │
     │ }                │   ret     ◄─── │ }                │
     └──────────────────┘                └──────────────────┘
       f is the caller                     g is the callee


The calling convention (ABI) decides who is responsible for keeping each register's value safe:
a0–a7, t0–t6, ra    caller save
s0–s11, sp	        callee save

prologue and epilogue 


- trap_func - save all reg + mepc, mstatus
- swtch, yield - save only ra, sp, s0–s11

proc_a->stack (8 KB)                     proc_b->stack (8 KB)
┌────────────────────┐ high              ┌────────────────────┐ high
│ s11 = 0            │                   │ s11 = 0            │
│ s10 = 0            │                   │ s10 = 0            │
│ ...                │  12 × 0           │ ...                │
│ s0  = 0            │                   │ s0  = 0            │
│ ra  = proc_a_entry │ ◄─ proc_a->sp     │ ra  = proc_b_entry │ ◄─ proc_b->sp
│                    │                   │                    │
│      (free)        │                   │      (free)        │
└────────────────────┘ low               └────────────────────┘ low

sscratch save sp top for exception, kernel stack free until exeption happaen


Registers used

Register	Where	Used for
time (CSR, read-only)	CPU	the current time, counts at 24 MHz
CLINT->mtimecmp (lo/hi, 0x14004000)	CLINT	"interrupt me when time ≥ this value". The scheduler moves it forward by 10 ms each tick
mie.MTIE (bit 7)	CSR	machine timer interrupt on
mstatus.MIE (bit 3)	CSR	the global interrupt switch: off inside traps and during a switch
mcause = 0x8000…0007	CSR	"machine timer interrupt" → scheduler_tick()
mepc, mstatus	CSR	per trap: now saved in each task's trap frame, because another task may take its own trap before this one returns
sp	CPU	the task switch itself: each task has its own stack; switching tasks means switching sp
ra, s0–s11, fs0–fs11	CPU	callee-saved: saved by switch_context


new task's stack (16 KB)
┌──────────────────────┐ top
│ unused               │ sp+200
│ fs0..fs11 = 0        │ sp+104..192
│ s2..s11   = 0        │
│ s1  = arg            │ sp+16
│ s0  = fn (task func) │ sp+8
│ ra  = task_start     │ sp+0   ◄── task->sp
├──────────────────────┤
│ free                 │
└──────────────────────┘ bottom