/* SPDX-License-Identifier: MIT */
/* The PPC side of powerpc.library (WarpOS V15 and Sonnet's additions):
 * the functions that PPC code calls through the library's jump table,
 * LVO -300 and below, base in r3, arguments from r4, result in r3. Each
 * slot's code is a native call with its number, and lands here.
 *
 * Written from the autodocs and headers of the WarpUp SDK, as collected in
 * work/docs/PPC_API_RESEARCH.md; not derived from WarpOS or Sonnet code.
 * Lists, tags and times work on Amiga memory as exec does; tasks,
 * signals, semaphores and ports have their state here, and only what
 * programs read of them is also kept in their Amiga structures.
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../../include/amithlon_ppc.h"
#include "ppc_daemon.h"
#include "ppc_kernel.h"

#define R(n) (cpu->gpr[n])

/* exec */
#define NT_MESSAGE 5
#define NT_FREEMSG 6
#define NT_REPLYMSG 7
#define NT_MSGPORT 4
#define NT_SEMAPHORE 15
#define NT_PPCTASK 100
#define LVO_ALLOCVEC (-684)
#define LVO_PUTMSG (-366)
#define LVO_REPLYMSG (-378)
#define MEMF_CLEAR 0x10000u
#define MEMF_PUBLIC 1u

#define CPUF_604E (1u << 16)
#define PVR_604E 0x00090202u

/* --- lists, as exec has them ------------------------------------------------------- */

void list_new(uint32_t l)
{
    wr32(l, l + 4);
    wr32(l + 4, 0);
    wr32(l + 8, l);
}

void list_add_head(uint32_t l, uint32_t n)
{
    uint32_t head = rd32(l);

    wr32(n, head);
    wr32(n + 4, l);
    wr32(head + 4, n);
    wr32(l, n);
}

void list_add_tail(uint32_t l, uint32_t n)
{
    uint32_t last = rd32(l + 8);

    wr32(n, l + 4);
    wr32(n + 4, last);
    wr32(last, n);
    wr32(l + 8, n);
}

void list_remove(uint32_t n)
{
    uint32_t succ = rd32(n), pred = rd32(n + 4);

    wr32(pred, succ);
    wr32(succ + 4, pred);
}

uint32_t list_rem_head(uint32_t l)
{
    uint32_t n = rd32(l);

    if (!rd32(n))
        return 0;
    list_remove(n);
    return n;
}

uint32_t list_rem_tail(uint32_t l)
{
    uint32_t n = rd32(l + 8);

    if (!rd32(n + 4))
        return 0;
    list_remove(n);
    return n;
}

void list_insert(uint32_t l, uint32_t n, uint32_t pred)
{
    if (!pred) {
        list_add_head(l, n);
    } else if (!rd32(pred)) {
        list_add_tail(l, n);
    } else {
        uint32_t succ = rd32(pred);

        wr32(n, succ);
        wr32(n + 4, pred);
        wr32(succ + 4, n);
        wr32(pred, n);
    }
}

void list_enqueue(uint32_t l, uint32_t n)
{
    int8_t pri = (int8_t)rd8(n + 9);
    uint32_t at;

    for (at = rd32(l); rd32(at); at = rd32(at))
        if ((int8_t)rd8(at + 9) < pri)
            break;
    /* before "at" */
    list_insert(l, n, rd32(at + 4) == l ? 0 : rd32(at + 4));
}

uint32_t list_find_name(uint32_t start, const char *name)
{
    for (uint32_t n = rd32(start); n && rd32(n); n = rd32(n)) {
        const char *own = amiga_string(rd32(n + 10));

        if (own && name && !strcmp(own, name))
            return n;
    }
    return 0;
}

int list_empty(uint32_t l)
{
    return rd32(rd32(l)) == 0;
}

/* --- tags --------------------------------------------------------------------------- */

#define TAG_DONE 0
#define TAG_IGNORE 1
#define TAG_MORE 2
#define TAG_SKIP 3

uint32_t tag_next(uint32_t *list)
{
    uint32_t ti = *list;

    while (ti) {
        uint32_t tag = rd32(ti);

        switch (tag) {
        case TAG_DONE:
            *list = 0;
            return 0;
        case TAG_IGNORE:
            ti += 8;
            break;
        case TAG_MORE:
            ti = rd32(ti + 4);
            break;
        case TAG_SKIP:
            ti += 8 * (1 + rd32(ti + 4));
            break;
        default:
            *list = ti + 8;
            return ti;
        }
    }
    *list = 0;
    return 0;
}

uint32_t tag_find(uint32_t tag, uint32_t list)
{
    for (uint32_t ti; (ti = tag_next(&list));)
        if (rd32(ti) == tag)
            return ti;
    return 0;
}

uint32_t tag_data(uint32_t tag, uint32_t fallback, uint32_t list)
{
    uint32_t ti = tag_find(tag, list);

    return ti ? rd32(ti + 4) : fallback;
}

/* --- RawDoFmt ------------------------------------------------------------------------ */


void sink_put(struct sink *s, char c)
{
    if (s->text) {
        if (s->used + 1 < s->size)
            s->text[s->used++] = c;
        s->text[s->used] = 0;
    } else if (s->proc) {
        call_ppc(s->t, s->proc, (uint8_t)c, s->data, 0, 0);
    } else if (s->data) {
        wr8(s->data++, (uint8_t)c);
    }
}

/* exec's RawDoFmt: %[flags][width][.limit][l]{d,u,x,X,c,s,b}; numbers are
 * words unless 'l'. Returns the address after the data used. */
uint32_t raw_do_fmt(struct sink *s, uint32_t format, uint32_t data)
{
    for (uint32_t f = format; f && rd8(f); ++f) {
        char c = (char)rd8(f), buffer[64], *text = buffer;
        int left = 0, zero = 0, is_long = 0;
        unsigned int width = 0, limit = ~0u;
        size_t length;

        if (c != '%') {
            sink_put(s, c);
            continue;
        }
        c = (char)rd8(++f);
        if (c == '-')
            left = 1, c = (char)rd8(++f);
        if (c == '0')
            zero = 1, c = (char)rd8(++f);
        while (c >= '0' && c <= '9')
            width = width * 10 + (unsigned int)(c - '0'), c = (char)rd8(++f);
        if (c == '.') {
            limit = 0;
            c = (char)rd8(++f);
            while (c >= '0' && c <= '9')
                limit = limit * 10 + (unsigned int)(c - '0'), c = (char)rd8(++f);
        }
        if (c == 'l')
            is_long = 1, c = (char)rd8(++f);
        switch (c) {
        case 'd':
        case 'D':
        case 'u':
        case 'U':
        case 'x':
        case 'X':
        case 'c': {
            uint32_t v;

            if (is_long || c == 'D' || c == 'U') {
                v = rd32(data);
                data += 4;
            } else {
                v = rd16(data);
                data += 2;
                if (c == 'd')
                    v = (uint32_t)(int32_t)(int16_t)v;
            }
            if (c == 'd' || c == 'D')
                snprintf(buffer, sizeof(buffer), "%d", (int32_t)v);
            else if (c == 'u' || c == 'U')
                snprintf(buffer, sizeof(buffer), "%u", v);
            else if (c == 'x')
                snprintf(buffer, sizeof(buffer), "%x", v);
            else if (c == 'X')
                snprintf(buffer, sizeof(buffer), "%X", v);
            else
                buffer[0] = (char)v, buffer[1] = 0;
            break;
        }
        case 's': {
            uint32_t p = rd32(data);

            data += 4;
            text = p ? amiga_string(p) : "(null)";
            zero = 0;
            break;
        }
        case 'b': {     /* a BSTR */
            uint32_t p = rd32(data) << 2;
            unsigned int n = p ? rd8(p) : 0;

            data += 4;
            if (n > sizeof(buffer) - 1)
                n = sizeof(buffer) - 1;
            for (unsigned int i = 0; i < n; ++i)
                buffer[i] = (char)rd8(p + 1 + i);
            buffer[n] = 0;
            zero = 0;
            break;
        }
        case 0:
            return data;
        default:
            buffer[0] = c, buffer[1] = 0;
            break;
        }
        length = strlen(text);
        if (length > limit)
            length = limit;
        if (!left)
            for (size_t i = length; i < width; ++i)
                sink_put(s, zero ? '0' : ' ');
        for (size_t i = 0; i < length; ++i)
            sink_put(s, text[i]);
        if (left)
            for (size_t i = length; i < width; ++i)
                sink_put(s, ' ');
    }
    return data;
}

/* --- 68k calls ------------------------------------------------------------------------ */

/* A 68k function: base + lvo (or "code" if lvo is 0), with d0-d7/a0-a6
 * from regs (15 longs), which get the results. a6 is the base if 0. */
uint32_t function_68k(struct task *t, uint32_t base, int32_t lvo, uint32_t code, uint32_t regs[15])
{
    uint32_t args, result;

    lock();
    args = pool_alloc(PPC_ARGS_SIZE);
    unlock();
    if (!args)
        return 0;
    wr32(args + PPC_ARGS_CODE, lvo ? base : code);
    wr32(args + PPC_ARGS_OFFSET, (uint32_t)lvo);
    if (!regs[14])
        regs[14] = base;
    for (uint32_t i = 0; i < 15; ++i)
        wr32(args + PPC_ARGS_REGS + 4 * i, regs[i]);
    call_68k(t, AMITHLON_PPC_RUN68K, args, 0, 0);
    for (uint32_t i = 0; i < 15; ++i)
        regs[i] = rd32(args + PPC_ARGS_REGS + 4 * i);
    result = regs[0];
    lock();
    pool_free(args);
    unlock();
    return result;
}

/* An exec function on the 68k: d0, d1, a0, a1 as given, a6 = SysBase. */
static uint32_t exec_68k(struct task *t, int32_t lvo, uint32_t d0, uint32_t d1, uint32_t a0, uint32_t a1)
{
    uint32_t regs[15] = {d0, d1, 0, 0, 0, 0, 0, 0, a0, a1, 0, 0, 0, 0, sysbase};

    return function_68k(t, sysbase, lvo, 0, regs);
}

/* --- memory ------------------------------------------------------------------------------ */

struct block {
    struct block *next;
    uint32_t address, real, size;
    uint32_t owner;             /* the task's id */
    uint32_t pool;              /* a PPC pool, or 0 */
};
static struct block *blocks;

static uint32_t memory_attributes(uint32_t attributes)
{
    /* exec's flags only; WarpOS's MMU flags and Sonnet's MEMF_PPC mean
     * nothing where all memory is everyone's */
    return attributes & 0x800f0007u;
}

uint32_t alloc_vec(struct task *t, uint32_t size, uint32_t attributes, uint32_t align, uint32_t pool)
{
    uint32_t real, address;
    struct block *b;

    if (align < 32)
        align = 32;
    while (align & (align - 1))
        align &= align - 1;
    if (!size || size > 0x7fffffffu - align - 32)
        return 0;
    real = call_68k(t, AMITHLON_PPC_ALLOC, 0, size + align + 8, memory_attributes(attributes));
    if (!real)
        return 0;
    address = (real + 8 + align - 1) & ~(align - 1);
    wr32(address - 4, real);
    wr32(address - 8, size);
    b = malloc(sizeof(*b));
    if (b) {
        lock();
        b->address = address;
        b->real = real;
        b->size = size;
        b->owner = t->id;
        b->pool = pool;
        b->next = blocks;
        blocks = b;
        unlock();
    }
    return address;
}

void free_vec(struct task *t, uint32_t address)
{
    uint32_t real = 0;

    if (!address)
        return;
    lock();
    for (struct block **p = &blocks; *p; p = &(*p)->next)
        if ((*p)->address == address) {
            struct block *b = *p;

            real = b->real;
            *p = b->next;
            free(b);
            break;
        }
    unlock();
    if (!real)
        real = rd32(address - 4);   /* not ours: trust what is before it */
    call_68k(t, AMITHLON_PPC_FREE_MEMORY, 0, real, 0);
}

/* Frees every block with this owner (or pool). */
void free_all(struct task *t, uint32_t owner, uint32_t pool)
{
    for (;;) {
        uint32_t address = 0;

        lock();
        for (struct block *b = blocks; b; b = b->next)
            if (pool ? b->pool == pool : (b->owner == owner && !b->pool)) {
                address = b->address;
                break;
            }
        unlock();
        if (!address)
            return;
        free_vec(t, address);
    }
}

/* --- tasks and signals ------------------------------------------------------------------- */

#define TASK_SIGALLOC 18
#define TASK_SIGWAIT 22
#define TASK_SIGRECVD 26
#define TASK_SIGEXCEPT 30
#define TASKPPC_STACKSIZE 92
#define TASKPPC_STACKMEM 96
#define TASKPPC_FLAGS 108
#define TASKPPC_PRIORITY 180
#define TASKPPC_POWERPCBASE 188
#define TASKPPC_ID 208
#define TASKPPC_NICE 212
#define TASKPPC_MSGPORT 216     /* V15: the task's own port, made with it */

static uint32_t port_new(struct task *t);
static void port_delete(uint32_t address);

/* What the TaskPPC says of its stack. With the lock held. */
void warpos_set_stack(struct task *t)
{
    uint32_t p = t->taskppc;

    wr32(p + 58, t->stack);     /* tc_SPLower, tc_SPUpper */
    wr32(p + 62, t->stack + t->stack_size);
    wr32(p + TASKPPC_STACKSIZE, t->stack_size);
    wr32(p + TASKPPC_STACKMEM, t->stack);
}

/* With the lock held. */
void warpos_init_taskppc(struct task *t, const char *name)
{
    uint32_t p = t->taskppc, n = p + 256;

    for (int i = 0; i < TASK_NAME - 1 && name[i]; ++i)
        wr8(n + (uint32_t)i, (uint8_t)name[i]);
    wr8(p + 8, NT_PPCTASK);
    wr8(p + 9, (uint8_t)t->priority);
    wr32(p + 10, n);
    wr8(p + 15, 2);             /* TS_RUN */
    wr32(p + TASK_SIGALLOC, t->allocated);
    list_new(p + 74);           /* tc_MemEntry */
    warpos_set_stack(t);
    wr32(p + TASKPPC_PRIORITY, (uint32_t)t->priority);
    wr32(p + TASKPPC_POWERPCBASE, library_base);
    wr32(p + TASKPPC_ID, t->id);
    wr32(p + TASKPPC_NICE, (uint32_t)t->nice);
    /* tp_Msgport: programs of WarpOS V15 on (MadWizards' demos) wait on it
     * at once (WaitPortPPC(FindTaskPPC(0)->tp_Msgport)) */
    wr32(p + TASKPPC_MSGPORT, port_new(t));
}

static void signals_written(struct task *t)
{
    wr32(t->taskppc + TASK_SIGALLOC, t->allocated);
    wr32(t->taskppc + TASK_SIGRECVD, t->signals);
    wr32(t->taskppc + TASK_SIGWAIT, t->wait_mask);
}

/* With the lock held. */
void signal_task(struct task *t, uint32_t mask)
{
    t->signals |= mask;
    signals_written(t);
    pthread_cond_broadcast(&t->wake);
}

/* Waits for any of "mask"; with the lock held. 0 at the deadline. */
uint32_t wait_signals(struct task *t, uint32_t mask, const struct timespec *deadline)
{
    uint32_t got;

    t->wait_mask = mask;
    signals_written(t);
    while (!(t->signals & mask))
        if (deadline ? wait_on_until(&t->wake, deadline) != 0 : (wait_on(&t->wake), 0))
            break;
    got = t->signals & mask;
    t->signals &= ~got;
    t->wait_mask = 0;
    signals_written(t);
    return got;
}

int alloc_signal(struct task *t, int32_t number)
{
    if (number >= 0 && number < 32) {
        if (t->allocated & (1u << number))
            return -1;
    } else {
        for (number = 31; number >= 0 && (t->allocated & (1u << number)); --number)
            ;
        if (number < 0)
            return -1;
    }
    t->allocated |= 1u << number;
    t->signals &= ~(1u << number);
    signals_written(t);
    return number;
}

void deadline_after(struct timespec *deadline, uint32_t micros)
{
    clock_gettime(CLOCK_REALTIME, deadline);
    deadline->tv_sec += micros / 1000000;
    deadline->tv_nsec += (long)(micros % 1000000) * 1000;
    if (deadline->tv_nsec >= 1000000000) {
        deadline->tv_nsec -= 1000000000;
        deadline->tv_sec++;
    }
}

/* --- semaphores -------------------------------------------------------------------------- */

struct semaphore {
    struct semaphore *next;
    uint32_t address;
    struct task *owner;
    int nest, shared;
    int public;
};
static struct semaphore *semaphores;
static pthread_cond_t semaphore_change = PTHREAD_COND_INITIALIZER;

static struct semaphore *semaphore_of(uint32_t address, int make)
{
    struct semaphore *s;

    for (s = semaphores; s; s = s->next)
        if (s->address == address)
            return s;
    if (!make)
        return 0;
    s = calloc(1, sizeof(*s));
    if (s) {
        s->address = address;
        s->next = semaphores;
        semaphores = s;
    }
    return s;
}

static void semaphore_written(struct semaphore *s)
{
    wr16(s->address + 14, (uint16_t)(s->nest + s->shared));                 /* ss_NestCount */
    wr32(s->address + 40, s->owner ? s->owner->taskppc : 0);                /* ss_Owner */
}

void semaphore_init(uint32_t address)
{
    struct semaphore *s = semaphore_of(address, 1);

    memset(amiga + address + 14, 0, 46 - 14);
    wr8(address + 8, NT_SEMAPHORE);
    list_new(address + 16);     /* ss_WaitQueue, a MinList */
    if (s) {
        s->owner = 0;
        s->nest = s->shared = 0;
    }
}

static int semaphore_free(struct semaphore *s, struct task *t, int shared)
{
    if (s->owner == t)
        return 1;
    return shared ? !s->owner : !s->owner && !s->shared;
}

/* With the lock held; 1 if obtained. */
int semaphore_obtain(struct task *t, uint32_t address, int shared, int try, const struct timespec *deadline)
{
    struct semaphore *s = semaphore_of(address, 1);

    if (!s)
        return 0;
    while (!semaphore_free(s, t, shared)) {
        if (try)
            return 0;
        if (deadline ? wait_on_until(&semaphore_change, deadline) != 0 : (wait_on(&semaphore_change), 0))
            if (!semaphore_free(s, t, shared))
                return 0;
    }
    if (s->owner == t || !shared) {
        s->owner = t;
        s->nest++;
    } else {
        s->shared++;
    }
    semaphore_written(s);
    return 1;
}

void semaphore_release(struct task *t, uint32_t address)
{
    struct semaphore *s = semaphore_of(address, 0);

    if (!s)
        return;
    if (s->owner == t && s->nest > 0) {
        if (--s->nest == 0)
            s->owner = 0;
    } else if (s->shared > 0) {
        s->shared--;
    }
    semaphore_written(s);
    pthread_cond_broadcast(&semaphore_change);
}

uint32_t semaphore_find(const char *name)
{
    for (struct semaphore *s = semaphores; s; s = s->next) {
        const char *own = amiga_string(rd32(s->address + 10));

        if (s->public && own && name && !strcmp(own, name))
            return s->address;
    }
    return 0;
}

/* --- message ports ------------------------------------------------------------------------- */

#define PORT_SIGBIT 15
#define PORT_SIGTASK 16
#define PORT_MSGLIST 20
#define PORT_BYTES 100
#define MESSAGE_REPLYPORT 14

struct port {
    struct port *next;
    uint32_t address;
    int public;
};
static struct port *ports;

static struct port *port_of(uint32_t address)
{
    for (struct port *p = ports; p; p = p->next)
        if (p->address == address)
            return p;
    return 0;
}

/* A MsgPortPPC of task t, signalling it with a signal bit of its own; 0 if
 * there is no bit or memory. With the lock held. */
static uint32_t port_new(struct task *t)
{
    int bit = alloc_signal(t, -1);
    uint32_t port = bit >= 0 ? pool_alloc(PORT_BYTES) : 0;
    struct port *p = port ? calloc(1, sizeof(*p)) : 0;

    if (!p) {
        pool_free(port);
        if (bit >= 0)
            t->allocated &= ~(1u << bit);
        return 0;
    }
    wr8(port + 8, NT_MSGPORT);
    wr8(port + 14, 0);          /* PA_SIGNAL */
    wr8(port + PORT_SIGBIT, (uint8_t)bit);
    wr32(port + PORT_SIGTASK, t->taskppc);
    list_new(port + PORT_MSGLIST);
    list_new(port + 34);
    semaphore_init(port + 48);
    p->address = port;
    p->next = ports;
    ports = p;
    return port;
}

/* Frees a port of port_new and its owner's signal bit. With the lock held. */
static void port_delete(uint32_t address)
{
    if (!address)
        return;
    for (struct port **p = &ports; *p; p = &(*p)->next)
        if ((*p)->address == address) {
            struct port *gone = *p;
            struct task *owner = task_of_taskppc(rd32(address + PORT_SIGTASK));

            if (owner)
                owner->allocated &= ~(1u << rd8(address + PORT_SIGBIT));
            *p = gone->next;
            free(gone);
            pool_free(address);
            return;
        }
}

static uint32_t port_find(const char *name)
{
    for (struct port *p = ports; p; p = p->next) {
        const char *own = amiga_string(rd32(p->address + 10));

        if (p->public && own && name && !strcmp(own, name))
            return p->address;
    }
    return 0;
}

/* Puts a message to a port of ours, or of the 68k's. Without the lock. */
static void put_message(struct task *t, uint32_t port, uint32_t message, uint8_t type)
{
    struct task *owner;

    lock();
    if (port_of(port)) {
        wr8(message + 8, type);
        list_add_tail(port + PORT_MSGLIST, message);
        owner = task_of_taskppc(rd32(port + PORT_SIGTASK));
        if (owner && (rd8(port + 14) & 3) == 0)     /* PA_SIGNAL */
            signal_task(owner, 1u << rd8(port + PORT_SIGBIT));
        unlock();
        return;
    }
    unlock();
    /* a 68k port: exec does it */
    if (type == NT_REPLYMSG)
        exec_68k(t, LVO_REPLYMSG, 0, 0, 0, message);
    else
        exec_68k(t, LVO_PUTMSG, 0, 0, port, message);
}

void warpos_put_from_68k(uint32_t port, uint32_t message, int reply)
{
    struct task *owner;

    if (!port_of(port)) {
        say("%s to 0x%08x, which is no PPC port\n", reply ? "XMsg reply" : "PutXMsg", port);
        return;
    }
    wr8(message + 8, reply ? NT_REPLYMSG : NT_MESSAGE);
    list_add_tail(port + PORT_MSGLIST, message);
    owner = task_of_taskppc(rd32(port + PORT_SIGTASK));
    if (owner && (rd8(port + 14) & 3) == 0)
        signal_task(owner, 1u << rd8(port + PORT_SIGBIT));
}

/* --- the table ----------------------------------------------------------------------------- */

#define ATTEMPT_SUCCESS 0xffffffffu
#define ATTEMPT_FAILURE 0
#define TASKATTR 0x80100000u
#define PPCINFO 0x80102000u
#define HINFO 0x80103000u

static struct timespec time_base;

void sys_time(uint32_t tv)
{
    struct timespec now;

    clock_gettime(CLOCK_REALTIME, &now);
    /* AmigaOS counts from 1 January 1978 */
    wr32(tv, (uint32_t)(now.tv_sec - 252460800));
    wr32(tv + 4, (uint32_t)(now.tv_nsec / 1000));
}

/* CreateTaskPPC's tags (TASKATTR_*): a new independent task, its TaskPPC or 0. "r2" is
 * the caller's, for TASKATTR_INHERITR2 (0 from the 68k). With the lock held. */
uint32_t warpos_create_task(uint32_t tags, uint32_t r2)
{
    uint32_t code = tag_data(TASKATTR + 0, 0, tags), name = tag_data(TASKATTR + 2, 0, tags);
    uint32_t r[11] = {0};
    struct task *created;

    if (!code || !name)
        return 0;
    r[2] = tag_find(TASKATTR + 19, tags) ? r2 : tag_data(TASKATTR + 5, 0, tags);
    for (int i = 3; i <= 10; ++i)
        r[i] = tag_data(TASKATTR + 3 + (uint32_t)i, 0, tags);
    created = task_create(amiga_string(name), code, tag_data(TASKATTR + 4, 16384, tags), r,
                          (int8_t)tag_data(TASKATTR + 3, 0, tags));
    if (!created)
        return 0;
    created->exit_code = tag_data(TASKATTR + 1, 0, tags);
    created->nice = (int32_t)tag_data(TASKATTR + 18, 0, tags);
    return created->taskppc;
}

static uint32_t warpos_function(struct ppc_cpu *cpu, struct task *t, uint32_t number)
{
    switch (number) {
    case 0:     /* Run68K(PPStruct) */
        call_68k(t, AMITHLON_PPC_RUN68K, R(4), 0, 0);
        return PPERR_SUCCESS;
    case 1:     /* WaitFor68K: Run68K has waited already */
        return PPERR_SUCCESS;
    case 2: {   /* SPrintF(format, values) */
        char text[1024];
        struct sink s = {.t = t, .text = text, .size = sizeof(text)};

        text[0] = 0;
        raw_do_fmt(&s, R(4), R(5));
        fprintf(stderr, "%s", text);
        return 0;
    }
    case 3:     /* Run68KLowLevel: private */
        return 0;
    case 4:     /* AllocVecPPC(size, attributes, alignment) */
    case 76:    /* AllocPrivateMem */
        return alloc_vec(t, R(4), R(5), R(6), 0);
    case 5:     /* FreeVecPPC(memory) */
    case 77:
        free_vec(t, R(4));
        return 0;
    case 6: {   /* CreateTaskPPC(tags) */
        uint32_t created;

        lock();
        created = warpos_create_task(R(4), cpu->gpr[2]);
        unlock();
        return created;
    }
    case 7: {   /* DeleteTaskPPC(task) */
        struct task *victim;

        if (!R(4) || R(4) == t->taskppc)
            task_exit_self();
        lock();
        victim = task_of_taskppc(R(4));
        if (victim)
            task_remove(victim);
        unlock();
        return 0;
    }
    case 8: {   /* FindTaskPPC(name) */
        struct task *found;
        uint32_t result;

        if (!R(4))
            return t->taskppc;
        lock();
        found = task_by_name(amiga_string(R(4)));
        result = found ? found->taskppc : 0;
        unlock();
        return result;
    }
    case 9:     /* InitSemaphorePPC(sem) */
        lock();
        semaphore_init(R(4));
        unlock();
        return 0xffffffffu;
    case 10: {  /* FreeSemaphorePPC(sem) */
        lock();
        for (struct semaphore **p = &semaphores; *p; p = &(*p)->next)
            if ((*p)->address == R(4)) {
                struct semaphore *s = *p;

                *p = s->next;
                free(s);
                break;
            }
        unlock();
        return 0;
    }
    case 11:    /* AddSemaphorePPC(sem) */
    case 93: {  /* AddUniqueSemaphorePPC(sem) */
        struct semaphore *s;
        uint32_t result = 0xffffffffu;

        lock();
        if (number == 93 && semaphore_find(amiga_string(rd32(R(4) + 10))))
            result = 0;
        else {
            semaphore_init(R(4));
            s = semaphore_of(R(4), 1);
            if (s)
                s->public = 1;
            else
                result = 0;
        }
        unlock();
        return result;
    }
    case 12: {  /* RemSemaphorePPC(sem) */
        struct semaphore *s;

        lock();
        s = semaphore_of(R(4), 0);
        if (s)
            s->public = 0;
        unlock();
        return 0;
    }
    case 13:    /* ObtainSemaphorePPC(sem) */
        lock();
        semaphore_obtain(t, R(4), 0, 0, 0);
        unlock();
        return 0;
    case 14: {  /* AttemptSemaphorePPC(sem) */
        int got;

        lock();
        got = semaphore_obtain(t, R(4), 0, 1, 0);
        unlock();
        return got ? ATTEMPT_SUCCESS : ATTEMPT_FAILURE;
    }
    case 15:    /* ReleaseSemaphorePPC(sem) */
        lock();
        semaphore_release(t, R(4));
        unlock();
        return 0;
    case 16: {  /* FindSemaphorePPC(name) */
        uint32_t found;

        lock();
        found = semaphore_find(amiga_string(R(4)));
        unlock();
        return found;
    }
    case 17: list_insert(R(4), R(5), R(6)); return 0;          /* InsertPPC */
    case 18: list_add_head(R(4), R(5)); return 0;              /* AddHeadPPC */
    case 19: list_add_tail(R(4), R(5)); return 0;              /* AddTailPPC */
    case 20: list_remove(R(4)); return 0;                      /* RemovePPC */
    case 21: return list_rem_head(R(4));                       /* RemHeadPPC */
    case 22: return list_rem_tail(R(4));                       /* RemTailPPC */
    case 23: list_enqueue(R(4), R(5)); return 0;               /* EnqueuePPC */
    case 24: return list_find_name(R(4), amiga_string(R(5)));  /* FindNamePPC */
    case 25: return tag_find(R(4), R(5));                      /* FindTagItemPPC */
    case 26: return tag_data(R(4), R(5), R(6));                /* GetTagDataPPC */
    case 27: {  /* NextTagItemPPC(&list) */
        uint32_t list = rd32(R(4)), ti = tag_next(&list);

        wr32(R(4), list);
        return ti;
    }
    case 28: {  /* AllocSignalPPC(number) */
        int n;

        lock();
        n = alloc_signal(t, (int32_t)R(4));
        unlock();
        return (uint32_t)n;
    }
    case 29:    /* FreeSignalPPC(number) */
        lock();
        if ((int32_t)R(4) >= 16 && R(4) < 32)
            t->allocated &= ~(1u << R(4));
        signals_written(t);
        unlock();
        return 0;
    case 30: {  /* SetSignalPPC(new, mask) */
        uint32_t old;

        lock();
        old = t->signals;
        t->signals = (old & ~R(5)) | (R(4) & R(5));
        signals_written(t);
        unlock();
        return old;
    }
    case 31: {  /* SignalPPC(task, signals) */
        struct task *to;

        lock();
        to = task_of_taskppc(R(4));
        if (to)
            signal_task(to, R(5));
        unlock();
        return 0;
    }
    case 32: {  /* WaitPPC(signals) */
        uint32_t got;

        lock();
        got = wait_signals(t, R(4), 0);
        unlock();
        return got;
    }
    case 33: {  /* SetTaskPriPPC(task, priority) */
        struct task *to;
        uint32_t old = 0;

        lock();
        to = task_of_taskppc(R(4));
        if (to) {
            old = (uint32_t)to->priority;
            to->priority = (int8_t)R(5);
            wr8(to->taskppc + 9, (uint8_t)to->priority);
            wr32(to->taskppc + TASKPPC_PRIORITY, (uint32_t)to->priority);
        }
        unlock();
        return old;
    }
    case 34:    /* Signal68K(task, signals) */
        signal_68k(R(4), R(5));
        return 0;
    case 35:    /* SetCache(flags, start, length): one memory, only the JIT's code to forget */
        ppc_jit_flush();
        return 0;
    case 36: {  /* SetExcHandler(tags): exceptions are not delivered */
        uint32_t lock_handle;

        lock();
        lock_handle = pool_alloc(16);
        unlock();
        return lock_handle;
    }
    case 37:    /* RemExcHandler(xlock) */
        lock();
        pool_free(R(4));
        unlock();
        return 0;
    case 38:    /* Super(): always "already supervisor" */
        return 0;
    case 39:    /* User(key) */
        return 0;
    case 40:    /* SetHardware(flags, parameter) */
        return R(4) == 5 || R(4) == 6 ? 0xffffffffu : 0;   /* FPEXCON/OFF: there, the rest not */
    case 41:    /* ModifyFPExc(flags) */
        return 0;
    case 42: {  /* WaitTime(signals, microseconds) */
        struct timespec deadline;
        uint32_t got;

        deadline_after(&deadline, R(5));
        lock();
        got = wait_signals(t, R(4), &deadline);
        unlock();
        return got;
    }
    case 43:    /* ChangeStack: private */
        return 0;
    case 44: {  /* LockTaskList() */
        uint32_t list, count = 0;

        lock();
        for (struct task *x = first_task(); x; x = x->next)
            ++count;
        list = pool_alloc(16 + count * 20);
        if (list) {
            uint32_t node = list + 16;

            list_new(list);
            for (struct task *x = first_task(); x; x = x->next, node += 20) {
                wr32(node + 10, rd32(x->taskppc + 10));
                wr32(node + 14, x->taskppc);
                list_add_tail(list, node);
            }
        }
        unlock();
        return list;
    }
    case 45:    /* UnLockTaskList() */
        return 0;   /* the list stays until the pool is reset: no handle comes back */
    case 46:    /* SetExcMMU */
    case 47:    /* ClearExcMMU */
    case 48:    /* ChangeMMU */
        return 0;
    case 49: {  /* GetInfo(tags) */
        uint32_t list = R(4);

        for (uint32_t ti; (ti = tag_next(&list));) {
            uint32_t v;

            switch (rd32(ti)) {
            case PPCINFO + 0: v = CPUF_604E; break;
            case PPCINFO + 1: v = PVR_604E; break;
            case PPCINFO + 2:
            case PPCINFO + 3: v = 1; break;         /* CACHEF_ON_UNLOCKED */
            case PPCINFO + 6: v = 66666666; break;  /* bus clock */
            case PPCINFO + 7: v = cpu_mhz * 1000000u; break;
            default: v = 0; break;
            }
            wr32(ti + 4, v);
        }
        return 0;
    }
    case 50: {  /* CreateMsgPortPPC() */
        uint32_t port;

        lock();
        port = port_new(t);
        unlock();
        return port;
    }
    case 51: {  /* DeleteMsgPortPPC(port) */
        lock();
        port_delete(R(4));
        unlock();
        return 0;
    }
    case 52:    /* AddPortPPC(port) */
    case 92: {  /* AddUniquePortPPC(port) */
        struct port *p;
        uint32_t result = 0xffffffffu;

        lock();
        p = port_of(R(4));
        if (!p || (number == 92 && port_find(amiga_string(rd32(R(4) + 10)))))
            result = 0;
        else
            p->public = 1;
        unlock();
        return result;
    }
    case 53: {  /* RemPortPPC(port) */
        struct port *p;

        lock();
        p = port_of(R(4));
        if (p)
            p->public = 0;
        unlock();
        return 0;
    }
    case 54: {  /* FindPortPPC(name) */
        uint32_t found;

        lock();
        found = port_find(amiga_string(R(4)));
        unlock();
        return found;
    }
    case 55: {  /* WaitPortPPC(port) */
        uint32_t port = R(4), bit;

        if (!port)
            return 0;
        bit = 1u << rd8(port + PORT_SIGBIT);
        lock();
        while (list_empty(port + PORT_MSGLIST))
            wait_signals(t, bit, 0);
        unlock();
        return rd32(port + PORT_MSGLIST);
    }
    case 56:    /* PutMsgPPC(port, message) */
        put_message(t, R(4), R(5), NT_MESSAGE);
        return 0;
    case 57: {  /* GetMsgPPC(port) */
        uint32_t m;

        if (!R(4))
            return 0;
        lock();
        m = list_rem_head(R(4) + PORT_MSGLIST);
        unlock();
        return m;
    }
    case 58: {  /* ReplyMsgPPC(message) */
        uint32_t reply = rd32(R(4) + MESSAGE_REPLYPORT);

        if (!reply)
            wr8(R(4) + 8, NT_FREEMSG);
        else
            put_message(t, reply, R(4), NT_REPLYMSG);
        return 0;
    }
    case 59:    /* FreeAllMem() */
        free_all(t, t->id, 0);
        return 0;
    case 60:    /* CopyMemPPC(source, destination, size) */
        memmove(amiga + R(5), amiga + R(4), R(6));
        return 0;
    case 61: {  /* AllocXMsgPPC(body size, reply port): behind the header of amithlon_ppc.h */
        uint32_t m = alloc_vec(t, AMITHLON_XMSG_HEADER + 20 + R(4), MEMF_PUBLIC | MEMF_CLEAR, 0, 0);

        if (!m)
            return 0;
        wr32(m, AMITHLON_XMSG_MAGIC);
        m += AMITHLON_XMSG_HEADER;
        wr32(m + MESSAGE_REPLYPORT, R(5));
        wr16(m + 18, (uint16_t)(20 + R(4)));
        return m;
    }
    case 62:    /* FreeXMsgPPC(message) */
        if (R(4) && rd32(R(4) - AMITHLON_XMSG_HEADER) == AMITHLON_XMSG_MAGIC) {
            wr32(R(4) - AMITHLON_XMSG_HEADER, 0);
            free_vec(t, R(4) - AMITHLON_XMSG_HEADER);
        } else {
            free_vec(t, R(4));
        }
        return 0;
    case 63: {  /* PutXMsgPPC(68k port, message) */
        uint32_t m = R(5), reply = m ? rd32(m + MESSAGE_REPLYPORT) : 0;
        uint32_t server_port = control_address ? rd32(control_address +
                                                      offsetof(struct amithlon_ppc_control, xreply)) : 0;
        int ours;

        /* a reply to a PPC port must come back through the server */
        lock();
        ours = reply && port_of(reply);
        unlock();
        if (ours && server_port && rd32(m - AMITHLON_XMSG_HEADER) == AMITHLON_XMSG_MAGIC) {
            wr32(m - 4, reply);
            wr32(m + MESSAGE_REPLYPORT, server_port);
        } else if (ours) {
            say("task %u: PutXMsgPPC of 0x%08x, no XMsg: its reply cannot reach the PPC\n", t->id, m);
        }
        exec_68k(t, LVO_PUTMSG, 0, 0, R(4), m);
        return 0;
    }
    case 64:    /* GetSysTimePPC(timeval) */
        sys_time(R(4));
        return 0;
    case 65: {  /* AddTimePPC(dest, source) */
        uint32_t s = rd32(R(4)) + rd32(R(5)), us = rd32(R(4) + 4) + rd32(R(5) + 4);

        if (us >= 1000000)
            us -= 1000000, ++s;
        wr32(R(4), s);
        wr32(R(4) + 4, us);
        return 0;
    }
    case 66: {  /* SubTimePPC(dest, source) */
        uint32_t s = rd32(R(4)) - rd32(R(5));
        int32_t us = (int32_t)rd32(R(4) + 4) - (int32_t)rd32(R(5) + 4);

        if (us < 0)
            us += 1000000, --s;
        wr32(R(4), s);
        wr32(R(4) + 4, (uint32_t)us);
        return 0;
    }
    case 67: {  /* CmpTimePPC(dest, source): -1 if dest is later */
        uint32_t ds = rd32(R(4)), ss = rd32(R(5)), du = rd32(R(4) + 4), su = rd32(R(5) + 4);

        if (ds == ss && du == su)
            return 0;
        return ds > ss || (ds == ss && du > su) ? 0xffffffffu : 1;
    }
    case 68: {  /* SetReplyPortPPC(message, port) */
        uint32_t old = rd32(R(4) + MESSAGE_REPLYPORT);

        wr32(R(4) + MESSAGE_REPLYPORT, R(5));
        return old;
    }
    case 69:    /* SnoopTask(tags): no callbacks, an id all the same */
        return 1;
    case 70:    /* EndSnoopTask(id) */
        return 0;
    case 71: {  /* GetHALInfo(tags) */
        uint32_t list = R(4);

        for (uint32_t ti; (ti = tag_next(&list));)
            wr32(ti + 4, 0);
        return 0;
    }
    case 72:    /* SetScheduling(tags) */
        return 0;
    case 73: {  /* FindTaskByID(id) */
        struct task *found;
        uint32_t result;

        lock();
        found = task_by_id(R(4));
        result = found ? found->taskppc : 0;
        unlock();
        return result;
    }
    case 74: {  /* SetNiceValue(task, nice) */
        struct task *to;
        uint32_t old = 0;

        lock();
        to = R(4) ? task_of_taskppc(R(4)) : t;
        if (to) {
            old = (uint32_t)to->nice;
            to->nice = (int32_t)R(5);
            wr32(to->taskppc + TASKPPC_NICE, R(5));
        }
        unlock();
        return old;
    }
    case 75: {  /* TrySemaphorePPC(sem, timeout in microseconds) */
        struct timespec deadline;
        int got;

        deadline_after(&deadline, R(5));
        lock();
        got = semaphore_obtain(t, R(4), 0, 0, &deadline);
        unlock();
        return got ? ATTEMPT_SUCCESS : ATTEMPT_FAILURE;
    }
    case 78:    /* ResetPPC: private */
        return 0;
    case 79:    /* NewListPPC(list) */
        list_new(R(4));
        return 0;
    case 80: {  /* SetExceptPPC(new, mask, flag): exceptions are not delivered */
        uint32_t old = rd32(t->taskppc + TASK_SIGEXCEPT);

        wr32(t->taskppc + TASK_SIGEXCEPT, (old & ~R(5)) | (R(4) & R(5)));
        return old;
    }
    case 81:    /* ObtainSemaphoreSharedPPC(sem) */
        lock();
        semaphore_obtain(t, R(4), 1, 0, 0);
        unlock();
        return 0;
    case 82: {  /* AttemptSemaphoreSharedPPC(sem) */
        int got;

        lock();
        got = semaphore_obtain(t, R(4), 1, 1, 0);
        unlock();
        return got ? ATTEMPT_SUCCESS : ATTEMPT_FAILURE;
    }
    case 83:    /* ProcurePPC(sem, message): obtained at once, then replied */
        lock();
        semaphore_obtain(t, R(4), rd32(R(5) + 10) == 1, 0, 0);     /* ln_Name SM_SHARED */
        unlock();
        wr32(R(5) + 20, R(4));
        put_message(t, rd32(R(5) + MESSAGE_REPLYPORT), R(5), NT_REPLYMSG);
        return 0;
    case 84:    /* VacatePPC(sem, message) */
        lock();
        semaphore_release(t, R(4));
        unlock();
        return 0;
    case 85:    /* CauseInterrupt() */
        return 0;
    case 86: {  /* CreatePoolPPC(attributes, puddle, threshold) */
        uint32_t pool;

        lock();
        pool = pool_alloc(16);
        unlock();
        if (pool)
            wr32(pool, R(4));
        return pool;
    }
    case 87:    /* DeletePoolPPC(pool) */
        if (R(4)) {
            free_all(t, 0, R(4));
            lock();
            pool_free(R(4));
            unlock();
        }
        return 0;
    case 88:    /* AllocPooledPPC(pool, size) */
        return R(4) ? alloc_vec(t, R(5), rd32(R(4)), 8, R(4)) : 0;
    case 89:    /* FreePooledPPC(pool, memory, size) */
        free_vec(t, R(5));
        return 0;
    case 90: {  /* RawDoFmtPPC(format, data, PutChProc, PutChData) */
        struct sink s = {.t = t, .proc = R(6), .data = R(7)};

        return raw_do_fmt(&s, R(4), R(5));
    }
    case 91: {  /* PutPublicMsgPPC(port name, message) */
        uint32_t port;

        lock();
        port = port_find(amiga_string(R(4)));
        unlock();
        if (!port)
            return 0;
        put_message(t, port, R(5), NT_MESSAGE);
        return 0xffffffffu;
    }
    case 94:    /* IsExceptionMode() */
        return 0;
    default:    /* Sonnet's private ones */
        return 0;
    }
}

int warpos_call(struct ppc_cpu *cpu, uint32_t number)
{
    struct task *t = cpu->user;

    if (number >= AMITHLON_PPC_SLOTS) {
        say("task %u: native call %u at 0x%08x is nobody's\n", t->id, number, cpu->pc - 4);
        return 0;
    }
    cpu->gpr[3] = warpos_function(cpu, t, number);
    return 0;
}

void warpos_reset(void)
{
    while (semaphores) {
        struct semaphore *s = semaphores;

        semaphores = s->next;
        free(s);
    }
    while (ports) {
        struct port *p = ports;

        ports = p->next;
        free(p);
    }
    while (blocks) {
        struct block *b = blocks;

        blocks = b->next;
        free(b);
    }
    pthread_cond_broadcast(&semaphore_change);
    clock_gettime(CLOCK_MONOTONIC, &time_base);
}

/* A task has ended (with the lock held): what it held is let go. Its
 * memory stays: freeing it takes the 68k. */
void warpos_task_gone(struct task *t)
{
    port_delete(rd32(t->taskppc + TASKPPC_MSGPORT));
    wr32(t->taskppc + TASKPPC_MSGPORT, 0);
    for (struct semaphore *s = semaphores; s; s = s->next)
        if (s->owner == t) {
            s->owner = 0;
            s->nest = 0;
            semaphore_written(s);
        }
    pthread_cond_broadcast(&semaphore_change);
}
