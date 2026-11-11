/* SPDX-License-Identifier: GPL-2.0-only */
/* A slower time-stamp counter for the emulator, on a processor whose real
 * one counts faster than the emulator can hold (4,294,967,295 Hz).
 *
 * kernel/amithlon_compat/tsc.c has the whole story. The module decides
 * whether the emulator is to see a scaled counter and says so in
 * /proc/amithlon_tsc. The supervisor's part:
 *
 *   - It makes RDTSC fault in the emulator: prctl(PR_SET_TSC,
 *     PR_TSC_SIGSEGV) in the process that becomes the emulator. The
 *     setting survives execve and is inherited by every task the emulator
 *     creates.
 *   - Normally the module answers the fault inside the kernel and the
 *     supervisor never sees it. If the module could not attach itself
 *     ("trap supervisor" in that file), each read stops the emulator with
 *     SIGSEGV, and the supervisor recognises the instruction, puts the
 *     shifted value of the counter into EDX:EAX, steps over the
 *     instruction and drops the signal, as ps2.h does for I/O ports. The
 *     same trap as there applies: a fault with SIGSEGV blocked costs the
 *     emulator its SIGSEGV handler, so ps2.h's care of signal masks is
 *     switched on in this mode too. This path costs two context switches
 *     and several system calls for every read; it exists so that the
 *     Amiga's clock is right even on a kernel the module's hook does not
 *     fit.
 */
#define TSC_STATE_FILE "/proc/amithlon_tsc"

static int tsc_trap;                    /* RDTSC is to fault in the emulator's tasks */
static int tsc_supervised;              /* and the supervisor has to answer it */
static unsigned int tsc_shift;

static void ps2_check_handler(const struct task *task);     /* ps2.h */

/* The value after "name " at the start of a line of text, or 0. */
static const char *tsc_field(const char *text, const char *name)
{
    for (const char *line = text; *line; ++line) {
        const char *p = line, *expected = name;

        while (*expected && *p == *expected) {
            ++p;
            ++expected;
        }
        if (!*expected && *p == ' ')
            return p + 1;
        while (*line && *line != '\n')
            ++line;
        if (!*line)
            break;
    }
    return 0;
}

/* Called once, before the emulator is started. */
static void tsc_start(void)
{
    char text[512];
    long fd = sys(__NR_open, TSC_STATE_FILE, O_RDONLY);
    long length = fd < 0 ? 0 : sys(__NR_read, fd, text, sizeof(text) - 1);
    const char *shift, *trap;

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    if (length <= 0)
        return;
    text[length] = 0;
    shift = tsc_field(text, "shift");
    trap = tsc_field(text, "trap");
    if (!shift || !trap || (trap[0] == 'o' && trap[1] == 'f'))
        return;
    for (; *shift >= '0' && *shift <= '9'; ++shift)
        tsc_shift = tsc_shift * 10 + (unsigned int)(*shift - '0');
    tsc_trap = 1;
    tsc_supervised = trap[0] == 's';
    print("supervisor: the emulator sees the time-stamp counter shifted right by %u; "
          "its RDTSC is answered by the %s\n", tsc_shift, tsc_supervised ? "supervisor" : "kernel");
}

/* Called in the child that is about to become the emulator. Returns 0 on
 * success.
 */
static long tsc_prepare_emulator(void)
{
    return tsc_trap ? sys(__NR_prctl, PR_SET_TSC, PR_TSC_SIGSEGV) : 0;
}

/* A task is about to install a signal handler; its flags are at flags_at.
 * (ps2.h, which has the task stopped there, has already taken SIGSEGV out
 * of the handler's mask.)
 *
 * The kernel blocks a signal while its own handler runs. The emulator's
 * SIGSEGV handler writes to the emulator's log, and writing a log line
 * reads the counter: with the supervisor answering, that is a fault with
 * SIGSEGV blocked, which costs the emulator the handler (seen: it died of
 * the next page fault of its JIT, half a second into the Amiga's start).
 * So the handler is installed with SA_NODEFER.
 */
static void tsc_sigaction(const struct task *task, int signal, unsigned long flags_at)
{
    __u32 flags;

    if (!tsc_supervised || signal != SIGSEGV || tracee_read(task->pid, flags_at, &flags, sizeof(flags)))
        return;
    if (!(flags & 0x40000000U /* SA_NODEFER */)) {
        flags |= 0x40000000U;
        (void)tracee_write(task->pid, flags_at, &flags, sizeof(flags));
    }
}

/* A task has been stopped by SIGSEGV. Returns 1 if that was a read of the
 * counter, which has then been answered, and 0 if the signal is the task's
 * own business.
 */
static int tsc_fault(struct task *task)
{
    struct user_regs_struct regs;
    unsigned char code[2];
    unsigned long value;
    unsigned int low, high;

    if (!tsc_supervised)
        return 0;
    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0 ||
        tracee_read(task->pid, regs.rip, code, sizeof(code)) ||
        code[0] != 0x0f || code[1] != 0x31)
        return 0;
    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    value = ((unsigned long)high << 32 | low) >> tsc_shift;
    regs.rax = value & 0xffffffffUL;
    regs.rdx = value >> 32;
    regs.rip += 2;
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &regs) < 0)
        fatal("could not change a task's registers");
    ps2_check_handler(task);
    return 1;
}
