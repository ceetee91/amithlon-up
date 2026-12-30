/* SPDX-License-Identifier: MIT */
/* The PPC side of ppc.library (PowerUp): the kernel functions that PowerUp
 * programs call by name. ppc.library's ELF loader points each import to a
 * trampoline that ends in a native call with the function's number in
 * include/amithlon_powerup.h; it lands here. Arguments in r3-r10 and f1-f8
 * (SysV), results in r3, r3:r4 for 64 bits.
 *
 * Written from the PowerUp headers' names and the notes in
 * work/docs/PPC_API_RESEARCH.md; not derived from ppc.library or
 * ppclibemu. A PowerUp task here is a WarpOS task of amithlon-ppc, so
 * signals, semaphores, lists and memory are those of ppc_warpos.c.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../../include/amithlon_ppc.h"
#include "../../include/amithlon_powerup.h"
#include "ppc_daemon.h"
#include "ppc_kernel.h"

#define R(n) (cpu->gpr[n])
#define MEMF_PUBLIC 1u
#define MEMF_CLEAR 0x10000u

static const char *const names[] = {
#define NAME(name) #name,
    AMITHLON_POWERUP_FUNCTIONS(NAME)
#undef NAME
};

/* dos.library */
enum { DOS_OPEN = -30, DOS_CLOSE = -36, DOS_READ = -42, DOS_WRITE = -48, DOS_INPUT = -54, DOS_OUTPUT = -60,
       DOS_SEEK = -66 };

static uint32_t dos_base(void)
{
    return rd32(library_base + AMITHLON_PPC_BASE_DOSLIB);
}

static uint32_t ppc_library(void)
{
    return rd32(library_base + AMITHLON_PPC_BASE_PPCLIB);
}

static uint32_t dos(struct task *t, int32_t lvo, uint32_t d1, uint32_t d2, uint32_t d3)
{
    uint32_t regs[15] = {0, d1, d2, d3};

    return function_68k(t, dos_base(), lvo, 0, regs);
}

/* ppc.library's own 68k function, for the PPC side's loader calls */
static uint32_t ppc_library_68k(struct task *t, int32_t lvo, uint32_t a0, uint32_t a1, uint32_t a2)
{
    uint32_t regs[15] = {0};

    if (!ppc_library())
        return 0;
    regs[8] = a0;
    regs[9] = a1;
    regs[10] = a2;
    return function_68k(t, ppc_library(), lvo, 0, regs);
}

/* Text written to a dos file handle in 68k memory: through a buffer in the pool */
static uint32_t write_text(struct task *t, uint32_t handle, const char *text, size_t length)
{
    uint32_t buffer, written;

    if (!handle || !length)
        return 0;
    lock();
    buffer = pool_alloc((uint32_t)length);
    unlock();
    if (!buffer)
        return 0;
    memcpy(amiga + buffer, text, length);
    written = dos(t, DOS_WRITE, handle, buffer, (uint32_t)length);
    lock();
    pool_free(buffer);
    unlock();
    return written;
}

/* --- C's printf, with SysV varargs ------------------------------------------------------ */

/* The variable arguments: as in registers at a call, or in a va_list */
struct varargs {
    struct ppc_cpu *cpu;
    unsigned int gpr, fpr;      /* the next ones */
    uint32_t overflow;          /* the next on the stack */
    uint32_t save;              /* a va_list's register save area, 0: the CPU's registers */
};

static uint32_t next_word(struct varargs *v)
{
    uint32_t x;

    if (v->gpr < 8) {
        x = v->save ? rd32(v->save + 4 * v->gpr) : v->cpu->gpr[3 + v->gpr];
        v->gpr++;
        return x;
    }
    x = rd32(v->overflow);
    v->overflow += 4;
    return x;
}

static uint64_t next_long_long(struct varargs *v)
{
    uint64_t hi, lo;

    v->gpr += v->gpr & 1;       /* an odd register pair: r3:r4, r5:r6... */
    if (v->gpr < 7) {
        hi = next_word(v);
        lo = next_word(v);
        return hi << 32 | lo;
    }
    v->gpr = 8;
    v->overflow = (v->overflow + 7) & ~7u;
    hi = rd32(v->overflow);
    lo = rd32(v->overflow + 4);
    v->overflow += 8;
    return hi << 32 | lo;
}

static double next_double(struct varargs *v)
{
    uint64_t bits;
    double d;

    if (v->fpr < 8) {
        if (v->save)
            bits = (uint64_t)rd32(v->save + 32 + 8 * v->fpr) << 32 | rd32(v->save + 36 + 8 * v->fpr);
        else
            bits = v->cpu->fpr[1 + v->fpr];
        v->fpr++;
    } else {
        v->overflow = (v->overflow + 7) & ~7u;
        bits = (uint64_t)rd32(v->overflow) << 32 | rd32(v->overflow + 4);
        v->overflow += 8;
    }
    memcpy(&d, &bits, 8);
    return d;
}

/* A va_list of the SysV ABI: {char gpr, fpr, reserved[2]; overflow area; save area} */
static void varargs_of_list(struct varargs *v, struct ppc_cpu *cpu, uint32_t list)
{
    v->cpu = cpu;
    v->gpr = rd8(list);
    v->fpr = rd8(list + 1);
    v->overflow = rd32(list + 4);
    v->save = rd32(list + 8);
}

/* The arguments after "fixed" register arguments of a call */
static void varargs_of_call(struct varargs *v, struct ppc_cpu *cpu, unsigned int fixed)
{
    v->cpu = cpu;
    v->gpr = fixed;
    v->fpr = 0;
    v->overflow = cpu->gpr[1] + 8;
    v->save = 0;
}

static size_t c_format(char *out, size_t size, uint32_t format, struct varargs *v)
{
    size_t used = 0;

#define PUT(c) do { if (used + 1 < size) out[used] = (c); ++used; } while (0)
    for (uint32_t f = format; f && rd8(f); ++f) {
        char spec[32], piece[512], c = (char)rd8(f);
        int n = 0, longs = 0, halves = 0, star;

        if (c != '%') {
            PUT(c);
            continue;
        }
        spec[n++] = '%';
        for (c = (char)rd8(++f); c && strchr("-+ #0", c) && n < 8; c = (char)rd8(++f))
            spec[n++] = c;
        for (star = 0; c == '*' || (c >= '0' && c <= '9'); c = (char)rd8(++f)) {
            if (c == '*') {
                n += snprintf(spec + n, sizeof(spec) - (size_t)n, "%d", (int32_t)next_word(v));
                star = 1;
            } else if (n < 16) {
                spec[n++] = c;
            }
        }
        (void)star;
        if (c == '.') {
            spec[n++] = c;
            for (c = (char)rd8(++f); c == '*' || (c >= '0' && c <= '9'); c = (char)rd8(++f)) {
                if (c == '*')
                    n += snprintf(spec + n, sizeof(spec) - (size_t)n, "%d", (int32_t)next_word(v));
                else if (n < 24)
                    spec[n++] = c;
            }
        }
        for (; c == 'l' || c == 'h' || c == 'z' || c == 'L' || c == 'q' || c == 'j' || c == 't'; c = (char)rd8(++f))
            if (c == 'l' || c == 'q' || c == 'L' || c == 'j')
                ++longs;
            else if (c == 'h')
                ++halves;
        if (!c)
            break;
        piece[0] = 0;
        switch (c) {
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'o':
        case 'c':
            if (longs >= 2) {
                uint64_t x = next_long_long(v);

                spec[n++] = 'l';
                spec[n++] = 'l';
                spec[n++] = c;
                spec[n] = 0;
                snprintf(piece, sizeof(piece), spec, (unsigned long long)x);
            } else {
                uint32_t x = next_word(v);

                if (halves == 1)
                    x = c == 'd' || c == 'i' ? (uint32_t)(int32_t)(int16_t)x : (uint16_t)x;
                else if (halves >= 2)
                    x = c == 'd' || c == 'i' ? (uint32_t)(int32_t)(int8_t)x : (uint8_t)x;
                spec[n++] = c;
                spec[n] = 0;
                snprintf(piece, sizeof(piece), spec, x);
            }
            break;
        case 'p':
            snprintf(piece, sizeof(piece), "0x%08x", next_word(v));
            break;
        case 's': {
            uint32_t p = next_word(v);

            spec[n++] = 's';
            spec[n] = 0;
            snprintf(piece, sizeof(piece), spec, p ? amiga_string(p) : "(null)");
            break;
        }
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A':
            spec[n++] = c;
            spec[n] = 0;
            snprintf(piece, sizeof(piece), spec, next_double(v));
            break;
        case 'n':
            wr32(next_word(v), (uint32_t)used);
            break;
        case '%':
            piece[0] = '%', piece[1] = 0;
            break;
        default:
            piece[0] = '%', piece[1] = c, piece[2] = 0;
            break;
        }
        for (char *p = piece; *p; ++p)
            PUT(*p);
    }
    if (size)
        out[used < size ? used : size - 1] = 0;
#undef PUT
    return used;
}

/* --- PowerUp's ports and messages, between PPC tasks ---------------------------------- */

#define PPCPORTTAG_NAME 0x80024000u
#define PPCPORTTAG_ERROR 0x80024001u
#define PPCMSGTAG_DATA 0x80025000u
#define PPCMSGTAG_DATALENGTH 0x80025001u
#define PPCMSGTAG_MSGID 0x80025002u
#define PPCMSGTAG_MSGTYPE 0x80025003u
#define PPCPORTERROR_OK 0
#define PPCPORTERROR_MEMORY 1
#define PPCPORTERROR_SIGNAL 2
#define PPCPORTERROR_PORTEXISTS 3
#define PPCPORTERROR_NOTFOUND 4

/* The ports' layout: include/amithlon_ppc.h (AMITHLON_PU_*). A port
 * belongs to a PPC task ("owner") or to a 68k task ("owner68k"). */
struct powerup_port {
    struct powerup_port *next;
    uint32_t address;
    struct task *owner;
    uint32_t owner68k;
    int signal, users;
};
static struct powerup_port *powerup_ports;

static struct powerup_port *pu_port(uint32_t address)
{
    for (struct powerup_port *p = powerup_ports; p; p = p->next)
        if (p->address == address)
            return p;
    return 0;
}

static struct powerup_port *pu_port_named(const char *name)
{
    if (!name)
        return 0;
    for (struct powerup_port *p = powerup_ports; p; p = p->next)
        if (!strcmp(amiga_string(p->address + AMITHLON_PU_PORT_NAME), name))
            return p;
    return 0;
}

/* The rest, with the lock held. */
static void pu_put(struct powerup_port *p, uint32_t message, uint32_t type)
{
    wr32(message + 32, type);
    list_add_tail(p->address, message);
    if (p->owner)
        signal_task(p->owner, 1u << p->signal);
    else if (p->owner68k)
        signal_68k(p->owner68k, 1u << p->signal);
}

/* For a PPC task t, or (t 0) the 68k task owner68k with its signal. */
static uint32_t pu_create_port(struct task *t, uint32_t owner68k, int signal, uint32_t tags)
{
    uint32_t name = tag_data(PPCPORTTAG_NAME, 0, tags), error = tag_data(PPCPORTTAG_ERROR, 0, tags);
    uint32_t code = PPCPORTERROR_OK, address = 0;
    struct powerup_port *p = 0;

    if (name && pu_port_named(amiga_string(name))) {
        code = PPCPORTERROR_PORTEXISTS;
    } else {
        int bit = t ? alloc_signal(t, -1) : signal;

        address = bit >= 0 ? pool_alloc(AMITHLON_PU_PORT_SIZE) : 0;
        p = address ? calloc(1, sizeof(*p)) : 0;
        if (bit < 0) {
            code = PPCPORTERROR_SIGNAL;
        } else if (!p) {
            if (address)
                pool_free(address);
            address = 0;
            if (t)
                t->allocated &= ~(1u << bit);
            code = PPCPORTERROR_MEMORY;
        } else {
            list_new(address);
            if (name)
                snprintf(amiga_string(address + AMITHLON_PU_PORT_NAME), 64, "%s", amiga_string(name));
            wr32(address + AMITHLON_PU_PORT_OWNER68K, t ? 0 : owner68k);
            wr32(address + AMITHLON_PU_PORT_SIGNAL, (uint32_t)bit);
            p->address = address;
            p->owner = t;
            p->owner68k = t ? 0 : owner68k;
            p->signal = bit;
            p->next = powerup_ports;
            powerup_ports = p;
        }
    }
    if (error)
        wr32(error, code);
    return address;
}

static uint32_t pu_delete_port(uint32_t address)
{
    for (struct powerup_port **p = &powerup_ports; *p; p = &(*p)->next)
        if ((*p)->address == address) {
            struct powerup_port *gone = *p;

            /* only ports obtained by others stay: messages still in it do not stop it
             * (ppclibemu so; msgtestPPC deletes its reply port with the reply unread) */
            if (gone->users)
                return 0;
            if (gone->owner)
                gone->owner->allocated &= ~(1u << gone->signal);
            *p = gone->next;
            pool_free(gone->address);
            free(gone);
            return 1;
        }
    return 0;
}

/* for the end of a run: the task's own port (PPCTASKTAG_MSGPORT), lock held */
uint32_t powerup_delete_port(uint32_t address)
{
    return pu_delete_port(address);
}

static uint32_t pu_obtain_port(uint32_t tags)
{
    struct powerup_port *p = pu_port_named(amiga_string(tag_data(PPCPORTTAG_NAME, 0, tags)));
    uint32_t error = tag_data(PPCPORTTAG_ERROR, 0, tags);

    if (p)
        p->users++;
    if (error)
        wr32(error, p ? PPCPORTERROR_OK : PPCPORTERROR_NOTFOUND);
    return p ? p->address : 0;
}

static uint32_t pu_release_port(uint32_t address)
{
    struct powerup_port *p = pu_port(address);

    if (!p || !p->users)
        return 0;
    p->users--;
    return 1;
}

static uint32_t pu_create_message(uint32_t reply_port)
{
    uint32_t m = pool_alloc(AMITHLON_PU_MSG_SIZE);

    if (m)
        wr32(m + 16, reply_port);
    return m;
}

static uint32_t pu_send(uint32_t port, uint32_t message, uint32_t data, uint32_t length, uint32_t id)
{
    struct powerup_port *p = pu_port(port);

    if (!p || !message)
        return 0;
    wr32(message + 20, data);
    wr32(message + 24, length);
    wr32(message + 28, id);
    pu_put(p, message, 0);
    return 1;
}

static uint32_t pu_reply(uint32_t message)
{
    struct powerup_port *p = message ? pu_port(rd32(message + 16)) : 0;

    if (!p)
        return 0;
    pu_put(p, message, 1);
    return 1;
}

static uint32_t pu_get_message(uint32_t port)
{
    return pu_port(port) ? list_rem_head(port) : 0;
}

static uint32_t pu_message_attr(uint32_t message, uint32_t attribute)
{
    switch (attribute) {
    case PPCMSGTAG_DATA: return rd32(message + 20);
    case PPCMSGTAG_DATALENGTH: return rd32(message + 24);
    case PPCMSGTAG_MSGID: return rd32(message + 28);
    case PPCMSGTAG_MSGTYPE: return rd32(message + 32);
    default: return 0;
    }
}

/* Port lists: up to 32 ports at 0 (0 where there is none), the received
 * signals at 124, the extended signals at 128. */
static uint32_t pu_create_port_list(uint32_t ports, uint32_t signals)
{
    uint32_t list = pool_alloc(4 * 33), i = 0;

    if (!list)
        return 0;
    for (uint32_t p = ports; p && rd32(p) && i < 31; p += 4)
        wr32(list + 4 * i++, rd32(p));
    wr32(list + 128, signals);
    return list;
}

static uint32_t pu_add_port_list(uint32_t list, uint32_t port)
{
    for (uint32_t i = 0; i < 31; ++i)
        if (!rd32(list + 4 * i)) {
            wr32(list + 4 * i, port);
            return 1;
        }
    return 0;
}

static void pu_rem_port_list(uint32_t list, uint32_t port)
{
    for (uint32_t i = 0; i < 31; ++i)
        if (rd32(list + 4 * i) == port)
            wr32(list + 4 * i, 0);
}

/* The first port of the list with a message, or 0; and the signals of
 * its ports for the owner to wait for. */
static uint32_t pu_port_list_ready(uint32_t list, uint32_t *mask)
{
    *mask = 0;
    for (uint32_t i = 0; i < 31; ++i) {
        uint32_t port = rd32(list + 4 * i);
        struct powerup_port *p = port ? pu_port(port) : 0;

        if (!p)
            continue;
        if (!list_empty(port))
            return port;
        *mask |= 1u << p->signal;
    }
    return 0;
}

static uint32_t pu_port_list_attr(uint32_t list, uint32_t attribute)
{
    return attribute == 0x80026001 ? rd32(list + 124) : rd32(list + 128);
}

static void pu_set_port_list_attr(uint32_t list, uint32_t attribute, uint32_t value)
{
    if (attribute == 0x80026000)
        wr32(list + 128, value);
}

/* --- 64-bit values -------------------------------------------------------------------------- */

static uint64_t pair(struct ppc_cpu *cpu, int r)
{
    return (uint64_t)cpu->gpr[r] << 32 | cpu->gpr[r + 1];
}

static uint32_t result64(struct ppc_cpu *cpu, uint64_t x)
{
    cpu->gpr[4] = (uint32_t)x;
    return (uint32_t)(x >> 32);
}

/* --- the functions ------------------------------------------------------------------------------ */

static uint32_t pools_create(uint32_t attributes)
{
    uint32_t pool;

    lock();
    pool = pool_alloc(16);
    unlock();
    if (pool)
        wr32(pool, attributes);
    return pool;
}

static uint32_t boopsi(struct task *t, uint32_t class_hook, uint32_t object, uint32_t message)
{
    static uint32_t utility;
    uint32_t regs[15] = {0};

    if (!class_hook)
        return 0;
    if (!utility) {
        uint32_t name;

        lock();
        name = pool_alloc(32);
        unlock();
        if (!name)
            return 0;
        memcpy(amiga + name, "utility.library", 16);
        regs[0] = 39;
        regs[9] = name;
        utility = function_68k(t, sysbase, -552, 0, regs);     /* OpenLibrary */
        if (!utility)
            return 0;
        memset(regs, 0, sizeof(regs));
    }
    regs[8] = class_hook;
    regs[10] = object;
    regs[9] = message;
    return function_68k(t, utility, -102, 0, regs);           /* CallHookPkt(hook a0, object a2, message a1) */
}

/* --- timer objects ------------------------------------------------------------------------
 * The tags (ppclib/time.h), as compiled into ppclibemu's tests/timerobj.elf and its library:
 * TAG_USER + 0x24000 + n. A CPU timer keeps time base values (16.67 MHz, as on a 66 MHz
 * bus); a 50 Hz timer signals its task every n ticks of 20 ms, or once with AUTOREMOVE. */

#define PPCTIMERTAG_ERROR        0x80024000u
#define PPCTIMERTAG_CPU          0x80024001u
#define PPCTIMERTAG_50HZ         0x80024002u
#define PPCTIMERTAG_SIGNALMASK   0x80024003u
#define PPCTIMERTAG_AUTOREMOVE   0x80024004u
#define PPCTIMERTAG_START        0x80024011u
#define PPCTIMERTAG_STOP         0x80024012u
#define PPCTIMERTAG_TICKSPERSEC  0x80024013u
#define PPCTIMERTAG_CURRENTTICKS 0x80024014u
#define PPCTIMERTAG_DIFFTICKS    0x80024015u
#define PPCTIMERTAG_DIFFMICRO    0x80024016u
#define PPCTIMERTAG_DIFFSECS     0x80024017u
#define PPCTIMERTAG_DIFFMINS     0x80024018u
#define PPCTIMERTAG_DIFFHOURS    0x80024019u
#define PPCTIMERTAG_DIFFDAYS     0x8002401au

struct pu_timer {
    struct pu_timer *next;
    uint32_t address;           /* what the program holds: a block of Amiga memory */
    uint64_t start, stop;       /* time base */
    int fifty;                  /* a 50 Hz timer */
    int autoremove, armed;
    uint64_t period_ns;
    uint32_t mask, taskppc;
    struct timespec due;        /* CLOCK_REALTIME, as wait_on_until has it */
};

static struct pu_timer *timers;         /* with the lock */
static pthread_cond_t timers_changed = PTHREAD_COND_INITIALIZER;
static int timer_thread_started;

static void timespec_add(struct timespec *t, uint64_t ns)
{
    ns += (uint64_t)t->tv_nsec;
    t->tv_sec += (time_t)(ns / 1000000000u);
    t->tv_nsec = (long)(ns % 1000000000u);
}

static int timespec_before(const struct timespec *a, const struct timespec *b)
{
    return a->tv_sec < b->tv_sec || (a->tv_sec == b->tv_sec && a->tv_nsec < b->tv_nsec);
}

/* The 50 Hz timers' thread: signals each task when its time comes. */
static void *pu_timer_thread(void *unused)
{
    (void)unused;
    lock();
    for (;;) {
        struct pu_timer *next = 0;
        struct timespec now;

        clock_gettime(CLOCK_REALTIME, &now);
        for (struct pu_timer *p = timers; p; p = p->next) {
            if (!p->armed)
                continue;
            if (!timespec_before(&now, &p->due)) {
                struct task *to = task_of_taskppc(p->taskppc);

                if (to && p->mask)
                    signal_task(to, p->mask);
                if (p->autoremove || !to)
                    p->armed = 0;
                else
                    while (!timespec_before(&now, &p->due))
                        timespec_add(&p->due, p->period_ns);
            }
            if (p->armed && (!next || timespec_before(&p->due, &next->due)))
                next = p;
        }
        if (next)
            wait_on_until(&timers_changed, &next->due);
        else
            wait_on(&timers_changed);
    }
    return 0;
}

static struct pu_timer *pu_timer_of(uint32_t address)
{
    for (struct pu_timer *p = timers; p; p = p->next)
        if (p->address == address)
            return p;
    return 0;
}

/* With the lock. */
static void pu_timer_arm(struct pu_timer *p)
{
    clock_gettime(CLOCK_REALTIME, &p->due);
    timespec_add(&p->due, p->period_ns);
    p->armed = 1;
    if (!timer_thread_started) {
        pthread_t thread;

        timer_thread_started = pthread_create(&thread, 0, pu_timer_thread, 0) == 0;
        if (timer_thread_started)
            pthread_detach(thread);
    }
    pthread_cond_broadcast(&timers_changed);
}

static uint32_t pu_timer_create(struct ppc_cpu *cpu, struct task *t, uint32_t tags)
{
    uint32_t error = tag_data(PPCTIMERTAG_ERROR, 0, tags), fifty = tag_find(PPCTIMERTAG_50HZ, tags);
    struct pu_timer *p;

    if (error)
        wr32(error, 0);
    if (!fifty && !tag_data(PPCTIMERTAG_CPU, 0, tags))
        return 0;
    p = calloc(1, sizeof(*p));
    if (!p || !(p->address = alloc_vec(t, 16, MEMF_PUBLIC | MEMF_CLEAR, 8, 0))) {
        free(p);
        if (error)
            wr32(error, 1);     /* PPCERR_MEMORY? the only failure there is */
        return 0;
    }
    p->start = p->stop = ppc_time_base(cpu);
    lock();
    p->next = timers;
    timers = p;
    if (fifty) {
        p->fifty = 1;
        p->period_ns = (uint64_t)rd32(fifty + 4) * 20000000u;
        p->mask = tag_data(PPCTIMERTAG_SIGNALMASK, 0, tags);
        p->autoremove = tag_data(PPCTIMERTAG_AUTOREMOVE, 0, tags) != 0;
        p->taskppc = t->taskppc;
        pu_timer_arm(p);   /* as ppclibemu: it runs from now; START starts it again */
    }
    unlock();
    return p->address;
}

static void pu_timer_delete(struct task *t, uint32_t address)
{
    struct pu_timer **link, *p = 0;

    lock();
    for (link = &timers; *link; link = &(*link)->next)
        if ((*link)->address == address) {
            p = *link;
            *link = p->next;
            break;
        }
    unlock();
    if (p) {
        free_vec(t, p->address);
        free(p);
    }
}

static void pu_timer_set(struct ppc_cpu *cpu, uint32_t address, uint32_t tag)
{
    struct pu_timer *p;
    uint64_t now = ppc_time_base(cpu);

    lock();
    p = pu_timer_of(address);
    if (p && tag == PPCTIMERTAG_START) {
        p->start = now;
        if (p->fifty)
            pu_timer_arm(p);
    } else if (p && tag == PPCTIMERTAG_STOP) {
        p->stop = now;
        if (p->fifty) {
            p->armed = 0;
            pthread_cond_broadcast(&timers_changed);
        }
    }
    unlock();
}

static void pu_timer_get(struct ppc_cpu *cpu, uint32_t address, uint32_t tag, uint32_t out)
{
    struct pu_timer *p;
    uint64_t value = 0, diff, hz = cpu->tb_hz;

    lock();
    p = pu_timer_of(address);
    diff = p && p->stop > p->start ? p->stop - p->start : 0;
    switch (tag) {
    case PPCTIMERTAG_TICKSPERSEC: value = hz; break;
    case PPCTIMERTAG_START: value = p ? p->start : 0; break;
    case PPCTIMERTAG_STOP: value = p ? p->stop : 0; break;
    case PPCTIMERTAG_CURRENTTICKS: value = ppc_time_base(cpu); break;
    case PPCTIMERTAG_DIFFTICKS: value = diff; break;
    case PPCTIMERTAG_DIFFMICRO: value = (uint64_t)((unsigned __int128)diff * 1000000u / hz); break;
    case PPCTIMERTAG_DIFFSECS: value = diff / hz; break;
    case PPCTIMERTAG_DIFFMINS: value = diff / hz / 60; break;
    case PPCTIMERTAG_DIFFHOURS: value = diff / hz / 3600; break;
    case PPCTIMERTAG_DIFFDAYS: value = diff / hz / 86400; break;
    default:
        unlock();
        say("PPCGetTimerObject: a tag not known, 0x%08x\n", tag);
        return;
    }
    unlock();
    wr32(out, (uint32_t)(value >> 32));
    wr32(out + 4, (uint32_t)value);
}

static uint32_t powerup_function(struct ppc_cpu *cpu, struct task *t, uint32_t number)
{
    switch (number) {
    case POWERUP_PPCAllocMem:
    case POWERUP_PPCAllocVec:
        return alloc_vec(t, R(3), R(4), 32, 0);
    case POWERUP_PPCFreeMem:
    case POWERUP_PPCFreeVec:
        free_vec(t, R(3));
        return 0;
    case POWERUP_PPCCreatePool:
        return pools_create(R(3));
    case POWERUP_PPCDeletePool:
        if (R(3)) {
            free_all(t, 0, R(3));
            lock();
            pool_free(R(3));
            unlock();
        }
        return 0;
    case POWERUP_PPCAllocPooled:
    case POWERUP_PPCAllocVecPooled:
        return R(3) ? alloc_vec(t, R(4), rd32(R(3)), 8, R(3)) : 0;
    case POWERUP_PPCFreePooled:
    case POWERUP_PPCFreeVecPooled:
        free_vec(t, R(4));
        return 0;

    case POWERUP_PPCOutput:
        return dos(t, DOS_OUTPUT, 0, 0, 0);
    case POWERUP_PPCInput:
        return dos(t, DOS_INPUT, 0, 0, 0);
    case POWERUP_PPCOpen:
        return dos(t, DOS_OPEN, R(3), R(4), 0);
    case POWERUP_PPCClose:
        return dos(t, DOS_CLOSE, R(3), 0, 0);
    case POWERUP_PPCRead:
        return dos(t, DOS_READ, R(3), R(4), R(5));
    case POWERUP_PPCWrite:
        return dos(t, DOS_WRITE, R(3), R(4), R(5));
    case POWERUP_PPCSeek:
        return dos(t, DOS_SEEK, R(3), R(4), R(5));

    case POWERUP_PPCCallOS:
    case POWERUP_PPCCallM68k: {
        /* struct Caos: the LVO or function, cache modes, d0-d7 at 28, a0-a5 at 60, a6 at 84 */
        uint32_t caos = R(3), regs[15], result;

        for (uint32_t i = 0; i < 15; ++i)
            regs[i] = rd32(caos + 28 + 4 * i);
        if (number == POWERUP_PPCCallOS)
            result = function_68k(t, regs[14], (int32_t)rd32(caos), 0, regs);
        else
            result = function_68k(t, regs[14], 0, rd32(caos), regs);
        for (uint32_t i = 0; i < 15; ++i)
            wr32(caos + 28 + 4 * i, regs[i]);
        return result;
    }

    case POWERUP_PPCSignal: {
        struct task *to;

        lock();
        to = task_of_taskppc(R(3));
        if (to)
            signal_task(to, R(4));
        unlock();
        if (!to)
            signal_68k(R(3), R(4));
        return 0;
    }
    case POWERUP_PPCWait: {
        uint32_t got;

        lock();
        got = wait_signals(t, R(3), 0);
        unlock();
        return got;
    }
    case POWERUP_PPCFindTask: {
        struct task *found;
        uint32_t result;

        if (!R(3))
            return t->taskppc;
        lock();
        found = task_by_name(amiga_string(R(3)));
        result = found ? found->taskppc : 0;
        unlock();
        return result;
    }
    case POWERUP_PPCAllocSignal: {
        int n;

        lock();
        n = alloc_signal(t, (int32_t)R(3));
        unlock();
        return (uint32_t)n;
    }
    case POWERUP_PPCFreeSignal:
        lock();
        if ((int32_t)R(3) >= 16 && R(3) < 32)
            t->allocated &= ~(1u << R(3));
        unlock();
        return 0;
    case POWERUP_PPCSetSignal: {
        uint32_t old;

        lock();
        old = t->signals;
        t->signals = (old & ~R(4)) | (R(3) & R(4));
        unlock();
        return old;
    }
    case POWERUP_PPCCreateTask:
        /* PPCCreateTask(object, pc, tags): with a pc, a thread of this task's object
         * there, with its r13 (ppclibemu has it so; vbcc 0.7's threadtest uses it) */
        if (R(4)) {
            uint32_t block, result;

            lock();
            block = pool_alloc(12);
            unlock();
            if (!block)
                return 0;
            wr32(block, 0x54485244u);
            wr32(block + 4, R(4));
            wr32(block + 8, R(13));
            result = ppc_library_68k(t, -84, R(3), R(5), block);
            lock();
            pool_free(block);
            unlock();
            return result;
        }
        return ppc_library_68k(t, -84, R(3), R(5), 0);
    case POWERUP_PPCDeleteTask:
        if (!R(3) || R(3) == t->taskppc)
            task_exit_self();
        return ppc_library_68k(t, -90, R(3), 0, 0);
    case POWERUP_PPCFinishTask:
        /* as if the task's code returned R(3): the trampoline's blr goes to the end */
        cpu->lr = t->independent ? stubs + 8 : stubs;
        return R(3);
    case POWERUP_PPCGetTaskAttr:
        switch (R(3)) {
        /* vbcc's PowerUp startup (V3.30, Glare) checks its stack with
         * PPCTASKTAG_STACKSIZE and quits with 20 when it gets 0 */
        case 0x80021004: case 0x8002000d: return t->stack_size;   /* PPCTASKINFOTAG_, PPCTASKTAG_STACKSIZE */
        case 0x80021002: case 0x80020003: return (uint32_t)t->priority;
        case 0x80021006: return t->taskppc;        /* PPCTASKINFOTAG_TASK */
        case 0x80021009: return t->allocated;
        case 0x8002100b: return t->signals;
        /* the startup message, data, length, ID: vbcc's PowerUp startup
         * asks with the PPCTASKTAG_ numbers (0x80020015-18); the
         * PPCTASKINFOTAG_ ones are 0x80021014-17 */
        case 0x80020015: case 0x80021014: return t->startup[0];
        case 0x80020016: case 0x80021015: return t->startup[1];
        case 0x80020017: case 0x80021016: return t->startup[2];
        case 0x80020018: case 0x80021017: return t->startup[3];
        case 0x80020014: case 0x80021013:   /* PPCTASKTAG_MSGPORT, PPCTASKINFOTAG_MSGPORT */
            lock();
            if (t->want_port && !t->msgport)
                t->msgport = pu_create_port(t, 0, -1, 0);
            unlock();
            return t->msgport;
        default: return 0;
        }
    case POWERUP_PPCSetTaskAttr:
        if (R(3) == 0x80021002) {
            lock();
            t->priority = (int8_t)R(4);
            unlock();
        }
        return 0;
    case POWERUP_PPCGetAttr:
        switch (R(3)) {
        case 0x8001f001: return 9;                 /* PPCINFOTAG_CPU: CPU_604E */
        case 0x8001f002: return 1;                 /* CPUCOUNT */
        case 0x8001f003: return cpu_mhz * 1000000u;
        case 0x8001f004: return 0x0202;            /* CPUREV */
        case 0x8001f009: return 66666666;          /* CPUBUSCLOCK */
        default: return 0;
        }
    case POWERUP_PPCCreateTimerObject:
        return pu_timer_create(cpu, t, R(3));
    case POWERUP_PPCDeleteTimerObject:
        pu_timer_delete(t, R(3));
        return 0;
    case POWERUP_PPCSetTimerObject:
        pu_timer_set(cpu, R(3), R(4));
        return 0;
    case POWERUP_PPCGetTimerObject:
        pu_timer_get(cpu, R(3), R(4), R(5));
        return 0;

    case POWERUP_PPCVersion:
        return 46;
    case POWERUP_PPCRevision:
        return 39;

    case POWERUP_PPCCacheFlush:
    case POWERUP_PPCCacheFlushAll:
    case POWERUP_PPCCacheInvalid:
    case POWERUP_PPCCacheClearE:
    case POWERUP_PPCCacheInvalidE:
    case POWERUP_PPCCacheTrashE:
        ppc_jit_flush();    /* one memory: only the JIT's code to forget */
        return 0;

    case POWERUP_PPCCreatePort: {
        uint32_t r;

        lock();
        r = pu_create_port(t, 0, -1, R(3));
        unlock();
        return r;
    }
#define LOCKED(expression)          \
    do {                            \
        uint32_t r_;                \
        lock();                     \
        r_ = (expression);          \
        unlock();                   \
        return r_;                  \
    } while (0)
    case POWERUP_PPCDeletePort: LOCKED(pu_delete_port(R(3)));
    case POWERUP_PPCObtainPort: LOCKED(pu_obtain_port(R(3)));
    case POWERUP_PPCReleasePort: LOCKED(pu_release_port(R(3)));
    case POWERUP_PPCCreateMessage: LOCKED(pu_create_message(R(3)));
    case POWERUP_PPCDeleteMessage:
        lock();
        if (R(3))
            pool_free(R(3));
        unlock();
        return 0;
    case POWERUP_PPCSendMessage: LOCKED(pu_send(R(3), R(4), R(5), R(6), R(7)));
    case POWERUP_PPCReplyMessage: LOCKED(pu_reply(R(3)));
    case POWERUP_PPCGetMessage: LOCKED(pu_get_message(R(3)));
    case POWERUP_PPCWaitPort: {
        struct powerup_port *p;

        lock();
        p = pu_port(R(3));
        while (p && list_empty(R(3)))
            wait_signals(t, 1u << p->signal, 0);
        unlock();
        return p ? rd32(R(3)) : 0;
    }
    case POWERUP_PPCGetMessageAttr: LOCKED(pu_message_attr(R(3), R(4)));
    case POWERUP_PPCCreatePortList: LOCKED(pu_create_port_list(R(3), R(4)));
    case POWERUP_PPCDeletePortList:
        lock();
        if (R(3))
            pool_free(R(3));
        unlock();
        return 0;
    case POWERUP_PPCAddPortList: LOCKED(pu_add_port_list(R(3), R(4)));
    case POWERUP_PPCRemPortList:
        lock();
        pu_rem_port_list(R(3), R(4));
        unlock();
        return 0;
    case POWERUP_PPCWaitPortList: {
        uint32_t mask, got, port;

        lock();
        for (;;) {
            port = pu_port_list_ready(R(3), &mask);
            if (port)
                break;
            got = wait_signals(t, mask | rd32(R(3) + 128), 0);
            if (got & rd32(R(3) + 128)) {
                wr32(R(3) + 124, got & rd32(R(3) + 128));
                break;
            }
        }
        unlock();
        return port;
    }
    case POWERUP_PPCGetPortListAttr: LOCKED(pu_port_list_attr(R(3), R(4)));
    case POWERUP_PPCSetPortListAttr:
        lock();
        pu_set_port_list_attr(R(3), R(4), R(5));
        unlock();
        return 0;
#undef LOCKED

    case POWERUP_PPCInsert:
    case POWERUP_PPCInsertSync:
        lock();
        list_insert(R(3), R(4), R(5));
        unlock();
        return 0;
    case POWERUP_PPCAddHead:
    case POWERUP_PPCAddHeadSync:
        lock();
        list_add_head(R(3), R(4));
        unlock();
        return 0;
    case POWERUP_PPCAddTail:
    case POWERUP_PPCAddTailSync:
        lock();
        list_add_tail(R(3), R(4));
        unlock();
        return 0;
    case POWERUP_PPCRemove:
    case POWERUP_PPCRemoveSync:
        lock();
        list_remove(R(3));
        unlock();
        return 0;
    case POWERUP_PPCRemHead:
    case POWERUP_PPCRemHeadSync: {
        uint32_t n;

        lock();
        n = list_rem_head(R(3));
        unlock();
        return n;
    }
    case POWERUP_PPCRemTail:
    case POWERUP_PPCRemTailSync: {
        uint32_t n;

        lock();
        n = list_rem_tail(R(3));
        unlock();
        return n;
    }
    case POWERUP_PPCEnqueue:
    case POWERUP_PPCEnqueueSync:
        lock();
        list_enqueue(R(3), R(4));
        unlock();
        return 0;
    case POWERUP_PPCFindName:
    case POWERUP_PPCFindNameSync:
        return list_find_name(R(3), amiga_string(R(4)));
    case POWERUP_PPCNewList:
        list_new(R(3));
        return 0;

    case POWERUP_PPCNextTagItem: {
        uint32_t list = rd32(R(3)), ti = tag_next(&list);

        wr32(R(3), list);
        return ti;
    }
    case POWERUP_PPCFindTagItem:
        return tag_find(R(3), R(4));
    case POWERUP_PPCGetTagData:
        return tag_data(R(3), R(4), R(5));

    case POWERUP_PPCObtainSemaphore:
    case POWERUP_PPCObtainSemaphoreShared:
        lock();
        semaphore_obtain(t, R(3), number == POWERUP_PPCObtainSemaphoreShared, 0, 0);
        unlock();
        return 0;
    case POWERUP_PPCAttemptSemaphore:
    case POWERUP_PPCAttemptSemaphoreShared: {
        int got;

        lock();
        got = semaphore_obtain(t, R(3), number == POWERUP_PPCAttemptSemaphoreShared, 1, 0);
        unlock();
        return got ? 0xffffffffu : 0;
    }
    case POWERUP_PPCReleaseSemaphore:
        lock();
        semaphore_release(t, R(3));
        unlock();
        return 0;
    case POWERUP_PPCCreateSemaphore: {
        uint32_t s;

        lock();
        s = pool_alloc(64);
        if (s)
            semaphore_init(s);
        unlock();
        return s;
    }
    case POWERUP_PPCDeleteSemaphore:
        lock();
        pool_free(R(3));
        unlock();
        return 0;
    case POWERUP_PPCObtainSemaphoreByName:
    case POWERUP_PPCAttemptSemaphoreByName: {
        uint32_t s;
        int got = 0;

        lock();
        s = semaphore_find(amiga_string(R(3)));
        if (s)
            got = semaphore_obtain(t, s, 0, number == POWERUP_PPCAttemptSemaphoreByName, 0);
        unlock();
        return got ? s : 0;
    }

    case POWERUP_PPCRawDoFmt: {
        struct sink s = {.t = t, .proc = R(5), .data = R(6)};

        return raw_do_fmt(&s, R(3), R(4));
    }
    case POWERUP_PPCprintf:
    case POWERUP_PPCvprintf:
    case POWERUP_PPCfprintf:
    case POWERUP_PPCvfprintf:
    case POWERUP_PPCkprintf:
    case POWERUP_PPCvkprintf:
    case POWERUP_PPCsprintf:
    case POWERUP_PPCvsprintf: {
        static __thread char text[4096];
        struct varargs v;
        int to_file = number == POWERUP_PPCfprintf || number == POWERUP_PPCvfprintf;
        int to_buffer = number == POWERUP_PPCsprintf || number == POWERUP_PPCvsprintf;
        int listed = number == POWERUP_PPCvprintf || number == POWERUP_PPCvfprintf ||
                     number == POWERUP_PPCvkprintf || number == POWERUP_PPCvsprintf;
        unsigned int fixed = to_file || to_buffer ? 2 : 1;
        uint32_t format = R(3 + fixed - 1);
        size_t length;

        if (listed)
            varargs_of_list(&v, cpu, R(3 + fixed));
        else
            varargs_of_call(&v, cpu, fixed);
        length = c_format(text, sizeof(text), format, &v);
        if (length >= sizeof(text))
            length = sizeof(text) - 1;
        if (to_buffer) {
            memcpy(amiga + R(3), text, length + 1);
            return (uint32_t)length;
        }
        if (number == POWERUP_PPCkprintf || number == POWERUP_PPCvkprintf) {
            fprintf(stderr, "%s", text);
            return (uint32_t)length;
        }
        write_text(t, to_file ? R(3) : dos(t, DOS_OUTPUT, 0, 0, 0), text, length);
        return (uint32_t)length;
    }

    case POWERUP_PPCReadByte: return rd8(R(3));
    case POWERUP_PPCReadWord: return rd16(R(3));
    case POWERUP_PPCReadLong: return rd32(R(3));
    case POWERUP_PPCWriteByte: wr8(R(3), (uint8_t)R(4)); return 0;
    case POWERUP_PPCWriteWord: wr16(R(3), (uint16_t)R(4)); return 0;
    case POWERUP_PPCWriteLong: wr32(R(3), R(4)); return 0;

    /* BOOPSI: the class's dispatcher hook (OCLASS(object) is at object - 4; cl_Super at 24) */
    case POWERUP_PPCDoMethodA:
        return R(3) ? boopsi(t, rd32(R(3) - 4), R(3), R(4)) : 0;
    case POWERUP_PPCCoerceMethodA:
        return boopsi(t, R(3), R(4), R(5));
    case POWERUP_PPCDoSuperMethodA:
        return R(3) ? boopsi(t, rd32(R(3) + 24), R(4), R(5)) : 0;

    case POWERUP_PPCAdd64: return result64(cpu, pair(cpu, 3) + pair(cpu, 5));
    case POWERUP_PPCSub64: return result64(cpu, pair(cpu, 3) - pair(cpu, 5));
    case POWERUP_PPCNeg64: return result64(cpu, -pair(cpu, 3));
    case POWERUP_PPCCmp64: {
        int64_t a = (int64_t)pair(cpu, 3), b = (int64_t)pair(cpu, 5);

        return a < b ? 0xffffffffu : a > b;
    }
    case POWERUP_PPCMulu64: return result64(cpu, pair(cpu, 3) * pair(cpu, 5));
    case POWERUP_PPCMuls64: return result64(cpu, (uint64_t)((int64_t)pair(cpu, 3) * (int64_t)pair(cpu, 5)));
    case POWERUP_PPCDivu64: return result64(cpu, pair(cpu, 5) ? pair(cpu, 3) / pair(cpu, 5) : 0);
    case POWERUP_PPCDivs64: {
        int64_t a = (int64_t)pair(cpu, 3), b = (int64_t)pair(cpu, 5);

        return result64(cpu, b && !(b == -1 && a == INT64_MIN) ? (uint64_t)(a / b) : 0);
    }
    case POWERUP_PPCModu64: return result64(cpu, pair(cpu, 5) ? pair(cpu, 3) % pair(cpu, 5) : 0);
    case POWERUP_PPCMods64: {
        int64_t a = (int64_t)pair(cpu, 3), b = (int64_t)pair(cpu, 5);

        return result64(cpu, b && !(b == -1 && a == INT64_MIN) ? (uint64_t)(a % b) : 0);
    }
    case POWERUP_PPCDivRem64: {     /* (a, b, remainder *) */
        int64_t a = (int64_t)pair(cpu, 3), b = (int64_t)pair(cpu, 5);
        int ok = b && !(b == -1 && a == INT64_MIN);

        if (R(7)) {
            wr32(R(7), ok ? (uint32_t)((uint64_t)(a % b) >> 32) : 0);
            wr32(R(7) + 4, ok ? (uint32_t)(uint64_t)(a % b) : 0);
        }
        return result64(cpu, ok ? (uint64_t)(a / b) : 0);
    }
    case POWERUP_PPCAnd64: return result64(cpu, pair(cpu, 3) & pair(cpu, 5));
    case POWERUP_PPCOr64: return result64(cpu, pair(cpu, 3) | pair(cpu, 5));
    case POWERUP_PPCXor64: return result64(cpu, pair(cpu, 3) ^ pair(cpu, 5));
    case POWERUP_PPCLsl64:
    case POWERUP_PPCAsl64: return result64(cpu, R(5) > 63 ? 0 : pair(cpu, 3) << R(5));
    case POWERUP_PPCLsr64: return result64(cpu, R(5) > 63 ? 0 : pair(cpu, 3) >> R(5));
    case POWERUP_PPCAsr64: {
        int64_t a = (int64_t)pair(cpu, 3);

        return result64(cpu, (uint64_t)(R(5) > 63 ? a >> 63 : a >> R(5)));
    }

    case POWERUP_PPCLoadObject:
        return ppc_library_68k(t, -30, R(3), 0, 0);
    case POWERUP_PPCUnLoadObject:
        return ppc_library_68k(t, -36, R(3), 0, 0);
    case POWERUP_PPCLoadObjectTagList:
        return ppc_library_68k(t, -408, R(3), 0, 0);
    case POWERUP_PPCOpenLibrary:
        return ppc_library_68k(t, -438, R(3), R(4), 0);
    case POWERUP_PPCCloseLibrary:
        return ppc_library_68k(t, -444, R(3), 0, 0);
    case POWERUP_PPCGetLibSymbol:
        return ppc_library_68k(t, -450, R(3), R(4), 0);
    case POWERUP_PPCGetObjectAttrs:
        return ppc_library_68k(t, -198, R(3), R(4), R(5));

    case POWERUP_strcmp: {
        const char *a = amiga_string(R(3)), *b = amiga_string(R(4));

        return (uint32_t)(a && b ? strcmp(a, b) : 0);
    }
    case POWERUP_strcpy:
        strcpy(amiga_string(R(3)), amiga_string(R(4)));
        return R(3);
    case POWERUP_strlen:
        return (uint32_t)strlen(amiga_string(R(3)));

    default:
        say("task %u: the PowerUp function %s is not there (from 0x%08x)\n", t->id,
            number < POWERUP_COUNT ? names[number] : "?", cpu->lr);
        return 0;
    }
}

int powerup_call(struct ppc_cpu *cpu, uint32_t number)
{
    struct task *t = cpu->user;

    if (number >= POWERUP_COUNT) {
        say("task %u: an unknown PowerUp function, called from 0x%08x\n", t->id, cpu->lr);
        cpu->gpr[3] = 0;
        return 0;
    }
    cpu->gpr[3] = powerup_function(cpu, t, number);
    return 0;
}

/* --- the 68k side of ppc.library's ports: AMITHLON_PPC_KERNEL, with the lock held ---------- */

/* PPCGetTaskAttrs(PPCTASKINFOTAG_MSGPORT) of the 68k: the port of the task
 * whose 68k process is "mirror"; 0 while it does not run yet. Lock held. */
static uint32_t pu_task_port(uint32_t mirror)
{
    struct task *u = task_of_mirror(mirror);

    if (!u || !u->want_port)
        return 0;
    if (!u->msgport)
        u->msgport = pu_create_port(u, 0, -1, 0);
    return u->msgport;
}

void powerup_from_68k(uint32_t request)
{
#define ARG(n) rd32(request + offsetof(struct amithlon_ppc_kernel, args) + 4 * (n))
    uint32_t function = rd32(request + offsetof(struct amithlon_ppc_kernel, function));
    uint32_t task = rd32(request + offsetof(struct amithlon_ppc_kernel, task));
    uint32_t result = 0, result2 = 0;

    switch (function) {
    case AMITHLON_KERNEL_CREATETASKPPC: result = warpos_create_task(ARG(0), 0); break;
    case AMITHLON_KERNEL_TASKPORT: result = pu_task_port(ARG(0)); break;
    case AMITHLON_KERNEL_EXCEPTION: result = (uint32_t)exception_message(task, ARG(0)); break;
    case POWERUP_PPCCreatePort: result = pu_create_port(0, task, (int)ARG(1), ARG(0)); break;
    case POWERUP_PPCDeletePort: result = pu_delete_port(ARG(0)); break;
    case POWERUP_PPCObtainPort: result = pu_obtain_port(ARG(0)); break;
    case POWERUP_PPCReleasePort: result = pu_release_port(ARG(0)); break;
    case POWERUP_PPCCreateMessage: result = pu_create_message(ARG(0)); break;
    case POWERUP_PPCDeleteMessage:
        if (ARG(0))
            pool_free(ARG(0));
        break;
    case POWERUP_PPCSendMessage: result = pu_send(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4)); break;
    case POWERUP_PPCReplyMessage: result = pu_reply(ARG(0)); break;
    case POWERUP_PPCGetMessage: result = pu_get_message(ARG(0)); break;
    case POWERUP_PPCGetMessageAttr: result = pu_message_attr(ARG(0), ARG(1)); break;
    case POWERUP_PPCCreatePortList: result = pu_create_port_list(ARG(0), ARG(1)); break;
    case POWERUP_PPCDeletePortList:
        if (ARG(0))
            pool_free(ARG(0));
        break;
    case POWERUP_PPCAddPortList: result = pu_add_port_list(ARG(0), ARG(1)); break;
    case POWERUP_PPCRemPortList: pu_rem_port_list(ARG(0), ARG(1)); break;
    case POWERUP_PPCWaitPortList: result = pu_port_list_ready(ARG(0), &result2); break;
    case POWERUP_PPCGetPortListAttr: result = pu_port_list_attr(ARG(0), ARG(1)); break;
    case POWERUP_PPCSetPortListAttr: pu_set_port_list_attr(ARG(0), ARG(1), ARG(2)); break;
    default:
        say("68k kernel call %u is not one of the ports'\n", function);
        break;
    }
#undef ARG
    wr32(request + offsetof(struct amithlon_ppc_kernel, result), result);
    wr32(request + offsetof(struct amithlon_ppc_kernel, result2), result2);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    wr32(request + offsetof(struct amithlon_ppc_kernel, done), 1);
    signal_68k(task, rd32(request + offsetof(struct amithlon_ppc_kernel, mask)));
}
