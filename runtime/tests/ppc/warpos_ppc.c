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
    AddTailPPC = 414, RemHeadPPC = 426, AllocSignalPPC = 468, SignalPPC = 486, WaitPPC = 492,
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
