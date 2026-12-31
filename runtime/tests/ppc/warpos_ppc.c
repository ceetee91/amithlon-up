/* SPDX-License-Identifier: MIT */
/* The PPC half of warpos_test: functions that the 68k half starts with
 * RunPPC. They call powerpc.library as WarpOS code does, through the
 * library's jump table with the base in r3. Built with clang for 32-bit
 * PowerPC and linked at address 0 (make_code.py): the code must not need
 * relocation, so no data, no strings, no absolute addresses. */
#include <stdint.h>

typedef uint32_t u32;

/* The function of slot LVO: the address after its JMP opcode. */
static inline void *lvo(u32 base, int offset)
{
    return (void *)*(volatile u32 *)(base - (u32)offset + 2);
}
#define CALL0(base, o) ((u32(*)(u32))lvo(base, o))(base)
#define CALL1(base, o, a) ((u32(*)(u32, u32))lvo(base, o))(base, (u32)(a))
#define CALL2(base, o, a, b) ((u32(*)(u32, u32, u32))lvo(base, o))(base, (u32)(a), (u32)(b))
#define CALL3(base, o, a, b, c) ((u32(*)(u32, u32, u32, u32))lvo(base, o))(base, (u32)(a), (u32)(b), (u32)(c))

enum {
    Run68K = 300, SPrintF = 312, AllocVecPPC = 324, FreeVecPPC = 330, CreateTaskPPC = 336, FindTaskPPC = 348,
    InitSemaphorePPC = 354, ObtainSemaphorePPC = 378, AttemptSemaphorePPC = 384, ReleaseSemaphorePPC = 390,
    AddTailPPC = 414, RemHeadPPC = 426, AllocSignalPPC = 468, SignalPPC = 486, WaitPPC = 492, WaitTime = 552,
    GetInfo = 594, CopyMemPPC = 660, GetSysTimePPC = 684, NewListPPC = 774,
};

/* d0 + d1 */
u32 add(u32 a, u32 b)
{
    return a + b;
}

/* d0, d1, a0, a1 arrive in r3, r4, r5, r6; d2 in r22, a2 in r28, a4 in r2 */
u32 mapping(u32 d0, u32 d1, u32 a0, u32 a1)
{
    u32 d2, a2, a4;

    __asm__ volatile("mr %0,22\n\tmr %1,28\n\tmr %2,2" : "=r"(d2), "=r"(a2), "=r"(a4));
    return d0 + 2 * d1 + 3 * a0 + 4 * a1 + 5 * d2 + 6 * a2 + 7 * a4;
}

/* With PPF_LINEAR: d0-d7 in r3-r10 */
u32 linear(u32 d0, u32 d1, u32 d2, u32 d3, u32 d4, u32 d5, u32 d6, u32 d7)
{
    return d0 + 2 * d1 + 3 * d2 + 4 * d3 + 5 * d4 + 6 * d5 + 7 * d6 + 8 * d7;
}

/* fp0 * fp1 + fp2, in f1 */
double fmadd(double a, double b, double c)
{
    return a * b + c;
}

/* a loop of n rounds, for the asynchronous call and the speed */
u32 loop(u32 n)
{
    u32 x = 1;

    for (u32 i = 0; i < n; ++i)
        x = x * 1664525u + 1013904223u;
    return x;
}

/* A PPCArgs on our stack: Run68K of the 68k function "f" with d0, d1;
 * returns its d0. */
struct ppcargs {
    u32 code, offset, flags, stack, stacksize, regs[15];
    double fregs[8];
};

u32 call_68k(u32 base, u32 f, u32 x, u32 y)
{
    struct ppcargs a;
    volatile u32 *p = (volatile u32 *)&a;

    for (unsigned int i = 0; i < sizeof(a) / 4; ++i)
        p[i] = 0;
    a.code = f;
    a.regs[0] = x;
    a.regs[1] = y;
    CALL1(base, Run68K, &a);
    return a.regs[0];
}

/* AllocVecPPC with 64-byte alignment, filled, freed; the address */
u32 memory(u32 base)
{
    volatile uint8_t *m = (volatile uint8_t *)CALL3(base, AllocVecPPC, 1000, 0x10001, 64);
    u32 sum = 0;

    if (!m)
        return 1;
    for (int i = 0; i < 1000; ++i)
        if (m[i] != 0)
            return 2;
    for (int i = 0; i < 1000; ++i)
        m[i] = (uint8_t)i;
    for (int i = 0; i < 1000; ++i)
        sum += m[i];
    if (sum != 124716)          /* the sum of (i & 255) for i < 1000 */
        return 3;
    CALL1(base, FreeVecPPC, m);
    return (u32)m;
}

/* What PPC programs do to the lowest memory: read ExecBase at 4, and write
 * through a null pointer, harmless on a real Amiga (GLSokoban: a byte to
 * 0xf3c). Returns what is at 4, or 0 if the byte is not there again. */
u32 low(void)
{
    volatile uint8_t *null;

    __asm__ volatile("li %0,0" : "=b"(null));
    null[0xf3c] = 0x5a;
    if (null[0xf3c] != 0x5a)
        return 0;
    return *(volatile u32 *)(null + 4);
}

/* A list of three nodes in "space": NewListPPC, AddTailPPC, RemHeadPPC;
 * returns the order of the nodes taken off, as digits */
u32 lists(u32 base, u32 space)
{
    u32 list = space, result = 0;

    CALL1(base, NewListPPC, list);
    for (u32 i = 1; i <= 3; ++i) {
        u32 node = space + 16 * i;

        *(volatile uint8_t *)(node + 9) = (uint8_t)i;
        CALL2(base, AddTailPPC, list, node);
    }
    for (;;) {
        u32 node = CALL1(base, RemHeadPPC, list);

        if (!node)
            break;
        result = result * 10 + *(volatile uint8_t *)(node + 9);
    }
    return result;
}

/* The child task: signal the parent (r3) with the mask (r4) */
void child(u32 parent, u32 mask, u32 base)
{
    CALL2(base, SignalPPC, parent, mask);
}

/* A task the 68k makes with CreatePPCTask: stores "value" at "address" */
void store(u32 address, u32 value)
{
    *(volatile u32 *)address = value;
}

/* CreateTaskPPC(child) named "name"; waits for its signal; the signals got */
u32 tasks(u32 base, u32 child_code, u32 name)
{
    u32 me = CALL1(base, FindTaskPPC, 0), tags[12];
    int signal = (int)CALL1(base, AllocSignalPPC, -1);

    if (signal < 0)
        return 0xdead;
    tags[0] = 0x80100000;       /* TASKATTR_CODE */
    tags[1] = child_code;
    tags[2] = 0x80100002;       /* TASKATTR_NAME */
    tags[3] = name;
    tags[4] = 0x80100006;       /* TASKATTR_R3 */
    tags[5] = me;
    tags[6] = 0x80100007;       /* TASKATTR_R4 */
    tags[7] = 1u << signal;
    tags[8] = 0x80100008;       /* TASKATTR_R5 */
    tags[9] = base;
    tags[10] = 0;
    if (!CALL1(base, CreateTaskPPC, tags))
        return 0xbad;
    return CALL1(base, WaitPPC, 1u << signal) == 1u << signal ? 1 : 0;
}

/* A second task waits, with exec's WaitPort through Run68K, at a port that
 * the 68k program made: the port signals the program's 68k task, and the
 * second task's 68k calls run elsewhere. Wipeout 2097's sound task does
 * this with audio.device's replies. */
struct port_block {
    u32 parent, mask, base, sysbase, port, got, put;
};

void port_child(u32 block)
{
    volatile struct port_block *b = (volatile struct port_block *)block;
    struct ppcargs a;
    volatile u32 *p = (volatile u32 *)&a;

    for (unsigned int i = 0; i < sizeof(a) / 4; ++i)
        p[i] = 0;
    a.code = b->sysbase;
    a.offset = (u32)-384;       /* WaitPort(a0) */
    a.regs[8] = b->port;
    a.regs[14] = b->sysbase;
    CALL1(b->base, Run68K, &a);
    b->got = a.regs[0];
    CALL2(b->base, SignalPPC, b->parent, b->mask);
}

/* Starts port_child, has the 68k put a message to the port a little later
 * (b->put), and waits up to 5 seconds for the child: what its WaitPort
 * returned, 0 if it did not return */
u32 ports(u32 base, u32 child_code, u32 name, u32 block)
{
    volatile struct port_block *b = (volatile struct port_block *)block;
    u32 tags[8];
    int signal = (int)CALL1(base, AllocSignalPPC, -1);

    if (signal < 0)
        return 0xdead;
    b->parent = CALL1(base, FindTaskPPC, 0);
    b->mask = 1u << signal;
    b->base = base;
    b->got = 0;
    tags[0] = 0x80100000;       /* TASKATTR_CODE */
    tags[1] = child_code;
    tags[2] = 0x80100002;       /* TASKATTR_NAME */
    tags[3] = name;
    tags[4] = 0x80100006;       /* TASKATTR_R3 */
    tags[5] = block;
    tags[6] = 0;
    if (!CALL1(base, CreateTaskPPC, tags))
        return 0xbad;
    call_68k(base, b->put, 0, 0);
    if (!(CALL2(base, WaitTime, 1u << signal, 5000000) & 1u << signal))
        return 0;
    return b->got;
}

/* A semaphore in "space": init, obtain, attempt (nested), release twice */
u32 semaphores(u32 base, u32 space)
{
    u32 r = 0;

    if (CALL1(base, InitSemaphorePPC, space) == 0xffffffffu)
        r |= 1;
    CALL1(base, ObtainSemaphorePPC, space);
    if (CALL1(base, AttemptSemaphorePPC, space) == 0xffffffffu)
        r |= 2;
    if (*(volatile uint16_t *)(space + 14) == 2)
        r |= 4;
    CALL1(base, ReleaseSemaphorePPC, space);
    CALL1(base, ReleaseSemaphorePPC, space);
    if (*(volatile u32 *)(space + 40) == 0)
        r |= 8;
    return r;
}

/* GetInfo(PPCINFO_CPU), GetSysTimePPC, SPrintF with "format" (a %ld) */
u32 info(u32 base, u32 format, u32 timeval)
{
    volatile u32 tags[4], values[1];

    tags[0] = 0x80102000;       /* PPCINFO_CPU */
    tags[1] = 0;
    tags[2] = 0;
    tags[3] = 0;
    CALL1(base, GetInfo, tags);
    CALL1(base, GetSysTimePPC, timeval);
    values[0] = tags[1];
    CALL2(base, SPrintF, format, values);
    return tags[1];
}

/* ---- the benchmark (warpos_test bench) --------------------------------------------------- */
/* Each does its thing n times and returns the time base's ticks that took. Numbers come from
 * the 68k half in memory (no data here), and results go back there so that nothing is left out. */

static inline u32 ticks_now(void)
{
    u32 t;

    __asm__ volatile("mftb %0" : "=r"(t));
    return t;
}

u32 bench_ticks(void)
{
    return ticks_now();
}

/* what RunPPC of an empty function costs */
void bench_nothing(void)
{
}

/* GetInfo(PPCINFO_BUSCLOCK) */
u32 bench_bus_clock(u32 base)
{
    volatile u32 tags[4];

    tags[0] = 0x80102006;
    tags[1] = tags[2] = tags[3] = 0;
    CALL1(base, GetInfo, tags);
    return tags[1];
}

/* Run68K of f(1, 2) */
u32 bench_run68k(u32 base, u32 f, u32 n)
{
    struct ppcargs a;
    volatile u32 *p = (volatile u32 *)&a;
    u32 start;

    for (unsigned int i = 0; i < sizeof(a) / 4; ++i)
        p[i] = 0;
    a.code = f;
    a.regs[0] = 1;
    a.regs[1] = 2;
    start = ticks_now();
    for (u32 i = 0; i < n; ++i)
        CALL1(base, Run68K, &a);
    return ticks_now() - start;
}

/* W3D_Query(0, W3D_Q_DRAW_TRIANGLE, 0) in Warp3DPPC.library: as every call of a WarpOS 3D
 * program goes; the function itself does nearly nothing */
u32 bench_library(u32 base, u32 n)
{
    u32 (*query)(u32, u32, u32) = (u32(*)(u32, u32, u32))lvo(base, 84);
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i)
        query(0, 3, 0);
    return ticks_now() - start;
}

u32 bench_int(volatile u32 *out, u32 n)
{
    u32 x = *out, start = ticks_now();

    for (u32 i = 0; i < n; ++i) {
        x = x * 5 + i;
        x ^= x >> 7;
        x = (x << 3 | x >> 29) + 0x1234;
    }
    *out = x;
    return ticks_now() - start;
}

/* lwz and stw: a word of the 256 at m into the 256 after them, and back */
u32 bench_words(volatile u32 *m, u32 n)
{
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i) {
        u32 k = i & 255;

        m[k + 256] = m[k] + 1;
        m[k] = m[k + 256];
    }
    return ticks_now() - start;
}

/* k: a number a little under 1, and one to add */
u32 bench_double(volatile double *k, u32 n)
{
    double a = k[0], b = k[1], x = b;
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i) {
        double t = x * a;

        x = t + b;
    }
    k[2] = x;
    return ticks_now() - start;
}

u32 bench_fmadd(volatile double *k, u32 n)
{
    double a = k[0], b = k[1], x = b;
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i)
        x = x * a + b;
    k[2] = x;
    return ticks_now() - start;
}

u32 bench_single(volatile float *k, u32 n)
{
    float a = k[0], b = k[1], x = b;
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i) {
        float t = x * a;

        x = t + b;
    }
    k[2] = x;
    return ticks_now() - start;
}

/* lfd and stfd */
u32 bench_doubles(volatile double *m, u32 n)
{
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i) {
        u32 k = i & 63;

        m[k + 64] = m[k];
        m[k] = m[k + 64];
    }
    return ticks_now() - start;
}

/* 4x4 matrix (16 singles at m) times a vertex: 32 vertices after it, results after those */
u32 bench_matrix(const float *m, u32 n)
{
    const float *from = m + 16;
    volatile float *to = (volatile float *)(m + 16 + 4 * 32);
    u32 start = ticks_now();

    for (u32 i = 0; i < n; ++i) {
        const float *v = from + 4 * (i & 31);
        volatile float *r = to + 4 * (i & 31);
        float x = v[0], y = v[1], z = v[2], w = v[3];

        r[0] = m[0] * x + m[4] * y + m[8] * z + m[12] * w;
        r[1] = m[1] * x + m[5] * y + m[9] * z + m[13] * w;
        r[2] = m[2] * x + m[6] * y + m[10] * z + m[14] * w;
        r[3] = m[3] * x + m[7] * y + m[11] * z + m[15] * w;
    }
    return ticks_now() - start;
}
