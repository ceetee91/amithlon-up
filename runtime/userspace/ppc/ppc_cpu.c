/* SPDX-License-Identifier: MIT */
/* The PowerPC CPU (ppc_cpu.h): an interpreter. Written from the PowerPC
 * architecture books (32-bit, UISA/VEA/OEA as the 603e and 604e implement
 * them). Floating point is done with the host's IEEE doubles; where
 * PowerPC and x86 differ (the default NaN, which NaN an operation passes
 * on, single precision loads and stores, the FPSCR) it is done by hand. */
#define _GNU_SOURCE
#include <fenv.h>
#include <math.h>
#include <setjmp.h>
#include <string.h>
#include <time.h>
#include "ppc_cpu.h"

/* ---- memory ---------------------------------------------------------------------- */

static __thread jmp_buf *fault_exit;
/* set while JIT code runs: it keeps cpu->pc at the instruction that may fault */
__thread int in_jit;

static inline uint8_t *at(struct ppc_cpu *cpu, uint32_t address, uint32_t bytes)
{
    if ((uint64_t)address + bytes > cpu->size)
        longjmp(*fault_exit, 1);
    return cpu->base + address;
}

/* The swapping window (ppc_cpu.h): n bytes at a, guest byte a + i being
 * host byte (a + i) ^ 1. */
static inline int swapped(const struct ppc_cpu *cpu, uint32_t a)
{
    return a - cpu->swap_start < cpu->swap_size;
}

static uint64_t swapped_load(struct ppc_cpu *cpu, uint32_t a, unsigned int n)
{
    const uint8_t *m = at(cpu, a & ~1u, n + 2) - (a & ~1u);
    uint64_t v = 0;

    for (unsigned int i = 0; i < n; ++i)
        v = v << 8 | m[(a + i) ^ 1];
    return v;
}

static void swapped_store(struct ppc_cpu *cpu, uint32_t a, unsigned int n, uint64_t v)
{
    uint8_t *m = at(cpu, a & ~1u, n + 2) - (a & ~1u);

    for (unsigned int i = n; i-- > 0; v >>= 8)
        m[(a + i) ^ 1] = (uint8_t)v;
}

uint32_t ppc_swapped_access(struct ppc_cpu *cpu, uint32_t address, uint32_t value, uint32_t how)
{
    unsigned int n = how & 0xff;
    uint32_t v;

    if (how & 0x100) {
        swapped_store(cpu, address, n, value);
        return value;
    }
    v = (uint32_t)swapped_load(cpu, address, n);
    if ((how & 0x200) && n == 2)
        v = (uint32_t)(int32_t)(int16_t)v;
    return v;
}

static inline uint32_t load32(struct ppc_cpu *cpu, uint32_t a)
{
    uint32_t v;

    if (swapped(cpu, a))
        return (uint32_t)swapped_load(cpu, a, 4);
    memcpy(&v, at(cpu, a, 4), 4);
    return __builtin_bswap32(v);
}

static inline uint32_t load16(struct ppc_cpu *cpu, uint32_t a)
{
    uint16_t v;

    if (swapped(cpu, a))
        return (uint32_t)swapped_load(cpu, a, 2);
    memcpy(&v, at(cpu, a, 2), 2);
    return __builtin_bswap16(v);
}

static inline uint32_t load8(struct ppc_cpu *cpu, uint32_t a)
{
    if (swapped(cpu, a))
        return (uint32_t)swapped_load(cpu, a, 1);
    return *at(cpu, a, 1);
}

static inline uint64_t load64(struct ppc_cpu *cpu, uint32_t a)
{
    uint64_t v;

    if (swapped(cpu, a))
        return swapped_load(cpu, a, 8);
    memcpy(&v, at(cpu, a, 8), 8);
    return __builtin_bswap64(v);
}

/* A debugging aid: the interpreter's stores into [ppc_watch_start,
 * ppc_watch_start + ppc_watch_size) are passed to ppc_watch_hook. */
uint32_t ppc_watch_start, ppc_watch_size;
void (*ppc_watch_hook)(struct ppc_cpu *cpu, uint32_t address, unsigned int bytes, uint64_t value);

static inline void watch(struct ppc_cpu *cpu, uint32_t a, unsigned int n, uint64_t v)
{
    if (__builtin_expect(a - ppc_watch_start < ppc_watch_size, 0) && ppc_watch_hook)
        ppc_watch_hook(cpu, a, n, v);
}

static inline void store32(struct ppc_cpu *cpu, uint32_t a, uint32_t v)
{
    watch(cpu, a, 4, v);
    if (swapped(cpu, a)) {
        swapped_store(cpu, a, 4, v);
        return;
    }
    v = __builtin_bswap32(v);
    memcpy(at(cpu, a, 4), &v, 4);
}

static inline void store16(struct ppc_cpu *cpu, uint32_t a, uint32_t v)
{
    uint16_t w = __builtin_bswap16((uint16_t)v);

    watch(cpu, a, 2, v);
    if (swapped(cpu, a)) {
        swapped_store(cpu, a, 2, v);
        return;
    }
    memcpy(at(cpu, a, 2), &w, 2);
}

static inline void store8(struct ppc_cpu *cpu, uint32_t a, uint32_t v)
{
    watch(cpu, a, 1, v);
    if (swapped(cpu, a)) {
        swapped_store(cpu, a, 1, v);
        return;
    }
    *at(cpu, a, 1) = (uint8_t)v;
}

static inline void store64(struct ppc_cpu *cpu, uint32_t a, uint64_t v)
{
    watch(cpu, a, 8, v);
    if (swapped(cpu, a)) {
        swapped_store(cpu, a, 8, v);
        return;
    }
    v = __builtin_bswap64(v);
    memcpy(at(cpu, a, 8), &v, 8);
}

uint32_t ppc_read32(struct ppc_cpu *cpu, uint32_t address)
{
    uint32_t v;

    if ((uint64_t)address + 4 > cpu->size)
        return 0;
    memcpy(&v, cpu->base + address, 4);
    return __builtin_bswap32(v);
}

void ppc_write32(struct ppc_cpu *cpu, uint32_t address, uint32_t value)
{
    if ((uint64_t)address + 4 > cpu->size)
        return;
    value = __builtin_bswap32(value);
    memcpy(cpu->base + address, &value, 4);
}

/* ---- registers ---------------------------------------------------------------------- */

#define XER_SO 0x80000000u
#define XER_OV 0x40000000u
#define XER_CA 0x20000000u

#define CR_LT 8u
#define CR_GT 4u
#define CR_EQ 2u
#define CR_SO 1u

static inline void set_cr_field(struct ppc_cpu *cpu, int field, uint32_t value)
{
    int shift = 28 - 4 * field;

    cpu->cr = (cpu->cr & ~(15u << shift)) | ((value & 15u) << shift);
}

static inline uint32_t get_cr_field(const struct ppc_cpu *cpu, int field)
{
    return cpu->cr >> (28 - 4 * field) & 15u;
}

static inline int cr_bit(const struct ppc_cpu *cpu, int bit)
{
    return cpu->cr >> (31 - bit) & 1;
}

static inline void set_cr_bit(struct ppc_cpu *cpu, int bit, int value)
{
    uint32_t m = 1u << (31 - bit);

    cpu->cr = value ? cpu->cr | m : cpu->cr & ~m;
}

static inline void record(struct ppc_cpu *cpu, uint32_t result)
{
    uint32_t c = (int32_t)result < 0 ? CR_LT : result ? CR_GT : CR_EQ;

    set_cr_field(cpu, 0, c | (cpu->xer & XER_SO ? CR_SO : 0));
}

static inline void set_ca(struct ppc_cpu *cpu, int ca)
{
    cpu->xer = ca ? cpu->xer | XER_CA : cpu->xer & ~XER_CA;
}

static inline void set_ov(struct ppc_cpu *cpu, int ov)
{
    if (ov)
        cpu->xer |= XER_OV | XER_SO;
    else
        cpu->xer &= ~XER_OV;
}

static inline uint32_t mask(int mb, int me)
{
    uint32_t m1 = 0xffffffffu >> mb, m2 = me == 31 ? 0 : 0xffffffffu >> (me + 1);

    return mb <= me ? m1 & ~m2 : m1 | ~m2;
}

static inline uint32_t rotl(uint32_t v, int n)
{
    n &= 31;
    return n ? v << n | v >> (32 - n) : v;
}

/* ---- floating point ------------------------------------------------------------------- */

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

double ppc_fpr(const struct ppc_cpu *cpu, int n)
{
    return as_double(cpu->fpr[n]);
}

void ppc_set_fpr(struct ppc_cpu *cpu, int n, double value)
{
    cpu->fpr[n] = bits_of(value);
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

/* The host's rounding modes for FPSCR[RN] */
static const int modes[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};

static void set_rounding(struct ppc_cpu *cpu)
{
    fesetround(modes[cpu->fpscr & 3]);
}

/* An operation of the host's between host_begin (which sets the rounding
 * mode, or keeps it for -1, and clears the exception flags) and host_flags.
 * On x86-64 all arithmetic here is SSE, and one access to MXCSR does what
 * takes the C library's functions many, as they do the x87 unit too. Only
 * the C library's fma, on a CPU without that instruction, may calculate
 * with the x87 unit: for it, x87 is set, and the functions are used. So on
 * such a CPU both units have the same rounding mode between instructions
 * (host_keep_x87).
 * KEEP goes around each operation, on its operands and its result: the
 * compiler does not move the operation over it. */
#ifdef __x86_64__
#define HOST_MXCSR 1
#define MXCSR_FLAGS 0x3fu       /* FE_INVALID and the others, and denormal operand */
#define MXCSR_MODE 0x6000u      /* FE_TOWARDZERO and the others, << 3 */
#define KEEP(v) __asm__ volatile("" : "+x"(v))
#define HOST_FMA (__builtin_cpu_supports("fma") != 0)

static inline uint32_t get_mxcsr(void)
{
    uint32_t v;

    __asm__ volatile("stmxcsr %0" : "=m"(v) : : "memory");
    return v;
}

static inline void set_mxcsr(uint32_t v)
{
    __asm__ volatile("ldmxcsr %0" : : "m"(v) : "memory");
}
#else
#define KEEP(v) ((void)0)
#endif

static inline void host_begin(int mode, int x87)
{
#ifdef HOST_MXCSR
    if (!x87) {
        uint32_t v = get_mxcsr();

        set_mxcsr(mode < 0 ? v & ~MXCSR_FLAGS : (v & ~(MXCSR_FLAGS | MXCSR_MODE)) | (uint32_t)mode << 3);
        return;
    }
#else
    (void)x87;
#endif
    if (mode >= 0)
        fesetround(mode);
    feclearexcept(FE_ALL_EXCEPT);
}

/* After host_begin(mode, 0) that sets the program's own mode. */
static inline void host_keep_x87(int mode)
{
#ifdef HOST_MXCSR
    if (!HOST_FMA && fegetround() != mode)      /* the x87 unit's */
        fesetround(mode);
#else
    (void)mode;
#endif
}

/* What the host raised since host_begin, as FPSCR bits. */
static inline uint32_t host_flags(int x87)
{
#ifdef HOST_MXCSR
    int e = x87 ? fetestexcept(FE_ALL_EXCEPT) : (int)(get_mxcsr() & FE_ALL_EXCEPT);
#else
    int e = fetestexcept(FE_ALL_EXCEPT);
#endif
    uint32_t f = 0;

    (void)x87;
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
    double d = as_double(b);

    if (is_nan(b))
        return b & 0xffffffffe0000000ull;
    KEEP(d);
    d = (double)(float)d;
    KEEP(d);
    return bits_of(d);
}

/* a * c + b, rounded once. x87: with the C library's */
static inline double host_fma(double a, double c, double b, int x87)
{
#ifdef HOST_MXCSR
    if (!x87) {
        __asm__("vfmadd213sd %2, %1, %0" : "+x"(a) : "x"(c), "x"(b));
        return a;
    }
#else
    (void)x87;
#endif
    return fma(a, c, b);
}

/* The usual operands, calculated without the host's flags: r and raised as
 * arith has them, or 0 where this is not proved exact and arith goes its
 * long way. Only with the host in round to nearest and FPSCR as well.
 * Everything is plain arithmetic of doubles, and must stay as it is written:
 * not on hosts where the compiler may make a * b + c one operation. */
#if defined(HOST_MXCSR) && !defined(__FMA__) && !defined(__FMA4__) && !defined(__FAST_MATH__)
#define ARITH_FAST 1

/* 0, or a normal number that a single can hold */
static inline int fast_single(uint64_t b)
{
    return !(b << 1) || (!(b & 0x1fffffffu) && (uint32_t)(b >> 52 & 0x7ff) - 897 < 254);
}

/* 0, or a double far from both ends: 2^-823 to 2^777 */
static inline int fast_double(uint64_t b)
{
    return !(b << 1) || (uint32_t)(b >> 52 & 0x7ff) - 200 < 1600;
}

/* What s = a + b lost: exact (Knuth), as nothing here overflows. */
static inline double sum_error(double a, double b, double s)
{
    double t = s - a;

    return (a - (s - t)) + (b - t);
}

/* What p = a * b lost: exact (Dekker) in fast_double's range. */
static inline double product_error(double a, double b, double p)
{
    double ah = a * 134217729.0, bh = b * 134217729.0, al, bl;     /* 2^27 + 1 */

    ah -= ah - a;
    bh -= bh - b;
    al = a - ah;
    bl = b - bh;
    return ((ah * bh - p) + ah * bl + al * bh) + al * bl;
}

static inline int arith_fast(enum fop op, uint64_t a, uint64_t b, uint64_t c, int single, uint64_t *result,
                             uint32_t *raised)
{
    double x = as_double(a), y = as_double(b), z = as_double(c), r, lost;
    uint64_t magnitude;

    if (op == F_SUB || op == F_MSUB || op == F_NMSUB)
        y = -y;
    if (single) {
        float f;

        if (!fast_single(a) || !fast_single(b) || !fast_single(c))
            return 0;       /* an operand the instruction has not is 0 */
        switch (op) {
        case F_MUL:         /* 48 bits: exact in a double */
            r = x * z;
            lost = 0;
            break;
        case F_ADD:
        case F_SUB:         /* rounded twice is as once: 53 bits are more than 2 * 24 + 1 */
            r = x + y;
            lost = sum_error(x, y, r);
            break;
        case F_DIV:         /* the same; exact if the single times y is x again */
            if (is_zero(b))
                return 0;
            r = x / y;
            f = (float)r;
            lost = (double)f * y - x;
            if (lost == 0)
                r = f;
            break;
        case F_MADD:
        case F_MSUB:
        case F_NMADD:
        case F_NMSUB: {     /* the sum rounded to odd: the last bit set if anything was lost */
            double p = x * z;

            r = p + y;
            lost = sum_error(p, y, r);
            if (lost != 0 && !(bits_of(r) & 1))
                r = as_double(bits_of(r) + ((lost > 0) == (r > 0) ? 1 : -1ull));
            break;
        }
        default:
            return 0;
        }
        /* 0, or from 2^-126 to below 2^127: no underflow or overflow */
        magnitude = bits_of(r) & 0x7fffffffffffffffull;
        if (magnitude ? magnitude < 0x3810000000000000ull || magnitude >= 0x47e0000000000000ull : lost != 0)
            return 0;
        f = (float)r;
        *raised = lost != 0 || (double)f != r ? FP_XX | FP_FI : 0;
        r = f;
    } else {
        if (!fast_double(a) || !fast_double(b) || !fast_double(c))
            return 0;
        switch (op) {
        case F_ADD:
        case F_SUB:
            r = x + y;
            lost = sum_error(x, y, r);
            break;
        case F_MUL:
            r = x * z;
            if (is_zero(bits_of(r)) ? !is_zero(a) && !is_zero(c) : !fast_double(bits_of(r)))
                return 0;
            lost = product_error(x, z, r);
            break;
        default:
            return 0;
        }
        *raised = lost != 0 ? FP_XX | FP_FI : 0;
    }
    *result = bits_of(r) ^ (uint64_t)(op == F_NMADD || op == F_NMSUB) << 63;
    return 1;
}
#endif

/* One arithmetic instruction: frD = op(a, b, c), FPSCR updated. */
static uint64_t arith(struct ppc_cpu *cpu, enum fop op, uint64_t a, uint64_t b, uint64_t c, int single)
{
    uint32_t raised = 0;
    uint64_t r;
    double x = as_double(a), y = as_double(b), z = as_double(c), v;
    int fused = op >= F_MADD && op <= F_NMSUB;
#ifdef HOST_MXCSR
    int x87 = fused && !HOST_FMA;
#else
    int x87 = 0;
#endif

#ifdef ARITH_FAST
    /* RN to nearest and no exception enabled; the host's mode is looked at
     * as well, as a nested run may have left another one */
    if ((single ? op <= F_DIV || fused : op <= F_MUL) &&
        !(cpu->fpscr & (3 | FP_VE | FP_OE | FP_UE | FP_ZE | FP_XE)) && !(get_mxcsr() & MXCSR_MODE) &&
        arith_fast(op, a, b, c, single, &r, &raised))
        goto classify;
#endif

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
    host_begin(single ? FE_TOWARDZERO : -1, x87);
    KEEP(x);
    KEEP(y);
    KEEP(z);
    switch (op) {
    case F_ADD: v = x + y; break;
    case F_SUB: v = x - y; break;
    case F_MUL: v = x * z; break;
    case F_DIV: v = x / y; break;
    case F_SQRT: v = sqrt(y); break;
    case F_RES: v = 1.0 / y; break;
    case F_RSQRTE: v = 1.0 / sqrt(y); break;
    case F_MADD:
    case F_NMADD: v = host_fma(x, z, y, x87); break;
    default: v = host_fma(x, z, -y, x87); break;
    }
    KEEP(v);
    r = bits_of(v);
    if (op == F_NMADD || op == F_NMSUB)
        r ^= 1ull << 63;
    if (single) {
        uint32_t f = host_flags(x87);
        uint64_t magnitude;

        raised |= f & ~(FP_UX | FP_OX);
        if ((f & FP_XX) && !is_nan(r) && !is_inf(r) && !is_zero(r))
            r |= 1;
        magnitude = r & 0x7fffffffffffffffull;
        host_begin(modes[cpu->fpscr & 3], x87);
        if (!x87)
            host_keep_x87(modes[cpu->fpscr & 3]);
        r = round_single(r);
        raised |= host_flags(x87) & ~FP_UX;
        if ((raised & FP_XX) && magnitude < 0x3810000000000000ull)    /* below 2^-126, zero included */
            raised |= FP_UX;
    } else {
        raised |= host_flags(x87);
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

static uint64_t load_single(uint32_t w)
{
    uint32_t exponent = w >> 23 & 0xff;

    if (exponent == 0xff)
        return (uint64_t)(w >> 31) << 63 | 0x7ff0000000000000ull | (uint64_t)(w & 0x7fffff) << 29;
    {
        float f;

        memcpy(&f, &w, 4);
        return bits_of((double)f);
    }
}

static uint32_t store_single(uint64_t b)
{
    uint32_t exponent = (uint32_t)(b >> 52 & 0x7ff);

    if (exponent > 896 || is_zero(b))
        return (uint32_t)(b >> 32 & 0xc0000000u) | (uint32_t)(b >> 29 & 0x3fffffffu);
    if (exponent >= 874) {
        uint64_t fraction = (1ull << 52) | (b & 0xfffffffffffffull);

        fraction >>= 897 - exponent;
        return (uint32_t)(b >> 63) << 31 | (uint32_t)(fraction >> 29 & 0x7fffff);
    }
    return (uint32_t)(b >> 63) << 31;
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

static void fcompare(struct ppc_cpu *cpu, int field, uint64_t a, uint64_t b, int ordered)
{
    uint32_t c, raised = 0;

    if (is_nan(a) || is_nan(b)) {
        c = 1;
        if (is_snan(a) || is_snan(b)) {
            raised |= FP_VXSNAN;
            if (ordered && !(cpu->fpscr & FP_VE))
                raised |= FP_VXVC;
        } else if (ordered) {
            raised |= FP_VXVC;
        }
    } else {
        double x = as_double(a), y = as_double(b);

        c = x < y ? 8 : x > y ? 4 : 2;
    }
    set_cr_field(cpu, field, c);
    cpu->fpscr = (cpu->fpscr & ~(15u << 12)) | c << 12;
    if (raised & FP_VXVC)
        cpu->fpscr |= 0x10u << 12;     /* invalid compare: FPRF says QNaN */
    fpscr_update(cpu, raised);
}

/* ---- the time base ---------------------------------------------------------------------- */

static uint64_t time_base(struct ppc_cpu *cpu)
{
    struct timespec t;
    unsigned __int128 ns;

    clock_gettime(CLOCK_MONOTONIC, &t);
    ns = (unsigned __int128)t.tv_sec * 1000000000u + (unsigned __int128)t.tv_nsec;
    return (uint64_t)(ns * cpu->tb_hz / 1000000000u) + (uint64_t)cpu->tb_offset;
}

uint64_t ppc_time_base(struct ppc_cpu *cpu)
{
    return time_base(cpu);
}

uint32_t ppc_time_base_low(struct ppc_cpu *cpu)
{
    return (uint32_t)time_base(cpu);
}

/* ---- the machine --------------------------------------------------------------------------- */

void ppc_reset(struct ppc_cpu *cpu, uint8_t *base, uint64_t size)
{
    memset(cpu, 0, sizeof(*cpu));
    cpu->base = base;
    cpu->size = size;
    cpu->pvr = 0x00090202;      /* 604e */
    cpu->tb_hz = 16666666;      /* a 66 MHz bus, divided by four */
    cpu->msr = 0x00002000;      /* FP available */
}

#define D(i) ((int)((i) >> 21 & 31))
#define A(i) ((int)((i) >> 16 & 31))
#define B(i) ((int)((i) >> 11 & 31))
#define C(i) ((int)((i) >> 6 & 31))
#define SIMM(i) ((int32_t)(int16_t)(i))
#define UIMM(i) ((uint32_t)(i) & 0xffffu)
#define RC(i) ((i) & 1u)

static int branch_taken(struct ppc_cpu *cpu, uint32_t bo, uint32_t bi, int use_ctr)
{
    int ctr_ok = 1, cond_ok;

    if (use_ctr && !(bo & 4)) {
        cpu->ctr--;
        ctr_ok = (cpu->ctr != 0) != ((bo >> 1) & 1);
    }
    cond_ok = (bo & 16) || cr_bit(cpu, (int)bi) == (int)((bo >> 3) & 1);
    return ctr_ok && cond_ok;
}

static int trap(uint32_t to, uint32_t a, uint32_t b)
{
    int32_t sa = (int32_t)a, sb = (int32_t)b;

    return ((to & 16) && sa < sb) || ((to & 8) && sa > sb) || ((to & 4) && a == b) || ((to & 2) && a < b) ||
           ((to & 1) && a > b);
}

/* rD = a + b + carry, with CA and (if oe) OV */
static uint32_t add3(struct ppc_cpu *cpu, uint32_t a, uint32_t b, uint32_t carry, int set_carry, int oe)
{
    uint64_t wide = (uint64_t)a + b + carry;
    uint32_t r = (uint32_t)wide;

    if (set_carry)
        set_ca(cpu, (int)(wide >> 32));
    if (oe)
        set_ov(cpu, (int)(((a ^ r) & (b ^ r)) >> 31));
    return r;
}

static uint32_t spr_read(struct ppc_cpu *cpu, int n)
{
    switch (n) {
    case 1: return cpu->xer;
    case 8: return cpu->lr;
    case 9: return cpu->ctr;
    case 26: return cpu->srr0;
    case 27: return cpu->srr1;
    case 268: return (uint32_t)time_base(cpu);
    case 269: return (uint32_t)(time_base(cpu) >> 32);
    case 287: return cpu->pvr;
    default: return cpu->spr[n & 1023];
    }
}

static void spr_write(struct ppc_cpu *cpu, int n, uint32_t v)
{
    switch (n) {
    case 1: cpu->xer = v & 0xe000ff7fu; break;
    case 8: cpu->lr = v; break;
    case 9: cpu->ctr = v; break;
    case 26: cpu->srr0 = v; break;
    case 27: cpu->srr1 = v; break;
    case 284: cpu->tb_offset += (int64_t)v - (int64_t)(uint32_t)time_base(cpu); break;
    case 285: cpu->tb_offset += ((int64_t)v - (int64_t)(time_base(cpu) >> 32)) << 32; break;
    default: cpu->spr[n & 1023] = v; break;
    }
}

/* lswi/lswx and stswi/stswx */
static void load_string(struct ppc_cpu *cpu, int d, uint32_t ea, uint32_t n)
{
    int r = d - 1;

    for (uint32_t i = 0; i < n; ++i) {
        int shift = 24 - 8 * (int)(i & 3);

        if (!(i & 3)) {
            r = (r + 1) & 31;
            cpu->gpr[r] = 0;
        }
        cpu->gpr[r] |= load8(cpu, ea + i) << shift;
    }
}

static void store_string(struct ppc_cpu *cpu, int s, uint32_t ea, uint32_t n)
{
    int r = s - 1;

    for (uint32_t i = 0; i < n; ++i) {
        if (!(i & 3))
            r = (r + 1) & 31;
        store8(cpu, ea + i, cpu->gpr[r] >> (24 - 8 * (int)(i & 3)));
    }
}

/* From a SIGSEGV handler (installed with SA_NODEFER) of the thread that
 * runs ppc_run: the instruction faults as an address outside the memory. */
int ppc_fault_now(void)
{
    if (!fault_exit)
        return 0;
    longjmp(*fault_exit, 1);
}

/* One instruction i at pc. Returns 0 with cpu->pc at the next one, or why
 * it stopped: pc at the instruction, after it for native calls and sc. */
static inline __attribute__((always_inline)) int step(struct ppc_cpu *cpu, uint32_t i, uint32_t pc)
{
    uint32_t next = pc + 4;
    uint32_t *g = cpu->gpr;

    switch (i >> 26) {
    case 1:     /* the native call */
        cpu->pc = next;
        if (cpu->native) {
            int r;

            cpu->call_pc = pc, cpu->in_call = 1;
            r = cpu->native(cpu, i & 0x03ffffffu);
            cpu->in_call = 0;
            if (r) {
                cpu->stop_value = r;
                return PPC_NATIVE;
            }
        }
        return 0;    /* pc is set */
    case 3:     /* twi */
        if (trap((uint32_t)D(i), g[A(i)], (uint32_t)SIMM(i))) {
            return PPC_TRAP;
        }
        break;
    case 7: {   /* mulli */
        g[D(i)] = (uint32_t)((int32_t)g[A(i)] * SIMM(i));
        break;
    }
    case 8: {   /* subfic */
        g[D(i)] = add3(cpu, ~g[A(i)], (uint32_t)SIMM(i), 1, 1, 0);
        break;
    }
    case 10: {  /* cmpli */
        uint32_t a = g[A(i)], b = UIMM(i);

        set_cr_field(cpu, D(i) >> 2, (a < b ? CR_LT : a > b ? CR_GT : CR_EQ) | (cpu->xer & XER_SO ? CR_SO : 0));
        break;
    }
    case 11: {  /* cmpi */
        int32_t a = (int32_t)g[A(i)], b = SIMM(i);

        set_cr_field(cpu, D(i) >> 2, (a < b ? CR_LT : a > b ? CR_GT : CR_EQ) | (cpu->xer & XER_SO ? CR_SO : 0));
        break;
    }
    case 12:    /* addic */
    case 13:    /* addic. */
        g[D(i)] = add3(cpu, g[A(i)], (uint32_t)SIMM(i), 0, 1, 0);
        if ((i >> 26) == 13)
            record(cpu, g[D(i)]);
        break;
    case 14:    /* addi */
        g[D(i)] = (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i);
        break;
    case 15:    /* addis */
        g[D(i)] = (A(i) ? g[A(i)] : 0) + (UIMM(i) << 16);
        break;
    case 16: {  /* bc */
        uint32_t target = (uint32_t)(int32_t)(int16_t)(i & 0xfffc);

        if (!(i & 2))
            target += pc;
        if (i & 1)
            cpu->lr = next;
        if (branch_taken(cpu, (uint32_t)D(i), (uint32_t)A(i), 1))
            next = target;
        break;
    }
    case 17:    /* sc */
        cpu->pc = next;
        if (cpu->syscall) {
            int r;

            cpu->call_pc = pc, cpu->in_call = 1;
            r = cpu->syscall(cpu);
            cpu->in_call = 0;
            if (r) {
                cpu->stop_value = r;
                return PPC_SYSCALL;
            }
        }
        return 0;    /* pc is set */
    case 18: {  /* b */
        uint32_t target = (uint32_t)((int32_t)(i << 6) >> 6) & ~3u;

        if (!(i & 2))
            target += pc;
        if (i & 1)
            cpu->lr = next;
        next = target;
        break;
    }
    case 19:
        switch ((i >> 1) & 0x3ff) {
        case 0:     /* mcrf */
            set_cr_field(cpu, D(i) >> 2, get_cr_field(cpu, A(i) >> 2));
            break;
        case 16: {  /* bclr */
            uint32_t target = cpu->lr & ~3u;

            if (branch_taken(cpu, (uint32_t)D(i), (uint32_t)A(i), 1))
                next = target;
            if (i & 1)
                cpu->lr = pc + 4;
            break;
        }
        case 528: { /* bcctr */
            uint32_t target = cpu->ctr & ~3u;

            if (branch_taken(cpu, (uint32_t)D(i), (uint32_t)A(i), 0))
                next = target;
            if (i & 1)
                cpu->lr = pc + 4;
            break;
        }
        case 33: set_cr_bit(cpu, D(i), !(cr_bit(cpu, A(i)) | cr_bit(cpu, B(i)))); break;     /* crnor */
        case 129: set_cr_bit(cpu, D(i), cr_bit(cpu, A(i)) & !cr_bit(cpu, B(i))); break;     /* crandc */
        case 193: set_cr_bit(cpu, D(i), cr_bit(cpu, A(i)) ^ cr_bit(cpu, B(i))); break;      /* crxor */
        case 225: set_cr_bit(cpu, D(i), !(cr_bit(cpu, A(i)) & cr_bit(cpu, B(i)))); break;   /* crnand */
        case 257: set_cr_bit(cpu, D(i), cr_bit(cpu, A(i)) & cr_bit(cpu, B(i))); break;      /* crand */
        case 289: set_cr_bit(cpu, D(i), cr_bit(cpu, A(i)) == cr_bit(cpu, B(i))); break;     /* creqv */
        case 417: set_cr_bit(cpu, D(i), cr_bit(cpu, A(i)) | !cr_bit(cpu, B(i))); break;     /* crorc */
        case 449: set_cr_bit(cpu, D(i), cr_bit(cpu, A(i)) | cr_bit(cpu, B(i))); break;      /* cror */
        case 150: break;    /* isync */
        case 50:            /* rfi */
            cpu->msr = cpu->srr1;
            next = cpu->srr0 & ~3u;
            break;
        default:
            return PPC_ILLEGAL;
        }
        break;
    case 20: {  /* rlwimi */
        uint32_t m = mask((int)((i >> 6) & 31), (int)((i >> 1) & 31));
        uint32_t r = rotl(g[D(i)], B(i));

        g[A(i)] = (r & m) | (g[A(i)] & ~m);
        if (RC(i))
            record(cpu, g[A(i)]);
        break;
    }
    case 21: {  /* rlwinm */
        g[A(i)] = rotl(g[D(i)], B(i)) & mask((int)((i >> 6) & 31), (int)((i >> 1) & 31));
        if (RC(i))
            record(cpu, g[A(i)]);
        break;
    }
    case 23: {  /* rlwnm */
        g[A(i)] = rotl(g[D(i)], (int)(g[B(i)] & 31)) & mask((int)((i >> 6) & 31), (int)((i >> 1) & 31));
        if (RC(i))
            record(cpu, g[A(i)]);
        break;
    }
    case 24: g[A(i)] = g[D(i)] | UIMM(i); break;            /* ori */
    case 25: g[A(i)] = g[D(i)] | UIMM(i) << 16; break;      /* oris */
    case 26: g[A(i)] = g[D(i)] ^ UIMM(i); break;            /* xori */
    case 27: g[A(i)] = g[D(i)] ^ UIMM(i) << 16; break;      /* xoris */
    case 28: g[A(i)] = g[D(i)] & UIMM(i); record(cpu, g[A(i)]); break;          /* andi. */
    case 29: g[A(i)] = g[D(i)] & UIMM(i) << 16; record(cpu, g[A(i)]); break;    /* andis. */

    case 31: {
        uint32_t xo = (i >> 1) & 0x3ff, xo9 = xo & 0x1ff;
        int oe = (int)((i >> 10) & 1), d = D(i), a = A(i), b = B(i);
        uint32_t ra = g[a], rb = g[b], ea_x = (a ? ra : 0) + rb;
        int arithmetic = 1;

        switch (xo9) {
        case 266: g[d] = add3(cpu, ra, rb, 0, 0, oe); break;                       /* add */
        case 10: g[d] = add3(cpu, ra, rb, 0, 1, oe); break;                        /* addc */
        case 138: g[d] = add3(cpu, ra, rb, cpu->xer >> 29 & 1, 1, oe); break;      /* adde */
        case 234: g[d] = add3(cpu, ra, 0xffffffffu, cpu->xer >> 29 & 1, 1, oe); break; /* addme */
        case 202: g[d] = add3(cpu, ra, 0, cpu->xer >> 29 & 1, 1, oe); break;       /* addze */
        case 40: g[d] = add3(cpu, ~ra, rb, 1, 0, oe); break;                       /* subf */
        case 8: g[d] = add3(cpu, ~ra, rb, 1, 1, oe); break;                        /* subfc */
        case 136: g[d] = add3(cpu, ~ra, rb, cpu->xer >> 29 & 1, 1, oe); break;     /* subfe */
        case 232: g[d] = add3(cpu, ~ra, 0xffffffffu, cpu->xer >> 29 & 1, 1, oe); break; /* subfme */
        case 200: g[d] = add3(cpu, ~ra, 0, cpu->xer >> 29 & 1, 1, oe); break;      /* subfze */
        case 104: g[d] = add3(cpu, ~ra, 0, 1, 0, oe); break;                       /* neg */
        case 235: {                                                                 /* mullw */
            int64_t p = (int64_t)(int32_t)ra * (int32_t)rb;

            g[d] = (uint32_t)p;
            if (oe)
                set_ov(cpu, p != (int32_t)p);
            break;
        }
        case 75:                                                                    /* mulhw */
            g[d] = (uint32_t)(((int64_t)(int32_t)ra * (int32_t)rb) >> 32);
            break;
        case 11:                                                                    /* mulhwu */
            g[d] = (uint32_t)(((uint64_t)ra * rb) >> 32);
            break;
        case 491: {                                                                 /* divw */
            int bad = rb == 0 || (ra == 0x80000000u && rb == 0xffffffffu);

            g[d] = bad ? ((int32_t)ra < 0 && rb == 0 ? 0xffffffffu : 0) : (uint32_t)((int32_t)ra / (int32_t)rb);
            if (oe)
                set_ov(cpu, bad);
            break;
        }
        case 459: {                                                                 /* divwu */
            g[d] = rb ? ra / rb : 0;
            if (oe)
                set_ov(cpu, rb == 0);
            break;
        }
        default:
            arithmetic = 0;
            break;
        }
        /* mulhw/mulhwu have no OE form: those numbers are not theirs */
        if (arithmetic && (xo9 == 75 || xo9 == 11) && xo != xo9)
            arithmetic = 0;
        if (arithmetic) {
            if (RC(i))
                record(cpu, g[d]);
            break;
        }

        switch (xo) {
        case 0: {   /* cmp */
            int32_t x = (int32_t)ra, y = (int32_t)rb;

            set_cr_field(cpu, d >> 2, (x < y ? CR_LT : x > y ? CR_GT : CR_EQ) | (cpu->xer & XER_SO ? CR_SO : 0));
            break;
        }
        case 32:    /* cmpl */
            set_cr_field(cpu, d >> 2, (ra < rb ? CR_LT : ra > rb ? CR_GT : CR_EQ) | (cpu->xer & XER_SO ? CR_SO : 0));
            break;
        case 4:     /* tw */
            if (trap((uint32_t)d, ra, rb)) {
                return PPC_TRAP;
            }
            break;
        case 19: g[d] = cpu->cr; break;                                     /* mfcr */
        case 144: {                                                         /* mtcrf */
            uint32_t fxm = (i >> 12) & 0xff, m = 0;

            for (int f = 0; f < 8; ++f)
                if (fxm & (0x80u >> f))
                    m |= 0xf0000000u >> (4 * f);
            cpu->cr = (cpu->cr & ~m) | (g[d] & m);
            break;
        }
        case 512:                                                           /* mcrxr */
            set_cr_field(cpu, d >> 2, cpu->xer >> 28);
            cpu->xer &= 0x0fffffffu;
            break;
        case 83: g[d] = cpu->msr; break;                                    /* mfmsr */
        case 146: cpu->msr = g[d]; break;                                   /* mtmsr */
        case 339: g[d] = spr_read(cpu, (int)(((i >> 16) & 31) | ((i >> 6) & 0x3e0))); break;  /* mfspr */
        case 371: g[d] = spr_read(cpu, (int)(((i >> 16) & 31) | ((i >> 6) & 0x3e0))); break;  /* mftb */
        case 467: spr_write(cpu, (int)(((i >> 16) & 31) | ((i >> 6) & 0x3e0)), g[d]); break; /* mtspr */
        case 595: g[d] = cpu->sr[(i >> 16) & 15]; break;                    /* mfsr */
        case 659: g[d] = cpu->sr[rb >> 28]; break;                          /* mfsrin */
        case 210: cpu->sr[(i >> 16) & 15] = g[d]; break;                    /* mtsr */
        case 242: cpu->sr[rb >> 28] = g[d]; break;                          /* mtsrin */

        case 28: g[a] = g[d] & rb; goto logical;                            /* and */
        case 60: g[a] = g[d] & ~rb; goto logical;                           /* andc */
        case 444: g[a] = g[d] | rb; goto logical;                           /* or */
        case 412: g[a] = g[d] | ~rb; goto logical;                          /* orc */
        case 316: g[a] = g[d] ^ rb; goto logical;                           /* xor */
        case 476: g[a] = ~(g[d] & rb); goto logical;                        /* nand */
        case 124: g[a] = ~(g[d] | rb); goto logical;                        /* nor */
        case 284: g[a] = ~(g[d] ^ rb); goto logical;                        /* eqv */
        case 954: g[a] = (uint32_t)(int32_t)(int8_t)g[d]; goto logical;     /* extsb */
        case 922: g[a] = (uint32_t)(int32_t)(int16_t)g[d]; goto logical;    /* extsh */
        case 26: g[a] = g[d] ? (uint32_t)__builtin_clz(g[d]) : 32; goto logical; /* cntlzw */
        case 24: {                                                          /* slw */
            uint32_t n = rb & 0x3f;

            g[a] = n > 31 ? 0 : g[d] << n;
            goto logical;
        }
        case 536: {                                                         /* srw */
            uint32_t n = rb & 0x3f;

            g[a] = n > 31 ? 0 : g[d] >> n;
            goto logical;
        }
        case 792: {                                                         /* sraw */
            uint32_t n = rb & 0x3f, s = g[d];

            if (n > 31) {
                g[a] = (uint32_t)((int32_t)s >> 31);
                set_ca(cpu, (int32_t)s < 0);
            } else {
                g[a] = (uint32_t)((int32_t)s >> n);
                set_ca(cpu, (int32_t)s < 0 && n && (s & ((1u << n) - 1)));
            }
            goto logical;
        }
        case 824: {                                                         /* srawi */
            uint32_t n = (uint32_t)b, s = g[d];

            g[a] = (uint32_t)((int32_t)s >> n);
            set_ca(cpu, (int32_t)s < 0 && n && (s & ((1u << n) - 1)));
            goto logical;
        }
        logical:
            if (RC(i))
                record(cpu, g[a]);
            break;

        /* loads and stores, indexed */
        case 23: g[d] = load32(cpu, ea_x); break;                           /* lwzx */
        case 55: g[d] = load32(cpu, ra + rb); g[a] = ra + rb; break;        /* lwzux */
        case 87: g[d] = load8(cpu, ea_x); break;                            /* lbzx */
        case 119: g[d] = load8(cpu, ra + rb); g[a] = ra + rb; break;        /* lbzux */
        case 279: g[d] = load16(cpu, ea_x); break;                          /* lhzx */
        case 311: g[d] = load16(cpu, ra + rb); g[a] = ra + rb; break;       /* lhzux */
        case 343: g[d] = (uint32_t)(int32_t)(int16_t)load16(cpu, ea_x); break;     /* lhax */
        case 375: g[d] = (uint32_t)(int32_t)(int16_t)load16(cpu, ra + rb); g[a] = ra + rb; break; /* lhaux */
        case 151: store32(cpu, ea_x, g[d]); break;                          /* stwx */
        case 183: store32(cpu, ra + rb, g[d]); g[a] = ra + rb; break;       /* stwux */
        case 215: store8(cpu, ea_x, g[d]); break;                           /* stbx */
        case 247: store8(cpu, ra + rb, g[d]); g[a] = ra + rb; break;        /* stbux */
        case 407: store16(cpu, ea_x, g[d]); break;                          /* sthx */
        case 439: store16(cpu, ra + rb, g[d]); g[a] = ra + rb; break;       /* sthux */
        case 534: g[d] = __builtin_bswap32(load32(cpu, ea_x)); break;       /* lwbrx */
        case 790: g[d] = __builtin_bswap16((uint16_t)load16(cpu, ea_x)); break; /* lhbrx */
        case 662: store32(cpu, ea_x, __builtin_bswap32(g[d])); break;       /* stwbrx */
        case 918: store16(cpu, ea_x, __builtin_bswap16((uint16_t)g[d])); break; /* sthbrx */
        case 20:                                                            /* lwarx */
            g[d] = load32(cpu, ea_x);
            cpu->reserved = 1;
            cpu->reserve_address = ea_x;
            cpu->reserve_value = g[d];
            break;
        case 150: {                                                         /* stwcx. */
            int ok = 0;

            if (cpu->reserved && cpu->reserve_address == ea_x) {
                uint32_t *p = (uint32_t *)(void *)at(cpu, ea_x, 4);
                uint32_t expected = __builtin_bswap32(cpu->reserve_value);

                ok = __atomic_compare_exchange_n(p, &expected, __builtin_bswap32(g[d]), 0, __ATOMIC_SEQ_CST,
                                                 __ATOMIC_SEQ_CST);
            }
            cpu->reserved = 0;
            set_cr_field(cpu, 0, (ok ? CR_EQ : 0) | (cpu->xer & XER_SO ? CR_SO : 0));
            break;
        }
        case 597: load_string(cpu, d, a ? ra : 0, b ? (uint32_t)b : 32); break;    /* lswi */
        case 533: load_string(cpu, d, ea_x, cpu->xer & 0x7f); break;               /* lswx */
        case 725: store_string(cpu, d, a ? ra : 0, b ? (uint32_t)b : 32); break;   /* stswi */
        case 661: store_string(cpu, d, ea_x, cpu->xer & 0x7f); break;              /* stswx */

        case 535: cpu->fpr[d] = load_single(load32(cpu, ea_x)); break;      /* lfsx */
        case 567: cpu->fpr[d] = load_single(load32(cpu, ra + rb)); g[a] = ra + rb; break; /* lfsux */
        case 599: cpu->fpr[d] = load64(cpu, ea_x); break;                   /* lfdx */
        case 631: cpu->fpr[d] = load64(cpu, ra + rb); g[a] = ra + rb; break; /* lfdux */
        case 663: store32(cpu, ea_x, store_single(cpu->fpr[d])); break;     /* stfsx */
        case 695: store32(cpu, ra + rb, store_single(cpu->fpr[d])); g[a] = ra + rb; break; /* stfsux */
        case 727: store64(cpu, ea_x, cpu->fpr[d]); break;                   /* stfdx */
        case 759: store64(cpu, ra + rb, cpu->fpr[d]); g[a] = ra + rb; break; /* stfdux */
        case 983: store32(cpu, ea_x, (uint32_t)cpu->fpr[d]); break;         /* stfiwx */

        case 1014: {                                                        /* dcbz */
            uint32_t line = ea_x & ~31u;

            memset(at(cpu, line, 32), 0, 32);
            break;
        }
        case 982:                                                           /* icbi */
#ifdef PPC_JIT
            ppc_jit_flush();
#endif
            break;
        case 54: case 86: case 246: case 278: case 470:                     /* dcbst dcbf dcbtst dcbt dcbi */
        case 598: case 854: case 306: case 370: case 566:                   /* sync eieio tlbie tlbia tlbsync */
            break;
        default:
            return PPC_ILLEGAL;
        }
        break;
    }

    /* loads and stores, with a displacement */
    case 32: g[D(i)] = load32(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i)); break;   /* lwz */
    case 33: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); g[D(i)] = load32(cpu, ea); g[A(i)] = ea; break; } /* lwzu */
    case 34: g[D(i)] = load8(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i)); break;    /* lbz */
    case 35: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); g[D(i)] = load8(cpu, ea); g[A(i)] = ea; break; }  /* lbzu */
    case 36: store32(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i), g[D(i)]); break;   /* stw */
    case 37: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); store32(cpu, ea, g[D(i)]); g[A(i)] = ea; break; } /* stwu */
    case 38: store8(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i), g[D(i)]); break;    /* stb */
    case 39: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); store8(cpu, ea, g[D(i)]); g[A(i)] = ea; break; }  /* stbu */
    case 40: g[D(i)] = load16(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i)); break;   /* lhz */
    case 41: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); g[D(i)] = load16(cpu, ea); g[A(i)] = ea; break; } /* lhzu */
    case 42: g[D(i)] = (uint32_t)(int32_t)(int16_t)load16(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i)); break; /* lha */
    case 43: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); g[D(i)] = (uint32_t)(int32_t)(int16_t)load16(cpu, ea); g[A(i)] = ea; break; } /* lhau */
    case 44: store16(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i), g[D(i)]); break;   /* sth */
    case 45: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); store16(cpu, ea, g[D(i)]); g[A(i)] = ea; break; } /* sthu */
    case 46: {  /* lmw */
        uint32_t ea = (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i);

        for (int r = D(i); r < 32; ++r, ea += 4)
            g[r] = load32(cpu, ea);
        break;
    }
    case 47: {  /* stmw */
        uint32_t ea = (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i);

        for (int r = D(i); r < 32; ++r, ea += 4)
            store32(cpu, ea, g[r]);
        break;
    }
    case 48: cpu->fpr[D(i)] = load_single(load32(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i))); break; /* lfs */
    case 49: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); cpu->fpr[D(i)] = load_single(load32(cpu, ea)); g[A(i)] = ea; break; } /* lfsu */
    case 50: cpu->fpr[D(i)] = load64(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i)); break;  /* lfd */
    case 51: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); cpu->fpr[D(i)] = load64(cpu, ea); g[A(i)] = ea; break; } /* lfdu */
    case 52: store32(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i), store_single(cpu->fpr[D(i)])); break; /* stfs */
    case 53: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); store32(cpu, ea, store_single(cpu->fpr[D(i)])); g[A(i)] = ea; break; } /* stfsu */
    case 54: store64(cpu, (A(i) ? g[A(i)] : 0) + (uint32_t)SIMM(i), cpu->fpr[D(i)]); break; /* stfd */
    case 55: { uint32_t ea = g[A(i)] + (uint32_t)SIMM(i); store64(cpu, ea, cpu->fpr[D(i)]); g[A(i)] = ea; break; } /* stfdu */

    case 59: {  /* single precision arithmetic */
        uint64_t *f = cpu->fpr;
        int d = D(i);

        switch ((i >> 1) & 31) {
        case 18: f[d] = arith(cpu, F_DIV, f[A(i)], f[B(i)], 0, 1); break;
        case 20: f[d] = arith(cpu, F_SUB, f[A(i)], f[B(i)], 0, 1); break;
        case 21: f[d] = arith(cpu, F_ADD, f[A(i)], f[B(i)], 0, 1); break;
        case 22: f[d] = arith(cpu, F_SQRT, 0, f[B(i)], 0, 1); break;
        case 24: f[d] = arith(cpu, F_RES, 0, f[B(i)], 0, 1); break;
        case 25: f[d] = arith(cpu, F_MUL, f[A(i)], 0, f[C(i)], 1); break;
        case 28: f[d] = arith(cpu, F_MSUB, f[A(i)], f[B(i)], f[C(i)], 1); break;
        case 29: f[d] = arith(cpu, F_MADD, f[A(i)], f[B(i)], f[C(i)], 1); break;
        case 30: f[d] = arith(cpu, F_NMSUB, f[A(i)], f[B(i)], f[C(i)], 1); break;
        case 31: f[d] = arith(cpu, F_NMADD, f[A(i)], f[B(i)], f[C(i)], 1); break;
        default: return PPC_ILLEGAL;
        }
        if (RC(i))
            set_cr_field(cpu, 1, cpu->fpscr >> 28);
        break;
    }
    case 63: {  /* double precision, and the rest of the FPU */
        uint64_t *f = cpu->fpr;
        int d = D(i);
        uint32_t xo5 = (i >> 1) & 31;

        if (xo5 >= 18) {
            switch (xo5) {
            case 18: f[d] = arith(cpu, F_DIV, f[A(i)], f[B(i)], 0, 0); break;
            case 20: f[d] = arith(cpu, F_SUB, f[A(i)], f[B(i)], 0, 0); break;
            case 21: f[d] = arith(cpu, F_ADD, f[A(i)], f[B(i)], 0, 0); break;
            case 22: f[d] = arith(cpu, F_SQRT, 0, f[B(i)], 0, 0); break;
            case 23: {  /* fsel */
                uint64_t a = f[A(i)];

                f[d] = !is_nan(a) && (is_zero(a) || !(a >> 63)) ? f[C(i)] : f[B(i)];
                break;
            }
            case 25: f[d] = arith(cpu, F_MUL, f[A(i)], 0, f[C(i)], 0); break;
            case 26: f[d] = arith(cpu, F_RSQRTE, 0, f[B(i)], 0, 0); break;
            case 28: f[d] = arith(cpu, F_MSUB, f[A(i)], f[B(i)], f[C(i)], 0); break;
            case 29: f[d] = arith(cpu, F_MADD, f[A(i)], f[B(i)], f[C(i)], 0); break;
            case 30: f[d] = arith(cpu, F_NMSUB, f[A(i)], f[B(i)], f[C(i)], 0); break;
            case 31: f[d] = arith(cpu, F_NMADD, f[A(i)], f[B(i)], f[C(i)], 0); break;
            default: return PPC_ILLEGAL;
            }
        } else {
            switch ((i >> 1) & 0x3ff) {
            case 0: fcompare(cpu, d >> 2, f[A(i)], f[B(i)], 0); break;      /* fcmpu */
            case 32: fcompare(cpu, d >> 2, f[A(i)], f[B(i)], 1); break;     /* fcmpo */
            case 12: {                                                      /* frsp */
                uint64_t b = f[B(i)];
                uint32_t raised = is_snan(b) ? FP_VXSNAN : 0;

                host_begin(-1, 0);
                f[d] = is_nan(b) ? round_single(quiet(b)) : round_single(b);
                raised |= host_flags(0);
                cpu->fpscr &= ~(FP_FR | FP_FI | FP_FPRF);
                fpscr_update(cpu, raised & ~FP_FI);
                cpu->fpscr |= fp_class(f[d], 1) << 12 | (raised & FP_FI);
                break;
            }
            case 14: f[d] = convert_to_int(cpu, f[B(i)], 0); break;         /* fctiw */
            case 15: f[d] = convert_to_int(cpu, f[B(i)], 1); break;         /* fctiwz */
            case 40: f[d] = f[B(i)] ^ (1ull << 63); break;                  /* fneg */
            case 72: f[d] = f[B(i)]; break;                                 /* fmr */
            case 136: f[d] = f[B(i)] | (1ull << 63); break;                 /* fnabs */
            case 264: f[d] = f[B(i)] & ~(1ull << 63); break;                /* fabs */
            case 583: f[d] = cpu->fpscr; break;                              /* mffs */
            case 64: {                                                      /* mcrfs */
                int s = A(i) >> 2;
                uint32_t field = cpu->fpscr >> (28 - 4 * s) & 15;
                uint32_t clear = (15u << (28 - 4 * s)) & (FP_FX | FP_EXCEPTIONS);

                set_cr_field(cpu, d >> 2, field);
                cpu->fpscr &= ~clear;
                fpscr_update(cpu, 0);
                break;
            }
            case 38:                                                        /* mtfsb1 */
                if (d != 1 && d != 2)
                    fpscr_update(cpu, 1u << (31 - d));
                set_rounding(cpu);
                break;
            case 70:                                                        /* mtfsb0 */
                if (d != 1 && d != 2)
                    cpu->fpscr &= ~(1u << (31 - d));
                fpscr_update(cpu, 0);
                set_rounding(cpu);
                break;
            case 134: {                                                     /* mtfsfi */
                int field = d >> 2;
                uint32_t shift = (uint32_t)(28 - 4 * field), imm = (i >> 12) & 15;
                uint32_t m = 15u << shift;

                if (field == 0)
                    m &= ~(FP_FEX | FP_VX);
                cpu->fpscr = (cpu->fpscr & ~m) | ((imm << shift) & m);
                fpscr_update(cpu, 0);
                set_rounding(cpu);
                break;
            }
            case 711: {                                                     /* mtfsf */
                uint32_t fm = (i >> 17) & 0xff, m = 0, v = (uint32_t)f[B(i)];

                for (int fl = 0; fl < 8; ++fl)
                    if (fm & (0x80u >> fl))
                        m |= 0xf0000000u >> (4 * fl);
                m &= ~(FP_FEX | FP_VX);
                cpu->fpscr = (cpu->fpscr & ~m) | (v & m);
                fpscr_update(cpu, 0);
                set_rounding(cpu);
                break;
            }
            default: return PPC_ILLEGAL;
            }
        }
        if (RC(i))
            set_cr_field(cpu, 1, cpu->fpscr >> 28);
        break;
    }
    default:
        return PPC_ILLEGAL;
    }
    cpu->pc = next;
    return 0;
}

int ppc_step(struct ppc_cpu *cpu, uint32_t i, uint32_t pc)
{
    return step(cpu, i, pc);
}

enum ppc_stop ppc_run(struct ppc_cpu *cpu, uint64_t limit)
{
    jmp_buf here, *outer = fault_exit;
    uint64_t done = 0;
    volatile uint32_t current = cpu->pc;
    enum ppc_stop why = PPC_LIMIT;
    int outer_in_jit = in_jit, outer_in_call = cpu->in_call;
#ifdef PPC_JIT
    int depth = cpu->jit ? ppc_jit_depth(cpu, -1) : 0;
#endif

    in_jit = 0;
    cpu->in_call = 0;       /* a handler that runs PPC code: this run's faults are its own */
    fault_exit = &here;
    if (setjmp(here)) {
        /* The JIT keeps pc at the instruction; the interpreter has it in
         * current. A native call or sc has set pc behind itself before its
         * handler ran: a fault in the handler puts it back at the call, with
         * the JIT as without. (With the JIT it stayed behind, and the daemon,
         * which maps the emulator's memory again and goes on, left the call out.) */
        if (cpu->in_call)
            cpu->pc = cpu->call_pc;
        else
            cpu->pc = in_jit || cpu->jit ? cpu->pc : current;
        cpu->in_call = outer_in_call;
        in_jit = outer_in_jit;
#ifdef PPC_JIT
        if (cpu->jit)
            ppc_jit_depth(cpu, depth);
#endif
        cpu->instructions += done;
        fault_exit = outer;
        return PPC_FAULT;
    }
    set_rounding(cpu);

    while (done < limit) {
        uint32_t pc = cpu->pc, i;
        int r;

#ifdef PPC_JIT
        if (cpu->jit) {
            r = ppc_jit_run(cpu, &done, limit);
            if (r) {
                why = (enum ppc_stop)r;
                break;
            }
            continue;
        }
#endif
        current = pc;
        i = load32(cpu, pc);
        done++;
        r = step(cpu, i, pc);
        if (r) {
            why = (enum ppc_stop)r;
            break;
        }
    }
    /* a stop at an instruction counts it if it was a call that ran */
    cpu->instructions += done;
    in_jit = outer_in_jit;
    cpu->in_call = outer_in_call;
    fault_exit = outer;
    return why;
}
