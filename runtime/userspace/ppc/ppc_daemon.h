/* SPDX-License-Identifier: MIT */
/* amithlon-ppc, inside: the daemon (ppc_daemon.c) and the PPC side of
 * powerpc.library (ppc_warpos.c). */
#ifndef PPC_DAEMON_H
#define PPC_DAEMON_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "ppc_cpu.h"

/* --- the Amiga's memory, mapped at amiga + address ------------------------ */

extern uint8_t *amiga;

static inline uint32_t rd32(uint32_t a)
{
    uint32_t v;

    memcpy(&v, amiga + a, 4);
    return __builtin_bswap32(v);
}
static inline uint16_t rd16(uint32_t a)
{
    uint16_t v;

    memcpy(&v, amiga + a, 2);
    return __builtin_bswap16(v);
}
static inline uint8_t rd8(uint32_t a) { return amiga[a]; }
static inline void wr32(uint32_t a, uint32_t v)
{
    v = __builtin_bswap32(v);
    memcpy(amiga + a, &v, 4);
}
static inline void wr16(uint32_t a, uint16_t v)
{
    v = __builtin_bswap16(v);
    memcpy(amiga + a, &v, 2);
}
static inline void wr8(uint32_t a, uint8_t v) { amiga[a] = v; }
static inline char *amiga_string(uint32_t a) { return a ? (char *)amiga + a : 0; }

/* --- tasks ------------------------------------------------------------------ */

/* Native numbers past the jump table's: the code at the daemon's stubs. */
enum {
    NATIVE_RETURN = 0x100000,   /* a call from the daemon has returned */
    NATIVE_EXIT,                /* a task's code has returned */
};
enum { STOP_RETURN = 1, STOP_EXIT };

#define TASK_NAME 64

struct allocation {
    struct allocation *next;
    uint32_t address, real, size;
};

struct task {
    struct task *next;
    uint32_t id;
    uint32_t mirror;            /* the 68k task of a mirror task, 0 for others */
    uint32_t taskppc;           /* its TaskPPC in the pool */
    uint32_t stack, stack_size; /* in the pool */
    uint32_t exit_code, exit_r2;
    pthread_t thread;
    pthread_cond_t wake;
    struct ppc_cpu cpu;

    /* messages for it, from the FIFO */
    uint32_t queue[64];
    unsigned int queued;
    uint32_t waiting;           /* the call block whose reply it waits for */
    uint32_t block;             /* the call block it works for (mirror), 0 = none */
    int depth;                  /* RunPPCs in progress */

    uint32_t signals, allocated, wait_mask;
    uint32_t startup[4];        /* PowerUp: startup message, data, length, ID (AMITHLON_PPF_STARTUP) */
    int want_port;              /* PowerUp: PPCTASKTAG_MSGPORT (AMITHLON_PPF_MSGPORT) */
    uint32_t msgport;           /* and the port, once asked for */
    int priority, nice;
    int quit;                   /* the Amiga reset: stop at once */
    int independent;            /* made by CreateTaskPPC */
    struct allocation *memory;  /* AllocVecPPC's */
    uint64_t last_used;
    /* the last time its code crashed: the CPU then, the PowerUp exception
     * (EXCEPTION_*) and the address that faulted; for ppc.library's
     * exception hooks (exception_message) */
    struct ppc_cpu *crashed;
    uint32_t crash_type, crash_address;
};

/* The big lock: all daemon state; never held while PPC code runs. */
void lock(void);
void unlock(void);
void wait_on(pthread_cond_t *cond);
int wait_on_until(pthread_cond_t *cond, const struct timespec *deadline);

struct task *current_task(void);
struct task *task_of_taskppc(uint32_t taskppc);
struct task *task_by_name(const char *name);
struct task *task_by_id(uint32_t id);
struct task *first_task(void);
/* The crash of the task that mirrors the 68k task "mirror" as a PowerUp
 * ExceptionMsg (version 1) at "buffer"; 1 if there was one. With the lock. */
int exception_message(uint32_t mirror, uint32_t buffer);

/* The 68k: a call through the task's own call block, or the library's
 * process. Returns the call's result. With the lock not held. */
uint32_t call_68k(struct task *t, uint32_t kind, uint32_t args, uint32_t a, uint32_t b);
/* exec's Signal(task, mask) on the 68k. */
void signal_68k(uint32_t task, uint32_t mask);

/* Runs PPC code at "address" on the task's CPU with the given r3-r6 and
 * returns r3: for callbacks (RawDoFmtPPC). The other registers survive. */
uint32_t call_ppc(struct task *t, uint32_t address, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6);

/* Memory of the pool, for the daemon's own structures: 32-byte aligned,
 * cleared. With the lock held. */
uint32_t pool_alloc(uint32_t size);
void pool_free(uint32_t address);

/* A new independent task (CreateTaskPPC). With the lock held. */
struct task *task_create(const char *name, uint32_t code, uint32_t stack_size, const uint32_t r[11],
                         int priority);
/* Ends a task that is not the caller. With the lock held. */
void task_remove(struct task *t);
_Noreturn void task_exit_self(void);

extern uint32_t control_address, library_base, sysbase;
extern uint32_t stubs;          /* NATIVE_RETURN, NATIVE_EXIT */
extern uint32_t cpu_mhz;

/* ppc_warpos.c */
int warpos_call(struct ppc_cpu *cpu, uint32_t number);
void warpos_reset(void);
void warpos_task_gone(struct task *t);
void warpos_set_stack(struct task *t);
void warpos_init_taskppc(struct task *t, const char *name);
/* PutXMsg of the 68k to a PPC port, or (reply 1) the 68k's reply to a
 * message of PutXMsgPPC; with the lock held */
void warpos_put_from_68k(uint32_t port, uint32_t message, int reply);

/* ppc_powerup.c */
int powerup_call(struct ppc_cpu *cpu, uint32_t number);
uint32_t powerup_delete_port(uint32_t address);   /* lock held */
struct task *task_of_mirror(uint32_t process);    /* lock held; 0 if it has none */
/* A PowerUp call from ppc.library on the 68k (AMITHLON_PPC_KERNEL); lock held */
void powerup_from_68k(uint32_t request);
/* Warp3DPPC.library function "index" (ppc_w3dppc.c) */
int w3dppc_call(struct ppc_cpu *cpu, uint32_t index);

/* amithlon.ppc_trace: say every 68k call */
extern int tracing;
void say(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
