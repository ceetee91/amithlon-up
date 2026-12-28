/* SPDX-License-Identifier: MIT */
/* What the WarpOS side (ppc_warpos.c) and the PowerUp side
 * (ppc_powerup.c) of amithlon-ppc share: exec's lists and tags on Amiga
 * memory, RawDoFmt, memory, signals, semaphores, 68k calls. */
#ifndef PPC_KERNEL_H
#define PPC_KERNEL_H

#include <time.h>
#include "ppc_daemon.h"

void list_new(uint32_t l);
void list_add_head(uint32_t l, uint32_t n);
void list_add_tail(uint32_t l, uint32_t n);
void list_remove(uint32_t n);
uint32_t list_rem_head(uint32_t l);
uint32_t list_rem_tail(uint32_t l);
void list_insert(uint32_t l, uint32_t n, uint32_t pred);
void list_enqueue(uint32_t l, uint32_t n);
uint32_t list_find_name(uint32_t start, const char *name);
int list_empty(uint32_t l);

uint32_t tag_next(uint32_t *list);
uint32_t tag_find(uint32_t tag, uint32_t list);
uint32_t tag_data(uint32_t tag, uint32_t fallback, uint32_t list);

/* Where formatted text goes. */
struct sink {
    struct task *t;
    uint32_t proc, data;        /* PPC PutChProc and its data, or a buffer at data */
    char *text;                 /* or into this */
    size_t used, size;
};
void sink_put(struct sink *s, char c);
uint32_t raw_do_fmt(struct sink *s, uint32_t format, uint32_t data);

/* AllocVecPPC: 68k AllocVec, aligned; owned by the task (or a pool). */
uint32_t alloc_vec(struct task *t, uint32_t size, uint32_t attributes, uint32_t align, uint32_t pool);
void free_vec(struct task *t, uint32_t address);
void free_all(struct task *t, uint32_t owner, uint32_t pool);

/* With the lock held. */
void signal_task(struct task *t, uint32_t mask);
uint32_t warpos_create_task(uint32_t tags, uint32_t r2);
uint32_t wait_signals(struct task *t, uint32_t mask, const struct timespec *deadline);
int alloc_signal(struct task *t, int32_t number);
void deadline_after(struct timespec *deadline, uint32_t micros);

/* With the lock held. */
void semaphore_init(uint32_t address);
int semaphore_obtain(struct task *t, uint32_t address, int shared, int try, const struct timespec *deadline);
void semaphore_release(struct task *t, uint32_t address);
uint32_t semaphore_find(const char *name);

void sys_time(uint32_t timeval);

/* A 68k function: base + lvo (or "code" if lvo is 0), d0-d7/a0-a6 from
 * regs, which get the results back; a6 = base if regs[14] is 0. Returns d0. */
uint32_t function_68k(struct task *t, uint32_t base, int32_t lvo, uint32_t code, uint32_t regs[15]);
void w3d_context_fix(struct task *t, uint32_t context);

#endif
