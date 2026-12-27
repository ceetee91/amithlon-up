/* SPDX-License-Identifier: MIT */
/* The PowerPC CPU's JIT (x86-64): basic blocks of PPC code become x86-64
 * code. The common integer instructions (arithmetic, logic, rotates,
 * compares, loads and stores, branches, LR and CTR) are translated; every
 * other instruction is a call of the interpreter's ppc_step for it, so
 * that both do exactly the same.
 *
 * The guest's registers stay in struct ppc_cpu: rbx holds the cpu, r12
 * the base of guest memory, r13 its size. Before an instruction that may
 * fault (a load, a store, a call), the code writes its address to cpu->pc,
 * so a fault stops at it as in the interpreter. A block ends at a branch,
 * a native call, sc, rfi, icbi or isync, after 64 instructions, or at the
 * end of a 4 KiB page.
 *
 * Each thread has its own blocks. ppc_jit_flush() (icbi, and the daemon
 * when code may have been loaded) drops every thread's blocks; their
 * memory is used again only when no block is running. */
#include "ppc_cpu.h"

#ifdef PPC_JIT
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

extern __thread int in_jit;

#define CODE_BYTES (16u << 20)
#define TABLE_BITS 16
#define MAX_BLOCK 64
#define BLOCK_ROOM 4096         /* code bytes one block may need, at most */

typedef int (*block_fn)(struct ppc_cpu *cpu);

struct entry {
    uint32_t pc;
    uint32_t count;             /* instructions */
    block_fn code;
};

struct jit {
    uint8_t *code, *free;
    struct entry table[1u << TABLE_BITS];
    unsigned int generation;
    int depth;                  /* blocks running (native calls run ppc_run again) */
};

static unsigned int generation;     /* of all threads' blocks */

void ppc_jit_flush(void)
{
    __atomic_add_fetch(&generation, 1, __ATOMIC_RELEASE);
}

int ppc_jit_enable(struct ppc_cpu *cpu)
{
    struct jit *j = calloc(1, sizeof(*j));

    if (!j)
        return -1;
    j->code = mmap(0, CODE_BYTES, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
                   -1, 0);
    if (j->code == MAP_FAILED) {
        free(j);
        return -1;
    }
    j->free = j->code;
    j->generation = __atomic_load_n(&generation, __ATOMIC_ACQUIRE);
    cpu->jit = j;
    return 0;
}

/* ---- the x86-64 code ---- */

struct out {
    uint8_t *p;
};

static void b1(struct out *o, unsigned int v) { *o->p++ = (uint8_t)v; }
static void b4(struct out *o, uint32_t v) { memcpy(o->p, &v, 4); o->p += 4; }
static void b8(struct out *o, uint64_t v) { memcpy(o->p, &v, 8); o->p += 8; }

#define GPR(n) ((uint32_t)(offsetof(struct ppc_cpu, gpr) + 4 * (n)))
#define F_PC ((uint32_t)offsetof(struct ppc_cpu, pc))
#define F_LR ((uint32_t)offsetof(struct ppc_cpu, lr))
#define F_CTR ((uint32_t)offsetof(struct ppc_cpu, ctr))
#define F_CR ((uint32_t)offsetof(struct ppc_cpu, cr))
#define F_XER ((uint32_t)offsetof(struct ppc_cpu, xer))

enum { EAX = 0, ECX = 1, EDX = 2 };

/* mov r32, [rbx + field] */
static void load_field(struct out *o, int r, uint32_t field)
{
    b1(o, 0x8b);
    b1(o, 0x83 | r << 3);
    b4(o, field);
}

/* mov [rbx + field], r32 */
static void store_field(struct out *o, int r, uint32_t field)
{
    b1(o, 0x89);
    b1(o, 0x83 | r << 3);
    b4(o, field);
}

/* mov dword [rbx + field], imm32 */
static void store_field_imm(struct out *o, uint32_t field, uint32_t v)
{
    b1(o, 0xc7);
    b1(o, 0x83);
    b4(o, field);
    b4(o, v);
}

/* op eax, [rbx + field]: add 03, or 0b, and 23, sub 2b, xor 33, cmp 3b */
static void op_field(struct out *o, unsigned int op, int r, uint32_t field)
{
    b1(o, op);
    b1(o, 0x83 | r << 3);
    b4(o, field);
}

/* op eax, imm32: add 05, or 0d, and 25, sub 2d, xor 35 */
static void op_eax_imm(struct out *o, unsigned int op, uint32_t v)
{
    b1(o, op);
    b4(o, v);
}

static void mov_imm(struct out *o, int r, uint32_t v)
{
    b1(o, 0xb8 + r);
    b4(o, v);
}

/* eax = rA, or 0 for rA 0 where the instruction says so */
static void load_ra0(struct out *o, int r, int a)
{
    if (a)
        load_field(o, r, GPR(a));
    else
        mov_imm(o, r, 0);
}

static void set_pc(struct out *o, uint32_t pc)
{
    store_field_imm(o, F_PC, pc);
}

/* The block's end: eax is the result. Jumps to it are patched later. */
struct block_out {
    struct out o;
    uint8_t *exits[MAX_BLOCK * 4];
    int nexits;
    uint8_t *faults[MAX_BLOCK * 2];
    int nfaults;
};

/* jnz/ja rel32 to the end (cc: 0x85 jnz, 0x87 ja) */
static void jump_to_end(struct block_out *b, unsigned int cc)
{
    b1(&b->o, 0x0f);
    b1(&b->o, cc);
    b->exits[b->nexits++] = b->o.p;
    b4(&b->o, 0);
}

static void jump_to_fault(struct block_out *b)
{
    b1(&b->o, 0x0f);
    b1(&b->o, 0x87);        /* ja */
    b->faults[b->nfaults++] = b->o.p;
    b4(&b->o, 0);
}

/* rax = effective address (zero-extended); faults if [ea, ea + n) is
 * outside the memory: lea rdx, [rax + n]; cmp rdx, r13; ja fault */
static void check_address(struct block_out *b, int n)
{
    b1(&b->o, 0x48); b1(&b->o, 0x8d); b1(&b->o, 0x50); b1(&b->o, (unsigned int)n);
    b1(&b->o, 0x4c); b1(&b->o, 0x39); b1(&b->o, 0xea);
    jump_to_fault(b);
}

/* CR field f from comparing eax with ecx (signed or not), and XER[SO] */
static void compare(struct out *o, int f, int is_signed)
{
    int shift = 28 - 4 * f;

    b1(o, 0x31); b1(o, 0xd2);                                   /* xor edx, edx */
    b1(o, 0x39); b1(o, 0xc8);                                   /* cmp eax, ecx */
    b1(o, 0x0f); b1(o, is_signed ? 0x9c : 0x92); b1(o, 0xc2);   /* setl/setb dl */
    b1(o, 0x0f); b1(o, is_signed ? 0x9f : 0x97); b1(o, 0xc6);   /* setg/seta dh */
    b1(o, 0x0f); b1(o, 0xb6); b1(o, 0xc2);                      /* movzx eax, dl */
    b1(o, 0xc1); b1(o, 0xe0); b1(o, 3);                         /* shl eax, 3 */
    b1(o, 0x0f); b1(o, 0xb6); b1(o, 0xce);                      /* movzx ecx, dh */
    b1(o, 0xc1); b1(o, 0xe1); b1(o, 2);                         /* shl ecx, 2 */
    b1(o, 0x09); b1(o, 0xc8);                                   /* or eax, ecx */
    b1(o, 0x75); b1(o, 3);                                      /* jnz +3 */
    b1(o, 0x83); b1(o, 0xc8); b1(o, 2);                         /* or eax, 2 (EQ) */
    load_field(o, ECX, F_XER);
    b1(o, 0xc1); b1(o, 0xe9); b1(o, 31);                        /* shr ecx, 31 */
    b1(o, 0x09); b1(o, 0xc8);                                   /* or eax, ecx */
    if (shift) {
        b1(o, 0xc1); b1(o, 0xe0); b1(o, (unsigned int)shift);   /* shl eax, shift */
    }
    load_field(o, ECX, F_CR);
    b1(o, 0x81); b1(o, 0xe1); b4(o, ~(15u << shift));           /* and ecx, ~field */
    b1(o, 0x09); b1(o, 0xc1);                                   /* or ecx, eax */
    store_field(o, ECX, F_CR);
}

/* Rc: CR0 from the result in eax */
static void record(struct out *o)
{
    mov_imm(o, ECX, 0);
    compare(o, 0, 1);
}

/* eax = ppc_step(cpu, i, pc); a stop leaves the block */
static void call_step(struct block_out *b, uint32_t i, uint32_t pc)
{
    struct out *o = &b->o;

    set_pc(o, pc);
    b1(o, 0x48); b1(o, 0x89); b1(o, 0xdf);          /* mov rdi, rbx */
    b1(o, 0xbe); b4(o, i);                          /* mov esi, i */
    b1(o, 0xba); b4(o, pc);                         /* mov edx, pc */
    b1(o, 0x48); b1(o, 0xb8); b8(o, (uint64_t)(uintptr_t)ppc_step);    /* mov rax, ppc_step */
    b1(o, 0xff); b1(o, 0xd0);                       /* call rax */
    b1(o, 0x85); b1(o, 0xc0);                       /* test eax, eax */
    jump_to_end(b, 0x85);
}

static __attribute__((noreturn)) void fault(void)
{
    ppc_fault_now();
    abort();
}

#define D(i) ((int)((i) >> 21) & 31)
#define A(i) ((int)((i) >> 16) & 31)
#define B(i) ((int)((i) >> 11) & 31)
#define SIMM(i) ((uint32_t)(int32_t)(int16_t)((i) & 0xffff))
#define UIMM(i) ((i) & 0xffffu)

static uint32_t rlw_mask(int mb, int me)
{
    uint32_t m = mb <= me ? (0xffffffffu >> mb) & (0xffffffffu << (31 - me))
                          : (0xffffffffu >> mb) | (0xffffffffu << (31 - me));
    return m;
}

#define F_SWAP_START ((uint32_t)offsetof(struct ppc_cpu, swap_start))
#define F_SWAP_SIZE ((uint32_t)offsetof(struct ppc_cpu, swap_size))
#define F_SCRATCH ((uint32_t)offsetof(struct ppc_cpu, jit_scratch))

/* A load or store of n bytes at eax (after check_address): ecx is the
 * value. Loads leave it in ecx. In the swapping window (ppc_cpu.h) it is
 * ppc_swapped_access's. */
static void memory_access(struct out *o, int n, int store, int sign)
{
    uint8_t *normal, *done;

    b1(o, 0x89); b1(o, 0xc2);                                       /* mov edx, eax */
    op_field(o, 0x2b, EDX, F_SWAP_START);                           /* sub edx, [swap_start] */
    op_field(o, 0x3b, EDX, F_SWAP_SIZE);                            /* cmp edx, [swap_size] */
    b1(o, 0x0f); b1(o, 0x83);                                       /* jae normal */
    normal = o->p;
    b4(o, 0);
    store_field(o, EAX, F_SCRATCH);
    b1(o, 0x48); b1(o, 0x89); b1(o, 0xdf);                          /* mov rdi, rbx */
    b1(o, 0x89); b1(o, 0xc6);                                       /* mov esi, eax */
    b1(o, 0x89); b1(o, 0xca);                                       /* mov edx, ecx */
    mov_imm(o, ECX, (uint32_t)n | (store ? 0x100u : 0) | (sign ? 0x200u : 0));
    b1(o, 0x48); b1(o, 0xb8); b8(o, (uint64_t)(uintptr_t)ppc_swapped_access);  /* mov rax, ... */
    b1(o, 0xff); b1(o, 0xd0);                                       /* call rax */
    b1(o, 0x89); b1(o, 0xc1);                                       /* mov ecx, eax */
    load_field(o, EAX, F_SCRATCH);
    b1(o, 0xe9);                                                    /* jmp done */
    done = o->p;
    b4(o, 0);
    {
        uint32_t rel = (uint32_t)(o->p - (normal + 4));

        memcpy(normal, &rel, 4);
    }
    if (store) {
        if (n == 4) {
            b1(o, 0x0f); b1(o, 0xc9);                                       /* bswap ecx */
            b1(o, 0x41); b1(o, 0x89); b1(o, 0x0c); b1(o, 0x04);             /* mov [r12+rax], ecx */
        } else if (n == 2) {
            b1(o, 0x66); b1(o, 0xc1); b1(o, 0xc1); b1(o, 8);                /* rol cx, 8 */
            b1(o, 0x66); b1(o, 0x41); b1(o, 0x89); b1(o, 0x0c); b1(o, 0x04); /* mov [r12+rax], cx */
        } else {
            b1(o, 0x41); b1(o, 0x88); b1(o, 0x0c); b1(o, 0x04);             /* mov [r12+rax], cl */
        }
    } else if (n == 4) {
        b1(o, 0x41); b1(o, 0x8b); b1(o, 0x0c); b1(o, 0x04);                 /* mov ecx, [r12+rax] */
        b1(o, 0x0f); b1(o, 0xc9);                                           /* bswap ecx */
    } else if (n == 2) {
        b1(o, 0x41); b1(o, 0x0f); b1(o, 0xb7); b1(o, 0x0c); b1(o, 0x04);    /* movzx ecx, word [r12+rax] */
        b1(o, 0x66); b1(o, 0xc1); b1(o, 0xc1); b1(o, 8);                    /* rol cx, 8 */
        if (sign) {
            b1(o, 0x0f); b1(o, 0xbf); b1(o, 0xc9);                          /* movsx ecx, cx */
        }
    } else {
        b1(o, 0x41); b1(o, 0x0f); b1(o, 0xb6); b1(o, 0x0c); b1(o, 0x04);    /* movzx ecx, byte [r12+rax] */
    }
    {
        uint32_t rel = (uint32_t)(o->p - (done + 4));

        memcpy(done, &rel, 4);
    }
}

/* d: register, update: the form writes ea back to rA */
static int load_store(struct block_out *b, uint32_t i, uint32_t pc, int n, int store, int sign, int update,
                      int indexed)
{
    struct out *o = &b->o;
    int d = D(i), a = A(i);

    if (update && (a == 0 || (!store && a == d)))
        return 0;       /* invalid forms: the interpreter decides */
    set_pc(o, pc);
    if (update)
        load_field(o, EAX, GPR(a));
    else
        load_ra0(o, EAX, a);
    if (indexed)
        op_field(o, 0x03, EAX, GPR(B(i)));
    else if (SIMM(i))
        op_eax_imm(o, 0x05, SIMM(i));
    check_address(b, n);
    if (store)
        load_field(o, ECX, GPR(d));
    memory_access(o, n, store, sign);
    if (!store)
        store_field(o, ECX, GPR(d));
    if (update)
        store_field(o, EAX, GPR(a));
    return 1;
}

/* bc / bclr / bcctr: what branch_taken decides, then pc. "target" is in
 * eax for the register forms. Ends the block. */
static void conditional(struct block_out *b, uint32_t bo, uint32_t bi, int use_ctr, uint32_t fall)
{
    struct out *o = &b->o;
    uint8_t *skip[2];
    int n = 0;

    /* esi = the target, kept over the tests */
    b1(o, 0x89); b1(o, 0xc6);                               /* mov esi, eax */
    set_pc(o, fall);
    if (use_ctr && !(bo & 4)) {
        b1(o, 0x83); b1(o, 0xab); b4(o, F_CTR); b1(o, 1);   /* sub dword [rbx+ctr], 1 */
        b1(o, 0x0f); b1(o, bo & 2 ? 0x85 : 0x84);           /* jnz / jz: not taken */
        skip[n++] = o->p;
        b4(o, 0);
    }
    if (!(bo & 16)) {
        b1(o, 0x0f); b1(o, 0xba); b1(o, 0xa3); b4(o, F_CR); b1(o, 31 - bi);  /* bt dword [rbx+cr], 31-bi */
        b1(o, 0x0f); b1(o, bo & 8 ? 0x83 : 0x82);           /* jnc / jc: not taken */
        skip[n++] = o->p;
        b4(o, 0);
    }
    store_field(o, 6 /* esi */, F_PC);
    for (int k = 0; k < n; ++k) {
        int32_t rel = (int32_t)(o->p - (skip[k] + 4));

        memcpy(skip[k], &rel, 4);
    }
    mov_imm(o, EAX, 0);
}

/* One instruction: 1 translated and the block goes on, 2 translated and
 * the block ends, 0 not translated (it becomes a ppc_step call). */
static int translate(struct block_out *b, uint32_t i, uint32_t pc)
{
    struct out *o = &b->o;
    int d = D(i), a = A(i), rb = B(i);

    switch (i >> 26) {
    case 7:     /* mulli */
        load_field(o, EAX, GPR(a));
        b1(o, 0x69); b1(o, 0xc0); b4(o, SIMM(i));      /* imul eax, eax, imm */
        store_field(o, EAX, GPR(d));
        return 1;
    case 10:    /* cmpli */
    case 11:    /* cmpi */
        if (d & 3)
            return 0;
        load_field(o, EAX, GPR(a));
        mov_imm(o, ECX, (i >> 26) == 10 ? UIMM(i) : SIMM(i));
        compare(o, d >> 2, (i >> 26) == 11);
        return 1;
    case 14:    /* addi */
    case 15:    /* addis */
        load_ra0(o, EAX, a);
        if ((i >> 26) == 14 ? SIMM(i) : UIMM(i))
            op_eax_imm(o, 0x05, (i >> 26) == 14 ? SIMM(i) : UIMM(i) << 16);
        store_field(o, EAX, GPR(d));
        return 1;
    case 16: {  /* bc */
        uint32_t target = SIMM(i & 0xfffc);

        if (!(i & 2))
            target += pc;
        if (i & 1)
            store_field_imm(o, F_LR, pc + 4);
        mov_imm(o, EAX, target);
        conditional(b, (uint32_t)d, (uint32_t)a, 1, pc + 4);
        return 2;
    }
    case 18: {  /* b */
        uint32_t target = (uint32_t)((int32_t)(i << 6) >> 6) & ~3u;

        if (!(i & 2))
            target += pc;
        if (i & 1)
            store_field_imm(o, F_LR, pc + 4);
        set_pc(o, target);
        mov_imm(o, EAX, 0);
        return 2;
    }
    case 19:
        switch ((i >> 1) & 0x3ff) {
        case 16:    /* bclr */
        case 528:   /* bcctr */
            if (((i >> 1) & 0x3ff) == 528 && !(d & 4))
                return 0;   /* bcctr that counts: invalid */
            load_field(o, EAX, ((i >> 1) & 0x3ff) == 16 ? F_LR : F_CTR);
            op_eax_imm(o, 0x25, ~3u);
            if (i & 1)
                store_field_imm(o, F_LR, pc + 4);
            conditional(b, (uint32_t)d, (uint32_t)a, ((i >> 1) & 0x3ff) == 16, pc + 4);
            return 2;
        }
        return 0;
    case 20: {  /* rlwimi */
        uint32_t m = rlw_mask((int)((i >> 6) & 31), (int)((i >> 1) & 31));

        load_field(o, EAX, GPR(d));
        if (rb) {
            b1(o, 0xc1); b1(o, 0xc0); b1(o, (unsigned int)rb);  /* rol eax, sh */
        }
        op_eax_imm(o, 0x25, m);
        load_field(o, ECX, GPR(a));
        b1(o, 0x81); b1(o, 0xe1); b4(o, ~m);                  /* and ecx, ~m */
        b1(o, 0x09); b1(o, 0xc8);                             /* or eax, ecx */
        store_field(o, EAX, GPR(a));
        if (i & 1)
            record(o);
        return 1;
    }
    case 21: {  /* rlwinm */
        uint32_t m = rlw_mask((int)((i >> 6) & 31), (int)((i >> 1) & 31));

        load_field(o, EAX, GPR(d));
        if (rb) {
            b1(o, 0xc1); b1(o, 0xc0); b1(o, (unsigned int)rb);
        }
        if (m != 0xffffffffu)
            op_eax_imm(o, 0x25, m);
        store_field(o, EAX, GPR(a));
        if (i & 1)
            record(o);
        return 1;
    }
    case 23: {  /* rlwnm */
        uint32_t m = rlw_mask((int)((i >> 6) & 31), (int)((i >> 1) & 31));

        load_field(o, EAX, GPR(d));
        load_field(o, ECX, GPR(rb));
        b1(o, 0xd3); b1(o, 0xc0);                              /* rol eax, cl */
        op_eax_imm(o, 0x25, m);
        store_field(o, EAX, GPR(a));
        if (i & 1)
            record(o);
        return 1;
    }
    case 24:    /* ori */
    case 25:    /* oris */
    case 26:    /* xori */
    case 27:    /* xoris */
    case 28:    /* andi. */
    case 29: {  /* andis. */
        static const unsigned int ops[] = {0x0d, 0x0d, 0x35, 0x35, 0x25, 0x25};
        uint32_t v = (i >> 26) & 1 ? UIMM(i) << 16 : UIMM(i);

        load_field(o, EAX, GPR(d));
        op_eax_imm(o, ops[(i >> 26) - 24], v);
        store_field(o, EAX, GPR(a));
        if ((i >> 26) >= 28)
            record(o);
        return 1;
    }
    case 31: {
        int rc = (int)(i & 1);

        switch ((i >> 1) & 0x3ff) {
        case 0:     /* cmp */
        case 32:    /* cmpl */
            if (d & 3)
                return 0;
            load_field(o, EAX, GPR(a));
            load_field(o, ECX, GPR(rb));
            compare(o, d >> 2, ((i >> 1) & 0x3ff) == 0);
            return 1;
        case 266:   /* add */
            load_field(o, EAX, GPR(a));
            op_field(o, 0x03, EAX, GPR(rb));
            store_field(o, EAX, GPR(d));
            if (rc)
                record(o);
            return 1;
        case 40:    /* subf: rB - rA */
            load_field(o, EAX, GPR(rb));
            op_field(o, 0x2b, EAX, GPR(a));
            store_field(o, EAX, GPR(d));
            if (rc)
                record(o);
            return 1;
        case 104:   /* neg */
            load_field(o, EAX, GPR(a));
            b1(o, 0xf7); b1(o, 0xd8);
            store_field(o, EAX, GPR(d));
            if (rc)
                record(o);
            return 1;
        case 235:   /* mullw */
            load_field(o, EAX, GPR(a));
            b1(o, 0x0f); b1(o, 0xaf); b1(o, 0x83); b4(o, GPR(rb));    /* imul eax, [rbx+rB] */
            store_field(o, EAX, GPR(d));
            if (rc)
                record(o);
            return 1;
        case 75:    /* mulhw */
        case 11:    /* mulhwu */
            load_field(o, EAX, GPR(a));
            b1(o, 0xf7); b1(o, ((i >> 1) & 0x3ff) == 75 ? 0xab : 0xa3); b4(o, GPR(rb));   /* imul/mul dword [rbx+rB] */
            store_field(o, EDX, GPR(d));
            if (rc) {
                b1(o, 0x89); b1(o, 0xd0);                              /* mov eax, edx */
                record(o);
            }
            return 1;
        case 28:    /* and */
        case 444:   /* or */
        case 316:   /* xor */
        case 60:    /* andc */
        case 412:   /* orc */
        case 124:   /* nor */
        case 476:   /* nand */
        case 284: { /* eqv */
            unsigned int x = (i >> 1) & 0x3ff;

            load_field(o, EAX, GPR(d));
            if (x == 60 || x == 412) {
                load_field(o, ECX, GPR(rb));
                b1(o, 0xf7); b1(o, 0xd1);                              /* not ecx */
                b1(o, x == 60 ? 0x21 : 0x09); b1(o, 0xc8);             /* and/or eax, ecx */
            } else {
                op_field(o, x == 28 || x == 476 ? 0x23 : x == 444 || x == 124 ? 0x0b : 0x33, EAX, GPR(rb));
                if (x == 124 || x == 476 || x == 284) {
                    b1(o, 0xf7); b1(o, 0xd0);                          /* not eax */
                }
            }
            store_field(o, EAX, GPR(a));
            if (rc)
                record(o);
            return 1;
        }
        case 24:    /* slw */
        case 536: { /* srw */
            load_field(o, EAX, GPR(d));
            load_field(o, ECX, GPR(rb));
            b1(o, 0xf6); b1(o, 0xc1); b1(o, 0x20);                     /* test cl, 32 */
            b1(o, 0x74); b1(o, 4);                                     /* jz +4 */
            b1(o, 0x31); b1(o, 0xc0);                                  /* xor eax, eax */
            b1(o, 0xeb); b1(o, 2);                                     /* jmp +2 */
            b1(o, 0xd3); b1(o, ((i >> 1) & 0x3ff) == 24 ? 0xe0 : 0xe8);    /* shl/shr eax, cl */
            store_field(o, EAX, GPR(a));
            if (rc)
                record(o);
            return 1;
        }
        case 954:   /* extsb */
        case 922:   /* extsh */
            load_field(o, EAX, GPR(d));
            b1(o, 0x0f); b1(o, ((i >> 1) & 0x3ff) == 954 ? 0xbe : 0xbf); b1(o, 0xc0);     /* movsx eax, al/ax */
            store_field(o, EAX, GPR(a));
            if (rc)
                record(o);
            return 1;
        case 19:    /* mfcr */
            load_field(o, EAX, F_CR);
            store_field(o, EAX, GPR(d));
            return 1;
        case 339:   /* mfspr */
        case 467: { /* mtspr */
            int spr = ((int)(i >> 16) & 31) | ((int)(i >> 11) & 31) << 5;
            uint32_t field = spr == 8 ? F_LR : spr == 9 ? F_CTR : 0;

            if (!field)
                return 0;
            if (((i >> 1) & 0x3ff) == 339) {
                load_field(o, EAX, field);
                store_field(o, EAX, GPR(d));
            } else {
                load_field(o, EAX, GPR(d));
                store_field(o, EAX, field);
            }
            return 1;
        }
        case 23: return load_store(b, i, pc, 4, 0, 0, 0, 1);      /* lwzx */
        case 55: return load_store(b, i, pc, 4, 0, 0, 1, 1);      /* lwzux */
        case 87: return load_store(b, i, pc, 1, 0, 0, 0, 1);      /* lbzx */
        case 119: return load_store(b, i, pc, 1, 0, 0, 1, 1);     /* lbzux */
        case 279: return load_store(b, i, pc, 2, 0, 0, 0, 1);     /* lhzx */
        case 343: return load_store(b, i, pc, 2, 0, 1, 0, 1);     /* lhax */
        case 151: return load_store(b, i, pc, 4, 1, 0, 0, 1);     /* stwx */
        case 183: return load_store(b, i, pc, 4, 1, 0, 1, 1);     /* stwux */
        case 215: return load_store(b, i, pc, 1, 1, 0, 0, 1);     /* stbx */
        case 407: return load_store(b, i, pc, 2, 1, 0, 0, 1);     /* sthx */
        }
        return 0;
    }
    case 32: return load_store(b, i, pc, 4, 0, 0, 0, 0);  /* lwz */
    case 33: return load_store(b, i, pc, 4, 0, 0, 1, 0);  /* lwzu */
    case 34: return load_store(b, i, pc, 1, 0, 0, 0, 0);  /* lbz */
    case 35: return load_store(b, i, pc, 1, 0, 0, 1, 0);  /* lbzu */
    case 36: return load_store(b, i, pc, 4, 1, 0, 0, 0);  /* stw */
    case 37: return load_store(b, i, pc, 4, 1, 0, 1, 0);  /* stwu */
    case 38: return load_store(b, i, pc, 1, 1, 0, 0, 0);  /* stb */
    case 39: return load_store(b, i, pc, 1, 1, 0, 1, 0);  /* stbu */
    case 40: return load_store(b, i, pc, 2, 0, 0, 0, 0);  /* lhz */
    case 41: return load_store(b, i, pc, 2, 0, 0, 1, 0);  /* lhzu */
    case 42: return load_store(b, i, pc, 2, 0, 1, 0, 0);  /* lha */
    case 43: return load_store(b, i, pc, 2, 0, 1, 1, 0);  /* lhau */
    case 44: return load_store(b, i, pc, 2, 1, 0, 0, 0);  /* sth */
    case 45: return load_store(b, i, pc, 2, 1, 0, 1, 0);  /* sthu */
    }
    return 0;
}

/* Instructions after which a block ends, run by ppc_step. */
static int ends_block(uint32_t i)
{
    switch (i >> 26) {
    case 1: case 16: case 17: case 18:
        return 1;
    case 19:
        switch ((i >> 1) & 0x3ff) {
        case 16: case 528: case 50: case 150:     /* bclr bcctr rfi isync */
            return 1;
        }
        return 0;
    case 31:
        return ((i >> 1) & 0x3ff) == 982 || ((i >> 1) & 0x3ff) == 146;     /* icbi, mtmsr */
    }
    return 0;
}

static struct entry *compile(struct jit *j, struct ppc_cpu *cpu, uint32_t pc)
{
    struct block_out b;
    struct out *o = &b.o;
    struct entry *e = &j->table[(pc >> 2) & ((1u << TABLE_BITS) - 1)];
    uint32_t at = pc, count = 0;

    if ((size_t)(j->free - j->code) + BLOCK_ROOM > CODE_BYTES)
        return 0;
    b.o.p = j->free;
    b.nexits = b.nfaults = 0;
    /* push rbx, r12, r13; rbx = cpu; r12 = base; r13 = size */
    b1(o, 0x53); b1(o, 0x41); b1(o, 0x54); b1(o, 0x41); b1(o, 0x55);
    b1(o, 0x48); b1(o, 0x89); b1(o, 0xfb);
    b1(o, 0x4c); b1(o, 0x8b); b1(o, 0xa3); b4(o, (uint32_t)offsetof(struct ppc_cpu, base));
    b1(o, 0x4c); b1(o, 0x8b); b1(o, 0xab); b4(o, (uint32_t)offsetof(struct ppc_cpu, size));
    for (;;) {
        uint32_t i;
        int r;

        if ((uint64_t)at + 4 > cpu->size)
            break;
        i = ppc_read32(cpu, at);
        ++count;
        r = translate(&b, i, at);
        if (r == 0) {
            call_step(&b, i, at);
            if (ends_block(i)) {
                mov_imm(o, EAX, 0);
                break;
            }
        } else if (r == 2) {
            break;
        }
        at += 4;
        if (count >= MAX_BLOCK || (at & 0xfff) == 0 || (size_t)(o->p - j->free) > BLOCK_ROOM - 256) {
            set_pc(o, at);
            mov_imm(o, EAX, 0);
            break;
        }
    }
    if (!count)
        return 0;
    /* the end: pop r13, r12, rbx; ret */
    for (int k = 0; k < b.nexits; ++k) {
        int32_t rel = (int32_t)(o->p - (b.exits[k] + 4));

        memcpy(b.exits[k], &rel, 4);
    }
    b1(o, 0x41); b1(o, 0x5d); b1(o, 0x41); b1(o, 0x5c); b1(o, 0x5b); b1(o, 0xc3);
    if (b.nfaults) {
        for (int k = 0; k < b.nfaults; ++k) {
            int32_t rel = (int32_t)(o->p - (b.faults[k] + 4));

            memcpy(b.faults[k], &rel, 4);
        }
        b1(o, 0x48); b1(o, 0xb8); b8(o, (uint64_t)(uintptr_t)fault);  /* mov rax, fault */
        b1(o, 0xff); b1(o, 0xd0);                                     /* call rax */
    }
    e->pc = pc;
    e->count = count;
    e->code = (block_fn)(void *)j->free;
    j->free = (uint8_t *)(((uintptr_t)o->p + 15) & ~(uintptr_t)15);
    return e;
}

int ppc_jit_depth(struct ppc_cpu *cpu, int set)
{
    struct jit *j = cpu->jit;

    if (set >= 0)
        j->depth = set;
    return j->depth;
}

static void drop_all(struct jit *j)
{
    memset(j->table, 0, sizeof(j->table));
    if (j->depth == 0)
        j->free = j->code;
}

int ppc_jit_run(struct ppc_cpu *cpu, uint64_t *done, uint64_t limit)
{
    struct jit *j = cpu->jit;
    int r = 0;

    while (*done < limit) {
        uint32_t pc = cpu->pc;
        struct entry *e;
        unsigned int now = __atomic_load_n(&generation, __ATOMIC_ACQUIRE);

        if (now != j->generation) {
            j->generation = now;
            drop_all(j);
        }
        e = &j->table[(pc >> 2) & ((1u << TABLE_BITS) - 1)];
        if (!e->code || e->pc != pc) {
            e = compile(j, cpu, pc);
            if (!e && j->depth == 0) {
                drop_all(j);
                j->free = j->code;
                e = compile(j, cpu, pc);
            }
            if (!e) {
                /* no room while blocks run below: this one interpreted */
                uint32_t i = ppc_read32(cpu, pc);

                if ((uint64_t)pc + 4 > cpu->size)
                    return PPC_FAULT;
                ++*done;
                r = ppc_step(cpu, i, pc);
                if (r)
                    return r;
                continue;
            }
        }
        {
            int outer = in_jit;

            ++j->depth;
            in_jit = 1;
            r = e->code(cpu);
            in_jit = outer;
            --j->depth;
        }
        *done += e->count;
        if (r)
            return r;
    }
    return 0;
}
#else
/* no JIT for this host: everything interpreted */
void ppc_jit_flush(void)
{
}

int ppc_jit_enable(struct ppc_cpu *cpu)
{
    (void)cpu;
    return -1;
}
#endif
