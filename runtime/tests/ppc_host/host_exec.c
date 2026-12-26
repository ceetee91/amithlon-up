/* SPDX-License-Identifier: MIT */
/* ppc_host: exec.library in C, and the libraries and devices made of C. */
#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "host.h"

uint32_t sysbase_address;
#define EXEC_POSITIVE 632
#define EB_LIBLIST 378
#define EB_PORTLIST 392
#define EB_DEVICELIST 350
#define EB_RESOURCELIST 336
#define EB_SEMAPHORELIST 532
#define EB_MEMLIST 322
#define EB_INTRLIST 364
#define EB_TASKREADY 406
#define EB_TASKWAIT 420
#define SIGF_SINGLE 0x10u
#define IOF_QUICK 1u
#define IOERR_OPENFAIL (-1)
#define IOERR_ABORTED (-2)
#define IOERR_NOCMD (-3)

void htask_exit_now(uint32_t code);

static uint32_t self_task(void)
{
    struct htask *t = task_self();

    return t ? t->task : 0;
}

/* --- libraries made of C ------------------------------------------------------- */

static uint32_t missing(struct regs *r, struct trap *t)
{
    host_log("%s.library %s (LVO %d) is not there: d0 %08x d1 %08x a0 %08x a1 %08x\n", t->library, t->name,
             t->lvo, r->d[0], r->d[1], r->a[0], r->a[1]);
    if (host_strict)
        host_fail("a library function that the harness does not have\n");
    return 0;
}

static uint32_t c_open(struct regs *r, struct trap *t)
{
    wr16(t->base + LIB_OPENCNT, (uint16_t)(rd16(t->base + LIB_OPENCNT) + 1));
    return t->base;
}

static uint32_t c_close(struct regs *r, struct trap *t)
{
    uint16_t n = rd16(t->base + LIB_OPENCNT);

    if (n)
        wr16(t->base + LIB_OPENCNT, (uint16_t)(n - 1));
    return 0;
}

static uint32_t c_null(struct regs *r, struct trap *t)
{
    return 0;
}

uint32_t c_library(const char *name, const char *fd_library, int version, uint32_t positive_size,
                   const struct c_function *functions)
{
    int most = 30;
    uint32_t negative, memory, base;

    for (const struct fd_function *f = fd_functions; f->library; ++f)
        if (!strcmp(f->library, fd_library) && -f->lvo > most)
            most = -f->lvo;
    negative = ((uint32_t)most + 6 + 3) & ~3u;
    memory = host_low_alloc(negative + positive_size);
    base = memory + negative;
    for (int lvo = 6; lvo <= most; lvo += 6) {
        const char *fname = lvo == 6 ? "LibOpen" : lvo == 12 ? "LibClose" : lvo == 18 ? "LibExpunge" : lvo == 24 ? "LibReserved" : 0;
        trap_fn fn = lvo == 6 ? c_open : lvo == 12 ? c_close : lvo <= 24 ? c_null : missing;
        uint32_t slot = base - (uint32_t)lvo;

        for (const struct fd_function *f = fd_functions; f->library && lvo > 24; ++f)
            if (!strcmp(f->library, fd_library) && f->lvo == -lvo) {
                fname = f->name;
                break;
            }
        for (const struct c_function *c = functions; c && c->name && lvo > 24; ++c)
            if (fname && !strcmp(c->name, fname)) {
                fn = c->fn;
                break;
            }
        wr16(slot, (uint16_t)trap_code(trap_new(fn, fd_library, fname ? fname : "?", -lvo, base, 0)));
        wr16(slot + 2, 0x4e71);
        wr16(slot + 4, 0x4e71);
    }
    wr8(base + TC_NODE_TYPE, NT_LIBRARY);
    wr32(base + TC_NODE_NAME, amiga_strdup(name));
    wr16(base + LIB_NEGSIZE, (uint16_t)negative);
    wr16(base + LIB_POSSIZE, (uint16_t)positive_size);
    wr16(base + LIB_VERSION, (uint16_t)version);
    wr32(base + LIB_IDSTRING, amiga_strdup(name));
    if (sysbase_address && strcmp(name, "exec.library"))
        exec_add_library(base);
    return base;
}

/* --- memory --------------------------------------------------------------------- */

static uint32_t AllocMem(struct regs *r, struct trap *t) { return mem_alloc(r->d[0], r->d[1]); }
static uint32_t FreeMem(struct regs *r, struct trap *t)
{
    if (r->a[1] && r->a[1] < HOST_HEAP_START)
        host_log("FreeMem(0x%08x, %u) from 0x%08x: memory the harness made, not AllocMem's\n", r->a[1], r->d[0],
                 rd32(r->a[7]));
    mem_free(r->a[1], r->d[0]);
    return 0;
}
static uint32_t AllocVec(struct regs *r, struct trap *t) { return mem_alloc_vec(r->d[0], r->d[1]); }
static uint32_t FreeVec(struct regs *r, struct trap *t)
{
    if (r->a[1] && r->a[1] < HOST_HEAP_START)
        host_log("FreeVec(0x%08x) from 0x%08x: memory the harness made, not AllocVec's\n", r->a[1], rd32(r->a[7]));
    mem_free_vec(r->a[1]);
    return 0;
}
static uint32_t AvailMem(struct regs *r, struct trap *t) { return mem_avail(r->d[1]); }

static uint32_t TypeOfMem(struct regs *r, struct trap *t)
{
    return r->a[1] && r->a[1] < HOST_RAM_END ? MEMF_PUBLIC | MEMF_FAST : 0;
}

/* struct MemHeader: mh_First 16, mh_Lower 20, mh_Upper 24, mh_Free 28; MemChunk: mc_Next, mc_Bytes */
static uint32_t Allocate(struct regs *r, struct trap *t)
{
    uint32_t mh = r->a[0], need = (r->d[0] + 7) & ~7u, prev = mh + 16;

    if (!need)
        return 0;
    sched_lock();
    for (uint32_t c = rd32(prev); c; prev = c, c = rd32(c)) {
        uint32_t bytes = rd32(c + 4);

        if (bytes < need)
            continue;
        if (bytes == need) {
            wr32(prev, rd32(c));
        } else {
            wr32(c + need, rd32(c));
            wr32(c + need + 4, bytes - need);
            wr32(prev, c + need);
        }
        wr32(mh + 28, rd32(mh + 28) - need);
        sched_unlock();
        return c;
    }
    sched_unlock();
    return 0;
}

static uint32_t Deallocate(struct regs *r, struct trap *t)
{
    uint32_t mh = r->a[0], block = r->a[1] & ~7u, size = (r->d[0] + (r->a[1] & 7) + 7) & ~7u, prev = mh + 16, c;

    if (!r->a[1] || !size)
        return 0;
    sched_lock();
    for (c = rd32(prev); c && c < block; prev = c, c = rd32(c))
        ;
    /* after "prev" (the header's mh_First when it is the first) */
    wr32(block, c);
    wr32(block + 4, size);
    wr32(prev, block);
    if (c && block + size == c) {
        wr32(block + 4, size + rd32(c + 4));
        wr32(block, rd32(c));
    }
    if (prev != mh + 16 && prev + rd32(prev + 4) == block) {
        wr32(prev + 4, rd32(prev + 4) + rd32(block + 4));
        wr32(prev, rd32(block));
    }
    wr32(mh + 28, rd32(mh + 28) + size);
    sched_unlock();
    return 0;
}

static uint32_t CopyMem(struct regs *r, struct trap *t)
{
    if (r->d[0] && (r->a[0] + r->d[0] > HOST_RAM_END || r->a[1] + r->d[0] > HOST_RAM_END)) {
        host_log("CopyMem(0x%08x, 0x%08x, %u) outside the memory\n", r->a[0], r->a[1], r->d[0]);
        return 0;
    }
    memmove(amiga + r->a[1], amiga + r->a[0], r->d[0]);
    return 0;
}

/* pools: every block remembered, for DeletePool */
struct pool {
    uint32_t attributes, count, room;
    uint32_t (*blocks)[2];
};

static struct pool *pool_of(uint32_t handle)
{
    return handle ? (struct pool *)(uintptr_t)(((uint64_t)rd32(handle) << 32) | rd32(handle + 4)) : 0;
}

static uint32_t CreatePool(struct regs *r, struct trap *t)
{
    struct pool *p = calloc(1, sizeof(*p));
    uint32_t handle = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
    uint64_t v = (uint64_t)(uintptr_t)p;

    if (!p || !handle)
        return 0;
    p->attributes = r->d[0];
    wr32(handle, (uint32_t)(v >> 32));
    wr32(handle + 4, (uint32_t)v);
    return handle;
}

static uint32_t AllocPooled(struct regs *r, struct trap *t)
{
    struct pool *p = pool_of(r->a[0]);
    uint32_t block;

    if (!p)
        return 0;
    block = mem_alloc(r->d[0], p->attributes);
    if (!block)
        return 0;
    sched_lock();
    if (p->count == p->room) {
        p->room = p->room ? p->room * 2 : 64;
        p->blocks = realloc(p->blocks, p->room * sizeof(*p->blocks));
    }
    p->blocks[p->count][0] = block;
    p->blocks[p->count][1] = r->d[0];
    ++p->count;
    sched_unlock();
    return block;
}

static void pool_forget(struct pool *p, uint32_t block)
{
    sched_lock();
    for (uint32_t i = p->count; i-- > 0;)
        if (p->blocks[i][0] == block) {
            p->blocks[i][0] = p->blocks[p->count - 1][0];
            p->blocks[i][1] = p->blocks[p->count - 1][1];
            --p->count;
            break;
        }
    sched_unlock();
}

static uint32_t FreePooled(struct regs *r, struct trap *t)
{
    struct pool *p = pool_of(r->a[0]);

    if (p && r->a[1]) {
        pool_forget(p, r->a[1]);
        mem_free(r->a[1], r->d[0]);
    }
    return 0;
}

static uint32_t DeletePool(struct regs *r, struct trap *t)
{
    struct pool *p = pool_of(r->a[0]);

    if (!p)
        return 0;
    for (uint32_t i = 0; i < p->count; ++i)
        mem_free(p->blocks[i][0], p->blocks[i][1]);
    free(p->blocks);
    free(p);
    mem_free(r->a[0], 16);
    return 0;
}

static uint32_t AllocVecPooled(struct regs *r, struct trap *t)
{
    struct regs q = *r;
    uint32_t block;

    q.d[0] = r->d[0] + 8;
    block = AllocPooled(&q, t);
    if (!block)
        return 0;
    wr32(block, r->d[0] + 8);
    return block + 8;
}

static uint32_t FreeVecPooled(struct regs *r, struct trap *t)
{
    struct regs q = *r;

    if (!r->a[1])
        return 0;
    q.a[1] = r->a[1] - 8;
    q.d[0] = rd32(r->a[1] - 8);
    return FreePooled(&q, t);
}

/* --- lists ---------------------------------------------------------------------------- */

static uint32_t Insert(struct regs *r, struct trap *t)
{
    uint32_t list = r->a[0], node = r->a[1], pred = r->a[2];

    sched_lock();
    if (!pred)
        hl_add_head(list, node);
    else if (!rd32(rd32(pred)) && rd32(pred) == list + 4)
        hl_add_tail(list, node);
    else {
        uint32_t succ = rd32(pred);

        wr32(node, succ);
        wr32(node + 4, pred);
        wr32(succ + 4, node);
        wr32(pred, node);
    }
    sched_unlock();
    return 0;
}

#define LOCKED(call) do { sched_lock(); call; sched_unlock(); } while (0)
static uint32_t AddHead(struct regs *r, struct trap *t) { LOCKED(hl_add_head(r->a[0], r->a[1])); return 0; }
static uint32_t AddTail(struct regs *r, struct trap *t) { LOCKED(hl_add_tail(r->a[0], r->a[1])); return 0; }
static uint32_t Remove(struct regs *r, struct trap *t) { LOCKED(hl_remove(r->a[1])); return 0; }
static uint32_t Enqueue(struct regs *r, struct trap *t) { LOCKED(hl_enqueue(r->a[0], r->a[1])); return 0; }

static uint32_t RemHead(struct regs *r, struct trap *t)
{
    uint32_t n;

    LOCKED(n = hl_rem_head(r->a[0]));
    return n;
}

static uint32_t RemTail(struct regs *r, struct trap *t)
{
    uint32_t n;

    LOCKED(n = hl_rem_tail(r->a[0]));
    return n;
}

static uint32_t FindName(struct regs *r, struct trap *t)
{
    return r->a[1] ? hl_find_name(r->a[0], (char *)amiga + r->a[1]) : 0;
}

/* --- tasks and signals -------------------------------------------------------------- */

uint32_t exec_new_task_struct(const char *name, int process, uint32_t stack_size)
{
    uint32_t task = mem_alloc(process ? PROCESS_SIZE : TASK_SIZE, MEMF_PUBLIC | MEMF_CLEAR);

    wr8(task + TC_NODE_TYPE, process ? NT_PROCESS : NT_TASK);
    wr32(task + TC_NODE_NAME, amiga_strdup(name));
    wr32(task + TC_SIGALLOC, 0x0000ffffu);
    wr16(task + TC_TRAPALLOC, 0x8000);
    hl_new(task + TC_MEMENTRY);
    if (process) {
        uint32_t port = task + PR_MSGPORT;

        wr8(port + TC_NODE_TYPE, NT_MSGPORT);
        wr8(port + MP_FLAGS, 0);
        wr8(port + MP_SIGBIT, 8);       /* SIGB_DOS */
        wr32(port + MP_SIGTASK, task);
        hl_new(port + MP_MSGLIST);
        wr32(task + PR_STACKSIZE, stack_size);
        hl_new(task + PR_LOCALVARS);
        wr32(task + PR_TASKNUM, 1);
    }
    return task;
}

uint32_t exec_find_task(const char *name)
{
    uint32_t found = 0;

    if (!name)
        return self_task();
    sched_lock();
    for (struct htask *t = host_tasks_for_find(); t; t = t->next) {
        uint32_t n = rd32(t->task + TC_NODE_NAME);

        if (n && !strcmp((char *)amiga + n, name)) {
            found = t->task;
            break;
        }
    }
    sched_unlock();
    return found;
}

static uint32_t FindTask(struct regs *r, struct trap *t)
{
    return exec_find_task(r->a[1] ? (char *)amiga + r->a[1] : 0);
}

static uint32_t SetTaskPri(struct regs *r, struct trap *t)
{
    int8_t old = (int8_t)rd8(r->a[1] + TC_NODE_PRI);

    wr8(r->a[1] + TC_NODE_PRI, (uint8_t)r->d[0]);
    return (uint32_t)(int32_t)old;
}

static uint32_t SetSignal(struct regs *r, struct trap *t)
{
    uint32_t task = self_task(), old;

    sched_lock();
    old = rd32(task + TC_SIGRECVD);
    wr32(task + TC_SIGRECVD, (old & ~r->d[1]) | (r->d[0] & r->d[1]));
    sched_unlock();
    return old;
}

static uint32_t Wait(struct regs *r, struct trap *t) { return host_wait(r->d[0]); }
static uint32_t Signal(struct regs *r, struct trap *t) { host_signal(r->a[1], r->d[0]); return 0; }

uint32_t exec_alloc_signal(uint32_t task, int wanted)
{
    uint32_t allocated, result = 0xffffffffu;

    sched_lock();
    allocated = rd32(task + TC_SIGALLOC);
    if (wanted < 0) {
        for (int i = 31; i >= 0; --i)
            if (!(allocated & (1u << i))) {
                wanted = i;
                break;
            }
    }
    if (wanted >= 0 && wanted < 32 && !(allocated & (1u << wanted))) {
        wr32(task + TC_SIGALLOC, allocated | (1u << wanted));
        wr32(task + TC_SIGRECVD, rd32(task + TC_SIGRECVD) & ~(1u << wanted));
        result = (uint32_t)wanted;
    }
    sched_unlock();
    return result;
}

void exec_free_signal(uint32_t task, int signal)
{
    if (signal < 0 || signal > 31)
        return;
    sched_lock();
    wr32(task + TC_SIGALLOC, rd32(task + TC_SIGALLOC) & ~(1u << signal));
    sched_unlock();
}

static uint32_t AllocSignal(struct regs *r, struct trap *t)
{
    return exec_alloc_signal(self_task(), (int)(int8_t)r->d[0]);
}

static uint32_t FreeSignal(struct regs *r, struct trap *t)
{
    exec_free_signal(self_task(), (int)(int8_t)r->d[0]);
    return 0;
}

static uint32_t AllocTrap(struct regs *r, struct trap *t) { return 0xffffffffu; }

static uint32_t Forbid(struct regs *r, struct trap *t)
{
    ++task_self()->forbid;
    return 0;
}

static uint32_t Permit(struct regs *r, struct trap *t)
{
    if (task_self()->forbid > 0)
        --task_self()->forbid;
    return 0;
}

static uint32_t AddTask(struct regs *r, struct trap *t)
{
    uint32_t task = r->a[1], lower = rd32(task + TC_SPLOWER), upper = rd32(task + TC_SPUPPER);
    struct htask *h = htask_new(task, r->a[2], 4096, rd8(task + TC_NODE_TYPE) == NT_PROCESS);

    /* its own stack, as the caller made it */
    if (lower && upper > lower) {
        mem_free(h->stack, h->stack_size);
        h->stack = lower;
        h->stack_size = (upper - lower) & ~3u;
    }
    if (!rd32(task + TC_SIGALLOC))
        wr32(task + TC_SIGALLOC, 0xffff);
    htask_start(h);
    return task;
}

static uint32_t RemTask(struct regs *r, struct trap *t)
{
    if (!r->a[1] || r->a[1] == self_task()) {
        htask_exit_now(0);
        return 0;
    }
    host_log("RemTask of another task (0x%08x): not done\n", r->a[1]);
    return 0;
}

void exec_task_gone(struct htask *t)
{
    wr8(t->task + TC_STATE, TS_REMOVED);
}

/* --- messages -------------------------------------------------------------------------- */

static void port_signal(uint32_t port)
{
    uint8_t flags = rd8(port + MP_FLAGS) & 3;
    uint32_t task = rd32(port + MP_SIGTASK);

    if (flags == 0 && task)
        host_signal(task, 1u << rd8(port + MP_SIGBIT));
    else if (flags == 1)
        host_log("a message to a PA_SOFTINT port (0x%08x): not done\n", port);
}

void exec_put_msg(uint32_t port, uint32_t message)
{
    if (!port) {
        host_log("PutMsg to port 0\n");
        return;
    }
    sched_lock();
    wr8(message + TC_NODE_TYPE, NT_MESSAGE);
    hl_add_tail(port + MP_MSGLIST, message);
    sched_unlock();
    port_signal(port);
}

uint32_t exec_get_msg(uint32_t port)
{
    uint32_t m;

    sched_lock();
    m = hl_rem_head(port + MP_MSGLIST);
    sched_unlock();
    return m;
}

void exec_reply_msg(uint32_t message)
{
    uint32_t port = rd32(message + MN_REPLYPORT);

    if (!port) {
        wr8(message + TC_NODE_TYPE, NT_FREEMSG);
        return;
    }
    sched_lock();
    wr8(message + TC_NODE_TYPE, NT_REPLYMSG);
    hl_add_tail(port + MP_MSGLIST, message);
    sched_unlock();
    port_signal(port);
}

uint32_t exec_wait_port(uint32_t port)
{
    for (;;) {
        uint32_t head;

        sched_lock();
        head = hl_empty(port + MP_MSGLIST) ? 0 : rd32(port + MP_MSGLIST);
        sched_unlock();
        if (head)
            return head;
        host_wait(1u << rd8(port + MP_SIGBIT));
    }
}

static uint32_t PutMsg(struct regs *r, struct trap *t) { exec_put_msg(r->a[0], r->a[1]); return 0; }
static uint32_t GetMsg(struct regs *r, struct trap *t) { return exec_get_msg(r->a[0]); }
static uint32_t ReplyMsg(struct regs *r, struct trap *t) { exec_reply_msg(r->a[1]); return 0; }
static uint32_t WaitPort(struct regs *r, struct trap *t) { return exec_wait_port(r->a[0]); }

static uint32_t AddPort(struct regs *r, struct trap *t)
{
    sched_lock();
    wr8(r->a[1] + TC_NODE_TYPE, NT_MSGPORT);
    hl_new(r->a[1] + MP_MSGLIST);
    hl_enqueue(sysbase_address + EB_PORTLIST, r->a[1]);
    sched_unlock();
    return 0;
}

static uint32_t RemPort(struct regs *r, struct trap *t) { LOCKED(hl_remove(r->a[1])); return 0; }

static uint32_t FindPort(struct regs *r, struct trap *t)
{
    uint32_t p;

    LOCKED(p = hl_find_name(sysbase_address + EB_PORTLIST, (char *)amiga + r->a[1]));
    return p;
}

static uint32_t CreateMsgPort(struct regs *r, struct trap *t)
{
    uint32_t port = mem_alloc(MSGPORT_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t s = exec_alloc_signal(self_task(), -1);

    if (!port || s == 0xffffffffu) {
        mem_free(port, MSGPORT_SIZE);
        return 0;
    }
    wr8(port + TC_NODE_TYPE, NT_MSGPORT);
    wr8(port + MP_SIGBIT, (uint8_t)s);
    wr32(port + MP_SIGTASK, self_task());
    hl_new(port + MP_MSGLIST);
    return port;
}

static uint32_t DeleteMsgPort(struct regs *r, struct trap *t)
{
    if (!r->a[0])
        return 0;
    exec_free_signal(self_task(), rd8(r->a[0] + MP_SIGBIT));
    mem_free(r->a[0], MSGPORT_SIZE);
    return 0;
}

static uint32_t CreateIORequest(struct regs *r, struct trap *t)
{
    uint32_t size = r->d[0] < 32 ? 32 : r->d[0], io;

    if (!r->a[0])
        return 0;
    io = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!io)
        return 0;
    wr8(io + TC_NODE_TYPE, NT_REPLYMSG);
    wr32(io + MN_REPLYPORT, r->a[0]);
    wr16(io + MN_LENGTH, (uint16_t)size);
    return io;
}

static uint32_t DeleteIORequest(struct regs *r, struct trap *t)
{
    if (r->a[0])
        mem_free(r->a[0], rd16(r->a[0] + MN_LENGTH));
    return 0;
}

/* --- semaphores ------------------------------------------------------------------------ */

#define SS_NESTCOUNT 14
#define SS_WAITQUEUE 16
#define SS_OWNER 40
#define SS_QUEUECOUNT 44

static uint32_t InitSemaphore(struct regs *r, struct trap *t)
{
    uint32_t s = r->a[0];

    memset(amiga + s + 14, 0, 46 - 14);
    wr8(s + TC_NODE_TYPE, NT_SEMAPHORE);
    hl_new(s + SS_WAITQUEUE);
    wr16(s + SS_QUEUECOUNT, 0xffff);
    return 0;
}

/* shared or not, one owner at a time: enough for what runs here */
static int obtain(uint32_t s, int attempt)
{
    uint32_t me = self_task();

    sched_lock();
    for (;;) {
        uint32_t owner = rd32(s + SS_OWNER);

        if (!owner || owner == me) {
            wr32(s + SS_OWNER, me);
            wr16(s + SS_NESTCOUNT, (uint16_t)(rd16(s + SS_NESTCOUNT) + 1));
            sched_unlock();
            return 1;
        }
        if (attempt) {
            sched_unlock();
            return 0;
        }
        sched_wait_any();
    }
}

static uint32_t ObtainSemaphore(struct regs *r, struct trap *t) { obtain(r->a[0], 0); return 0; }
static uint32_t AttemptSemaphore(struct regs *r, struct trap *t) { return obtain(r->a[0], 1) ? 0xffffffffu : 0; }

static uint32_t ReleaseSemaphore(struct regs *r, struct trap *t)
{
    uint32_t s = r->a[0];
    uint16_t n;

    sched_lock();
    n = rd16(s + SS_NESTCOUNT);
    if (n)
        --n;
    wr16(s + SS_NESTCOUNT, n);
    if (!n)
        wr32(s + SS_OWNER, 0);
    sched_broadcast();
    sched_unlock();
    return 0;
}

static uint32_t AddSemaphore(struct regs *r, struct trap *t)
{
    InitSemaphore(&(struct regs){.a = {r->a[1]}}, t);
    LOCKED(hl_enqueue(sysbase_address + EB_SEMAPHORELIST, r->a[1]));
    return 0;
}

static uint32_t RemSemaphore(struct regs *r, struct trap *t) { LOCKED(hl_remove(r->a[1])); return 0; }

static uint32_t FindSemaphore(struct regs *r, struct trap *t)
{
    uint32_t s;

    LOCKED(s = hl_find_name(sysbase_address + EB_SEMAPHORELIST, (char *)amiga + r->a[1]));
    return s;
}

/* --- libraries ------------------------------------------------------------------------- */

void exec_add_library(uint32_t library)
{
    wr8(library + TC_NODE_TYPE, rd8(library + TC_NODE_TYPE) ? rd8(library + TC_NODE_TYPE) : NT_LIBRARY);
    LOCKED(hl_add_tail(sysbase_address + (rd8(library + TC_NODE_TYPE) == NT_DEVICE ? EB_DEVICELIST : EB_LIBLIST),
                         library));
}

static uint32_t init_struct(uint32_t table, uint32_t memory, uint32_t size)
{
    uint32_t at = memory;

    if (size)
        memset(amiga + memory, 0, size);
    for (;;) {
        uint8_t command = rd8(table++);
        unsigned int count = (command & 15) + 1, unit, kind = command >> 6;

        if (!command)
            break;
        switch ((command >> 4) & 3) {
        case 0: unit = 4; break;
        case 1: unit = 2; break;
        case 2: unit = 1; break;
        default: host_log("InitStruct: a bad command 0x%02x\n", command); return 0;
        }
        if (kind == 2) {
            at = memory + rd8(table++);
        } else if (kind == 3) {
            at = memory + ((uint32_t)rd8(table) << 16 | (uint32_t)rd8(table + 1) << 8 | rd8(table + 2));
            table += 3;
        }
        if (unit > 1)
            table = (table + 1) & ~1u;
        if (kind == 1) {
            for (unsigned int i = 0; i < count; ++i, at += unit)
                memcpy(amiga + at, amiga + table, unit);
            table += unit;
        } else {
            memcpy(amiga + at, amiga + table, unit * count);
            at += unit * count;
            table += unit * count;
        }
        if (table & 1)
            ++table;
    }
    return 0;
}

static uint32_t InitStruct(struct regs *r, struct trap *t) { return init_struct(r->a[1], r->a[2], r->d[0]); }

static uint32_t function_count(uint32_t functions)
{
    uint32_t n = 0;

    if (rd16(functions) == 0xffff) {
        while (rd16(functions + 2 + 2 * n) != 0xffff)
            ++n;
    } else {
        while (rd32(functions + 4 * n) != 0xffffffffu)
            ++n;
    }
    return n;
}

static uint32_t function_at(uint32_t functions, uint32_t i)
{
    if (rd16(functions) == 0xffff)
        return functions + (uint32_t)(int32_t)(int16_t)rd16(functions + 2 + 2 * i);
    return rd32(functions + 4 * i);
}

static uint32_t make_functions(uint32_t target, uint32_t functions, uint32_t base)
{
    uint32_t n = function_count(functions);

    for (uint32_t i = 0; i < n; ++i) {
        uint32_t slot = target - 6 * (i + 1), f = function_at(functions, i);

        if (base && rd16(functions) != 0xffff)
            f += base;
        wr16(slot, 0x4ef9);
        wr32(slot + 2, f);
    }
    return n * 6;
}

static uint32_t MakeFunctions(struct regs *r, struct trap *t) { return make_functions(r->a[0], r->a[1], r->a[2]); }

uint32_t exec_make_library(uint32_t functions, uint32_t struct_init, uint32_t init, uint32_t size, uint32_t seglist)
{
    uint32_t n = function_count(functions), negative = (n * 6 + 3) & ~3u, memory, base;
    struct regs r = {{0}};

    memory = mem_alloc(negative + size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!memory)
        return 0;
    base = memory + negative;
    make_functions(base, functions, 0);
    wr16(base + LIB_NEGSIZE, (uint16_t)negative);
    wr16(base + LIB_POSSIZE, (uint16_t)size);
    if (struct_init)
        init_struct(struct_init, base, 0);
    if (init) {
        r.d[0] = base;
        r.a[0] = seglist;
        r.a[6] = sysbase_address;
        base = call68k(init, &r);
    }
    return base;
}

static uint32_t MakeLibrary(struct regs *r, struct trap *t)
{
    return exec_make_library(r->a[0], r->a[1], r->a[2], r->d[0], r->d[1]);
}

/* struct Resident: rt_MatchWord 0, rt_MatchTag 2, rt_EndSkip 6, rt_Flags 10,
 * rt_Version 11, rt_Type 12, rt_Pri 13, rt_Name 14, rt_IdString 18, rt_Init 22 */
uint32_t exec_init_resident(uint32_t resident, uint32_t seglist)
{
    uint8_t flags = rd8(resident + 10), type = rd8(resident + 12);
    uint32_t init = rd32(resident + 22), base;
    struct regs r = {{0}};

    if (flags & 0x80) {         /* RTF_AUTOINIT */
        base = exec_make_library(rd32(init + 4), rd32(init + 8), 0, rd32(init), seglist);
        if (!base)
            return 0;
        wr8(base + TC_NODE_TYPE, type);
        if (!rd32(base + TC_NODE_NAME))
            wr32(base + TC_NODE_NAME, rd32(resident + 14));
        if (!rd32(base + LIB_IDSTRING))
            wr32(base + LIB_IDSTRING, rd32(resident + 18));
        if (!rd16(base + LIB_VERSION))
            wr16(base + LIB_VERSION, rd8(resident + 11));
        if (rd32(init + 12)) {
            r.d[0] = base;
            r.a[0] = seglist;
            r.a[6] = sysbase_address;
            base = call68k(rd32(init + 12), &r);
        }
        if (base && (type == NT_LIBRARY || type == NT_DEVICE))
            exec_add_library(base);
        return base;
    }
    r.d[0] = 0;
    r.a[0] = seglist;
    r.a[6] = sysbase_address;
    return call68k(init, &r);
}

static uint32_t InitResident(struct regs *r, struct trap *t) { return exec_init_resident(r->a[1], r->d[1]); }
static uint32_t FindResident(struct regs *r, struct trap *t) { return 0; }

static uint32_t AddLibrary(struct regs *r, struct trap *t) { exec_add_library(r->a[1]); return 0; }
static uint32_t RemLibrary(struct regs *r, struct trap *t) { LOCKED(hl_remove(r->a[1])); return 0; }

static uint32_t OpenLibrary(struct regs *r, struct trap *t)
{
    return r->a[1] ? library_open((char *)amiga + r->a[1], r->d[0]) : 0;
}

static uint32_t OldOpenLibrary(struct regs *r, struct trap *t)
{
    return r->a[1] ? library_open((char *)amiga + r->a[1], 0) : 0;
}

static uint32_t CloseLibrary(struct regs *r, struct trap *t)
{
    library_close(r->a[1]);
    return 0;
}

static uint32_t SetFunction(struct regs *r, struct trap *t)
{
    uint32_t slot = r->a[1] + (uint32_t)(int32_t)(int16_t)r->a[0], old;

    old = rd16(slot) == 0x4ef9 ? rd32(slot + 2) : slot;
    wr16(slot, 0x4ef9);
    wr32(slot + 2, r->d[0]);
    return old;
}

static uint32_t SumLibrary(struct regs *r, struct trap *t) { return 0; }

/* --- formatting ---------------------------------------------------------------------- */

static void put_char(uint32_t put, uint32_t *put_data, char c)
{
    if (!put) {
        return;
    } else if (rd16(put) == 0x16c0 && rd16(put + 2) == 0x4e75) {   /* move.b d0,(a3)+; rts */
        wr8((*put_data)++, (uint8_t)c);
    } else {
        struct regs r = {{0}};

        r.d[0] = (uint8_t)c;
        r.a[3] = *put_data;
        r.a[6] = sysbase_address;
        call68k(put, &r);
        *put_data = r.a[3];
    }
}

uint32_t exec_raw_do_fmt(uint32_t format, uint32_t data, uint32_t put, uint32_t put_data)
{
    const char *f = (char *)amiga + format;

    for (; *f; ++f) {
        char buffer[64], text[300];
        int left = 0, zero = 0, width = 0, limit = -1, longer = 0, n = 0;
        const char *s = text;

        if (*f != '%') {
            put_char(put, &put_data, *f);
            continue;
        }
        ++f;
        if (*f == '-')
            left = 1, ++f;
        if (*f == '0')
            zero = 1, ++f;
        while (*f >= '0' && *f <= '9')
            width = width * 10 + (*f++ - '0');
        if (*f == '.') {
            limit = 0;
            for (++f; *f >= '0' && *f <= '9'; ++f)
                limit = limit * 10 + (*f - '0');
        }
        if (*f == 'l')
            longer = 1, ++f;
        switch (*f) {
        case 'd': case 'u': case 'x': case 'X': case 'c': {
            uint32_t v;

            if (longer) {
                v = rd32(data);
                data += 4;
            } else {
                v = rd16(data);
                data += 2;
                if (*f == 'd')
                    v = (uint32_t)(int32_t)(int16_t)v;
            }
            if (*f == 'd')
                snprintf(text, sizeof(text), "%d", (int32_t)v);
            else if (*f == 'u')
                snprintf(text, sizeof(text), "%u", v);
            else if (*f == 'c')
                snprintf(text, sizeof(text), "%c", (char)v);
            else
                snprintf(text, sizeof(text), *f == 'x' ? "%x" : "%X", v);
            break;
        }
        case 's': {
            uint32_t p = rd32(data);

            data += 4;
            s = p ? (char *)amiga + p : "";
            break;
        }
        case 'b': {
            uint32_t p = rd32(data);

            data += 4;
            s = rd_bstr(p, text, sizeof(text));
            break;
        }
        case 0:
            --f;
            text[0] = 0;
            break;
        default:
            text[0] = *f;
            text[1] = 0;
        }
        n = (int)strlen(s);
        if (limit >= 0 && n > limit)
            n = limit;
        snprintf(buffer, sizeof(buffer), "%s", "");
        if (!left)
            for (int i = n; i < width; ++i)
                put_char(put, &put_data, zero ? '0' : ' ');
        for (int i = 0; i < n; ++i)
            put_char(put, &put_data, s[i]);
        if (left)
            for (int i = n; i < width; ++i)
                put_char(put, &put_data, ' ');
    }
    put_char(put, &put_data, 0);
    return data;
}

static uint32_t RawDoFmt(struct regs *r, struct trap *t)
{
    return exec_raw_do_fmt(r->a[0], r->a[1], r->a[2], r->a[3]);
}

static uint32_t RawPutChar(struct regs *r, struct trap *t)
{
    fputc((int)(r->d[0] & 0xff), stderr);
    return 0;
}

static uint32_t RawMayGetChar(struct regs *r, struct trap *t) { return 0xffffffffu; }

static uint32_t Alert(struct regs *r, struct trap *t)
{
    host_log("Alert(0x%08x)\n", r->d[7]);
    if ((r->d[7] & 0x80000000u) || host_strict)
        host_fail("a dead-end alert\n");
    return 0;
}

static uint32_t StackSwap(struct regs *r, struct trap *t)
{
    uint32_t s = r->a[0], sp = r->a[7], ret = rd32(sp), task = self_task();
    uint32_t lower = rd32(task + TC_SPLOWER), upper = rd32(task + TC_SPUPPER);
    uint32_t new_sp = rd32(s + 8) - 4;

    /* the return address goes with it, to the new stack */
    wr32(task + TC_SPLOWER, rd32(s));
    wr32(task + TC_SPUPPER, rd32(s + 4));
    wr32(s, lower);
    wr32(s + 4, upper);
    wr32(s + 8, sp + 4);
    wr32(new_sp, ret);
    r->a[7] = new_sp;
    return 0;
}

static uint32_t CacheControl(struct regs *r, struct trap *t) { return 0; }
static uint32_t CachePreDMA(struct regs *r, struct trap *t) { return r->a[0]; }
static uint32_t SetSR(struct regs *r, struct trap *t) { return 0; }
static uint32_t SuperState(struct regs *r, struct trap *t) { return 0; }

/* --- devices ------------------------------------------------------------------------- */

#define IO_DEVICE 20
#define IO_UNIT 24
#define IO_COMMAND 28
#define IO_FLAGS 30
#define IO_ERROR 31
#define TR_SECS 32
#define TR_MICRO 36
#define TR_ADDREQUEST 9
#define TR_GETSYSTIME 10
#define TR_SETSYSTIME 11
#define AMIGA_EPOCH 252460800u  /* 1978-01-01 in Unix time */
#define ECLOCK 709379u

static uint32_t timer_base;

struct pending_io {
    struct pending_io *next;
    uint32_t request;
    struct timespec until;
    int aborted;
};
static struct pending_io *pending;
static pthread_cond_t timer_change = PTHREAD_COND_INITIALIZER;

static void io_done(uint32_t request, int8_t error)
{
    wr8(request + IO_ERROR, (uint8_t)error);
    if (rd8(request + IO_FLAGS) & IOF_QUICK)
        wr8(request + TC_NODE_TYPE, NT_REPLYMSG);
    else
        exec_reply_msg(request);
}

static void *timer_thread(void *unused)
{
    sched_lock();
    for (;;) {
        struct timespec now;
        struct pending_io **p, *soonest = 0;

        clock_gettime(CLOCK_REALTIME, &now);
        for (p = &pending; *p;) {
            struct pending_io *io = *p;

            if (io->aborted || io->until.tv_sec < now.tv_sec ||
                (io->until.tv_sec == now.tv_sec && io->until.tv_nsec <= now.tv_nsec)) {
                *p = io->next;
                sched_unlock();
                io_done(io->request, io->aborted ? IOERR_ABORTED : 0);
                sched_lock();
                free(io);
                p = &pending;
                continue;
            }
            if (!soonest || io->until.tv_sec < soonest->until.tv_sec ||
                (io->until.tv_sec == soonest->until.tv_sec && io->until.tv_nsec < soonest->until.tv_nsec))
                soonest = io;
            p = &io->next;
        }
        sched_timed_wait(&timer_change, soonest ? &soonest->until : 0);
    }
    return 0;
}

static void timer_begin_io(uint32_t request)
{
    uint16_t command = rd16(request + IO_COMMAND);
    uint32_t unit = rd32(request + IO_UNIT);

    switch (command) {
    case TR_ADDREQUEST: {
        struct pending_io *io = calloc(1, sizeof(*io));
        uint32_t secs = rd32(request + TR_SECS), micro = rd32(request + TR_MICRO);
        struct timespec now;

        clock_gettime(CLOCK_REALTIME, &now);
        if (unit == 3) {        /* UNIT_WAITUNTIL: an absolute system time */
            io->until.tv_sec = (time_t)secs + AMIGA_EPOCH;
            io->until.tv_nsec = (long)micro * 1000;
        } else if (unit == 2 || unit == 4) {    /* E-clock ticks (UNIT_ECLOCK; WAITECLOCK as relative) */
            uint64_t ticks = (uint64_t)secs << 32 | micro, ns = ticks * 1000000000ull / ECLOCK;

            io->until.tv_sec = now.tv_sec + (time_t)(ns / 1000000000ull);
            io->until.tv_nsec = now.tv_nsec + (long)(ns % 1000000000ull);
        } else {
            io->until.tv_sec = now.tv_sec + secs + micro / 1000000;
            io->until.tv_nsec = now.tv_nsec + (long)(micro % 1000000) * 1000;
        }
        if (io->until.tv_nsec >= 1000000000) {
            io->until.tv_sec += 1;
            io->until.tv_nsec -= 1000000000;
        }
        io->request = request;
        wr8(request + IO_FLAGS, rd8(request + IO_FLAGS) & ~IOF_QUICK);
        wr8(request + TC_NODE_TYPE, NT_MESSAGE);
        sched_lock();
        io->next = pending;
        pending = io;
        pthread_cond_broadcast(&timer_change);
        sched_unlock();
        return;
    }
    case TR_GETSYSTIME: {
        struct timeval now;

        gettimeofday(&now, 0);
        wr32(request + TR_SECS, (uint32_t)now.tv_sec - AMIGA_EPOCH);
        wr32(request + TR_MICRO, (uint32_t)now.tv_usec);
        io_done(request, 0);
        return;
    }
    case TR_SETSYSTIME:
        io_done(request, 0);
        return;
    }
    io_done(request, IOERR_NOCMD);
}

static uint32_t timer_abort(uint32_t request)
{
    sched_lock();
    for (struct pending_io *io = pending; io; io = io->next)
        if (io->request == request)
            io->aborted = 1;
    pthread_cond_broadcast(&timer_change);
    sched_unlock();
    return 0;
}

static uint32_t BeginIO_timer(struct regs *r, struct trap *t) { timer_begin_io(r->a[1]); return 0; }
static uint32_t AbortIO_timer(struct regs *r, struct trap *t) { return timer_abort(r->a[1]); }

static uint32_t GetSysTime(struct regs *r, struct trap *t)
{
    struct timeval now;

    gettimeofday(&now, 0);
    wr32(r->a[0], (uint32_t)now.tv_sec - AMIGA_EPOCH);
    wr32(r->a[0] + 4, (uint32_t)now.tv_usec);
    return 0;
}

static uint32_t ReadEClock(struct regs *r, struct trap *t)
{
    struct timespec now;
    uint64_t ticks;

    clock_gettime(CLOCK_MONOTONIC, &now);
    ticks = (uint64_t)now.tv_sec * ECLOCK + (uint64_t)now.tv_nsec * ECLOCK / 1000000000ull;
    wr32(r->a[0], (uint32_t)(ticks >> 32));
    wr32(r->a[0] + 4, (uint32_t)ticks);
    return ECLOCK;
}

static void normalise(uint32_t tv)
{
    uint32_t s = rd32(tv), u = rd32(tv + 4);

    while ((int32_t)u < 0) {
        u += 1000000;
        --s;
    }
    s += u / 1000000;
    u %= 1000000;
    wr32(tv, s);
    wr32(tv + 4, u);
}

static uint32_t AddTime(struct regs *r, struct trap *t)
{
    wr32(r->a[0], rd32(r->a[0]) + rd32(r->a[1]));
    wr32(r->a[0] + 4, rd32(r->a[0] + 4) + rd32(r->a[1] + 4));
    normalise(r->a[0]);
    return 0;
}

static uint32_t SubTime(struct regs *r, struct trap *t)
{
    wr32(r->a[0], rd32(r->a[0]) - rd32(r->a[1]));
    wr32(r->a[0] + 4, rd32(r->a[0] + 4) - rd32(r->a[1] + 4));
    normalise(r->a[0]);
    return 0;
}

static uint32_t CmpTime(struct regs *r, struct trap *t)
{
    uint64_t a = (uint64_t)rd32(r->a[0]) * 1000000 + rd32(r->a[0] + 4);
    uint64_t b = (uint64_t)rd32(r->a[1]) * 1000000 + rd32(r->a[1] + 4);

    return a == b ? 0 : a > b ? 0xffffffffu : 1;
}

uint32_t exec_open_device(uint32_t name, uint32_t unit, uint32_t request, uint32_t flags)
{
    const char *n = name ? (char *)amiga + name : "";

    if (!strcmp(n, "timer.device")) {
        wr32(request + IO_DEVICE, timer_base);
        wr32(request + IO_UNIT, unit);
        wr8(request + IO_ERROR, 0);
        wr16(timer_base + LIB_OPENCNT, (uint16_t)(rd16(timer_base + LIB_OPENCNT) + 1));
        return 0;
    }
    host_log("OpenDevice(\"%s\", %u): not a device the harness has\n", n, unit);
    wr8(request + IO_ERROR, (uint8_t)IOERR_OPENFAIL);
    return (uint32_t)IOERR_OPENFAIL;
}

static uint32_t OpenDevice(struct regs *r, struct trap *t) { return exec_open_device(r->a[0], r->d[0], r->a[1], r->d[1]); }
static uint32_t CloseDevice(struct regs *r, struct trap *t) { return 0; }

static void begin_io(uint32_t request)
{
    uint32_t device = rd32(request + IO_DEVICE);

    if (device == timer_base) {
        timer_begin_io(request);
    } else {
        struct regs q = {{0}};

        q.a[1] = request;
        q.a[6] = device;
        call68k(device - 30, &q);
    }
}

static uint32_t wait_io(uint32_t request)
{
    uint32_t port = rd32(request + MN_REPLYPORT);

    for (;;) {
        sched_lock();
        if (rd8(request + TC_NODE_TYPE) == NT_REPLYMSG) {
            /* off the reply port, if it got there */
            if (port && !(rd8(request + IO_FLAGS) & IOF_QUICK)) {
                for (uint32_t n = rd32(port + MP_MSGLIST); rd32(n); n = rd32(n))
                    if (n == request) {
                        hl_remove(n);
                        break;
                    }
            }
            sched_unlock();
            return (uint32_t)(int32_t)(int8_t)rd8(request + IO_ERROR);
        }
        sched_unlock();
        if (port)
            host_wait(1u << rd8(port + MP_SIGBIT));
        else {
            sched_lock();
            sched_wait_any();
            sched_unlock();
        }
    }
}

uint32_t exec_do_io(uint32_t request)
{
    wr8(request + IO_FLAGS, IOF_QUICK);
    wr8(request + TC_NODE_TYPE, NT_MESSAGE);
    begin_io(request);
    return wait_io(request);
}

static uint32_t DoIO(struct regs *r, struct trap *t) { return exec_do_io(r->a[1]); }

static uint32_t SendIO(struct regs *r, struct trap *t)
{
    wr8(r->a[1] + IO_FLAGS, 0);
    wr8(r->a[1] + TC_NODE_TYPE, NT_MESSAGE);
    begin_io(r->a[1]);
    return 0;
}

static uint32_t CheckIO(struct regs *r, struct trap *t)
{
    return rd8(r->a[1] + TC_NODE_TYPE) == NT_REPLYMSG ? r->a[1] : 0;
}

static uint32_t WaitIO(struct regs *r, struct trap *t) { return wait_io(r->a[1]); }

static uint32_t AbortIO(struct regs *r, struct trap *t)
{
    uint32_t device = rd32(r->a[1] + IO_DEVICE);

    if (device == timer_base)
        return timer_abort(r->a[1]);
    {
        struct regs q = {{0}};

        q.a[1] = r->a[1];
        q.a[6] = device;
        return call68k(device - 36, &q);
    }
}

static uint32_t ignore(struct regs *r, struct trap *t) { return 0; }

static const struct c_function exec_functions[] = {
    {"AllocMem", AllocMem}, {"FreeMem", FreeMem}, {"AllocVec", AllocVec}, {"FreeVec", FreeVec},
    {"AvailMem", AvailMem}, {"TypeOfMem", TypeOfMem}, {"Allocate", Allocate}, {"Deallocate", Deallocate}, {"CopyMem", CopyMem}, {"CopyMemQuick", CopyMem},
    {"CreatePool", CreatePool}, {"DeletePool", DeletePool}, {"AllocPooled", AllocPooled},
    {"FreePooled", FreePooled}, {"AllocVecPooled", AllocVecPooled}, {"FreeVecPooled", FreeVecPooled},
    {"Insert", Insert}, {"AddHead", AddHead}, {"AddTail", AddTail}, {"Remove", Remove}, {"RemHead", RemHead},
    {"RemTail", RemTail}, {"Enqueue", Enqueue}, {"FindName", FindName},
    {"FindTask", FindTask}, {"SetTaskPri", SetTaskPri}, {"SetSignal", SetSignal}, {"Wait", Wait},
    {"Signal", Signal}, {"AllocSignal", AllocSignal}, {"FreeSignal", FreeSignal}, {"AllocTrap", AllocTrap},
    {"FreeTrap", ignore}, {"SetExcept", ignore}, {"AddTask", AddTask}, {"RemTask", RemTask},
    {"Forbid", Forbid}, {"Permit", Permit}, {"Disable", Forbid}, {"Enable", Permit},
    {"PutMsg", PutMsg}, {"GetMsg", GetMsg}, {"ReplyMsg", ReplyMsg}, {"WaitPort", WaitPort},
    {"AddPort", AddPort}, {"RemPort", RemPort}, {"FindPort", FindPort}, {"CreateMsgPort", CreateMsgPort},
    {"DeleteMsgPort", DeleteMsgPort}, {"CreateIORequest", CreateIORequest}, {"DeleteIORequest", DeleteIORequest},
    {"InitSemaphore", InitSemaphore}, {"ObtainSemaphore", ObtainSemaphore},
    {"ObtainSemaphoreShared", ObtainSemaphore}, {"AttemptSemaphore", AttemptSemaphore},
    {"AttemptSemaphoreShared", AttemptSemaphore}, {"ReleaseSemaphore", ReleaseSemaphore},
    {"AddSemaphore", AddSemaphore}, {"RemSemaphore", RemSemaphore}, {"FindSemaphore", FindSemaphore},
    {"InitStruct", InitStruct}, {"MakeFunctions", MakeFunctions}, {"MakeLibrary", MakeLibrary},
    {"InitResident", InitResident}, {"FindResident", FindResident}, {"AddLibrary", AddLibrary},
    {"RemLibrary", RemLibrary}, {"OpenLibrary", OpenLibrary}, {"OldOpenLibrary", OldOpenLibrary},
    {"CloseLibrary", CloseLibrary}, {"SetFunction", SetFunction}, {"SumLibrary", SumLibrary},
    {"RawDoFmt", RawDoFmt}, {"RawPutChar", RawPutChar}, {"RawMayGetChar", RawMayGetChar},
    {"RawIOInit", ignore}, {"Alert", Alert}, {"Debug", ignore}, {"StackSwap", StackSwap},
    {"CacheClearU", ignore}, {"CacheClearE", ignore}, {"CacheControl", CacheControl},
    {"CachePreDMA", CachePreDMA}, {"CachePostDMA", ignore}, {"SetSR", SetSR}, {"SuperState", SuperState},
    {"UserState", ignore}, {"GetCC", ignore}, {"Cause", ignore}, {"AddIntServer", ignore},
    {"RemIntServer", ignore}, {"SetIntVector", ignore}, {"AddMemHandler", ignore}, {"RemMemHandler", ignore},
    {"OpenDevice", OpenDevice}, {"CloseDevice", CloseDevice}, {"DoIO", DoIO}, {"SendIO", SendIO},
    {"CheckIO", CheckIO}, {"WaitIO", WaitIO}, {"AbortIO", AbortIO},
    {0, 0},
};

static const struct c_function timer_functions[] = {
    {"AddTime", AddTime}, {"SubTime", SubTime}, {"CmpTime", CmpTime}, {"ReadEClock", ReadEClock},
    {"GetSysTime", GetSysTime},
    {0, 0},
};

void exec_init(void)
{
    uint32_t base = c_library("exec.library", "exec", 40, EXEC_POSITIVE, exec_functions);
    pthread_t thread;

    sysbase_address = base;
    wr32(4, base);
    wr16(base + 34, 40);                        /* SoftVer */
    wr16(base + 296, 0x7f);                     /* AttnFlags: 68040 with its FPU */
    wr8(base + 530, 50);                        /* VBlankFrequency */
    wr8(base + 531, 50);
    wr32(base + 568, ECLOCK);                   /* ex_EClockFrequency */
    wr32(base + 316, 0xffff);                   /* TaskSigAlloc */
    for (uint32_t l = EB_MEMLIST; l <= EB_TASKWAIT; l += 14)
        hl_new(base + l);
    hl_new(base + EB_SEMAPHORELIST);
    exec_add_library(base);
    timer_base = c_library("timer.device", "timer", 40, LIB_SIZE, timer_functions);
    wr8(timer_base + TC_NODE_TYPE, NT_DEVICE);
    {
        /* the device vectors: BeginIO -30, AbortIO -36 */
        wr16(timer_base - 30, (uint16_t)trap_code(trap_new(BeginIO_timer, "timer", "BeginIO", -30, timer_base, 0)));
        wr16(timer_base - 36, (uint16_t)trap_code(trap_new(AbortIO_timer, "timer", "AbortIO", -36, timer_base, 0)));
    }
    if (pthread_create(&thread, 0, timer_thread, 0))
        host_fail("no timer thread\n");
    pthread_detach(thread);
}
