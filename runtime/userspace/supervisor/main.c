// SPDX-License-Identifier: GPL-2.0-only
/* The supervisor: starts the original emulator, /linuxrc, and stays attached
 * to it with ptrace for the whole session.
 *
 * The emulator was written for a patched Linux 2.4 kernel. Most of what it
 * asks of the kernel still works, and the Amithlon-specific interface is
 * supplied by the kernel modules. What is left are a few system calls that
 * a modern kernel answers differently from what the emulator needs. The
 * supervisor stops the emulator at exactly those calls and changes their
 * arguments or results:
 *
 *   memory.h       mappings of physical memory from /dev/mem
 *   framebuffer.h  everything the emulator does with /dev/fb0
 *   presenter.h    showing the emulator's video memory on the real screen
 *   picture.h      the presenter's pictures of the screen (Print Screen) as
 *                  PNG files
 *   ps2.h         the PS/2 controller, when Linux owns keyboard and mouse
 *   tsc.h          a slower time-stamp counter, when the real one is too fast
 *   power.h        the Amiga asking for the PC to be switched off or restarted
 *   disks.h        disks of the machine that were handed to the Amiga
 *   clock.h        the time of day: local time for the Amiga, and the Amiga
 *                  setting its clock
 *
 * It never changes the emulator's code, and of its data only the registers
 * of a system call, the memory a system call would have written, and the
 * spare entries of its table of screen modes (framebuffer.h).
 *
 * It also decides which new tasks the emulator may create (see
 * creation_allowed) and follows each of them, because every task of the
 * emulator makes these calls.
 */
#include "sys.h"
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <linux/audit.h>
#include <linux/fb.h>
#include <linux/fcntl.h>
#include <linux/filter.h>
#include <linux/kd.h>
#include <linux/memfd.h>
#include <linux/poll.h>
#include <linux/prctl.h>
#include <linux/ptrace.h>
#include <linux/seccomp.h>
#include <linux/wait.h>
#include "memory_map.h"
#include "amithlon_abi.h"
#include "amithlon_pci_abi.h"
#include "amithlon_fb_abi.h"
#include "amithlon_display_abi.h"

#define EMULATOR "/linuxrc"

#include "tracee.h"
#include "task.h"
#include "memory.h"
#include "default_palette.h"
#include "picture.h"
#include "presenter.h"
#include "jit.h"
#include "framebuffer.h"
#include "sound.h"
#include "clock.h"
#include "filter.h"
#include "affinity.h"
#include "tsc.h"
#include "ps2.h"
#include "power.h"
#include "disks.h"
#include "cmdline.h"

/* The clone flags of the threads the emulator starts: its own workers share
 * memory, filesystem state and signal handlers; the threads of its sound
 * and network drivers share the descriptor table as well. */
#define CLONE_FLAGS_WORKER 0xb00UL
#define CLONE_FLAGS_DRIVER 0xf00UL

/* May the task create the child that a ptrace event has just announced?
 *
 * The framebuffer state above is kept per task and copied to a child, which
 * is right for a fork and for these two kinds of thread (the driver threads
 * share descriptors, but only ever use their own). Any other way of
 * creating a task has not been looked at, and the session is ended rather
 * than run with state that may be wrong.
 */
static int creation_allowed(const struct task *parent, unsigned int event)
{
    if (!parent->creating)
        return 0;
    if (event == PTRACE_EVENT_FORK)
        return parent->creating_call == I386_FORK;
    if (event == PTRACE_EVENT_CLONE)
        return parent->creating_call == I386_CLONE &&
               (parent->creating_flags == CLONE_FLAGS_WORKER ||
                parent->creating_flags == CLONE_FLAGS_DRIVER);
    return 0;
}

/* A task is about to make one of the system calls the filter selects. */
static void call_entry(struct task *task, __u32 architecture, unsigned long number, const __u64 *arguments)
{
    struct old_mmap request;

    task->creating = 0;
    if (architecture != AUDIT_ARCH_I386)
        return;
    sound_trace_entry(task, number, arguments);
    switch (number) {
    case I386_FORK:
    case I386_CLONE:
    case I386_VFORK:
    case I386_CLONE3:
        task->creating = 1;
        task->creating_call = number;
        task->creating_flags = (unsigned long)arguments[0];
        break;
    case I386_CLOSE:
        task->fb_closing = task->fb_open && (int)arguments[0] == task->fb_fd;
        break;
    case I386_IOCTL:
        if (!disks_ioctl(task, (int)arguments[0], (__u32)arguments[1]) &&
            !sound_ioctl(task, (int)arguments[0], (__u32)arguments[1], (__u32)arguments[2]))
            (void)framebuffer_ioctl(task, (int)arguments[0], (__u32)arguments[1], (__u32)arguments[2]);
        break;
    case I386_OPEN:
        disks_open_entry(task, arguments);
        break;
    case I386_OLD_MMAP:
        if (tracee_read(task->pid, (__u32)arguments[0], &request, sizeof(request)))
            break;
        if (!framebuffer_mmap(task, &request) && !memory_mmap(task, &request))
            sound_mmap_entry(task, &request);
        break;
    case I386_REBOOT:
        power_call_entry(task, (__u32)arguments[2]);
        break;
    case I386_TIME:
    case I386_SETTIMEOFDAY:
        clock_call_entry(task, number, arguments);
        break;
    case I386_IOPL:
    case I386_SIGACTION:
    case I386_RT_SIGACTION:
        ps2_call_entry(task, number, arguments);
        break;
    }
}

/* That system call has ended. */
static void call_exit(struct task *task, const struct ptrace_syscall_info *info)
{
    task->creating = 0;
    if (task->fb_closing) {
        if (info->exit.rval == 0)
            task->fb_open = 0;
        task->fb_closing = 0;
    }
    sound_call_exit(task, (long)info->exit.rval);
    call_finish(task, (long)info->exit.rval);
    if (task->record_map_length)
        (void)sound_mmap_exit(task, (long)info->exit.rval);
}

/* A task has forked or cloned. */
static void child_created(struct task *parent, unsigned int event)
{
    unsigned long child_pid;
    struct task *child;

    if (ptrace(PTRACE_GETEVENTMSG, parent->pid, 0, &child_pid) < 0)
        fatal("could not find out which task was created");
    if (!creation_allowed(parent, event)) {
        print("supervisor: task %ld created a task in a way that is not supported "
              "(i386 call %lu, flags 0x%lx)\n",
              parent->pid, parent->creating_call, parent->creating_flags);
        fatal("unsupported kind of new task");
    }
    /* The child's first stop may have been reported before this event. */
    child = task_find((long)child_pid);
    if (!child)
        child = task_add((long)child_pid);
    child->fb_open = parent->fb_open;
    child->fb_fd = parent->fb_fd;
    if (child->held) {
        child->held = 0;
        child->attach_stop_due = 0;
        task_resume(child, 0);
    }
}

/* The emulator, as the child process that will become it. Does not return. */
__attribute__((noreturn))
static void emulator_start(void)
{
    if (ptrace(PTRACE_TRACEME, 0, 0, 0) == 0) {
        /* Wait here until the supervisor has set its tracing options. */
        (void)sys(__NR_kill, sys(__NR_getpid), SIGSTOP);
        cmdline_prepare_emulator();
        if (affinity_apply() == 0 && filter_install() == 0 && ps2_prepare_emulator() == 0 &&
            tsc_prepare_emulator() == 0 && disks_prepare_emulator() == 0)
            (void)execute(EMULATOR);
    }
    (void)sys(__NR_exit, 127);
    __builtin_unreachable();
}

/* A task is about to be given a fault signal. The emulator handles most of
 * them itself (its compiler relies on SIGSEGV), so nothing is printed; the
 * fault is kept, and if the task dies of that signal, supervise() says where
 * it was. An instruction in the emulator's program is below 0x10000000; one
 * in Amiga memory belongs to x86 code that AmigaOS has loaded.
 */
/* Copies the line of /proc/PID/maps whose range holds the address into
 * line, or "?" if there is none.
 */
static void map_line(const char *maps, long length, unsigned long address, char *line, unsigned long size)
{
    long start = 0;

    line[0] = '?';
    line[1] = 0;
    while (start < length) {
        long end = start;
        unsigned long low = 0, high = 0;
        long at = start;

        while (end < length && maps[end] != '\n')
            ++end;
        for (; at < end && maps[at] != '-'; ++at)
            low = low * 16 + (unsigned long)(maps[at] <= '9' ? maps[at] - '0' : maps[at] - 'a' + 10);
        for (++at; at < end && maps[at] != ' '; ++at)
            high = high * 16 + (unsigned long)(maps[at] <= '9' ? maps[at] - '0' : maps[at] - 'a' + 10);
        if (address >= low && address < high) {
            unsigned long n = (unsigned long)(end - start) < size - 1 ? (unsigned long)(end - start) : size - 1;

            for (unsigned long i = 0; i < n; ++i)
                line[i] = maps[(unsigned long)start + i];
            line[n] = 0;
            return;
        }
        start = end + 1;
    }
}

/* The emulator's 68k registers (struct regstruct, D0-D7 and A0-A7 first):
 * the symbol "regs" of payload/linuxrc.symbols. Only for the log. */
#define EMULATOR_REGS 0xb8242080UL

/* For a fault by an instruction above the emulator's program and Amiga
 * memory, both below AMITHLON_POOL_HIGHEST (a library of the emulator, for instance), keeps the lines
 * of the task's memory map that say what the instruction and the address
 * belong to. Such faults are rare, unlike those of the emulator's compiler,
 * so reading the map each time costs nothing worth counting.
 */
static void fault_where(struct task *task)
{
    static char maps[65536];
    char path[32] = "/proc/";
    unsigned int n = 6;
    long fd, length = 0, got;
    char digits[12];
    unsigned int d = 0;
    long pid = task->pid;

    task->fault_code_map[0] = 0;
    task->fault_data_map[0] = 0;
    if (task->fault_instruction < AMITHLON_POOL_HIGHEST)
        return;
    do
        digits[d++] = (char)('0' + pid % 10);
    while ((pid /= 10) != 0);
    while (d)
        path[n++] = digits[--d];
    for (const char *tail = "/maps"; *tail; ++tail)
        path[n++] = *tail;
    path[n] = 0;
    fd = sys(__NR_open, path, O_RDONLY, 0);
    if (fd < 0)
        return;
    while (length < (long)sizeof(maps) &&
           (got = sys(__NR_read, fd, maps + length, sizeof(maps) - (unsigned long)length)) > 0)
        length += got;
    (void)sys(__NR_close, fd);
    map_line(maps, length, task->fault_instruction, task->fault_code_map, sizeof(task->fault_code_map));
    map_line(maps, length, task->fault_address, task->fault_data_map, sizeof(task->fault_data_map));
}

static void fault_note(struct task *task, unsigned int signal)
{
    struct user_regs_struct regs;
    siginfo_t info;

    task->fault_signal = 0;
    if (ptrace(PTRACE_GETSIGINFO, task->pid, 0, &info) < 0 ||
        ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0)
        return;
    task->fault_signal = signal;
    task->fault_code = info.si_code;
    task->fault_address = (unsigned long)info.si_addr;
    task->fault_instruction = regs.rip;
    task->fault_ring[task->fault_ring_next % 8].instruction = task->fault_instruction;
    task->fault_ring[task->fault_ring_next % 8].address = task->fault_address;
    task->fault_ring[task->fault_ring_next % 8].code = task->fault_code;
    ++task->fault_ring_next;
    task->fault_regs = regs;
    if (tracee_read(task->pid, (__u32)regs.rsp, task->fault_stack, sizeof(task->fault_stack)))
        task->fault_stack[0] = task->fault_stack[1] = 0;
    task->fault_bytes_read =
        tracee_read(task->pid, (__u32)(regs.rip - 16), task->fault_bytes, sizeof(task->fault_bytes)) == 0;
    task->fault_68k_read = tracee_read(task->pid, EMULATOR_REGS, task->fault_68k, sizeof(task->fault_68k)) == 0;
    /* What the 68k ran: its code at pc_p (Amiga addresses are the
     * emulator's own) and the task, ExecBase (at 4) -> ThisTask -> name. */
    task->fault_68k_code_read = task->fault_68k_read && task->fault_68k[23] >= 8 &&
                                tracee_read(task->pid, task->fault_68k[23] - 8, task->fault_68k_code,
                                            sizeof(task->fault_68k_code)) == 0;
    task->fault_68k_task = 0;
    task->fault_68k_task_name[0] = 0;
    {
        __u32 base, at;

        if (tracee_read(task->pid, 4, &base, 4) == 0 &&
            tracee_read(task->pid, __builtin_bswap32(base) + 0x114, &at, 4) == 0) {
            task->fault_68k_task = __builtin_bswap32(at);
            if (tracee_read(task->pid, task->fault_68k_task + 10, &at, 4) == 0 &&
                tracee_read(task->pid, __builtin_bswap32(at), task->fault_68k_task_name,
                            sizeof(task->fault_68k_task_name) - 1) == 0) {
                unsigned int c;

                task->fault_68k_task_name[sizeof(task->fault_68k_task_name) - 1] = 0;
                for (c = 0; task->fault_68k_task_name[c]; ++c)
                    if (task->fault_68k_task_name[c] < ' ' || task->fault_68k_task_name[c] > '~')
                        task->fault_68k_task_name[c] = '.';
            } else
                task->fault_68k_task_name[0] = 0;
        }
    }
    fault_where(task);
    if (regs.rip < 0x10000 || regs.rip >= 0xc0000000UL) {
        task->wild_instruction = regs.rip;
        task->wild_stack = regs.rsp;
        if (tracee_read(task->pid, (__u32)regs.rsp, task->wild_words, sizeof(task->wild_words)))
            task->wild_words[0] = task->wild_words[1] = 0;
        /* The emulator's 68k registers, when the jump came from code it
         * compiled for the 68k: a jump of the 68k into nowhere. */
        if (tracee_read(task->pid, EMULATOR_REGS, task->wild_68k, sizeof(task->wild_68k)) ||
            tracee_read(task->pid, task->wild_68k[15], task->wild_68k_stack, sizeof(task->wild_68k_stack)))
            task->wild_68k[15] = 0;
    }
}

/* Follows the emulator's tasks until the last one has exited. Returns the
 * wait status of the first task, the emulator proper.
 */
static int supervise(void)
{
    int first_status = 0;

    for (;;) {
        struct task *task;
        unsigned int signal, event;
        int status = 0;
        long pid = sys(__NR_wait4, -1, &status, __WALL, 0);

        if (pid == presenter_pid) {
            if (presenter_replace(status))
                fatal("the display presenter has died");
            continue;
        }
        if (pid > 0 && pid == renderer_pid) {
            print("supervisor: the 3D renderer has ended (status 0x%x): no more 3D until the next start\n", status);
            renderer_pid = -1;
            continue;
        }
        if (pid < 0)
            fatal("waiting for the emulator failed");

        task = task_find(pid);
        if (!task) {
            /* A new task can stop for the first time before its parent's
             * fork or clone event has been reported. Keep it stopped until
             * then: the event says whether it is allowed and brings its
             * framebuffer state. */
            task = task_add(pid);
            if ((status & 0xff) == 0x7f) {
                task->held = 1;
                continue;
            }
        }

        if ((status & 0xff) != 0x7f) {
            /* The task has exited or was killed. */
            /* The emulator is two processes: the first only waits for
             * the second, which does the work, and starts another one if
             * it dies. That looks like an Amiga reset from outside but is
             * a cold start, so it is worth a line. (SIGKILL is how the
             * emulator ends its own helper threads.) */
            if ((status & 0x7f) && (status & 0x7f) == task->fault_signal)
                print("supervisor: a task of the emulator was ended by signal %d: the last fault "
                      "it was given was at the address 0x%lx (code %d), by the instruction at 0x%lx\n",
                      status & 0x7f, task->fault_address, task->fault_code, task->fault_instruction);
            if ((status & 0x7f) && (status & 0x7f) == task->fault_signal) {
                const struct user_regs_struct *g = &task->fault_regs;
                const unsigned char *b = task->fault_bytes;
                const __u32 *r = task->fault_68k;
                char hex[3 * sizeof(task->fault_bytes) + 4];
                unsigned int i, at = 0;

                for (i = 0; task->fault_bytes_read && i < sizeof(task->fault_bytes); ++i) {
                    if (i == 16)
                        hex[at++] = '|';
                    hex[at++] = "0123456789abcdef"[b[i] >> 4];
                    hex[at++] = "0123456789abcdef"[b[i] & 15];
                    hex[at++] = ' ';
                }
                hex[at] = 0;
                print("supervisor: the code there: %s\n", hex);
                print("supervisor: eax %lx ebx %lx ecx %lx edx %lx esi %lx edi %lx ebp %lx esp %lx eflags %lx\n",
                      (unsigned long)g->rax, (unsigned long)g->rbx, (unsigned long)g->rcx, (unsigned long)g->rdx,
                      (unsigned long)g->rsi, (unsigned long)g->rdi, (unsigned long)g->rbp, (unsigned long)g->rsp,
                      (unsigned long)g->eflags);
                {
                    const __u32 *k = task->fault_stack;
                    unsigned int f;

                    print("supervisor: its stack: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n", k[0], k[1],
                          k[2], k[3], k[4], k[5], k[6], k[7], k[8], k[9], k[10], k[11], k[12], k[13], k[14], k[15]);
                    for (f = 0; f < 8; ++f) {
                        unsigned int n = task->fault_ring_next - 8 + f;

                        if (task->fault_ring_next >= 8 - f && n < task->fault_ring_next - 1)
                            print("supervisor: an earlier fault: at 0x%lx (code %d), by 0x%lx\n",
                                  task->fault_ring[n % 8].address, task->fault_ring[n % 8].code,
                                  task->fault_ring[n % 8].instruction);
                    }
                }
                if (task->fault_68k_read) {
                    print("supervisor: 68k registers then: d0-d7 %x %x %x %x %x %x %x %x\n", r[0], r[1], r[2],
                          r[3], r[4], r[5], r[6], r[7]);
                    print("supervisor: 68k registers then: a0-a7 %x %x %x %x %x %x %x %x\n", r[8], r[9], r[10],
                          r[11], r[12], r[13], r[14], r[15]);
                    print("supervisor: 68k pc then (as of the last block): %x (pc_p %x, oldp %x), supervisor %u, "
                          "task %x \"%s\"\n",
                          r[22] + (r[23] - r[24]), r[23], r[24], r[20] & 0xff, task->fault_68k_task,
                          task->fault_68k_task_name);
                    if (task->fault_68k_code_read) {
                        const unsigned char *k = task->fault_68k_code;

                        print("supervisor: 68k code at pc-8: %02x%02x %02x%02x %02x%02x %02x%02x | %02x%02x "
                              "%02x%02x %02x%02x %02x%02x\n",
                              k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], k[9], k[10], k[11], k[12],
                              k[13], k[14], k[15]);
                    }
                }
            }
            if ((status & 0x7f) && (status & 0x7f) == task->fault_signal && task->fault_code_map[0])
                print("supervisor: the instruction is in %s\nsupervisor: the address is in %s\n",
                      task->fault_code_map, task->fault_data_map);
            if ((status & 0x7f) && (status & 0x7f) == task->fault_signal && task->wild_instruction)
                print("supervisor: before that it jumped to 0x%lx; its stack at 0x%lx held "
                      "%x %x %x %x %x %x\n",
                      task->wild_instruction, task->wild_stack, task->wild_words[0], task->wild_words[1],
                      task->wild_words[2], task->wild_words[3], task->wild_words[4], task->wild_words[5]);
            if ((status & 0x7f) && (status & 0x7f) == task->fault_signal && task->wild_instruction &&
                task->wild_68k[15]) {
                const __u32 *r = task->wild_68k, *w = task->wild_68k_stack;

                print("supervisor: 68k then: d0-d7 %x %x %x %x %x %x %x %x\n", r[0], r[1], r[2], r[3], r[4],
                      r[5], r[6], r[7]);
                print("supervisor: 68k then: a0-a7 %x %x %x %x %x %x %x %x\n", r[8], r[9], r[10], r[11], r[12],
                      r[13], r[14], r[15]);
                print("supervisor: 68k stack: %x %x %x %x %x %x %x %x\n", __builtin_bswap32(w[0]),
                      __builtin_bswap32(w[1]), __builtin_bswap32(w[2]), __builtin_bswap32(w[3]),
                      __builtin_bswap32(w[4]), __builtin_bswap32(w[5]), __builtin_bswap32(w[6]),
                      __builtin_bswap32(w[7]));
            }
            else if ((status & 0x7f) && (status & 0x7f) != SIGKILL)
                print("supervisor: a task of the emulator was ended by signal %d\n", status & 0x7f);
            task_reset(task);
            if (task->alive) {
                task->alive = 0;
                --alive_count;
            }
            if (task == &tasks[0])
                first_status = status;
            else
                task->pid = 0;
            if (!alive_count)
                return first_status;
            continue;
        }

        signal = ((unsigned int)status >> 8) & 0xff;
        event = (unsigned int)status >> 16;
        if (signal == (SIGTRAP | 0x80) || (signal == SIGTRAP && event == PTRACE_EVENT_SECCOMP)) {
            /* A system call the filter selected. The stop at its start is
             * reported as a seccomp event, the one at its end as an
             * ordinary system call stop. */
            struct ptrace_syscall_info info;

            if (ptrace(PTRACE_GET_SYSCALL_INFO, pid, sizeof(info), &info) < 0)
                fatal("could not read a task's system call");
            if (task->injected && event != PTRACE_EVENT_SECCOMP &&
                sound_injected_stop(task, info.op == PTRACE_SYSCALL_INFO_EXIT ? (long)info.exit.rval : 0)) {
                /* The call the supervisor made the task do (sound.h). */
            } else if (task->injected && event != PTRACE_EVENT_SECCOMP && !task->in_call) {
                /* While that call is due the task is traced at every
                 * call: this is one the filter did not select, made by a
                 * signal handler that ran first. */
            } else if (event == PTRACE_EVENT_SECCOMP) {
                if (info.op != PTRACE_SYSCALL_INFO_SECCOMP || task->in_call)
                    fatal("unexpected system call entry");
                task->in_call = 1;
                call_entry(task, info.arch, (unsigned long)info.seccomp.nr, info.seccomp.args);
            } else {
                if (info.op != PTRACE_SYSCALL_INFO_EXIT || !task->in_call)
                    fatal("unexpected system call exit");
                task->in_call = 0;
                call_exit(task, &info);
            }
            signal = 0;
        } else if (signal == SIGTRAP && event == PTRACE_EVENT_EXEC) {
            /* The task is now another program. */
            task_reset(task);
            signal = 0;
        } else if (signal == SIGTRAP && (event == PTRACE_EVENT_FORK || event == PTRACE_EVENT_VFORK ||
                                         event == PTRACE_EVENT_CLONE)) {
            child_created(task, event);
            signal = 0;
        } else if (signal == SIGSTOP && task->attach_stop_due) {
            /* The stop every new traced task begins with. */
            task->attach_stop_due = 0;
            signal = 0;
        } else if (signal == SIGSEGV && (tsc_fault(task) || ps2_fault(task))) {
            /* A read of the time-stamp counter or an access to the PS/2
             * controller, now done. */
            signal = 0;
        } else if (signal == SIGSEGV || signal == SIGBUS || signal == SIGILL || signal == SIGFPE) {
            fault_note(task, signal);
        }
        /* Anything else is a signal for the emulator itself: the timer
         * (32), keyboard and mouse interrupts (33, 44), the signal its
         * helper threads wake it with (63), and the page faults it handles
         * on its own. Pass it on unchanged. */
        task_resume(task, signal);
    }
}

int main(void)
{
    unsigned long options = PTRACE_O_TRACESYSGOOD | PTRACE_O_EXITKILL | PTRACE_O_TRACEEXEC |
                            PTRACE_O_TRACEFORK | PTRACE_O_TRACEVFORK | PTRACE_O_TRACECLONE |
                            PTRACE_O_TRACESECCOMP;
    int status = 0;
    long pid;

    print("supervisor: starting, the emulator is " EMULATOR "\n");
    if (ram_open() < 0)
        fatal("cannot open /dev/amithlon_ram");
    if (framebuffer_start() < 0)
        fatal("cannot set up the display");
    print("supervisor: display ready, %u MB of video memory\n", VIDEO_MEMORY_BYTES >> 20);
    affinity_choose();
    clock_start();
    tsc_start();
    ps2_start();
    disks_start();

    pid = sys(__NR_fork);
    if (pid < 0)
        fatal("cannot create a process");
    if (pid == 0)
        emulator_start();
    ram_close();
    if (sys(__NR_wait4, pid, &status, 0, 0) != pid || (status & 0xff) != 0x7f)
        fatal("the emulator process did not start");
    if (ptrace(PTRACE_SETOPTIONS, pid, 0, (void *)options) < 0)
        fatal("cannot set the tracing options");

    tasks[0].pid = pid;
    tasks[0].alive = 1;
    task_count = alive_count = 1;
    task_resume(&tasks[0], 0);

    status = supervise();
    presenter_stop();
    if ((status & 0x7f) == 0)
        print("supervisor: the emulator exited with status %d\n", (status >> 8) & 0xff);
    else
        print("supervisor: the emulator was killed by signal %d\n", status & 0x7f);
    return status == 0 ? 0 : 1;
}
