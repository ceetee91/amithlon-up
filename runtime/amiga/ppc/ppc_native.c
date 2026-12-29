/* SPDX-License-Identifier: MIT */
/* ppc.elf: the native half of powerpc.library, i386 code that the
 * emulator loads with open_elf and runs in its own process.
 *
 * It does two things. It hands the library's requests to amithlon-ppc,
 * the daemon with the PPC CPU, as messages through a FIFO. And it brings
 * the daemon's answers back to the 68k: the daemon puts "Signal(task,
 * mask)" in a ring in the control area and sends the emulator signal 63;
 * the emulator then runs amithlon_x86cb_HOOK, on its own thread, between
 * two 68k instructions, and our hook calls exec's Signal() for each entry
 * through call68k. The Linux-backed sound and network drivers of the
 * Amithlon update wake their 68k halves in the same way.
 *
 * Built like warp3d.elf: freestanding, regparm(3) for the functions the
 * 68k calls, system calls with int $0x80.
 */
#include <stdint.h>
#include "../../include/amithlon_ppc.h"

#define SYS_WRITE 4
#define SYS_OPEN 5
#define SYS_CLOSE 6
#define SYS_GETPID 20
#define SYS_KILL 37
#define O_WRONLY 01
#define O_NONBLOCK 04000
#define O_CLOEXEC 02000000

/* The emulator's. call68k takes its arguments on the stack: the 68k
 * function, then d0, d1, a0, a1, a6. */
extern void write_log(const char *format, ...) __attribute__((regparm(0)));
/* The emulator's own printf: unlike write_log, it reaches the serial log. */
extern int printf(const char *format, ...) __attribute__((regparm(0)));
extern uint32_t call68k(uint32_t function, uint32_t d0, uint32_t d1, uint32_t a0, uint32_t a1, uint32_t a6)
    __attribute__((regparm(0)));
extern void (*amithlon_x86cb_HOOK)(void);
extern void (*customreset_HOOK)(void);
/* The emulator's Exception(nr, oldpc), through its hook: every 68k
 * exception and interrupt goes through it. */
typedef void exception_fn(int nr, uint32_t oldpc) __attribute__((regparm(0)));
extern exception_fn *Exception_HOOK;
static exception_fn *old_exception;
static exception_fn log_exception;
/* The emulator's 68k registers, in the emulator of update 1.31: d0-d7, a0-a7
 * (a7 the active one), usp, isp, msp, then the supervisor and master flags
 * (bytes) and its three pc words: pc, pc_p and pc_oldp. */
#define EMULATOR_REGS ((volatile const uint32_t *)0xb8242080UL)

static long sys3(long number, long a, long b, long c)
{
    long result;

    __asm__ volatile("int $0x80" : "=a"(result) : "a"(number), "b"(a), "c"(b), "d"(c) : "memory");
    return result;
}

static uint32_t be32(uint32_t value)
{
    return __builtin_bswap32(value);
}

static int fifo = -1;
static volatile struct amithlon_ppc_control *control;
static void (*old_x86cb)(void);
static void (*old_customreset)(void);
static int hooked;

#define LVO_SIGNAL (-324)

/* The emulator's mixed-mode state (linuxrc.symbols): the context of the
 * native call in progress (0 while its call68k runs), the a7 that
 * finished_x86 takes instead of the context's, the depth of its signal
 * handler, and its spcflags. */
#define EMU_M68KVALID (*(volatile uint32_t *)0xb819d824UL)
#define EMU_ADJUST_A7 (*(volatile uint32_t *)0xb819d828UL)
#define EMU_SIGDEPTH (*(volatile uint32_t *)0xb819df74UL)
#define EMU_SPCFLAGS (*(volatile uint32_t *)0xb8242148UL)

static uint32_t peek(uint32_t address)
{
    return address >= 0x1000 && address < 0xb8000000u ? be32(*(volatile uint32_t *)address) : 0xdeadbeefu;
}

/* The x86cb task calls the hook from the same place each time, so its
 * native call's context (the 68k a7 the hook sees), the a7 before it and
 * the return address there are always the same. A wrong one is what the
 * signal handler's race (patch_takeover) left: the 68k would return to
 * garbage once the hook is done. Checked, and told, as a tripwire. */
static uint32_t cb_context, cb_old_a7, cb_return;
static unsigned int cb_reports;

static void check_frame(const char *where)
{
    volatile const uint32_t *r = EMULATOR_REGS;
    uint32_t a7 = r[15], old_a7 = peek(a7 + 4), ret = peek(old_a7);
    int i;

    if (!cb_context) {
        cb_context = a7, cb_old_a7 = old_a7, cb_return = ret;
        printf("ppc: x86cb native call: context %08x, a7 %08x, returns to %08x\n", a7, old_a7, ret);
        return;
    }
    if (a7 == cb_context && old_a7 == cb_old_a7 && ret == cb_return)
        return;
    if (++cb_reports > 8)
        return;
    printf("ppc: x86cb frame wrong %s the hook: a7 %08x [a7+4] %08x [that] %08x; m68kvalid %08x adjust_A7 %08x sigdepth %u spcflags %08x\n",
           where, a7, old_a7, ret, EMU_M68KVALID, EMU_ADJUST_A7, EMU_SIGDEPTH, EMU_SPCFLAGS);
    for (i = 0; i < 0xa4; i += 16)
        printf("ppc:  context+%02x: %08x %08x %08x %08x\n", i, peek(cb_context + i), peek(cb_context + i + 4),
               peek(cb_context + i + 8), peek(cb_context + i + 12));
    for (i = -0x20; i < 0x20; i += 16)
        printf("ppc:  a7%+d: %08x %08x %08x %08x\n", i, peek(a7 + i), peek(a7 + i + 4), peek(a7 + i + 8), peek(a7 + i + 12));
}

/* Runs between two 68k instructions, on the emulator's thread. */
static void drain(void)
{
    volatile struct amithlon_ppc_control *c = control;

    check_frame("on entry to");
    if (c) {
        uint32_t sysbase = be32(c->sysbase);
        uint32_t tail = c->ring_tail;

        while (tail != __atomic_load_n(&c->ring_head, __ATOMIC_ACQUIRE)) {
            uint32_t task = c->ring[tail % AMITHLON_PPC_RING].task;
            uint32_t mask = c->ring[tail % AMITHLON_PPC_RING].mask;

            ++tail;
            __atomic_store_n(&c->ring_tail, tail, __ATOMIC_RELEASE);
            if (task)
                call68k(sysbase + (uint32_t)LVO_SIGNAL, mask, 0, 0, task, sysbase);
        }
    }
    check_frame("after ours, in");
    if (old_x86cb)
        old_x86cb();
    check_frame("on leaving");
}

static void send(uint32_t type, uint32_t a, uint32_t b)
{
    struct amithlon_ppc_message m = {type, a, b, 0};

    if (fifo >= 0 && sys3(SYS_WRITE, fifo, (long)&m, sizeof(m)) != sizeof(m))
        write_log("ppc: the message to amithlon-ppc was not written\n");
}

/* The emulator's signal handler, x86_interrupt_fn, runs the 68k's
 * interrupts at once when a signal comes in the middle of a native call.
 * It writes the 68k frame that resumes the native call (the function and
 * the a7 before it) 0x78 bytes below its own esp, unblocks every signal,
 * and only then longjmps to the emulator's loop on its own stack. Another
 * signal in between gets its kernel frame written over those two words:
 * the emulator then takes the resumption for a new native call, whose
 * return address is that frame's garbage, and the 68k runs off to 0 when
 * the call ends (in FreeSpace's PPC version, the CHK at pc 0xc in
 * amithlon_x86cb, once in a few runs; with amithlon.ppc_sigstorm=500 in
 * minutes). The signals of amithlon-ppc are what makes that window likely.
 *
 * So its sigprocmask() call there becomes ours, which leaves them blocked
 * (the handler's sa_mask blocks all of them), and they are unblocked again
 * on the emulator's own stack: by the next 68k exception, which is the
 * interrupt that the handler longjmped out for, or by the handler's own
 * return when it had none to run. */
#define SYS_MPROTECT 125
#define SYS_RT_SIGPROCMASK 175
#define TAKEOVER_CALL 0xb8121190UL
static const unsigned char takeover_call_original[5] = {0xe8, 0x0b, 0x89, 0x01, 0x00};
static volatile int takeover_masked;
static int takeover_patched;

static long sys4(long number, long a, long b, long c, long d)
{
    long result;

    __asm__ volatile("int $0x80" : "=a"(result) : "a"(number), "b"(a), "c"(b), "d"(c), "S"(d) : "memory");
    return result;
}

static int __attribute__((regparm(0))) takeover_sigprocmask(int how, const void *set, void *old)
{
    (void)how, (void)set, (void)old;
    takeover_masked = 1;
    return 0;
}

static void unmask_after_takeover(void)
{
    static const uint32_t none[2] = {0, 0};

    static unsigned int count;

    if (!takeover_masked)
        return;
    takeover_masked = 0;
    sys4(SYS_RT_SIGPROCMASK, 2 /* SIG_SETMASK */, (long)none, 0, 8);
    ++count;
    if (!(count & (count - 1)))
        printf("ppc: %u signals so far ran the 68k in the middle of a native call\n", count);
}

static int patch_code(uintptr_t address, const unsigned char *bytes, unsigned int size)
{
    uintptr_t page = address & ~(uintptr_t)4095;
    unsigned int i;

    if (sys3(SYS_MPROTECT, (long)page, 8192, 7) != 0)
        return -1;
    for (i = 0; i < size; ++i)
        ((volatile unsigned char *)address)[i] = bytes[i];
    sys3(SYS_MPROTECT, (long)page, 8192, 5);
    return 0;
}

static void patch_takeover(int on)
{
    volatile const unsigned char *at = (volatile const unsigned char *)TAKEOVER_CALL;
    unsigned char call[5];
    int32_t rel = (int32_t)((uintptr_t)takeover_sigprocmask - (TAKEOVER_CALL + 5));
    unsigned int i;

    if (on == takeover_patched)
        return;
    if (!on) {
        if (patch_code(TAKEOVER_CALL, takeover_call_original, 5) == 0)
            takeover_patched = 0;
        unmask_after_takeover();
        return;
    }
    for (i = 0; i < 5; ++i)
        if (at[i] != takeover_call_original[i]) {
            printf("ppc: the emulator's signal handler is not the one of update 1.31: left as it is\n");
            return;
        }
    call[0] = 0xe8;
    for (i = 0; i < 4; ++i)
        call[1 + i] = (unsigned char)((uint32_t)rel >> (8 * i));
    if (patch_code(TAKEOVER_CALL, call, 5) == 0) {
        takeover_patched = 1;
        printf("ppc: the emulator's signal handler mended (signals stay blocked until its frame is safe)\n");
    }
    else
        printf("ppc: the emulator's signal handler could not be mended (mprotect)\n");
}

static void unhook(void)
{
    if (!hooked)
        return;
    patch_takeover(0);
    /* Ours are the last ones unless a later driver put its own over them;
     * then ours stay, and do nothing without a control area. */
    if (amithlon_x86cb_HOOK == drain)
        amithlon_x86cb_HOOK = old_x86cb, old_x86cb = 0;
    if (Exception_HOOK == log_exception)
        Exception_HOOK = old_exception;
    hooked = 0;
}

/* Every 68k exception that is neither an interrupt
 * (vectors 24-31) nor a privilege violation (8, Exec's Supervisor()), the
 * first three of each vector: where it happened and in which task. A crash
 * of the Amiga starts with one of these, and this is the only place that
 * sees it before Exec turns it into an alert. Found so: the CHK at pc 0xc of
 * a software interrupt without code, of the sound driver (ahi_driver_fix.py).
 * Always on: three lines of each kind at most, and a crash in a long run
 * (FreeSpace's, 13 minutes into a mission) is seldom caught again. */
static unsigned char exceptions_told[256];

static void __attribute__((regparm(0))) log_exception(int nr, uint32_t oldpc)
{
    volatile const uint32_t *r = EMULATOR_REGS;
    volatile const struct amithlon_ppc_control *c = control;

    unmask_after_takeover();
    if (c && (nr < 24 || nr > 31) && nr != 8 && nr >= 0 && nr < 256 &&
        exceptions_told[nr] < 3) {
        uint32_t pc_p = r[23], pc = r[22] + (r[23] - r[24]);
        volatile const unsigned char *flags = (volatile const unsigned char *)&r[20];
        uint32_t sysbase = be32(c->sysbase), task, name_at;
        const char *name = "?";

        ++exceptions_told[nr];
        /* ExecBase->ThisTask, and its name */
        task = sysbase ? be32(*(volatile const uint32_t *)(uintptr_t)(sysbase + 0x114)) : 0;
        name_at = task >= 0x10000000U && task < 0x70000000U ? be32(*(volatile const uint32_t *)(uintptr_t)(task + 10))
                                                            : 0;
        if (name_at >= 0x00f00000U && name_at < 0x70000000U)
            name = (const char *)(uintptr_t)name_at;
        printf("ppc: 68k exception %d in task %08x (%s)\n", nr, task, name);
        printf("ppc: exception: pc %08x (oldpc %08x), supervisor %d master %d, a7 %08x usp %08x isp %08x\n", pc,
               oldpc, flags[0], flags[1], r[15], r[16], r[17]);
        printf("ppc: exception: d0-d7 %08x %08x %08x %08x %08x %08x %08x %08x\n", r[0], r[1], r[2], r[3], r[4],
               r[5], r[6], r[7]);
        printf("ppc: exception: a0-a7 %08x %08x %08x %08x %08x %08x %08x %08x\n", r[8], r[9], r[10], r[11], r[12],
               r[13], r[14], r[15]);
        if (pc < 0x400) {
            /* a jump to nowhere: the emulator's mixed-mode state and the stack */
            uint32_t sp = r[15];
            int i;

            printf("ppc: exception: m68kvalid %08x adjust_A7 %08x sigdepth %u spcflags %08x; x86cb context %08x\n",
                   EMU_M68KVALID, EMU_ADJUST_A7, EMU_SIGDEPTH, EMU_SPCFLAGS, cb_context);
            for (i = -0x20; i < 0x40; i += 16)
                printf("ppc:  a7%+d: %08x %08x %08x %08x\n", i, peek(sp + i), peek(sp + i + 4), peek(sp + i + 8),
                       peek(sp + i + 12));
            if (cb_context)
                for (i = 0; i < 0xb0; i += 16)
                    printf("ppc:  context+%02x: %08x %08x %08x %08x\n", i, peek(cb_context + i),
                           peek(cb_context + i + 4), peek(cb_context + i + 8), peek(cb_context + i + 12));
        }
        if (pc_p >= 0x00f00000U && pc_p < 0x70000000U) {
            volatile const unsigned char *code = (volatile const unsigned char *)(uintptr_t)(pc_p - 8);

            printf("ppc: exception: code at pc-8: %02x%02x %02x%02x %02x%02x %02x%02x | %02x%02x %02x%02x "
                   "%02x%02x %02x%02x\n",
                   code[0], code[1], code[2], code[3], code[4], code[5], code[6], code[7], code[8], code[9],
                   code[10], code[11], code[12], code[13], code[14], code[15]);
        }
    }
    old_exception(nr, oldpc);
}

/* For finding out what led to a reset: the 68k
 * registers and the top of the 68k stack, which after a dead-end alert
 * still holds the frame of the exception that caused it. */
static void log_68k_state(void)
{
    volatile const uint32_t *r = EMULATOR_REGS;
    uint32_t sp = r[15];
    unsigned int i;

    if (!control)
        return;
    printf("ppc: reset: 68k d0-d7 %08x %08x %08x %08x %08x %08x %08x %08x\n", r[0], r[1], r[2], r[3], r[4], r[5],
           r[6], r[7]);
    printf("ppc: reset: 68k a0-a7 %08x %08x %08x %08x %08x %08x %08x %08x\n", r[8], r[9], r[10], r[11], r[12],
           r[13], r[14], r[15]);
    printf("ppc: reset: 68k pc words %08x %08x %08x\n", r[22], r[23], r[24]);
    if (sp < 0x10000000U || sp >= 0x70000000U || (sp & 1))
        return;
    for (i = 0; i < 32; i += 8) {
        volatile const uint32_t *w = (volatile const uint32_t *)(uintptr_t)(sp + i * 4);

        printf("ppc: reset: stack +%02x %08x %08x %08x %08x %08x %08x %08x %08x\n", i * 4, be32(w[0]),
               be32(w[1]), be32(w[2]), be32(w[3]), be32(w[4]), be32(w[5]), be32(w[6]), be32(w[7]));
    }
}

static void reset(void)
{
    void (*next)(void) = old_customreset;

    log_68k_state();

    /* The Amiga's memory is about to be another Amiga's. */
    send(AMITHLON_PPC_BYE, 0, 0);
    control = 0;
    unhook();
    if (customreset_HOOK == reset)
        customreset_HOOK = old_customreset, old_customreset = 0;
    if (fifo >= 0)
        sys3(SYS_CLOSE, fifo, 0, 0);
    fifo = -1;
    if (next)
        next();
}

/* --- for the 68k: regparm(3), arguments d0, d1, d2 --------------------------- */

uint32_t ppcn_version(uint32_t a, uint32_t b, uint32_t c)
{
    (void)a, (void)b, (void)c;
    return AMITHLON_PPC_VERSION;
}

/* Returns 0 once amithlon-ppc has been told about the control area. */
uint32_t ppcn_open(uint32_t area, uint32_t b, uint32_t c)
{
    long fd;

    (void)b, (void)c;
    if (fifo < 0) {
        /* Without the daemon there is no reader and the open fails. */
        fd = sys3(SYS_OPEN, (long)AMITHLON_PPC_FIFO, O_WRONLY | O_NONBLOCK | O_CLOEXEC, 0);
        if (fd < 0) {
            write_log("ppc: %s cannot be opened (%d): amithlon-ppc does not run\n", AMITHLON_PPC_FIFO, (int)fd);
            return (uint32_t)fd;
        }
        fifo = (int)fd;
    }
    control = (volatile struct amithlon_ppc_control *)area;
    if (!hooked) {
        old_x86cb = amithlon_x86cb_HOOK;
        amithlon_x86cb_HOOK = drain;
        old_customreset = customreset_HOOK;
        customreset_HOOK = reset;
        old_exception = Exception_HOOK;
        Exception_HOOK = log_exception;
#ifndef PPC_NATIVE_NO_MEND /* for testing: the emulator's handler as it was */
        patch_takeover(1);
#endif
        hooked = 1;
    }
    send(AMITHLON_PPC_HELLO, area, (uint32_t)sys3(SYS_GETPID, 0, 0, 0));
    write_log("ppc: amithlon-ppc told, control area at 0x%08x\n", area);
    return 0;
}

uint32_t ppcn_send(uint32_t type, uint32_t a, uint32_t b)
{
    send(type, a, b);
    return 0;
}

/* SPrintF68K's text, to the emulator's log. */
uint32_t ppcn_log(uint32_t text, uint32_t b, uint32_t c)
{
    static const char done[] = "amithlon_run: done";
    const char *t = (const char *)text;
    unsigned int i;

    (void)b, (void)c;
    for (i = 0; done[i] && t[i] == done[i]; ++i)
        ;
    if (!done[i]) {
        /* tests/amiga_run.py's last command: the disk written out before
         * the run is stopped (sync, 36 on i386) */
        long r;

        __asm__ volatile("int $0x80" : "=a"(r) : "0"(36L) : "memory");
        write_log("amithlon_run: synced\n");
        return 0;
    }
    write_log("%s", t);
    return 0;
}

uint32_t ppcn_close(uint32_t a, uint32_t b, uint32_t c)
{
    (void)a, (void)b, (void)c;
    send(AMITHLON_PPC_BYE, 0, 0);
    control = 0;
    unhook();
    return 0;
}
