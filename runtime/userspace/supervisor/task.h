/* SPDX-License-Identifier: GPL-2.0-only */
/* The tasks being traced, and how one of their system calls is changed. */

/* The emulator runs as a handful of tasks: itself, the worker threads it
 * starts at boot, and the helper threads of its sound and network drivers.
 * The sound driver starts a thread for every playback and kills it
 * afterwards, so entries are reused. */
#define MAX_TASKS 32

/* The registers that carry an i386 system call, as they were before the
 * supervisor changed them. */
struct saved_call {
    int active;
    int cancelled;              /* the call was not made; "result" is its answer */
    long result;
    unsigned long number, bx, cx, dx, si, di, bp;
};

struct task {
    long pid;                   /* 0: the entry is free */
    int alive;
    int attach_stop_due;        /* its next SIGSTOP comes from ptrace, not from the emulator */
    int held;                   /* stopped at birth; waits for its parent's fork or clone event */
    int in_call;                /* stopped at a system call; the stop at its end is still to come */

    /* A fork or clone this task is in the middle of. */
    int creating;
    unsigned long creating_call, creating_flags;

    struct saved_call call;

    /* Framebuffer: the descriptor on which this task has asked for the
     * fixed information of /dev/fb0, which the emulator does once before it
     * maps the video memory. */
    int fb_open;
    int fb_fd;
    int fb_closing;             /* a close() of that descriptor is under way */

    /* The last fault signal passed on to the task (main.c, fault_note),
     * so that the log can say where a task that dies of one died. */
    unsigned int fault_signal;  /* 0: none */
    int fault_code;
    unsigned long fault_address, fault_instruction;
    /* The lines of /proc/PID/maps that hold the fault's instruction and
     * address, read while the task still exists, for a fault outside the
     * emulator's own program (main.c, fault_where). */
    char fault_code_map[160], fault_data_map[160];
    /* For the log: the bytes around that instruction (16 before it, 32
     * from it), the task's registers then, and the emulator's 68k ones. */
    unsigned char fault_bytes[48];
    int fault_bytes_read;
    struct user_regs_struct fault_regs;
    __u32 fault_68k[25];                /* d0-a7, usp isp msp, flags, pc pc_p pc_oldp */
    int fault_68k_read;
    unsigned char fault_68k_code[16];   /* at the 68k pc - 8 */
    int fault_68k_code_read;
    __u32 fault_68k_task;               /* ExecBase->ThisTask */
    char fault_68k_task_name[32];
    __u32 fault_stack[16];
    /* The faults before it, oldest first from fault_ring_next. */
    struct {
        unsigned long instruction, address;
        int code;
    } fault_ring[8];
    unsigned int fault_ring_next;
    /* The last fault whose instruction address was wild (a jump to
     * nowhere), with the top of the stack then: what called it. */
    unsigned long wild_instruction, wild_stack;
    __u32 wild_words[6];
    __u32 wild_68k[16], wild_68k_stack[8];      /* D0-D7, A0-A7, and what A7 points at */

    /* sound.h: the length of a read-only mapping of the card's recording
     * buffer under way (0: none), and a system call the supervisor has
     * made the task do after it (1: its entry is due, 2: its exit), with
     * the task's registers to restore when it has ended. */
    unsigned long record_map_length;
    int injected;
    struct user_regs_struct injected_regs;
};

static struct task tasks[MAX_TASKS];
static unsigned int task_count;         /* entries in use so far, free ones included */
static unsigned int alive_count;

__attribute__((noreturn))
static void fatal(const char *message)
{
    print("supervisor: fatal: %s\n", message);
    /* The tasks are traced with PTRACE_O_EXITKILL: they die with us. */
    (void)sys(__NR_exit_group, 1);
    __builtin_unreachable();
}

static struct task *task_find(long pid)
{
    for (unsigned int i = 0; i < task_count; ++i)
        if (tasks[i].pid == pid)
            return &tasks[i];
    return 0;
}

/* A new entry for a task. Entry 0 belongs to the emulator's first task and
 * is never given to another one. */
static struct task *task_add(long pid)
{
    unsigned int slot;

    for (slot = 1; slot < task_count; ++slot)
        if (!tasks[slot].pid)
            break;
    if (slot == task_count) {
        if (task_count == MAX_TASKS)
            fatal("the emulator has more tasks than the supervisor can follow");
        ++task_count;
    }
    memset(&tasks[slot], 0, sizeof(tasks[slot]));
    tasks[slot].pid = pid;
    tasks[slot].alive = 1;
    tasks[slot].attach_stop_due = 1;
    ++alive_count;
    return &tasks[slot];
}

/* Forget what was known about the task's system call in progress and its
 * descriptors: it has exited, or become another program. */
static void task_reset(struct task *task)
{
    task->creating = 0;
    task->call.active = 0;
    task->fb_open = 0;
    task->fb_closing = 0;
    task->record_map_length = 0;
    task->injected = 0;
    task->wild_instruction = 0;
}

/* Lets a stopped task run again, delivering the signal if there is one. */
static void task_resume(struct task *task, unsigned int signal)
{
    unsigned long request = task->in_call || task->injected ? PTRACE_SYSCALL : PTRACE_CONT;

    if (ptrace(request, task->pid, 0, (void *)(unsigned long)signal) < 0)
        fatal("could not resume a task");
}

static void call_save(struct task *task, const struct user_regs_struct *regs)
{
    struct saved_call *call = &task->call;

    call->active = 1;
    call->cancelled = 0;
    call->number = regs->orig_rax;
    call->bx = regs->rbx;
    call->cx = regs->rcx;
    call->dx = regs->rdx;
    call->si = regs->rsi;
    call->di = regs->rdi;
    call->bp = regs->rbp;
}

/* At a system call entry: make the task perform a different i386 call. Its
 * own registers come back when the call ends, with the call's result. */
static void call_replace(struct task *task, unsigned long number, unsigned long a, unsigned long b,
                         unsigned long c, unsigned long d, unsigned long e, unsigned long f)
{
    struct user_regs_struct regs;

    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0)
        fatal("could not read a task's registers");
    call_save(task, &regs);
    regs.orig_rax = number;
    regs.rbx = a;
    regs.rcx = b;
    regs.rdx = c;
    regs.rsi = d;
    regs.rdi = e;
    regs.rbp = f;
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &regs) < 0)
        fatal("could not change a task's registers");
}

/* At a system call entry: do not make the call, and let the task see this
 * result instead. */
static void call_cancel(struct task *task, long result)
{
    struct user_regs_struct regs;

    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0)
        fatal("could not read a task's registers");
    call_save(task, &regs);
    task->call.cancelled = 1;
    task->call.result = result;
    regs.orig_rax = (unsigned long)-1L;     /* no such call: the kernel skips it */
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &regs) < 0)
        fatal("could not change a task's registers");
}

/* At a system call exit: undo call_replace or call_cancel. */
static void call_finish(struct task *task, long kernel_result)
{
    struct saved_call *call = &task->call;
    struct user_regs_struct regs;

    if (!call->active)
        return;
    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0)
        fatal("could not read a task's registers");
    regs.orig_rax = call->number;
    regs.rbx = call->bx;
    regs.rcx = call->cx;
    regs.rdx = call->dx;
    regs.rsi = call->si;
    regs.rdi = call->di;
    regs.rbp = call->bp;
    regs.rax = (unsigned long)(call->cancelled ? call->result : kernel_result);
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &regs) < 0)
        fatal("could not change a task's registers");
    call->active = 0;
}
