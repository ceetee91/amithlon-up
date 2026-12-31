/* SPDX-License-Identifier: MIT */
/* A PowerPC CPU: the 32-bit user instruction set with the FPU, as the
 * 603e and 604e of the Amiga's PPC cards have it, and the supervisor
 * instructions their programs use. Memory is one flat range: guest
 * address a is host address base + a, big-endian. */
#ifndef PPC_CPU_H
#define PPC_CPU_H

#include <stdint.h>

/* Why ppc_run returned. */
enum ppc_stop {
    PPC_LIMIT,          /* ran the number of instructions it was given */
    PPC_NATIVE,         /* a native call asked to stop (its handler's result) */
    PPC_SYSCALL,        /* sc, and the handler asked to stop */
    PPC_ILLEGAL,        /* an instruction it does not know; pc is at it */
    PPC_TRAP,           /* tw/twi trapped; pc is at it */
    PPC_FAULT,          /* an address outside the memory; pc is at the instruction */
};

/* The native call: primary opcode 1, the other 26 bits are its number. */
#define PPC_NATIVE_OPCODE 0x04000000u
#define PPC_NATIVE_CALL(n) (PPC_NATIVE_OPCODE | ((n) & 0x03ffffffu))

struct ppc_cpu {
    uint32_t gpr[32];
    uint64_t fpr[32];           /* the bits of the doubles */
    uint32_t pc, lr, ctr, xer, cr, fpscr, msr;
    uint32_t srr0, srr1, pvr;
    uint32_t spr[1024];         /* the others, as written */
    uint32_t sr[16];

    uint8_t *base;              /* host address of guest address 0 */
    uint64_t size;              /* guest addresses [0, size) are memory */

    uint32_t reserve_address, reserve_value;
    int reserved;

    uint64_t tb_hz;             /* time base frequency */
    int64_t tb_offset;          /* time base = host clock in ticks + offset */

    /* Handlers return 0 to go on, anything else to stop ppc_run. The
     * native handler finds pc at the instruction after the call. */
    int (*native)(struct ppc_cpu *cpu, uint32_t number);
    int (*syscall)(struct ppc_cpu *cpu);
    int stop_value;             /* what the handler returned */
    /* A handler is running, for the call or sc at call_pc: a fault in it
     * stops ppc_run with pc there, so that the call can be made again. */
    int in_call;
    uint32_t call_pc;
    void *user;

    /* A byte-swapping window, as on the graphics cards of PPC Amigas: in
     * [swap_start, swap_start + swap_size) every 16 bits are stored with
     * their bytes swapped, guest byte a being host byte a ^ 1. Size 0: none. */
    uint32_t swap_start, swap_size;
    uint32_t jit_scratch;       /* the JIT's, over a call */

    uint64_t instructions;      /* executed, in all */
    void *jit;                  /* the JIT's blocks (ppc_jit_enable), or 0: interpreted */
};

void ppc_reset(struct ppc_cpu *cpu, uint8_t *base, uint64_t size);
enum ppc_stop ppc_run(struct ppc_cpu *cpu, uint64_t limit);

/* The JIT (ppc_jit.c, x86-64 only; PPC_NO_JIT leaves it out). After
 * ppc_reset: ppc_jit_enable makes ppc_run translate code for this CPU.
 * ppc_jit_flush makes every CPU compare its translations with the code in
 * memory before it uses them again: call it when PPC code may have changed
 * (icbi does). */
#if defined(__x86_64__) && !defined(PPC_NO_JIT)
#define PPC_JIT 1
#endif
int ppc_jit_enable(struct ppc_cpu *cpu);
void ppc_jit_flush(void);
/* For the JIT: one instruction i at pc, as the interpreter does it. */
int ppc_step(struct ppc_cpu *cpu, uint32_t i, uint32_t pc);
int ppc_jit_run(struct ppc_cpu *cpu, uint64_t *done, uint64_t limit);
int ppc_jit_depth(struct ppc_cpu *cpu, int set);

/* For the JIT: a load or store in the swapping window. how: the size in
 * bytes, | 0x100 for a store, | 0x200 for a sign-extended load. Returns
 * the value loaded. */
uint32_t ppc_swapped_access(struct ppc_cpu *cpu, uint32_t address, uint32_t value, uint32_t how);

/* For the handlers: the guest's memory, big-endian. */
uint32_t ppc_read32(struct ppc_cpu *cpu, uint32_t address);
void ppc_write32(struct ppc_cpu *cpu, uint32_t address, uint32_t value);
double ppc_fpr(const struct ppc_cpu *cpu, int n);
void ppc_set_fpr(struct ppc_cpu *cpu, int n, double value);
uint32_t ppc_time_base_low(struct ppc_cpu *cpu);
uint64_t ppc_time_base(struct ppc_cpu *cpu);

/* For a SIGSEGV handler installed with SA_NODEFER, on the thread in
 * ppc_run: ends ppc_run with PPC_FAULT, pc at the instruction. Returns 0,
 * and does nothing, outside ppc_run. */
int ppc_fault_now(void);

/* The interpreter's store watch (a debugging aid; the JIT's stores pass by) */
extern uint32_t ppc_watch_start, ppc_watch_size;
extern void (*ppc_watch_hook)(struct ppc_cpu *cpu, uint32_t address, unsigned int bytes,
                              uint64_t value);

#endif
