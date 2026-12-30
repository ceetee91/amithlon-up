/* SPDX-License-Identifier: GPL-2.0-only */
/* carry_test: the flags C, X and Z after ADDX, SUBX, BTST, BCHG, BCLR and
 * BSET, run often enough for the emulator's 68k compiler
 * (userspace/supervisor/jit.h). Before the mend C was lost after each of
 * them. The expected flags are computed from the operands. For bebbo's
 * m68k-amigaos-gcc (libnix). */
#include <stdio.h>

typedef unsigned long u32;

/* X and C from bit 0 of x, Z from bit 1; the instruction; then C, X and Z
 * are each read by an instruction that uses them (Scc, ADDX), as MOVE
 * from CCR would have the compiler write all flags out first. */
#define CASE(name, instruction) \
static u32 name(u32 a, u32 b, u32 flags) \
{ \
    u32 c = 0, x = 0, z = 0; \
    __asm__ volatile("movew %5,%%ccr\n\t" instruction "\n\tscs %1\n\tseq %3\n\taddxl %2,%2" \
                     : "+d"(a), "+d"(c), "+d"(x), "+d"(z) : "d"(b), "d"(flags) : "cc"); \
    c &= 1; \
    z &= 1; \
    return c | x << 1 | z << 2; \
}
CASE(addx_b, "addxb %4,%0")
CASE(addx_w, "addxw %4,%0")
CASE(addx_l, "addxl %4,%0")
CASE(subx_b, "subxb %4,%0")
CASE(subx_w, "subxw %4,%0")
CASE(subx_l, "subxl %4,%0")
CASE(btst_r, "btst %4,%0")
CASE(bchg_r, "bchg %4,%0")
CASE(bclr_r, "bclr %4,%0")
CASE(bset_r, "bset %4,%0")
CASE(btst_i, "btst #7,%0")

static const struct {
    const char *name;
    u32 (*run)(u32, u32, u32);
    int kind, bits; /* 0 ADDX, 1 SUBX, 2 a bit in b, 3 bit 7 */
} tests[] = {
    {"addx.b", addx_b, 0, 8}, {"addx.w", addx_w, 0, 16}, {"addx.l", addx_l, 0, 32},
    {"subx.b", subx_b, 1, 8}, {"subx.w", subx_w, 1, 16}, {"subx.l", subx_l, 1, 32},
    {"btst dn", btst_r, 2, 0}, {"bchg dn", bchg_r, 2, 0}, {"bclr dn", bclr_r, 2, 0},
    {"bset dn", bset_r, 2, 0}, {"btst #", btst_i, 3, 0},
};

static u32 expected(int kind, int bits, u32 a, u32 b, u32 flags)
{
    u32 carry = flags & 1, extend = flags >> 4 & 1, zero = flags >> 2 & 1;

    if (kind < 2) {
        unsigned long long mask = (1ULL << bits) - 1, x = a & mask, y = b & mask, r;

        r = kind ? x - y - extend : x + y + extend;
        carry = extend = (u32)(r >> bits) & 1;
        if (r & mask)
            zero = 0;
    } else {
        zero = !(a >> (kind == 2 ? b & 31 : 7) & 1);
    }
    return carry | extend << 1 | zero << 2;
}

int main(void)
{
    static const u32 values[] = {0, 1, 0x7f, 0x80, 0xff, 0x8000, 0xffff, 0x80000000UL, 0xffffffffUL, 0x12345678};
    /* X C, none, X C Z, Z, C alone, X alone */
    static const u32 flags[] = {0x11, 0, 0x15, 4, 1, 0x10};
    int failed = 0;

    for (unsigned int t = 0; t < sizeof(tests) / sizeof(tests[0]); ++t) {
        u32 bad = 0, count = 0, first = 0;

        for (int round = 0; round < 40; ++round)
            for (int i = 0; i < 10; ++i)
                for (int j = 0; j < 10; ++j)
                    for (int f = 0; f < 6; ++f) {
                        u32 want = expected(tests[t].kind, tests[t].bits, values[i], values[j], flags[f]);
                        u32 got = tests[t].run(values[i], values[j], flags[f]);

                        ++count;
                        if (got != want && !bad++)
                            first = got << 4 | want;
                    }
        printf("carry_test: %-8s %lu of %lu wrong", tests[t].name, bad, count);
        if (bad)
            printf(" (the first ZXC %lx, not %lx)", first >> 4, first & 15);
        printf("\n");
        failed += bad != 0;
    }
    printf("carry_test: %s\n", failed ? "FAIL" : "PASS");
    return failed ? 20 : 0;
}
