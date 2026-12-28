/* SPDX-License-Identifier: MIT */
/* ppc_host: Amiga memory, Musashi, the 68k tasks and the library traps. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "host.h"
#include "m68k.h"

uint32_t ppc_host_memory_end = HOST_RAM_END;
int host_trace, host_strict;

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

void host_log(const char *format, ...)
{
    va_list list;

    pthread_mutex_lock(&log_lock);
    fputs("host: ", stderr);
    va_start(list, format);
    vfprintf(stderr, format, list);
    va_end(list);
    pthread_mutex_unlock(&log_lock);
}

void host_fail(const char *format, ...)
{
    va_list list;

    fputs("host: FATAL: ", stderr);
    va_start(list, format);
    vfprintf(stderr, format, list);
    va_end(list);
    fflush(stderr);
    _exit(70);
}

/* --- memory ------------------------------------------------------------------------ */

#define EXTENTS 65536
static struct extent {
    uint32_t start, size;
} extents[EXTENTS];
static unsigned int extent_count;
static pthread_mutex_t memory_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t low_next = 0x00010000u;

static void memory_init(void)
{
    amiga = mmap(0, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (amiga == MAP_FAILED)
        host_fail("no room for 4 GiB of addresses: %s\n", strerror(errno));
    if (mprotect(amiga, HOST_RAM_END, PROT_READ | PROT_WRITE))
        host_fail("no %u MiB of memory: %s\n", HOST_RAM_END >> 20, strerror(errno));
    extents[0].start = HOST_HEAP_START;
    extents[0].size = HOST_RAM_END - HOST_HEAP_START;
    extent_count = 1;
}

uint32_t host_low_alloc(uint32_t size)
{
    uint32_t a;

    pthread_mutex_lock(&memory_lock);
    a = low_next;
    low_next = (low_next + size + 15) & ~15u;
    pthread_mutex_unlock(&memory_lock);
    if (low_next > HOST_LOW_END)
        host_fail("the low area is full\n");
    memset(amiga + a, 0, size);
    return a;
}

uint32_t mem_alloc(uint32_t size, uint32_t attributes)
{
    uint32_t need = (size + 7) & ~7u, block = 0;

    if (!size || size > 0x7fff0000u)
        return 0;
    pthread_mutex_lock(&memory_lock);
    for (unsigned int i = 0; i < extent_count; ++i)
        if (extents[i].size >= need) {
            block = extents[i].start;
            extents[i].start += need;
            extents[i].size -= need;
            if (!extents[i].size) {
                memmove(&extents[i], &extents[i + 1], (extent_count - i - 1) * sizeof(*extents));
                --extent_count;
            }
            break;
        }
    pthread_mutex_unlock(&memory_lock);
    if (block && (attributes & MEMF_CLEAR))
        memset(amiga + block, 0, need);
    else if (block)
        memset(amiga + block, 0xa5, need < 64 ? need : 64);   /* not cleared: let it show */
    return block;
}

void mem_free(uint32_t address, uint32_t size)
{
    uint32_t need = (size + 7) & ~7u;
    unsigned int i;

    if (!address || !size)
        return;
    if (address < HOST_HEAP_START || address + need > HOST_RAM_END) {
        host_log("FreeMem(0x%08x, %u): not our memory (68k pc 0x%08x, returning to 0x%08x)\n", address, size,
                 m68k_get_reg(0, M68K_REG_PPC), rd32(m68k_get_reg(0, M68K_REG_A7)));
        return;
    }
    pthread_mutex_lock(&memory_lock);
    for (i = 0; i < extent_count && extents[i].start < address; ++i)
        ;
    if ((i > 0 && extents[i - 1].start + extents[i - 1].size > address) ||
        (i < extent_count && address + need > extents[i].start)) {
        pthread_mutex_unlock(&memory_lock);
        host_log("FreeMem(0x%08x, %u): already free\n", address, size);
        if (host_strict)
            host_fail("memory freed twice\n");
        return;
    }
    if (i > 0 && extents[i - 1].start + extents[i - 1].size == address) {
        extents[i - 1].size += need;
        if (i < extent_count && address + need == extents[i].start) {
            extents[i - 1].size += extents[i].size;
            memmove(&extents[i], &extents[i + 1], (extent_count - i - 1) * sizeof(*extents));
            --extent_count;
        }
    } else if (i < extent_count && address + need == extents[i].start) {
        extents[i].start = address;
        extents[i].size += need;
    } else if (extent_count < EXTENTS) {
        memmove(&extents[i + 1], &extents[i], (extent_count - i) * sizeof(*extents));
        extents[i].start = address;
        extents[i].size = need;
        ++extent_count;
    }
    pthread_mutex_unlock(&memory_lock);
}

/* AllocVec: the size (with the 8 bytes) in the long before, as exec has it */
uint32_t mem_alloc_vec(uint32_t size, uint32_t attributes)
{
    uint32_t block = mem_alloc(size + 8, attributes);

    if (!block)
        return 0;
    wr32(block, size + 8);
    return block + 8;
}

void mem_free_vec(uint32_t address)
{
    if (address)
        mem_free(address - 8, rd32(address - 8));
}

uint32_t mem_avail(uint32_t attributes)
{
    uint32_t total = 0, largest = 0;

    pthread_mutex_lock(&memory_lock);
    for (unsigned int i = 0; i < extent_count; ++i) {
        total += extents[i].size;
        if (extents[i].size > largest)
            largest = extents[i].size;
    }
    pthread_mutex_unlock(&memory_lock);
    return attributes & MEMF_LARGEST ? largest : total;
}

uint32_t amiga_strdup(const char *s)
{
    uint32_t a = mem_alloc_vec((uint32_t)strlen(s) + 1, MEMF_PUBLIC);

    if (a)
        strcpy((char *)amiga + a, s);
    return a;
}

void wr_bstr(uint32_t address, const char *s)
{
    size_t n = strlen(s);

    if (n > 255)
        n = 255;
    amiga[address] = (uint8_t)n;
    memcpy(amiga + address + 1, s, n);
}

char *rd_bstr(uint32_t b, char *out, size_t size)
{
    uint32_t a = baddr(b);
    size_t n;

    out[0] = 0;
    if (!b || a >= HOST_RAM_END)
        return out;
    n = amiga[a];
    if (n >= size)
        n = size - 1;
    memcpy(out, amiga + a + 1, n);
    out[n] = 0;
    return out;
}

/* --- lists ------------------------------------------------------------------------ */

void hl_new(uint32_t l)
{
    wr32(l, l + 4);
    wr32(l + 4, 0);
    wr32(l + 8, l);
}

int hl_empty(uint32_t l)
{
    return rd32(l + 8) == l;
}

void hl_add_tail(uint32_t l, uint32_t n)
{
    uint32_t pred = rd32(l + 8);

    wr32(n, l + 4);
    wr32(n + 4, pred);
    wr32(pred, n);
    wr32(l + 8, n);
}

void hl_add_head(uint32_t l, uint32_t n)
{
    uint32_t succ = rd32(l);

    wr32(n, succ);
    wr32(n + 4, l);
    wr32(succ + 4, n);
    wr32(l, n);
}

void hl_remove(uint32_t n)
{
    uint32_t succ = rd32(n), pred = rd32(n + 4);

    wr32(pred, succ);
    wr32(succ + 4, pred);
}

uint32_t hl_rem_head(uint32_t l)
{
    uint32_t n = rd32(l);

    if (!rd32(n))
        return 0;
    hl_remove(n);
    return n;
}

uint32_t hl_rem_tail(uint32_t l)
{
    uint32_t n = rd32(l + 8);

    if (n == l)
        return 0;
    hl_remove(n);
    return n;
}

void hl_enqueue(uint32_t l, uint32_t n)
{
    int8_t pri = (int8_t)rd8(n + 9);
    uint32_t at;

    for (at = rd32(l); rd32(at); at = rd32(at))
        if ((int8_t)rd8(at + 9) < pri)
            break;
    /* before "at" */
    {
        uint32_t pred = rd32(at + 4);

        wr32(n, at);
        wr32(n + 4, pred);
        wr32(pred, n);
        wr32(at + 4, n);
    }
}

uint32_t hl_find_name(uint32_t start, const char *name)
{
    /* start: a list, or a node to go on after (as exec's FindName) */
    for (uint32_t n = rd32(start); n && rd32(n); n = rd32(n)) {
        uint32_t s = rd32(n + 10);

        if (s && !strcmp((char *)amiga + s, name))
            return n;
    }
    return 0;
}

/* --- Musashi's memory ------------------------------------------------------------ */

static void bad_address(unsigned int a, const char *what)
{
    static int reported;

    if (reported++ < 20)
        host_log("68k %s at 0x%08x outside the memory (pc 0x%08x)\n", what, a, m68k_get_reg(0, M68K_REG_PPC));
}

unsigned int m68k_read_memory_8(unsigned int a)
{
    if (a >= HOST_RAM_END) {
        bad_address(a, "read");
        return 0;
    }
    return amiga[a];
}

unsigned int m68k_read_memory_16(unsigned int a)
{
    if (a >= HOST_RAM_END - 1) {
        bad_address(a, "read");
        return 0;
    }
    return (unsigned int)amiga[a] << 8 | amiga[a + 1];
}

unsigned int m68k_read_memory_32(unsigned int a)
{
    if (a >= HOST_RAM_END - 3) {
        bad_address(a, "read");
        return 0;
    }
    return rd32(a);
}

void m68k_write_memory_8(unsigned int a, unsigned int v)
{
    if (a >= HOST_RAM_END) {
        bad_address(a, "write");
        return;
    }
    amiga[a] = (uint8_t)v;
}

void m68k_write_memory_16(unsigned int a, unsigned int v)
{
    if (a >= HOST_RAM_END - 1) {
        bad_address(a, "write");
        return;
    }
    amiga[a] = (uint8_t)(v >> 8);
    amiga[a + 1] = (uint8_t)v;
}

void m68k_write_memory_32(unsigned int a, unsigned int v)
{
    if (a >= HOST_RAM_END - 3) {
        bad_address(a, "write");
        return;
    }
    wr32(a, v);
}

unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

/* --- traps ---------------------------------------------------------------------------- */

#define TRAPS 4096
#define TRAP_RETURN 0           /* the end of a call68k */
#define TRAP_EXIT 1             /* a task's code has returned */
static struct trap traps[TRAPS];
const char *volatile host_last_trap;   /* the last trap entered, for the watchdog */

/* The 68k's PC as the CPU has it now (read without the scheduler's lock). */
uint32_t host_pc_now(void)
{
    return m68k_get_reg(0, M68K_REG_PPC);
}
static unsigned int trap_count = 2;
static pthread_mutex_t trap_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t return_code, exit_code_stub;

uint32_t trap_new(trap_fn fn, const char *library, const char *name, int lvo, uint32_t base, void *user)
{
    uint32_t id;

    pthread_mutex_lock(&trap_lock);
    if (trap_count == TRAPS)
        host_fail("no more traps\n");
    id = trap_count++;
    traps[id] = (struct trap){fn, library, name, lvo, base, user};
    pthread_mutex_unlock(&trap_lock);
    return id;
}

uint32_t trap_code(uint32_t id)
{
    return 0xa000u | id;
}

static __thread struct htask *self;

struct htask *task_self(void)
{
    return self;
}

static void get_regs(struct regs *r)
{
    for (int i = 0; i < 8; ++i) {
        r->d[i] = m68k_get_reg(0, M68K_REG_D0 + i);
        r->a[i] = m68k_get_reg(0, M68K_REG_A0 + i);
    }
}

static void set_changed_regs(const struct regs *before, const struct regs *after)
{
    for (int i = 0; i < 8; ++i) {
        if (before->d[i] != after->d[i])
            m68k_set_reg(M68K_REG_D0 + i, after->d[i]);
        if (before->a[i] != after->a[i])
            m68k_set_reg(M68K_REG_A0 + i, after->a[i]);
    }
}

static int aline(unsigned int opcode, unsigned int pc)
{
    unsigned int id = opcode & 0xfffu;
    struct trap *t;
    struct regs before, r;

    if (id == TRAP_RETURN) {
        self->done = 1;
        m68k_end_timeslice();
        return M68K_ALINE_NONE;
    }
    if (id == TRAP_EXIT) {
        self->exit_code = m68k_get_reg(0, M68K_REG_D0);
        self->exited = 1;
        m68k_end_timeslice();
        return M68K_ALINE_NONE;
    }
    if (id >= trap_count || !traps[id].fn) {
        host_log("A-line opcode 0x%04x at 0x%08x that is not ours\n", opcode, pc);
        return M68K_ALINE_EXCEPT;
    }
    t = &traps[id];
    host_last_trap = t->name;   /* for the watchdog */
    get_regs(&before);
    r = before;
    if (host_trace > 1)
        host_log("%s %s d0 %08x d1 %08x d2 %08x a0 %08x a1 %08x\n", t->library, t->name, r.d[0], r.d[1], r.d[2],
                 r.a[0], r.a[1]);
    r.d[0] = t->fn(&r, t);
    set_changed_regs(&before, &r);
    return M68K_ALINE_RTS;
}

/* --- the CPU and its tasks ---------------------------------------------------- */

#define SLICE 200000
static pthread_mutex_t sched = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t any_change = PTHREAD_COND_INITIALIZER;
static struct htask *owner;
static struct htask *queue[1024];
static unsigned int queue_head, queue_tail;
static volatile unsigned int queued;
static struct htask *tasks;
static void *template_context;
static unsigned int context_size;

void sched_lock(void)
{
    pthread_mutex_lock(&sched);
}

int sched_trylock_for(int ms)
{
    for (int i = 0; i < ms; ++i) {
        if (!pthread_mutex_trylock(&sched))
            return 1;
        usleep(1000);
    }
    return 0;
}

void sched_unlock(void)
{
    pthread_mutex_unlock(&sched);
}

void sched_broadcast(void)
{
    pthread_cond_broadcast(&any_change);
}

struct htask *task_of(uint32_t task)
{
    for (struct htask *t = tasks; t; t = t->next)
        if (t->task == task)
            return t;
    return 0;
}

/* with "sched" held */
static void hand_over(void)
{
    if (queue_head != queue_tail) {
        owner = queue[queue_head++ % 1024];
        --queued;
        pthread_cond_signal(&owner->wake);
    } else {
        owner = 0;
    }
}

void cpu_acquire(void)
{
    struct htask *t = self;

    pthread_mutex_lock(&sched);
    if (!owner && queue_head == queue_tail) {
        owner = t;
    } else {
        queue[queue_tail++ % 1024] = t;
        ++queued;
        while (owner != t)
            pthread_cond_wait(&t->wake, &sched);
    }
    pthread_mutex_unlock(&sched);
    m68k_set_context(t->context);
    wr32(sysbase_address + 276, t->task);       /* ExecBase ThisTask */
    wr8(t->task + TC_STATE, TS_RUN);
}

void cpu_release(void)
{
    struct htask *t = self;

    m68k_get_context(t->context);
    pthread_mutex_lock(&sched);
    hand_over();
    pthread_mutex_unlock(&sched);
}

/* with "sched" held: gives the CPU away until "cond" is signalled */
void sched_wait(pthread_cond_t *cond)
{
    struct htask *t = self;

    m68k_get_context(t->context);
    hand_over();
    pthread_cond_wait(cond, &sched);
    /* the CPU back: as cpu_acquire, "sched" still held */
    if (!owner && queue_head == queue_tail) {
        owner = t;
    } else {
        queue[queue_tail++ % 1024] = t;
        ++queued;
        while (owner != t)
            pthread_cond_wait(&t->wake, &sched);
    }
    m68k_set_context(t->context);
    wr32(sysbase_address + 276, t->task);
}

void sched_timed_wait(pthread_cond_t *cond, const struct timespec *until)
{
    if (until)
        pthread_cond_timedwait(cond, &sched, until);
    else
        pthread_cond_wait(cond, &sched);
}

struct htask *host_tasks_for_find(void)
{
    return tasks;
}

void sched_wait_any(void)
{
    sched_wait(&any_change);
}

void host_signal(uint32_t task, uint32_t mask)
{
    struct htask *t;
    uint32_t received;

    pthread_mutex_lock(&sched);
    t = task_of(task);
    if (!t) {
        pthread_mutex_unlock(&sched);
        if (host_trace)
            host_log("Signal(0x%08x, 0x%08x): no task of ours\n", task, mask);
        return;
    }
    received = rd32(task + TC_SIGRECVD) | mask;
    wr32(task + TC_SIGRECVD, received);
    if (t->waiting && (received & rd32(task + TC_SIGWAIT))) {
        t->waiting = 0;
        wr8(task + TC_STATE, TS_READY);
        pthread_cond_signal(&t->wake);
    }
    pthread_cond_broadcast(&any_change);
    pthread_mutex_unlock(&sched);
}

uint32_t host_wait(uint32_t mask)
{
    struct htask *t = self;
    uint32_t task = t->task;

    pthread_mutex_lock(&sched);
    for (;;) {
        uint32_t received = rd32(task + TC_SIGRECVD);

        if (received & mask) {
            wr32(task + TC_SIGRECVD, received & ~mask);
            wr32(task + TC_SIGWAIT, 0);
            pthread_mutex_unlock(&sched);
            return received & mask;
        }
        if (!mask) {
            pthread_mutex_unlock(&sched);
            host_log("task 0x%08x (%s) waits for no signal: forever\n", task, amiga_string(rd32(task + 10)));
            if (host_strict)
                host_fail("Wait(0)\n");
        }
        wr32(task + TC_SIGWAIT, mask);
        wr8(task + TC_STATE, TS_WAIT);
        t->waiting = 1;
        /* away with the CPU, until host_signal */
        m68k_get_context(t->context);
        hand_over();
        while (t->waiting)
            pthread_cond_wait(&t->wake, &sched);
        if (!owner && queue_head == queue_tail) {
            owner = t;
        } else {
            queue[queue_tail++ % 1024] = t;
            ++queued;
            while (owner != t)
                pthread_cond_wait(&t->wake, &sched);
        }
        m68k_set_context(t->context);
        wr32(sysbase_address + 276, task);
        wr8(task + TC_STATE, TS_RUN);
    }
}

static void maybe_yield(struct htask *t)
{
    if (queued && !t->forbid) {
        cpu_release();
        cpu_acquire();
    }
}

static void push32(uint32_t v)
{
    uint32_t sp = m68k_get_reg(0, M68K_REG_A7) - 4;

    m68k_set_reg(M68K_REG_A7, sp);
    wr32(sp, v);
}

uint32_t call68k(uint32_t address, struct regs *r)
{
    struct htask *t = self;
    uint8_t saved[4096];
    uint32_t sp;

    if (!t)
        host_fail("call68k(0x%08x) from a thread without a 68k task\n", address);
    if (context_size > sizeof(saved))
        host_fail("Musashi's context is too big\n");
    m68k_get_context(saved);
    for (int i = 0; i < 7; ++i) {
        m68k_set_reg(M68K_REG_D0 + i, r->d[i]);
        m68k_set_reg(M68K_REG_A0 + i, r->a[i]);
    }
    m68k_set_reg(M68K_REG_D7, r->d[7]);
    /* below what the caller has on its stack */
    sp = (m68k_get_reg(0, M68K_REG_A7) - 64) & ~3u;
    m68k_set_reg(M68K_REG_A7, sp);
    push32(return_code);
    m68k_set_reg(M68K_REG_PC, address);
    ++t->depth;
    t->done = 0;
    while (!t->done && !t->exited) {
        m68k_execute(SLICE);
        if (!t->done)
            maybe_yield(t);
    }
    t->done = 0;
    --t->depth;
    get_regs(r);
    m68k_set_context(saved);
    return r->d[0];
}

struct htask *htask_new(uint32_t task, uint32_t entry, uint32_t stack_size, int process)
{
    struct htask *t = calloc(1, sizeof(*t));

    if (!t)
        host_fail("no memory\n");
    t->task = task;
    t->entry = entry;
    t->process = process;
    t->stack_size = stack_size < 4096 ? 4096 : stack_size;
    t->stack = mem_alloc(t->stack_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t->stack)
        host_fail("no stack\n");
    wr32(task + TC_SPLOWER, t->stack);
    wr32(task + TC_SPUPPER, t->stack + t->stack_size);
    pthread_cond_init(&t->wake, 0);
    t->context = malloc(context_size);
    memcpy(t->context, template_context, context_size);
    pthread_mutex_lock(&sched);
    t->next = tasks;
    tasks = t;
    pthread_mutex_unlock(&sched);
    return t;
}

static void run_task(struct htask *t)
{
    uint32_t top = t->stack + t->stack_size;

    self = t;
    cpu_acquire();
    for (int i = 0; i < 8; ++i) {
        m68k_set_reg(M68K_REG_D0 + i, 0);
        m68k_set_reg(M68K_REG_A0 + i, 0);
    }
    m68k_set_reg(M68K_REG_D0, t->init_d0);
    m68k_set_reg(M68K_REG_A0, t->init_a0);
    m68k_set_reg(M68K_REG_A6, sysbase_address);
    /* as AmigaDOS starts a program: the stack size at 4(sp), the return address at 0(sp) */
    m68k_set_reg(M68K_REG_A7, top - 8);
    wr32(top - 4, t->stack_size);
    wr32(top - 8, exit_code_stub);
    /* pr_ReturnAddr: the stack size's place, just above the return address,
     * as RunCommand leaves it; exit() of libnix and vbcc's startups puts the
     * stack back from it (ppclibemu's msgtest, portlists, objattr_demo) */
    if (t->process)
        wr32(t->task + PR_RETURNADDR, top - 4);
    m68k_set_reg(M68K_REG_PC, t->entry);
    while (!t->exited) {
        m68k_execute(SLICE);
        if (!t->exited)
            maybe_yield(t);
    }
    if (t->on_exit)
        t->on_exit(t);
    exec_task_gone(t);
    pthread_mutex_lock(&sched);
    for (struct htask **p = &tasks; *p; p = &(*p)->next)
        if (*p == t) {
            *p = t->next;
            break;
        }
    hand_over();
    pthread_cond_broadcast(&any_change);
    pthread_mutex_unlock(&sched);
    self = 0;
}

static void *task_thread(void *p)
{
    run_task(p);
    return 0;
}

void htask_start(struct htask *t)
{
    pthread_attr_t attributes;

    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 1u << 20);
    if (pthread_create(&t->thread, &attributes, task_thread, t))
        host_fail("no thread\n");
    pthread_detach(t->thread);
}

void htask_run_here(struct htask *t)
{
    run_task(t);
}

/* As if the task's code had returned: from RemTask(0) or Exit. */
void htask_exit_now(uint32_t code)
{
    self->exit_code = code;
    self->exited = 1;
    m68k_end_timeslice();
}

void cpu_init(void)
{
    uint32_t stubs;

    memory_init();
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68040);
    m68k_set_aline_hook_callback(aline);
    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_SR, 0x0000);      /* user mode */
    context_size = m68k_context_size();
    template_context = malloc(context_size);
    m68k_get_context(template_context);
    stubs = host_low_alloc(16);
    wr16(stubs, (uint16_t)trap_code(TRAP_RETURN));
    wr16(stubs + 4, (uint16_t)trap_code(TRAP_EXIT));
    return_code = stubs;
    exit_code_stub = stubs + 4;
}
