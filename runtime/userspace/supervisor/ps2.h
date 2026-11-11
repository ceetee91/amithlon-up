/* SPDX-License-Identifier: GPL-2.0-only */
/* Keyboard and mouse when Linux owns them (boot option amithlon.input=bridge).
 *
 * The emulator drives a PS/2 controller through I/O ports 0x60 and 0x64.
 * In this mode there may be no such controller, or Linux's own drivers are
 * using it, and the module amithlon_ps2 plays the controller instead. The
 * supervisor's part is to get the emulator's port accesses to the module:
 *
 *   - The emulator is started without access to those two ports and its
 *     own request for all ports, iopl(3), is answered with "done" but not
 *     made. Every other port stays open to it, as before.
 *   - Each access to one of the two ports then fails and stops the
 *     emulator with SIGSEGV. The supervisor recognises the instruction,
 *     hands the access to the module, puts the result into the emulator's
 *     register, steps over the instruction and drops the signal.
 *
 * There is one trap in this. The emulator handles interrupts with every
 * signal blocked, and when a fault hits a task that has SIGSEGV blocked the
 * kernel removes the task's SIGSEGV handler for good. The emulator needs
 * that handler (its JIT relies on it), so the supervisor takes SIGSEGV out
 * of the mask of every handler the emulator installs. That changes nothing
 * else: a real fault with SIGSEGV blocked was already fatal.
 *
 * Without the module's control device all of this is switched off and the
 * emulator talks to the real controller, as it always did.
 */
#include <linux/filter.h>
#include "amithlon_ps2.h"

#define PS2_CONTROL_DEVICE "/ps2-bridge"

#define I386_SIGACTION 67
#define I386_IOPL 110
#define I386_RT_SIGACTION 174

static long ps2_fd = -1;

/* Called once, before the emulator is started. */
static void ps2_start(void)
{
    ps2_fd = sys(__NR_open, PS2_CONTROL_DEVICE, O_RDWR | O_CLOEXEC);
    if (ps2_fd >= 0)
        print("supervisor: keyboard and mouse come from Linux, as a PS/2 controller\n");
}

/* The system calls that only this mode has to see. A second filter: the
 * kernel runs every installed filter and a stop wins over "allow".
 */
static const struct sock_filter ps2_filter_program[] = {
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_I386, 0, 4),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, I386_IOPL, 3, 0),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, I386_SIGACTION, 2, 0),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, I386_RT_SIGACTION, 1, 0),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRACE),
};

/* Called in the child that is about to become the emulator, after the
 * first filter is installed. Port permissions survive execve. Returns 0 on
 * success.
 */
static long ps2_prepare_emulator(void)
{
    struct sock_fprog program = {
        .len = sizeof(ps2_filter_program) / sizeof(ps2_filter_program[0]),
        .filter = (struct sock_filter *)ps2_filter_program,
    };

    /* tsc.h needs the care of signal masks too, when the supervisor has to
     * answer the emulator's reads of the time-stamp counter. */
    if (ps2_fd < 0 && !tsc_supervised)
        return 0;
    if (ps2_fd >= 0 &&
        (sys(__NR_ioperm, 0, AMITHLON_PS2_DATA_PORT, 1) ||
         sys(__NR_ioperm, AMITHLON_PS2_DATA_PORT + 1,
             AMITHLON_PS2_COMMAND_PORT - AMITHLON_PS2_DATA_PORT - 1, 1) ||
         sys(__NR_ioperm, AMITHLON_PS2_COMMAND_PORT + 1, 0x10000 - AMITHLON_PS2_COMMAND_PORT - 1, 1)))
        return -1;
    return sys(__NR_prctl, PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program);
}

/* A task is about to make one of the calls of the filter above. */
static void ps2_call_entry(struct task *task, unsigned long number, const __u64 *arguments)
{
    /* Where the signal mask is in the structure the call takes: the old
     * call has handler, mask, flags, restorer; the new one handler, flags,
     * restorer, mask. Signal n is bit n-1. */
    unsigned long mask_at = (__u32)arguments[1] + (number == I386_SIGACTION ? 4 : 12);
    __u32 mask;

    if (ps2_fd < 0 && !tsc_supervised)
        return;
    if (number == I386_IOPL) {
        if (ps2_fd >= 0)
            call_cancel(task, 0);
        return;
    }
    if (!(__u32)arguments[1] || tracee_read(task->pid, mask_at, &mask, sizeof(mask)))
        return;
    if (mask & (1U << (SIGSEGV - 1))) {
        mask &= ~(1U << (SIGSEGV - 1));
        (void)tracee_write(task->pid, mask_at, &mask, sizeof(mask));
    }
    tsc_sigaction(task, (int)arguments[0], (__u32)arguments[1] + (number == I386_SIGACTION ? 8 : 4));
}

/* Does the task have a handler for SIGSEGV? Returns 1 or 0, and -1 if that
 * cannot be found out. /proc/<pid>/status has the line "SigCgt:" with the
 * caught signals as a 64-bit hexadecimal mask.
 */
static int ps2_catches_sigsegv(long pid)
{
    char path[40], text[2048];
    long fd, size;

    (void)format(path, sizeof(path), "/proc/%ld/status", pid);
    fd = sys(__NR_open, path, O_RDONLY);
    if (fd < 0)
        return -1;
    size = sys(__NR_read, fd, text, sizeof(text) - 1);
    (void)sys(__NR_close, fd);
    if (size <= 0)
        return -1;
    text[size] = 0;
    for (const char *line = text; *line; ++line) {
        const char *p = line, *label = "SigCgt:\t";
        unsigned long mask = 0;

        while (*label && *p == *label) {
            ++p;
            ++label;
        }
        if (!*label)
            return parse_hex(&p, &mask) ? (int)((mask >> (SIGSEGV - 1)) & 1) : -1;
    }
    return -1;
}

/* The trap described at the top would show as a crash of the emulator much
 * later. So now and then (at the 1st, 2nd, 4th, 8th... access) it is
 * checked that a SIGSEGV handler, once seen, is still there.
 */
static void ps2_check_handler(const struct task *task)
{
    static unsigned long accesses;
    static int seen, warned;
    int catches;

    ++accesses;
    if (warned || (accesses & (accesses - 1)))
        return;
    catches = ps2_catches_sigsegv(task->pid);
    if (catches == 1)
        seen = 1;
    if (catches == 0 && seen) {
        warned = 1;
        print("supervisor: WARNING: the emulator has lost its SIGSEGV handler; it accessed "
              "the PS/2 controller or read the time-stamp counter with SIGSEGV blocked\n");
    }
}

/* A task has been stopped by SIGSEGV. Returns 1 if that was an access to
 * the controller, which has then been carried out, and 0 if the signal is
 * the task's own business.
 *
 * The instructions understood are the four ways of moving one byte to or
 * from a port: in/out with the port number in DX or as the second byte.
 * CLI and STI are stepped over as well, because the kernel did so while
 * iopl(3) was in force.
 */
static int ps2_fault(struct task *task)
{
    struct user_regs_struct regs;
    struct amithlon_ps2_access access;
    unsigned char code[2];
    unsigned long length = 1;

    if (ps2_fd < 0)
        return 0;
    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0 ||
        tracee_read(task->pid, regs.rip, code, sizeof(code)))
        return 0;
    access.port = (__u8)regs.rdx;
    access.write = code[0] == 0xee || code[0] == 0xe6;
    access.value = (__u8)regs.rax;
    switch (code[0]) {
    case 0xfa:          /* cli */
    case 0xfb:          /* sti */
        goto step;
    case 0xec:          /* in (%dx),%al */
    case 0xee:          /* out %al,(%dx) */
        if ((regs.rdx & 0xffff) != access.port)
            return 0;
        break;
    case 0xe4:          /* in $port,%al */
    case 0xe6:          /* out %al,$port */
        access.port = code[1];
        length = 2;
        break;
    default:
        return 0;
    }
    if (sys(__NR_ioctl, ps2_fd, AMITHLON_PS2_ACCESS, &access))
        return 0;
    if (!access.write)
        regs.rax = (regs.rax & ~0xffUL) | access.value;
    ps2_check_handler(task);
step:
    regs.rip += length;
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &regs) < 0)
        fatal("could not change a task's registers");
    return 1;
}
