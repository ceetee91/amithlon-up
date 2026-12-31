/* SPDX-License-Identifier: MIT */
/* The PPC CPU's JIT against its interpreter: the same code from the same
 * state on both, then registers, stop reason and memory must be the same.
 *   forms      single instructions the JIT translates, with chosen operands
 *              (every CR logic instruction with every three bits)
 *   addresses  every load and store at the memory's end, at 4 GiB and at the
 *              edges of the byte-swapping window
 *   holes      the same at a hole in the host's memory (SIGSEGV, as in the
 *              daemon), and code in a hole that was translated before
 *   sequences  random code of up to 70 instructions, with branches
 *   flushes    code written again with the same and with other words, then
 *              flushed; also in a nested run, by another thread, and until
 *              the JIT's buffer is full
 *     cc -O2 -pthread -o jit_test jit_test.c ../../userspace/ppc/ppc_cpu.c ../../userspace/ppc/ppc_jit.c -lm
 *     jit_test [SEQUENCES [SEED]]    exits 0 when nothing differs (x86-64 only) */
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../../userspace/ppc/ppc_cpu.h"

#define MEMORY (4u << 20)
#define CODE 0x10000u           /* the code under test: up to DATA */
#define DATA 0x100000u
#define WINDOW 0x300000u

#define FORM_D(op, d, a, imm) ((uint32_t)(op) << 26 | (uint32_t)(d) << 21 | (uint32_t)(a) << 16 | ((uint32_t)(imm) & 0xffffu))
#define FORM_X(op, d, a, b, xo, rc) \
    ((uint32_t)(op) << 26 | (uint32_t)(d) << 21 | (uint32_t)(a) << 16 | (uint32_t)(b) << 11 | (uint32_t)(xo) << 1 | (uint32_t)(rc))
#define SC 0x44000002u
#define BLR 0x4e800020u
#define ICBI(a) FORM_X(31, 0, 0, a, 982, 0)
#define COUNT(t) (sizeof(t) / sizeof((t)[0]))
#define PICK(t) ((t)[rnd() % COUNT(t)])

static struct ppc_cpu ic, jc;   /* the interpreter's CPU and the JIT's */
static int failures;
static uint64_t state;

static uint32_t rnd(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return (uint32_t)(state >> 16);
}

static const uint32_t values[] = {0, 1, 2, 3, 31, 32, 33, 0x7f, 0x80, 0x7fff, 0x8000, 0xffff, 0x10000, 0x12345678,
                                  0x40000000, 0x7ffffffe, 0x7fffffff, 0x80000000, 0x80000001, 0xaaaaaaaa,
                                  0xffff8000, 0xfffffffe, 0xffffffff};

static uint32_t value(void) { return rnd() % 4 ? rnd() : PICK(values); }

static int sys(struct ppc_cpu *cpu)
{
    (void)cpu;
    return 1;
}

static void both(uint32_t address, uint32_t w)
{
    ppc_write32(&ic, address, w);
    ppc_write32(&jc, address, w);
}

static void random_state(void)
{
    for (int k = 0; k < 32; ++k) {
        ic.gpr[k] = value();
        ic.fpr[k] = (uint64_t)value() << 32 | value();
    }
    ic.cr = rnd();
    ic.xer = rnd() & 0xe000007fu;
    ic.lr = rnd();
    ic.ctr = rnd() % 4 ? rnd() : rnd() % 3;
    ic.fpscr = rnd() % 4 ? 0 : rnd() & 0xf3;
    ic.reserved = 0;
}

/* Both from ic's state at pc. With code: it is that long, and when the run
 * wrote over it (without a flush: anything may happen) nothing is compared
 * and the result is 1. */
static int run_both(uint32_t pc, const char *what, uint32_t i, uint32_t code)
{
    static uint8_t keep[2048];
    int a, b;
    uint8_t *base = jc.base;
    void *jit = jc.jit;

    ic.pc = pc;
    jc = ic;
    jc.base = base;
    jc.jit = jit;
    memcpy(keep, ic.base + pc, code);
    a = ppc_run(&ic, 100000);
    b = ppc_run(&jc, 100000);
    if (memcmp(keep, ic.base + pc, code) || memcmp(keep, jc.base + pc, code))
        return 1;
    if (a == b && !memcmp(ic.gpr, jc.gpr, sizeof(ic.gpr)) && !memcmp(ic.fpr, jc.fpr, sizeof(ic.fpr)) &&
        ic.pc == jc.pc && ic.lr == jc.lr && ic.ctr == jc.ctr && ic.cr == jc.cr && ic.xer == jc.xer &&
        ic.fpscr == jc.fpscr)
        return 0;
    if (++failures <= 20) {
        printf("DIFFERENT %s %08x at %08x: stop %d/%d pc %08x/%08x cr %08x/%08x xer %08x/%08x lr %08x/%08x "
               "ctr %08x/%08x fpscr %08x/%08x\n", what, i, pc, a, b, ic.pc, jc.pc, ic.cr, jc.cr, ic.xer, jc.xer,
               ic.lr, jc.lr, ic.ctr, jc.ctr, ic.fpscr, jc.fpscr);
        for (int k = 0; k < 32; ++k) {
            if (ic.gpr[k] != jc.gpr[k])
                printf("    r%d %08x/%08x\n", k, ic.gpr[k], jc.gpr[k]);
            if (ic.fpr[k] != jc.fpr[k])
                printf("    f%d %016llx/%016llx\n", k, (unsigned long long)ic.fpr[k], (unsigned long long)jc.fpr[k]);
        }
    }
    return 0;
}

static void same_memory(const char *what)
{
    if (!memcmp(ic.base, jc.base, MEMORY))
        return;
    if (++failures <= 20)
        for (uint32_t a = 0; a < MEMORY; ++a)
            if (ic.base[a] != jc.base[a]) {
                printf("DIFFERENT memory after %s, at %08x: %02x/%02x\n", what, a, ic.base[a], jc.base[a]);
                break;
            }
    memcpy(jc.base, ic.base, MEMORY);
}

/* ---- forms ---- */

static uint32_t place = CODE;

/* One instruction, from the present state of ic. */
static void one(uint32_t i, const char *what)
{
    if (place + 8 > DATA) {
        ppc_jit_flush();
        place = CODE;
    }
    both(place, i);
    both(place + 4, SC);
    run_both(place, what, i, 0);
    place += 8;
}

static void forms(void)
{
    static const int cr_ops[] = {33, 129, 193, 225, 257, 289, 417, 449};
    static const int carry[] = {10, 138, 234, 202, 8, 136, 232, 200, 266, 40, 104};
    static const int hints[] = {54, 86, 246, 278, 470};
    static const int moves[] = {40, 72, 136, 264};
    unsigned long n = 0;

    for (unsigned int k = 0; k < COUNT(cr_ops); ++k)
        for (uint32_t bits = 0; bits < 1u << 15; ++bits, ++n) {
            random_state();
            one(19u << 26 | bits << 11 | (uint32_t)cr_ops[k] << 1, "CR logic");
        }
    for (int d = 0; d < 8; ++d)
        for (int s = 0; s < 8; ++s, ++n) {
            random_state();
            one(FORM_X(19, d << 2 | (rnd() & 3), s << 2 | (rnd() & 3), 0, 0, 0), "mcrf");
        }
    for (uint32_t m = 0; m < 256; ++m)
        for (int k = 0; k < 8; ++k, ++n) {
            random_state();
            one(31u << 26 | (rnd() & 31) << 21 | m << 12 | 144u << 1, "mtcrf");
        }
    for (int sh = 0; sh < 32; ++sh)
        for (unsigned int v = 0; v < COUNT(values) + 40; ++v)
            for (int k = 0; k < 4; ++k, ++n) {
                int s = (int)(rnd() & 31), a = rnd() % 4 ? (int)(rnd() & 31) : s;

                random_state();
                ic.gpr[s] = v < COUNT(values) ? values[v] : v % 2 ? rnd() : rnd() << (rnd() & 31);
                one(FORM_X(31, s, a, sh, 824, k & 1), "srawi");
            }
    for (int bit = -1; bit < 32; ++bit)
        for (int k = 0; k < 16; ++k, ++n) {
            int s = (int)(rnd() & 31);

            random_state();
            ic.gpr[s] = bit < 0 ? 0 : 1u << bit | (k & 2 ? rnd() & ((1u << bit) - 1) : 0);
            one(FORM_X(31, s, rnd() & 31, 0, 26, k & 1), "cntlzw");
        }
    for (unsigned int k = 0; k < COUNT(carry); ++k)
        for (unsigned int x = 0; x < COUNT(values); ++x)
            for (unsigned int y = 0; y < COUNT(values); ++y)
                for (int how = 0; how < 4; ++how, ++n) {
                    int a = (int)(rnd() & 31), b = (int)(rnd() & 31), d = rnd() & 1 ? (int)(rnd() & 31) : rnd() & 1 ? a : b;

                    random_state();
                    ic.gpr[a] = values[x];
                    ic.gpr[b] = values[y];
                    ic.xer = (ic.xer & ~0x20000000u) | (how & 1 ? 0x20000000u : 0);
                    one(FORM_X(31, d, a, b, carry[k], how >> 1), "carry");
                }
    for (unsigned int x = 0; x < COUNT(values); ++x)
        for (unsigned int y = 0; y < COUNT(values); ++y)
            for (int op = 8; op < 14; ++op, ++n) {
                int a = (int)(rnd() & 31);

                if (op == 9 || op == 10 || op == 11)
                    continue;
                random_state();
                ic.gpr[a] = values[x];
                one(FORM_D(op, rnd() & 31, a, values[y]), "carry");
            }
    for (unsigned int k = 0; k < COUNT(hints); ++k)
        for (int t = 0; t < 64; ++t, ++n) {
            random_state();     /* any address: they do not fault */
            one(FORM_X(31, rnd() & 31, rnd() & 31, rnd() & 31, hints[k], 0), "cache hint");
        }
    for (unsigned int k = 0; k < COUNT(moves); ++k)
        for (int t = 0; t < 2000; ++t, ++n) {
            static const uint64_t special[] = {0, 1ull << 63, 1, 0x7ff0000000000000ull, 0xfff0000000000000ull,
                                               0x7ff0000000000001ull, 0xfff8000000000042ull, 0x3ff0000000000000ull};
            int b = (int)(rnd() & 31);

            random_state();
            ic.fpscr = rnd() & 0xfffff0f8u;
            if (t & 1)
                ic.fpr[b] = PICK(special);
            one(FORM_X(63, rnd() & 31, rnd() % 8 ? 0 : rnd() & 31, b, moves[k], rnd() % 8 == 0), "FP move");
        }
    printf("jit_test: %lu single instructions\n", n);
}

/* ---- addresses ---- */

static const int d_ops[] = {32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55};
static const int x_ops[] = {23, 55, 87, 119, 279, 311, 343, 375, 151, 183, 215, 247, 407, 439, 534, 790, 662, 918,
                            535, 567, 599, 631, 663, 695, 727, 759, 983};

static int in_hole;             /* faults are expected */

static void access_at(uint32_t ea)
{
    for (unsigned int k = 0; k < COUNT(d_ops) + COUNT(x_ops); ++k) {
        int d = (int)(rnd() & 31), a = 1 + (int)(rnd() % 31), b = (int)(rnd() & 31);
        uint32_t i, imm = rnd() % 4 ? rnd() & 0xffff : 0;

        if (k < COUNT(d_ops) && d_ops[k] >= 46 && d_ops[k] <= 47 && d < 28)
            d = 28;             /* lmw, stmw: a few words */
        random_state();
        if (k < COUNT(d_ops)) {
            if (rnd() % 16 == 0 && (ea < 0x8000 || ea >= 0xffff8000u)) {
                a = 0;          /* rA 0: no register */
                imm = ea;
            }
            ic.gpr[a] = ea - (uint32_t)(int32_t)(int16_t)imm;
            i = FORM_D(d_ops[k], d, a, imm);
        } else {
            if (a == b)
                b = a - 1;
            if (rnd() % 16 == 0)
                a = 0;
            if (a == b)
                b = 1;
            ic.gpr[a] = rnd();
            ic.gpr[b] = ea - (a ? ic.gpr[a] : 0);
            i = FORM_X(31, d, a, b, x_ops[k - COUNT(d_ops)], 0);
            if (a == 0 && (x_ops[k - COUNT(d_ops)] & 63) == 55)
                ic.gpr[b] = ea - ic.gpr[0];
        }
        one(i, "access");
        if (!in_hole && ic.pc == place - 8 && ea < MEMORY - 256 && ea >= 16) {
            failures++;
            printf("FAIL: %08x faults at %08x\n", i, ea);
        }
    }
}

static void addresses(void)
{
    static const struct { uint32_t start, size; } windows[] = {
        {0, 0}, {WINDOW, 0x1000}, {WINDOW + 1, 0x101}, {MEMORY - 0x1000, 0x1000}, {MEMORY - 0x1000, 0x10000}};

    for (unsigned int w = 0; w < COUNT(windows); ++w) {
        ic.swap_start = windows[w].start;
        ic.swap_size = windows[w].size;
        for (int round = 0; round < 4; ++round)
            for (int k = -20; k <= 20; ++k) {
                access_at(DATA + 0x100u + (uint32_t)k);
                access_at(MEMORY + (uint32_t)k);
                access_at((uint32_t)k);         /* 0 and just below 4 GiB */
                access_at(WINDOW + (uint32_t)k);
                access_at(WINDOW + 0x102u + (uint32_t)k);
                access_at(WINDOW + 0x1000u + (uint32_t)k);
                access_at(MEMORY - 0x1000u + (uint32_t)k);
                access_at(0x80000000u + (uint32_t)k);
                same_memory("accesses");
                for (uint32_t a = 0; a < 64; ++a)       /* new contents where they fall */
                    both((DATA + 0xe0 + 4 * a) & ~3u, rnd());
            }
    }
    ic.swap_start = ic.swap_size = 0;
    printf("jit_test: %u loads and stores at the edges\n",
           (unsigned int)(COUNT(windows) * 4 * 41 * 8 * (COUNT(d_ops) + COUNT(x_ops))));
}

/* ---- holes ---- */

#define HOLE 0x200000u
#define HOLE_SIZE 0x10000u

static void segv(int sig)
{
    if (!ppc_fault_now()) {
        signal(sig, SIG_DFL);
        raise(sig);
    }
}

static void hole(int there)
{
    if (mprotect(ic.base + HOLE, HOLE_SIZE, there ? PROT_NONE : PROT_READ | PROT_WRITE) ||
        mprotect(jc.base + HOLE, HOLE_SIZE, there ? PROT_NONE : PROT_READ | PROT_WRITE))
        exit(2);
}

/* a handler that touches the hole: ppc_run stops with a fault, pc at the call */
static int hole_handler(struct ppc_cpu *cpu, uint32_t number)
{
    (void)number;
    cpu->gpr[3] += ppc_read32(cpu, HOLE + 16);
    return 0;
}

static int hole_syscall(struct ppc_cpu *cpu)
{
    return hole_handler(cpu, 0);
}

static void holes(void)
{
    struct sigaction sa = {.sa_handler = segv, .sa_flags = SA_NODEFER};

    sigaction(SIGSEGV, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
    hole(1);
    in_hole = 1;
    for (int round = 0; round < 8; ++round)
        for (int k = -16; k <= 8; ++k) {
            access_at(HOLE + (uint32_t)k);
            access_at(HOLE + HOLE_SIZE + (uint32_t)k);
        }
    in_hole = 0;
    hole(0);
    same_memory("accesses at a hole");
    for (uint32_t k = 0; k < 20; ++k) {
        for (uint32_t n = 0; n < 6; ++n)
            both(HOLE + 0x100 + 4 * n, FORM_D(14, 3, 3, k / 2 + 1));
        both(HOLE + 0x118, SC);
        ppc_jit_flush();
        random_state();
        run_both(HOLE + 0x100, "code before the hole", k, 0);
        hole(1);
        ppc_jit_flush();        /* without it the JIT may still run the translation */
        random_state();
        run_both(HOLE + 0x100, "code in the hole", k, 0);
        hole(0);
        random_state();
        run_both(HOLE + 0x100, "code there again", k, 0);
    }
    /* a native call and an sc whose handlers fault: both stop at the call,
     * and run it when the memory is there */
    both(CODE + 0x500, FORM_D(14, 3, 3, 1));
    both(CODE + 0x504, PPC_NATIVE_CALL(9));
    both(CODE + 0x508, FORM_D(14, 3, 3, 2));
    both(CODE + 0x50c, SC);
    both(CODE + 0x510, FORM_D(14, 3, 3, 4));
    both(CODE + 0x514, SC);
    ppc_jit_flush();
    for (int k = 0; k < 4; ++k) {
        int (*keep)(struct ppc_cpu *);

        hole(k & 1 ? 0 : 1);
        random_state();
        ic.native = hole_handler;
        run_both(CODE + 0x500, "a native call whose handler faults", (uint32_t)k, 0);
        if (!(k & 1) && ic.pc != CODE + 0x504u && ++failures <= 20)
            printf("DIFFERENT a native call whose handler faults: stopped at %08x\n", ic.pc);
        ic.native = 0;
        keep = ic.syscall;
        ic.syscall = hole_syscall;
        random_state();
        run_both(CODE + 0x508, "an sc whose handler faults", (uint32_t)k, 0);
        if (!(k & 1) && ic.pc != CODE + 0x50cu && ++failures <= 20)
            printf("DIFFERENT an sc whose handler faults: stopped at %08x\n", ic.pc);
        ic.syscall = keep;
    }
    hole(0);
    signal(SIGSEGV, SIG_DFL);
    signal(SIGBUS, SIG_DFL);
    printf("jit_test: accesses and code at a hole in the memory, handlers that fault\n");
}

/* ---- sequences ---- */

/* Any register, but seldom the bases of the accesses: most sequences then
 * run to their end. */
static int any(void)
{
    int r = (int)(rnd() & 31);

    return (r == 28 || r == 29 || r == 30) && rnd() % 16 ? r & 15 : r;
}

static uint32_t random_instruction(void)
{
    static const int xs[] = {266, 40, 104, 235, 75, 11, 28, 444, 316, 60, 412, 124, 476, 284, 24, 536, 954, 922,
                             10, 138, 8, 136, 234, 202, 232, 200, 26, 792, 824, 491, 459, 778, 552, 522, 650};
    static const int crs[] = {33, 129, 193, 225, 257, 289, 417, 449};
    static const int fp[] = {40, 72, 136, 264, 12, 14, 15, 583};
    static const int arithmetic[] = {18, 20, 21, 25, 28, 29, 30, 31};
    static const int hints[] = {54, 86, 246, 278, 470, 598, 854};
    int d = any(), a = any(), b = (int)(rnd() & 31), rc = (int)(rnd() & 1);
    /* most accesses from r28 and r30, which start as good addresses */
    int base = rnd() % 8 ? 28 + 2 * (int)(rnd() & 1) : 0;

    switch (rnd() % 15) {
    case 0: {
        static const int o[] = {7, 8, 12, 13, 14, 15};
        return FORM_D(PICK(o), d, a, rnd());
    }
    case 1: return FORM_D(24 + (int)(rnd() % 6), d, a, rnd());
    case 2: {
        static const int o[] = {20, 21, 23};
        return FORM_D(PICK(o), d, a, rnd());
    }
    case 3: return FORM_D(10 + rc, d & 28, a, rnd());
    case 4: return FORM_X(31, d & 28, a, b, rc ? 0 : 32, 0);
    case 5: case 6: case 7: return FORM_X(31, d, a, b, PICK(xs), rc);
    case 8: case 9: {
        int op = PICK(d_ops);

        return FORM_D(op, op == 46 ? 31 : d, base, rnd() % 0x4000);     /* lmw: not over the bases */
    }
    case 10: return FORM_X(31, d, rnd() % 4 ? 28 : 0, 29, PICK(x_ops), 0);
    case 11: {
        static const int sprs[] = {8, 9, 1};
        return FORM_X(31, d, PICK(sprs), 0, rc ? 339 : 467, 0);
    }
    case 12:
        switch (rnd() % 4) {
        case 0: return FORM_X(31, d, 0, 0, 19, 0);                              /* mfcr */
        case 1: return 31u << 26 | (uint32_t)d << 21 | (rnd() & 0xff) << 12 | 144u << 1;    /* mtcrf */
        case 2: return FORM_X(19, d & 28, a & 28, 0, 0, 0);                     /* mcrf */
        default: return FORM_X(31, 0, a, b, PICK(hints), 0);
        }
    case 13:
        if (rc)
            return FORM_X(63, d, 0, b, PICK(fp), rnd() % 4 == 0);
        return (rnd() & 1 ? 59u : 63u) << 26 | (rnd() & 0x3ffff) << 6 | (rnd() & 0xff) << 18 |
               (uint32_t)PICK(arithmetic) << 1;
    default: {
        int bit = (int)(rnd() & 31);

        return rc ? FORM_X(19, bit, bit, bit, PICK(crs), 0) : FORM_X(19, d, a, b, PICK(crs), 0);
    }
    }
}

static void sequences(int count)
{
    long stops[8] = {0}, skipped = 0;

    for (int t = 0; t < count; ++t) {
        /* one in four over the end of a page, where a block ends */
        uint32_t code = rnd() % 4 ? CODE + rnd() % 256 * 4 : CODE + 0x1000 - 4 * (1 + rnd() % 40), p = code;
        int n = 1 + (int)(rnd() % 70);

        for (int k = 0; k < n; ++k, p += 4) {
            uint32_t i = random_instruction();

            if (rnd() % 25 == 0)        /* bc forwards */
                i = 16u << 26 | (rnd() & 31) << 21 | (rnd() & 31) << 16 | (1 + rnd() % 6) * 4 | (rnd() & 1);
            else if (rnd() % 60 == 0)   /* b, bl forwards */
                i = 18u << 26 | (1 + rnd() % 4) * 4 | (rnd() & 1);
            both(p, i);
        }
        for (int k = 0; k < 8; ++k, p += 4)
            both(p, SC);
        random_state();
        ic.gpr[28] = DATA + rnd() % 0x100000;
        ic.gpr[29] = rnd() % 16 ? rnd() % 0x10000 : rnd();
        ic.gpr[30] = rnd() % 32 ? WINDOW + rnd() % 64 : MEMORY - rnd() % 0x4000;
        ic.swap_start = WINDOW;
        ic.swap_size = rnd() & 1 ? 0x80000 : 0;
        ppc_jit_flush();
        if (run_both(code, "sequence", (uint32_t)t, p - code)) {
            ++skipped;
            memcpy(jc.base, ic.base, MEMORY);
            continue;
        }
        ++stops[ic.pc >= code && ic.pc < p ? (ppc_read32(&ic, ic.pc - 4) == SC ? 0 : 1) : 2];
        if (t % 16 == 0)
            same_memory("sequences");
    }
    same_memory("sequences");
    ic.swap_start = ic.swap_size = 0;
    printf("jit_test: %d sequences: %ld to the end, %ld stopped by a fault or a bad instruction, %ld left the code, "
           "%ld skipped\n", count, stops[0], stops[1], stops[2], skipped);
}

/* ---- flushes ---- */

#define SUB (CODE + 0x2000u)    /* a routine that is written again and again */
#define FAR (SUB + 0x40000u)    /* the same place in the JIT's table as SUB */
#define BIG (CODE + 0x4000u)

static uint32_t seen;           /* a checksum of what the runs returned */
static int nested_step, handler_depth;

static void note(uint32_t v) { seen = (seen << 5 | seen >> 27) ^ v; }

/* n - 1 times addi r3,r3,k and blr, or with last: the last addi is another */
static void write_routine(struct ppc_cpu *cpu, uint32_t at, int n, uint32_t k, uint32_t last)
{
    for (int i = 0; i < n - 1; ++i)
        ppc_write32(cpu, at + 4 * (uint32_t)i, FORM_D(14, 3, 3, i == n - 2 ? last : k));
    ppc_write32(cpu, at + 4 * (uint32_t)(n - 1), BLR);
}

static uint32_t call(struct ppc_cpu *cpu, uint32_t at, uint32_t r3)
{
    struct ppc_cpu *saved = malloc(sizeof(*saved));
    uint32_t r;

    if (!saved)
        exit(2);
    *saved = *cpu;
    cpu->gpr[3] = r3;
    cpu->pc = at;
    cpu->lr = CODE + 0x100;     /* sc there */
    r = ppc_run(cpu, 1u << 20) == PPC_SYSCALL ? cpu->gpr[3] : 0xdeadbeefu;
    *cpu = *saved;
    free(saved);
    return r;
}

static void expect(const char *what, uint32_t got, uint32_t want)
{
    note(got);
    if (got != want && ++failures <= 20)
        printf("FAIL %s: %08x, not %08x\n", what, got, want);
}

/* The same and other words, at this depth. */
static void rewrite_cases(struct ppc_cpu *cpu, const char *what)
{
    for (uint32_t k = 1; k <= 40; ++k) {
        write_routine(cpu, SUB, 10, k, k);
        ppc_jit_flush();
        expect(what, call(cpu, SUB, 100), 100 + 9 * k);
        ppc_jit_flush();                                /* nothing changed */
        expect(what, call(cpu, SUB, 200), 200 + 9 * k);
        write_routine(cpu, SUB, 10, k, k);              /* the same words again */
        ppc_jit_flush();
        expect(what, call(cpu, SUB, 300), 300 + 9 * k);
        write_routine(cpu, SUB, 10, k, k + 7);          /* only the last of them another */
        ppc_jit_flush();
        expect(what, call(cpu, SUB, 400), 400 + 9 * k + 7);
        write_routine(cpu, SUB, 10, k, k);              /* there and back between two flushes */
        ppc_jit_flush();
        ppc_jit_flush();
        expect(what, call(cpu, SUB, 500), 500 + 9 * k);
        write_routine(cpu, SUB, 5, k, k);               /* shorter: the block's end moves */
        ppc_jit_flush();
        expect(what, call(cpu, SUB, 600), 600 + 4 * k);
        expect(what, call(cpu, SUB + 8, 700), 700 + 2 * k);     /* a block inside it */
        write_routine(cpu, FAR, 6, k + 1, k + 1);       /* two blocks for one place in the table */
        ppc_jit_flush();
        for (int j = 0; j < 3; ++j) {
            expect(what, call(cpu, FAR, 800), 800 + 5 * (k + 1));
            expect(what, call(cpu, SUB, 900), 900 + 4 * k);
        }
    }
}

/* More translations than the JIT's 16 MiB hold. */
static void fill_buffer(struct ppc_cpu *cpu, const char *what)
{
    for (uint32_t k = 0; k < 24000; ++k) {
        uint32_t want = 0;

        for (uint32_t i = 0; i < 60; ++i) {     /* compares: long x86 code */
            ppc_write32(cpu, BIG + 8 * i, FORM_D(11, 0, 3, (k + i) & 0x7fff));
            ppc_write32(cpu, BIG + 8 * i + 4, FORM_D(14, 3, 3, (k + i) & 0xff));
            want += (k + i) & 0xff;
        }
        ppc_write32(cpu, BIG + 480, BLR);
        ppc_jit_flush();
        if (k % 8 == 0)
            expect(what, call(cpu, SUB, 1), 1 + 4 * 40);        /* has not changed */
        expect(what, call(cpu, BIG, 7), 7 + want);
    }
}

static int native(struct ppc_cpu *cpu, uint32_t number)
{
    if (number == 1) {          /* everything again, with a block of the outer run below */
        rewrite_cases(cpu, "nested");
        if (++handler_depth < 3)
            expect("nested deeper", call(cpu, CODE + 0x200, 5), 5 + 30);
        --handler_depth;
    } else if (number == 2) {   /* change the code this call returns to */
        ppc_write32(cpu, cpu->pc, FORM_D(14, 3, 3, ++nested_step));
        ppc_jit_flush();
    } else if (number == 3) {
        fill_buffer(cpu, "nested, buffer full");
    }
    return 0;
}

/* Another thread rewrites the counter's step and flushes, as a 68k task may. */
static struct ppc_cpu *other_cpu;

static void *other_thread(void *unused)
{
    (void)unused;
    for (volatile int i = 0; i < 20000000; ++i)
        ;
    ppc_write32(other_cpu, CODE + 0x304, FORM_D(14, 5, 0, 1));  /* li r5, 1: ends the loop */
    ppc_jit_flush();
    return 0;
}

static uint32_t flushes(struct ppc_cpu *cpu)
{
    pthread_t thread;

    seen = 0;
    nested_step = 0;
    handler_depth = 0;
    cpu->native = native;
    ppc_write32(cpu, CODE + 0x100, SC);
    /* 0x200: the outer code of the nested runs */
    ppc_write32(cpu, CODE + 0x200, FORM_D(14, 3, 3, 10));
    ppc_write32(cpu, CODE + 0x204, PPC_NATIVE_CALL(1));
    ppc_write32(cpu, CODE + 0x208, FORM_D(14, 3, 3, 20));
    ppc_write32(cpu, CODE + 0x20c, BLR);
    /* 0x240: a call that changes the instruction after it */
    ppc_write32(cpu, CODE + 0x240, PPC_NATIVE_CALL(2));
    ppc_write32(cpu, CODE + 0x244, FORM_D(14, 3, 3, 0));
    ppc_write32(cpu, CODE + 0x248, BLR);
    ppc_write32(cpu, CODE + 0x280, FORM_D(14, 3, 3, 1));
    ppc_write32(cpu, CODE + 0x284, PPC_NATIVE_CALL(3));
    ppc_write32(cpu, CODE + 0x288, FORM_D(14, 3, 3, 2));
    ppc_write32(cpu, CODE + 0x28c, BLR);
    ppc_jit_flush();

    rewrite_cases(cpu, "depth 0");
    expect("nested", call(cpu, CODE + 0x200, 5), 5 + 30);
    for (uint32_t k = 1; k <= 50; ++k)
        expect("the code after the call", call(cpu, CODE + 0x240, 1000), 1000 + k);
    /* code that writes over itself and does icbi: the code after it at once */
    for (uint32_t k = 1; k <= 50; ++k) {
        cpu->gpr[4] = FORM_D(14, 3, 3, k);
        cpu->gpr[5] = CODE + 0x3cc;
        ppc_write32(cpu, CODE + 0x3c0, FORM_D(36, 4, 5, 0));
        ppc_write32(cpu, CODE + 0x3c4, ICBI(5));
        ppc_write32(cpu, CODE + 0x3c8, 0x4c00012cu);    /* isync */
        ppc_write32(cpu, CODE + 0x3cc, k % 5 ? FORM_D(14, 3, 3, 0) : FORM_D(14, 3, 3, k));
        ppc_write32(cpu, CODE + 0x3d0, BLR);
        ppc_jit_flush();
        expect("icbi", call(cpu, CODE + 0x3c0, 3000), 3000 + k);
        expect("icbi, the same words", call(cpu, CODE + 0x3c0, 3000), 3000 + k);
    }
    write_routine(cpu, SUB, 5, 40, 40);
    fill_buffer(cpu, "buffer full");
    write_routine(cpu, SUB, 5, 40, 40);
    expect("nested, buffer full", call(cpu, CODE + 0x280, 0), 3);
    rewrite_cases(cpu, "after the buffer was full");

    /* loop: li r5,0 (changed to li r5,1 by the thread); cmpwi r5,0; beq loop; blr */
    ppc_write32(cpu, CODE + 0x300, FORM_D(14, 3, 3, 0));
    ppc_write32(cpu, CODE + 0x304, FORM_D(14, 5, 0, 0));
    ppc_write32(cpu, CODE + 0x308, FORM_D(11, 0, 5, 0));
    ppc_write32(cpu, CODE + 0x30c, 16u << 26 | 12u << 21 | 2u << 16 | (0xfffcu & (uint32_t)-12));
    ppc_write32(cpu, CODE + 0x310, BLR);
    ppc_jit_flush();
    other_cpu = cpu;
    if (pthread_create(&thread, 0, other_thread, 0))
        exit(2);
    cpu->pc = CODE + 0x300;
    cpu->gpr[3] = 77;
    cpu->lr = CODE + 0x100;
    {
        int why;

        do
            why = ppc_run(cpu, 1u << 20);
        while (why == PPC_LIMIT);
        expect("another thread's flush", why == PPC_SYSCALL ? cpu->gpr[3] : 0, 77);
    }
    pthread_join(thread, 0);
    cpu->native = 0;
    return seen;
}

int main(int argc, char **argv)
{
    int count = argc > 1 ? atoi(argv[1]) : 20000;
    uint8_t *a = mmap(0, MEMORY, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    uint8_t *b = mmap(0, MEMORY, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    uint32_t x, y;

    if (a == MAP_FAILED || b == MAP_FAILED)
        return 2;
    state = 88172645463325252ull + (argc > 2 ? strtoull(argv[2], 0, 0) : 0) * 0x9e3779b97f4a7c15ull;
    ppc_reset(&ic, a, MEMORY);
    ppc_reset(&jc, b, MEMORY);
    ic.syscall = jc.syscall = sys;
    if (ppc_jit_enable(&jc)) {
        printf("jit_test: no JIT here\n");
        return 2;
    }
    forms();
    addresses();
    holes();
    sequences(count);
    x = flushes(&ic);
    y = flushes(&jc);
    if (x != y) {
        ++failures;
        printf("FAIL: flushes: the interpreter saw %08x, the JIT %08x\n", x, y);
    }
    printf("jit_test: flushes checked\njit_test: %s (%d differences)\n", failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
