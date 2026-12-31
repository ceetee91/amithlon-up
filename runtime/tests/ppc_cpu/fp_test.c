/* SPDX-License-Identifier: MIT */
/* The PPC CPU's floating point against its first version, kept here: the
 * same operation in all rounding modes on both, then the result, the FPSCR
 * and the host's rounding mode must be the same bits. ppc_cpu.c has faster
 * ways for x86-64; they must not be seen.
 *     cc -O2 -o fp_test fp_test.c ../../userspace/ppc/ppc_cpu.c ../../userspace/ppc/ppc_jit.c -lm
 *     fp_test [COUNT [SEED]]     exits 0 when nothing differs */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../userspace/ppc/ppc_cpu.h"

/* ---- the reference: ppc_cpu.c's FPU of December 2026, unchanged ---- */

#define DEFAULT_NAN 0x7ff8000000000000ull
#define QUIET_BIT 0x0008000000000000ull

/* FPSCR bits, as masks of the 32-bit register (PowerPC bit n is 1 << (31 - n)) */
#define FP_FX (1u << 31)
#define FP_FEX (1u << 30)
#define FP_VX (1u << 29)
#define FP_OX (1u << 28)
#define FP_UX (1u << 27)
#define FP_ZX (1u << 26)
#define FP_XX (1u << 25)
#define FP_VXSNAN (1u << 24)
#define FP_VXISI (1u << 23)
#define FP_VXIDI (1u << 22)
#define FP_VXZDZ (1u << 21)
#define FP_VXIMZ (1u << 20)
#define FP_VXVC (1u << 19)
#define FP_FR (1u << 18)
#define FP_FI (1u << 17)
#define FP_FPRF (31u << 12)
#define FP_VXSOFT (1u << 10)
#define FP_VXSQRT (1u << 9)
#define FP_VXCVI (1u << 8)
#define FP_VE (1u << 7)
#define FP_OE (1u << 6)
#define FP_UE (1u << 5)
#define FP_ZE (1u << 4)
#define FP_XE (1u << 3)
#define FP_VX_ALL (FP_VXSNAN | FP_VXISI | FP_VXIDI | FP_VXZDZ | FP_VXIMZ | FP_VXVC | FP_VXSOFT | FP_VXSQRT | FP_VXCVI)
#define FP_EXCEPTIONS (FP_OX | FP_UX | FP_ZX | FP_XX | FP_VX_ALL)

static inline double as_double(uint64_t b)
{
    double d;

    memcpy(&d, &b, 8);
    return d;
}

static inline uint64_t bits_of(double d)
{
    uint64_t b;

    memcpy(&b, &d, 8);
    return b;
}

static inline int is_nan(uint64_t b)
{
    return (b & 0x7fffffffffffffffull) > 0x7ff0000000000000ull;
}

static inline int is_snan(uint64_t b)
{
    return is_nan(b) && !(b & QUIET_BIT);
}

static inline int is_inf(uint64_t b)
{
    return (b & 0x7fffffffffffffffull) == 0x7ff0000000000000ull;
}

static inline int is_zero(uint64_t b)
{
    return !(b & 0x7fffffffffffffffull);
}

/* The class of a result, for FPRF. */
static uint32_t fp_class(uint64_t b, int single)
{
    int negative = (int)(b >> 63);

    if (is_nan(b))
        return 0x11;
    if (is_inf(b))
        return negative ? 0x9 : 0x5;
    if (is_zero(b))
        return negative ? 0x12 : 0x2;
    {
        int exponent = (int)(b >> 52 & 0x7ff);
        int denormal = single ? exponent < 1023 - 126 : exponent == 0;

        if (denormal)
            return negative ? 0x18 : 0x14;
        return negative ? 0x8 : 0x4;
    }
}

static void fpscr_update(struct ppc_cpu *cpu, uint32_t raised)
{
    uint32_t old = cpu->fpscr, f = old | raised;

    if ((raised & ~old) & FP_EXCEPTIONS)
        f |= FP_FX;
    f = f & FP_VX_ALL ? f | FP_VX : f & ~FP_VX;
    if (((f & FP_VX) && (f & FP_VE)) || ((f & FP_OX) && (f & FP_OE)) || ((f & FP_UX) && (f & FP_UE)) ||
        ((f & FP_ZX) && (f & FP_ZE)) || ((f & FP_XX) && (f & FP_XE)))
        f |= FP_FEX;
    else
        f &= ~FP_FEX;
    cpu->fpscr = f;
}

static void set_rounding(struct ppc_cpu *cpu)
{
    static const int modes[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};

    fesetround(modes[cpu->fpscr & 3]);
}

/* What the host raised since the last feclearexcept, as FPSCR bits. */
static uint32_t host_flags(void)
{
    int e = fetestexcept(FE_ALL_EXCEPT);
    uint32_t f = 0;

    if (e & FE_OVERFLOW)
        f |= FP_OX;
    if (e & FE_UNDERFLOW)
        f |= FP_UX;
    if (e & FE_DIVBYZERO)
        f |= FP_ZX;
    if (e & FE_INEXACT)
        f |= FP_XX | FP_FI;
    return f;
}

enum fop { F_ADD, F_SUB, F_MUL, F_DIV, F_SQRT, F_MADD, F_MSUB, F_NMADD, F_NMSUB, F_RES, F_RSQRTE };

static uint64_t quiet(uint64_t b)
{
    return b | QUIET_BIT;
}

/* Single precision rounding of a double result, PowerPC style: NaNs keep
 * their upper fraction bits, everything else is rounded in the mode. */
static uint64_t round_single(uint64_t b)
{
    if (is_nan(b))
        return b & 0xffffffffe0000000ull;
    return bits_of((double)(float)as_double(b));
}

/* One arithmetic instruction: frD = op(a, b, c), FPSCR updated. */
static uint64_t arith(struct ppc_cpu *cpu, enum fop op, uint64_t a, uint64_t b, uint64_t c, int single)
{
    uint32_t raised = 0;
    uint64_t r;
    double x = as_double(a), y = as_double(b), z = as_double(c);
    int fused = op >= F_MADD && op <= F_NMSUB;

    /* signalling NaNs and invalid operations */
    if (is_snan(a) || ((op != F_SQRT && op != F_RES && op != F_RSQRTE) && is_snan(b)) ||
        ((op == F_MUL || fused) && is_snan(c)) || ((op == F_SQRT || op == F_RES || op == F_RSQRTE) && is_snan(b)))
        raised |= FP_VXSNAN;
    switch (op) {
    case F_ADD:
    case F_SUB:
        if (is_inf(a) && is_inf(b) && ((a ^ b) >> 63) == (op == F_ADD))
            raised |= FP_VXISI;
        break;
    case F_MUL:
        if ((is_inf(a) && is_zero(c)) || (is_zero(a) && is_inf(c)))
            raised |= FP_VXIMZ;
        break;
    case F_DIV:
        if (is_inf(a) && is_inf(b))
            raised |= FP_VXIDI;
        if (is_zero(a) && is_zero(b))
            raised |= FP_VXZDZ;
        break;
    case F_SQRT:
    case F_RSQRTE:
        if ((b >> 63) && !is_zero(b) && !is_nan(b))
            raised |= FP_VXSQRT;
        break;
    default:
        if (fused) {
            if ((is_inf(a) && is_zero(c)) || (is_zero(a) && is_inf(c)))
                raised |= FP_VXIMZ;
            else if (!is_nan(a) && !is_nan(c) && !is_nan(b) && (is_inf(a) || is_inf(c)) && is_inf(b)) {
                int product_sign = (int)((a ^ c) >> 63), b_sign = (int)(b >> 63);
                int subtract = op == F_MSUB || op == F_NMSUB;

                if ((product_sign != b_sign) != subtract)
                    raised |= FP_VXISI;
            }
        }
        break;
    }

    /* NaN operands: the first of frA, frB, frC, made quiet */
    if (op == F_SQRT || op == F_RES || op == F_RSQRTE) {
        if (is_nan(b)) {
            r = quiet(b);
            goto done;
        }
    } else if (is_nan(a)) {
        r = quiet(a);
        goto done;
    } else if (op != F_MUL && is_nan(b)) {
        r = quiet(b);
        goto done;
    } else if ((op == F_MUL || fused) && is_nan(c)) {
        r = quiet(c);
        goto done;
    }

    /* Single precision: the double step rounds to odd (toward zero, and the
     * last bit set if anything was lost), then one rounding to single in the
     * program's mode gives the correctly rounded single result; double has
     * more than 2 * 24 + 2 bits. The truncated value also tells whether the
     * exact result was tiny, which PowerPC decides before rounding. */
    if (single)
        fesetround(FE_TOWARDZERO);
    feclearexcept(FE_ALL_EXCEPT);
    switch (op) {
    case F_ADD: r = bits_of(x + y); break;
    case F_SUB: r = bits_of(x - y); break;
    case F_MUL: r = bits_of(x * z); break;
    case F_DIV: r = bits_of(x / y); break;
    case F_SQRT: r = bits_of(sqrt(y)); break;
    case F_RES: r = bits_of(1.0 / y); break;
    case F_RSQRTE: r = bits_of(1.0 / sqrt(y)); break;
    case F_MADD: r = bits_of(fma(x, z, y)); break;
    case F_MSUB: r = bits_of(fma(x, z, -y)); break;
    case F_NMADD: r = bits_of(fma(x, z, y)) ^ (1ull << 63); break;
    default: r = bits_of(fma(x, z, -y)) ^ (1ull << 63); break;
    }
    if (single) {
        int lost = fetestexcept(FE_INEXACT) != 0;
        uint64_t magnitude;

        raised |= host_flags() & ~(FP_UX | FP_OX);
        set_rounding(cpu);
        if (lost && !is_nan(r) && !is_inf(r) && !is_zero(r))
            r |= 1;
        magnitude = r & 0x7fffffffffffffffull;
        feclearexcept(FE_ALL_EXCEPT);
        r = round_single(r);
        raised |= host_flags() & ~FP_UX;
        if ((raised & FP_XX) && magnitude < 0x3810000000000000ull)    /* below 2^-126, zero included */
            raised |= FP_UX;
    } else {
        raised |= host_flags();
    }
    if (raised & FP_VX_ALL) {
        r = DEFAULT_NAN;
        raised &= ~(FP_XX | FP_FI | FP_OX | FP_UX | FP_ZX);
    } else if (is_nan(r)) {
        /* a NaN of the host's: -nan when nmadd/nmsub flipped it */
        r = DEFAULT_NAN;
    }
    if (op == F_RSQRTE && is_zero(b))
        raised |= FP_ZX;
    if (op == F_RSQRTE || op == F_RES)
        raised &= ~(FP_XX | FP_FI);     /* estimates: not marked inexact */
    goto classify;
done:
    if (single)
        r = round_single(r);
classify:
    cpu->fpscr &= ~(FP_FR | FP_FI | FP_FPRF);
    fpscr_update(cpu, raised);
    cpu->fpscr |= fp_class(r, single) << 12;
    if (raised & FP_FI)
        cpu->fpscr |= FP_FI;
    return r;
}

/* fctiw/fctiwz */
static uint64_t convert_to_int(struct ppc_cpu *cpu, uint64_t b, int toward_zero)
{
    uint32_t raised = 0, result;
    double d = as_double(b);

    if (is_nan(b)) {
        raised |= FP_VXCVI | (is_snan(b) ? FP_VXSNAN : 0);
        result = 0x80000000u;
    } else {
        double r;

        feclearexcept(FE_ALL_EXCEPT);
        r = toward_zero ? trunc(d) : nearbyint(d);
        if (r > 2147483647.0) {
            raised |= FP_VXCVI;
            result = 0x7fffffffu;
        } else if (r < -2147483648.0) {
            raised |= FP_VXCVI;
            result = 0x80000000u;
        } else {
            result = (uint32_t)(int32_t)r;
            if (r != d)
                raised |= FP_XX | FP_FI;
        }
    }
    cpu->fpscr &= ~(FP_FR | FP_FI);
    if (raised & FP_VXCVI)
        cpu->fpscr = (cpu->fpscr & ~FP_FPRF) | 0x11u << 12;    /* invalid: the class of a QNaN */
    fpscr_update(cpu, raised & ~FP_FI);
    if (raised & FP_FI)
        cpu->fpscr |= FP_FI;
    /* the upper word is undefined in 32 bits; this is what qemu does */
    return is_nan(b) ? result : (uint64_t)(int64_t)(int32_t)result;
}
#define D(i) ((int)((i) >> 21 & 31))
#define A(i) ((int)((i) >> 16 & 31))
#define B(i) ((int)((i) >> 11 & 31))
#define C(i) ((int)((i) >> 6 & 31))

/* The instructions that calculate: ppc_step's cases for them. */
static void reference_step(struct ppc_cpu *cpu, uint32_t i, uint32_t pc)
{
    uint64_t *f = cpu->fpr;
    int d = D(i), single = i >> 26 == 59;

    if (((i >> 1) & 31) >= 18) {
        switch ((i >> 1) & 31) {
        case 18: f[d] = arith(cpu, F_DIV, f[A(i)], f[B(i)], 0, single); break;
        case 20: f[d] = arith(cpu, F_SUB, f[A(i)], f[B(i)], 0, single); break;
        case 21: f[d] = arith(cpu, F_ADD, f[A(i)], f[B(i)], 0, single); break;
        case 22: f[d] = arith(cpu, F_SQRT, 0, f[B(i)], 0, single); break;
        case 24: f[d] = arith(cpu, F_RES, 0, f[B(i)], 0, 1); break;
        case 25: f[d] = arith(cpu, F_MUL, f[A(i)], 0, f[C(i)], single); break;
        case 26: f[d] = arith(cpu, F_RSQRTE, 0, f[B(i)], 0, 0); break;
        case 28: f[d] = arith(cpu, F_MSUB, f[A(i)], f[B(i)], f[C(i)], single); break;
        case 29: f[d] = arith(cpu, F_MADD, f[A(i)], f[B(i)], f[C(i)], single); break;
        case 30: f[d] = arith(cpu, F_NMSUB, f[A(i)], f[B(i)], f[C(i)], single); break;
        case 31: f[d] = arith(cpu, F_NMADD, f[A(i)], f[B(i)], f[C(i)], single); break;
        }
    } else {
        switch ((i >> 1) & 0x3ff) {
        case 12: {                                                      /* frsp */
            uint64_t b = f[B(i)];
            uint32_t raised = is_snan(b) ? FP_VXSNAN : 0;

            feclearexcept(FE_ALL_EXCEPT);
            f[d] = is_nan(b) ? round_single(quiet(b)) : round_single(b);
            raised |= host_flags();
            cpu->fpscr &= ~(FP_FR | FP_FI | FP_FPRF);
            fpscr_update(cpu, raised & ~FP_FI);
            cpu->fpscr |= fp_class(f[d], 1) << 12 | (raised & FP_FI);
            break;
        }
        case 14: f[d] = convert_to_int(cpu, f[B(i)], 0); break;         /* fctiw */
        case 15: f[d] = convert_to_int(cpu, f[B(i)], 1); break;         /* fctiwz */
        }
    }
    if (i & 1)
        cpu->cr = (cpu->cr & 0xf0ffffffu) | (cpu->fpscr >> 28) << 24;
    cpu->pc = pc + 4;
}

/* ---- the operands ---- */

static uint64_t state;

static uint64_t rnd(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

static const uint64_t special[] = {
    0, 1ull << 63, 0x3ff0000000000000ull, 0xbff0000000000000ull, 0x4000000000000000ull,
    0x7ff0000000000000ull, 0xfff0000000000000ull,                               /* infinities */
    0x7ff8000000001234ull, 0xfff8000020000000ull, 0x7ff0000000005678ull, 0xfff4000000000001ull,     /* NaNs */
    1, 0x000fffffffffffffull, 0x0010000000000000ull, 0x0010000000000001ull, 0x001fffffffffffffull,
    0x7fefffffffffffffull, 0x7fe0000000000000ull,
    0x36a0000000000000ull, 0x3690000000000000ull, 0x380fffffc0000000ull, 0x380fffffffffffffull,     /* singles' edges */
    0x3810000000000000ull, 0x3810000020000000ull, 0x380fffffe0000000ull, 0x47efffffe0000000ull,
    0x47effffff0000000ull, 0x47efffffefffffffull, 0x47f0000000000000ull, 0x47e0000000000000ull,
    0x41dfffffffc00000ull, 0x41e0000000000000ull, 0xc1e0000000200000ull, 0x3fe0000000000000ull,
    0x0c80000000000000ull, 0x0c70000000000000ull, 0x7070000000000000ull, 0x7080000000000000ull,     /* the fast ways' */
    0x3ca0000000000000ull, 0x3c90000000000000ull, 0x3cb0000000000001ull, 0x433fffffffffffffull};

static uint64_t with_exponent(uint64_t v, int e)
{
    return (v & 0x800fffffffffffffull) | (uint64_t)(e & 0x7ff) << 52;
}

/* near: the other operand, for sums that cancel and products and quotients
 * that end near a boundary. single: mostly numbers a single can hold. */
static uint64_t operand(int single, uint64_t near)
{
    static const int edges[] = {1, 53, 128, 200, 256, 600, 767, 874, 896, 960, 1023, 1086, 1150, 1200, 1400, 1800, 2000, 2046};
    uint64_t v = rnd();
    unsigned int k = (unsigned int)(rnd() >> 20) & 63;

    if (k < 6)
        return special[rnd() % (sizeof(special) / sizeof(special[0]))];
    if (k < 8)
        return (v & (1ull << 63)) | (v & 0xfffffffffffffull) >> (rnd() & 31);   /* denormals, small ones too */
    if (k < 10)
        ;                                                                       /* any bits */
    else if (k < 16)
        v = near ^ (rnd() & 1) << 63 ^ (rnd() & 7) << (rnd() & 1 ? 29 : 0);     /* the other one, or almost */
    else if (k < 22)
        v = with_exponent(v, (int)(near >> 52 & 0x7ff) + (int)(rnd() % 116) - 58);
    else if (k < 28)
        v = with_exponent(v, edges[rnd() % (sizeof(edges) / sizeof(edges[0]))] + (int)(rnd() % 7) - 3);
    else if (k < 34)
        v = with_exponent(v, 1023 + 896 - (int)(near >> 52 & 0x7ff) + (int)(rnd() % 60) - 30);  /* products near 2^-126 */
    else if (k < 48)
        v = with_exponent(v, 1023 - 140 + (int)(rnd() % 280));
    else
        v = with_exponent(v, 1023 - 20 + (int)(rnd() % 40));
    if (rnd() % 4 == 0)
        v &= ~0ull << (rnd() % 52);             /* few bits: exact results, ties */
    if (rnd() % 16 == 0)
        v |= (1ull << (rnd() % 52)) - 1;
    if (single && rnd() % 16)
        v &= ~0x1fffffffull;
    return v;
}

static int host_mode(void)
{
#ifdef __x86_64__
    unsigned int m;

    __asm__("stmxcsr %0" : "=m"(m));
    return fegetround() | (int)(m >> 13 & 3) << 16;
#else
    return fegetround();
#endif
}

/* An instruction that calculates fD from f1, f2 (B) and f3 (C). */
static uint32_t instruction(int single, int d)
{
    static const int singles[] = {18, 18, 20, 21, 22, 24, 25, 28, 29, 30, 31, 21, 25, 29};
    static const int doubles[] = {18, 20, 21, 22, 25, 26, 28, 29, 30, 31, 21, 25};
    static const int others[] = {12, 12, 14, 15};
    uint64_t r = rnd();
    uint32_t i;

    if ((r & 15) == 0)
        i = 63u << 26 | (uint32_t)others[r >> 8 & 3] << 1;
    else if (single)
        i = 59u << 26 | (uint32_t)singles[(r >> 8) % 14] << 1 | 3u << 6;
    else
        i = 63u << 26 | (uint32_t)doubles[(r >> 8) % 12] << 1 | 3u << 6;
    return i | (uint32_t)d << 21 | 1u << 16 | 2u << 11 | (uint32_t)(r >> 40 & 1);
}

int main(int argc, char **argv)
{
    static const int modes[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
    static struct ppc_cpu a, b;
    static uint8_t memory[4096];
    long count = argc > 1 ? atol(argv[1]) : 2000000, bad = 0, by_mode[4] = {0}, inexact = 0, enabled = 0;

    state = 88172645463325252ull + (argc > 2 ? strtoull(argv[2], 0, 0) : 0) * 0x9e3779b97f4a7c15ull;
    ppc_reset(&a, memory, sizeof(memory));
    b = a;
    for (long t = 0; t < count;) {
        uint64_t choice = rnd();
        int single = (int)(choice & 1), mode = choice >> 1 & 1 ? 0 : (int)(choice >> 2 & 3), host = mode;
        /* one, or three in a row: what the first leaves in the host's FPU must not matter */
        int n = (choice >> 4 & 7) == 0 ? 3 : 1;
        uint32_t i[3];

        i[0] = instruction(single, 4);
        i[1] = instruction((int)(choice >> 8 & 1), 5);
        i[2] = instruction((int)(choice >> 9 & 1), 6);
        a.fpr[1] = operand(single, special[2]);
        a.fpr[3] = operand(single, a.fpr[1]);
        a.fpr[2] = operand(single, rnd() & 1 ? a.fpr[1] : a.fpr[3]);
        if (rnd() % 8 == 0)     /* a sum of a product and almost its negative */
            a.fpr[2] = operand(single, 0x8000000000000000ull ^ bits_of(as_double(a.fpr[1]) * as_double(a.fpr[3])));
        a.fpr[4] = a.fpr[5] = a.fpr[6] = 0;
        a.cr = (uint32_t)rnd();
        a.fpscr = (uint32_t)mode;
        if ((choice >> 41 & 3) == 0)
            a.fpscr |= (uint32_t)rnd() & (FP_FX | FP_EXCEPTIONS | FP_FR | FP_FI | FP_FPRF);     /* what earlier ones left */
        if ((choice >> 43 & 3) == 0) {
            a.fpscr |= (uint32_t)rnd() & 0xfc;      /* enabled exceptions, NI */
            ++enabled;
        }
        /* now and then the host in another mode than FPSCR says, as after a nested run */
        if ((choice >> 45 & 15) == 0)
            host = (int)(choice >> 49 & 3);
        a.pc = 0;
        memcpy(b.fpr, a.fpr, sizeof(a.fpr));
        b.cr = a.cr;
        b.fpscr = a.fpscr;
        fesetround(modes[host]);
        for (int k = 0; k < n; ++k)
            reference_step(&a, i[k], 4 * (uint32_t)k);
        {
            int want = host_mode(), got;

            fesetround(modes[host]);
            for (int k = 0; k < n; ++k)
                ppc_step(&b, i[k], 4 * (uint32_t)k);
            got = host_mode();
            fesetround(FE_TONEAREST);
#ifdef __x86_64__
            if (__builtin_cpu_supports("fma")) {
                want >>= 16;    /* the x87 unit is not used then: its mode does not matter */
                got >>= 16;
            }
#endif
            t += n;
            by_mode[mode] += n;
            inexact += (a.fpscr & FP_FI) != 0;
            if (!memcmp(&a.fpr[4], &b.fpr[4], 24) && a.fpscr == b.fpscr && a.cr == b.cr && a.pc == b.pc && want == got)
                continue;
            if (++bad <= 20) {
                printf("DIFFERENT fpscr mode %d, host mode %d, %016llx %016llx %016llx: fpscr %08x/%08x cr %08x/%08x "
                       "host %x/%x\n", mode, host, (unsigned long long)a.fpr[1], (unsigned long long)a.fpr[2],
                       (unsigned long long)a.fpr[3], a.fpscr, b.fpscr, a.cr, b.cr, (unsigned int)want,
                       (unsigned int)got);
                for (int k = 0; k < n; ++k)
                    printf("    %08x: %016llx/%016llx\n", i[k], (unsigned long long)a.fpr[4 + k],
                           (unsigned long long)b.fpr[4 + k]);
            }
        }
    }
    printf("fp_test: %ld operations (to nearest %ld, to zero %ld, up %ld, down %ld; %ld inexact, %ld with enabled "
           "exceptions or NI)\nfp_test: %s (%ld differences)\n", count, by_mode[0], by_mode[1], by_mode[2], by_mode[3],
           inexact, enabled, bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
