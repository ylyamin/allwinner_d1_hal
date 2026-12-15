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
CLINT->mtimecmp (lo/hi, 0x14004000)	CLINT	"interrupt me when  mtime >= mtimecmp". The scheduler moves it forward by 10 ms each tick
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


Task preempted by the timer               Task that called task_yield / task_sleep_ms
┌──────────────────────────┐ high          ┌──────────────────────────┐ high
│ task's own C frames      │               │ task's own C frames      │
│ (e.g. inside g2d_blit)   │               │ (e.g. display_task loop) │
├──────────────────────────┤               ├──────────────────────────┤
│ TRAP FRAME 432 B         │               │ task_sleep_ms frame      │
│  all regs, mepc, mstatus │               │  (holds local "mie")     │
├──────────────────────────┤               ├──────────────────────────┤
│ handle_trap frame        │               │ schedule() frame         │
│ scheduler_irq_exit frame │               ├──────────────────────────┤
│ schedule() frame         │               │ SWITCH FRAME 208 B       │
├──────────────────────────┤               │  ra, s0–s11, fs0–fs11    │
│ SWITCH FRAME 208 B       │               └──────────────────────────┘ ◄── tasks[i].sp
│  ra, s0–s11, fs0–fs11    │
└──────────────────────────┘ ◄── tasks[i].sp



Suggested order
#	Step	Why here
1	Stack canary + high-water mark in ps	Cheap (~20 lines), and it's your safety net for every later refactor: a broken frame or a stack overflow shows up immediately.
2	One trap frame for switch and exception	The foundation: removes switch.s, leaves one resume path (mret).
3	Separate interrupt stack	After step 2 it's a 3-line change in trap_func. Moving it up lets you shrink task stacks right away and keeps the canaries meaningful (task stacks then measure only the task's own usage).
4	Task descriptor: init and run separated (your step 2, see below)	Cleans up main_scheduler.c before adding priorities, so the priority becomes just another field.
5	Wait queues + semaphore (ISR can give) + blocking mutex	Removes polling and busy-yield. Must come before priorities: with strict priorities, a high-priority task that polls or busy-yields starves everything below it.
6	Priorities	Only useful once tasks block properly (step 5).
7	Optional: tickless idle	Needs a clean "next wake-up time", which steps 5–6 provide.
Each step in more detail
1. Stack canary
In create_task, fill the whole stack with 0xDEADBEEF before building the frame.
ps scans from the bottom of the stack for the first word that is not the pattern: used = top - that address. Show used/size per task.
Optional: check the lowest word at every switch, and if it changed, print "stack overflow in <task>" and stop.
Test: ps shows realistic numbers. A recursive test function in a task makes "used" grow.
2. One frame
trap_func: mv a0, sp → call handle_trap → mv sp, a0.
handle_trap(sp) returns the next sp. For ecall (cause 11), do frame[MEPC] += 4.
task_yield, task_sleep_ms and mutex_lock set the state and execute ecall.
create_task builds a fake trap frame (mepc = fn, a0 = arg, ra = task_exit, valid gp/tp, mstatus with MPP = M, MPIE = 1).
Delete switch.s and irq_exit_assign.
Test: the existing demo works unchanged: ps shows runs growing, a never-yielding spin task still gets preempted, and DOOM runs.
Bonus: a faulting task can now be marked DEAD instead of freezing the whole system.
3. ISR stack
A 16 KB __isr_stack in the linker script or a static array. In trap_func: mv a0, sp; la sp, __isr_stack_top; call handle_trap; mv sp, a0.
Add a canary on the ISR stack too, shown in ps as "isr".
Test: the task stacks' high-water marks drop by the handler depth, and the ISR stack shows its own usage.
4. Task descriptor (your "task init and execution implemented differently")

I understood this step as separating a task's init from its loop, instead of the current "init inside the task + tasks_ready counter" pattern. One clean way is a static table:

struct task_desc {
	const char *name;
	void (*init)(void);      /* run once, in order, before preemption starts */
	void (*run)(void);       /* one loop round */
	uint32_t period_ms;      /* sleep between rounds (0 = blocks by itself) */
	int prio;                /* used from step 6 */
	uint32_t stack;          /* per-task stack size (DOOM big, others small) */
};

static const struct task_desc app_tasks[] = {
	{ "console",   console_task_init,  console_render,    10, 1,  8*1024 },
	{ "statusbar", statusbar_init,     statusbar,        100, 1,  8*1024 },
	{ "display",   display_init_all,   display_task_exec, 10, 2, 16*1024 },
	{ "command",   inputs_init,        command_round,     10, 1, 96*1024 },  /* doom */
	{ "usb",       usb_task_init,      usb_task_exec,     10, 3,  8*1024 },
};

The scheduler then calls all inits in table order on task 0 before scheduler_start(), so tasks_ready goes away. Each task is a generic wrapper: while (1) { run(); task_sleep_ms(period); }. The mutex for display tasks can be a flag in the descriptor. Per-task stack sizes save a lot of memory compared to 64 KB for everyone.

If you meant something different by step 2, tell me and I'll adjust.

5. Wait queues + semaphore + blocking mutex
Add a new state TASK_BLOCKED and a struct task *next_waiter link.
sem_wait(s): if count > 0, decrement and return. Otherwise add the task to s's wait list, set it BLOCKED, then ecall.
sem_post(s) / sem_post_from_isr(s): if a waiter exists, make it READY and set need_switch = 1. Otherwise count++.
Rebuild mutex_lock/unlock on the same wait list (plus an owner field).
First users: UART RX, USB keyboard input, G2D completion (g2d_wait) and the audio refill, each with an ISR giving a semaphore instead of the task polling.
Test: CPU load drops, because tasks no longer poll. The console reacts to a keypress without the 10 ms polling delay.
6. Priorities
In schedule(): choose the READY task with the highest prio, round robin among equal ones. Idle stays the lowest.
A suggested order: audio > USB/input > display > console/statusbar > command/DOOM.
Watch for priority inversion with the display mutex: a low-priority DOOM holding the mutex while display waits. Simple fix: priority inheritance in mutex_lock (the owner temporarily gets the waiter's priority).
Test: audio stays glitch-free and input stays responsive while DOOM runs at full speed.
7. Tickless idle (optional)
In the idle task, program mtimecmp to the nearest wake_at (or "far away" if nothing sleeps) instead of the next 10 ms tick.
Time slicing among equal-priority READY tasks still needs the periodic tick, so only stop the tick while idle.
Test: the tick count stops growing while idle, and sleep times stay correct.

Each step leaves a working system, so you can commit after every one of them and catch regressions early. I can draft any step as a patch or text for you to apply.