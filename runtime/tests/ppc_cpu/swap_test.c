/* SPDX-License-Identifier: MIT */
/* The CPU's byte-swapping window (ppc_cpu.h: swap_start, swap_size), as
 * the interpreter and, with --jit, the JIT do it: a loop of stores and
 * loads of 1, 2, 4 and 8 bytes in the window and outside it, then the bytes
 * in memory and the registers are checked.
 *     cc -O2 -o swap_test swap_test.c ../../userspace/ppc/ppc_cpu.c ../../userspace/ppc/ppc_jit.c -lm
 *     swap_test [--jit]          exits 0 when every check passes */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../userspace/ppc/ppc_cpu.h"

#define MEMORY (4u << 20)
#define CODE 0x1000u
#define WINDOW 0x100000u        /* r3 */
#define OUTSIDE 0x200000u       /* r8 */

static int sys(struct ppc_cpu *cpu)
{
    (void)cpu;
    return 1;
}

#define D_A_IMM(op, d, a, imm) ((uint32_t)(op) << 26 | (uint32_t)(d) << 21 | (uint32_t)(a) << 16 | ((imm) & 0xffffu))

static const uint32_t program[] = {
    D_A_IMM(15, 3, 0, WINDOW >> 16),            /* lis r3, WINDOW */
    D_A_IMM(15, 8, 0, OUTSIDE >> 16),           /* lis r8, OUTSIDE */
    D_A_IMM(14, 4, 0, 0x1234),                  /* li r4, 0x1234 */
    D_A_IMM(15, 5, 0, 0xaabb),                  /* lis r5, 0xaabb */
    D_A_IMM(24, 5, 5, 0xccdd),                  /* ori r5, r5, 0xccdd */
    D_A_IMM(14, 9, 0, 1000),                    /* li r9, 1000 */
    0x7c0903a6u | 9u << 21,                     /* mtctr r9 */
    /* loop: */
    D_A_IMM(44, 4, 3, 0),                       /* sth r4, 0(r3) */
    D_A_IMM(36, 5, 3, 4),                       /* stw r5, 4(r3) */
    D_A_IMM(38, 4, 3, 9),                       /* stb r4, 9(r3) */
    D_A_IMM(40, 6, 3, 0),                       /* lhz r6, 0(r3) */
    D_A_IMM(32, 7, 3, 4),                       /* lwz r7, 4(r3) */
    D_A_IMM(34, 10, 3, 9),                      /* lbz r10, 9(r3) */
    D_A_IMM(42, 11, 3, 4),                      /* lha r11, 4(r3) */
    D_A_IMM(44, 4, 8, 0),                       /* sth r4, 0(r8) */
    D_A_IMM(36, 5, 8, 4),                       /* stw r5, 4(r8) */
    D_A_IMM(50, 1, 3, 4),                       /* lfd f1, 4(r3): r5 and what follows it */
    D_A_IMM(54, 1, 3, 16),                      /* stfd f1, 16(r3) */
    D_A_IMM(54, 1, 8, 16),                      /* stfd f1, 16(r8) */
    D_A_IMM(50, 2, 8, 16),                      /* lfd f2, 16(r8) */
    D_A_IMM(50, 3, 3, 16),                      /* lfd f3, 16(r3) */
    16u << 26 | 16u << 21 | ((uint32_t)-56 & 0xfffcu),  /* bdnz loop */
    D_A_IMM(14, 0, 0, 1),                       /* li r0, 1 */
    0x44000002u,                                /* sc */
};

static int failed;

static void check(const char *what, uint32_t got, uint32_t want)
{
    if (got != want) {
        printf("FAIL %s: %08x, not %08x\n", what, got, want);
        failed = 1;
    }
}

int main(int argc, char **argv)
{
    static struct ppc_cpu cpu;
    uint8_t *m = calloc(1, MEMORY);
    int jit = argc > 1 && !strcmp(argv[1], "--jit");

    if (!m)
        return 2;
    for (unsigned int i = 0; i < sizeof(program) / 4; ++i) {
        uint32_t w = program[i];

        m[CODE + 4 * i] = (uint8_t)(w >> 24);
        m[CODE + 4 * i + 1] = (uint8_t)(w >> 16);
        m[CODE + 4 * i + 2] = (uint8_t)(w >> 8);
        m[CODE + 4 * i + 3] = (uint8_t)w;
    }
    ppc_reset(&cpu, m, MEMORY);
    cpu.syscall = sys;
    cpu.pc = CODE;
    cpu.swap_start = WINDOW;
    cpu.swap_size = 0x10000;
    if (jit && ppc_jit_enable(&cpu)) {
        printf("no JIT here\n");
        return 2;
    }
    if (ppc_run(&cpu, 1000000) != PPC_SYSCALL) {
        printf("FAIL: did not get to sc (pc %08x)\n", cpu.pc);
        return 1;
    }
    /* in the window: guest byte a is host byte a ^ 1 */
    check("sth in the window", (uint32_t)m[WINDOW] << 8 | m[WINDOW + 1], 0x3412);
    check("stw in the window", (uint32_t)m[WINDOW + 4] << 24 | m[WINDOW + 5] << 16 | m[WINDOW + 6] << 8 |
                                   m[WINDOW + 7], 0xbbaaddccu);
    check("stb in the window", m[WINDOW + 8], 0x34);
    check("lhz", cpu.gpr[6], 0x1234);
    check("lwz", cpu.gpr[7], 0xaabbccddu);
    check("lbz", cpu.gpr[10], 0x34);
    check("lha", cpu.gpr[11], 0xffffaabbu);
    check("lfd, high", (uint32_t)(cpu.fpr[1] >> 32), 0xaabbccddu);
    check("lfd, low", (uint32_t)cpu.fpr[1], 0x00340000);
    check("stfd in the window", (uint32_t)m[WINDOW + 16] << 24 | m[WINDOW + 17] << 16 | m[WINDOW + 18] << 8 |
                                    m[WINDOW + 19], 0xbbaaddccu);
    check("stfd in the window, low", (uint32_t)m[WINDOW + 20] << 24 | m[WINDOW + 21] << 16 | m[WINDOW + 22] << 8 |
                                         m[WINDOW + 23], 0x34000000);
    check("stfd outside", (uint32_t)m[OUTSIDE + 16] << 24 | m[OUTSIDE + 17] << 16 | m[OUTSIDE + 18] << 8 |
                              m[OUTSIDE + 19], 0xaabbccddu);
    check("lfd of both", cpu.fpr[2] == cpu.fpr[1] && cpu.fpr[3] == cpu.fpr[1], 1);
    /* outside it: big-endian as ever */
    check("sth outside", (uint32_t)m[OUTSIDE] << 8 | m[OUTSIDE + 1], 0x1234);
    check("stw outside", (uint32_t)m[OUTSIDE + 4] << 24 | m[OUTSIDE + 5] << 16 | m[OUTSIDE + 6] << 8 |
                             m[OUTSIDE + 7], 0xaabbccddu);
    printf("%s: %s\n", jit ? "JIT" : "interpreter", failed ? "FAILED" : "all checks passed");
    return failed;
}
