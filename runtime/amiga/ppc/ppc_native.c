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
extern uint32_t call68k(uint32_t function, uint32_t d0, uint32_t d1, uint32_t a0, uint32_t a1, uint32_t a6)
    __attribute__((regparm(0)));
extern void (*amithlon_x86cb_HOOK)(void);
extern void (*customreset_HOOK)(void);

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

/* Runs between two 68k instructions, on the emulator's thread. */
static void drain(void)
{
    volatile struct amithlon_ppc_control *c = control;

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
    if (old_x86cb)
        old_x86cb();
}

static void send(uint32_t type, uint32_t a, uint32_t b)
{
    struct amithlon_ppc_message m = {type, a, b, 0};

    if (fifo >= 0 && sys3(SYS_WRITE, fifo, (long)&m, sizeof(m)) != sizeof(m))
        write_log("ppc: the message to amithlon-ppc was not written\n");
}

static void unhook(void)
{
    if (!hooked)
        return;
    /* Ours are the last ones unless a later driver put its own over them;
     * then ours stay, and do nothing without a control area. */
    if (amithlon_x86cb_HOOK == drain)
        amithlon_x86cb_HOOK = old_x86cb, old_x86cb = 0;
    hooked = 0;
}

static void reset(void)
{
    void (*next)(void) = old_customreset;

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
