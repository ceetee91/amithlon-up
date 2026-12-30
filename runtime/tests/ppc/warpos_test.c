/* SPDX-License-Identifier: MIT */
/* warpos_test: a WarpOS program, for powerpc.library and amithlon-ppc.
 * Its PPC half (warpos_ppc.c, built into warpos_ppc_code.h) runs with
 * RunPPC; the checks print "ok" or "FAIL", and at the end "warpos_test:
 * PASS" or the number of failures.
 *
 *     warpos_test [rounds]     rounds of the speed loop, default 20000000
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <inline/macros.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "warpos_ppc_code.h"

struct Library *PowerPCBase;

struct PPCArgs {
    APTR PP_Code;
    LONG PP_Offset;
    ULONG PP_Flags;
    APTR PP_Stack;
    ULONG PP_StackSize;
    ULONG PP_Regs[15];
    double PP_FRegs[8];
};
#define PPF_ASYNC 1
#define PPF_LINEAR 2

#define RunPPC(a) LP1(30, ULONG, RunPPC, struct PPCArgs *, a, a0, , PowerPCBase)
#define WaitForPPC(a) LP1(36, ULONG, WaitForPPC, struct PPCArgs *, a, a0, , PowerPCBase)
#define GetCPU() LP0(42, ULONG, GetCPU, , PowerPCBase)
#define CreatePPCTask(t) LP1(102, APTR, CreatePPCTask, ULONG *, t, a0, , PowerPCBase)
#define AllocVec32(s, f) LP2(54, APTR, AllocVec32, ULONG, s, d0, ULONG, f, d1, , PowerPCBase)
#define FreeVec32(m) LP1NR(60, FreeVec32, APTR, m, a1, , PowerPCBase)

static int failures;

static void check(int ok, const char *what)
{
    printf("warpos_test: %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        ++failures;
}

static ULONG code(ULONG offset)
{
    return (ULONG)ppc_code + offset;
}

static void args_for(struct PPCArgs *a, ULONG offset)
{
    memset(a, 0, sizeof(*a));
    a->PP_Code = (APTR)code(offset);
}

/* Run68K's target: d0 * 1000 + d1 */
static ULONG times_1000(ULONG a __asm("d0"), ULONG b __asm("d1"))
{
    return a * 1000 + b;
}

/* Run68K's target that makes a RunPPC of its own: add(d0, d1) */
static ULONG nested(ULONG a __asm("d0"), ULONG b __asm("d1"))
{
    struct PPCArgs x;

    args_for(&x, PPC_add);
    x.PP_Regs[0] = a;
    x.PP_Regs[1] = b;
    if (RunPPC(&x))
        return 0;
    return x.PP_Regs[0] + 1;
}

int main(int argc, char **argv)
{
    struct PPCArgs a;
    ULONG rounds = argc > 1 ? strtoul(argv[1], 0, 0) : 20000000, status, before, after;
    ULONG stack[2] = {1000, 234};
    UBYTE *space;
    union {
        double d;
        ULONG l[2];
    } u;
    struct DateStamp t0, t1;

    PowerPCBase = OpenLibrary("powerpc.library", 15);
    check(PowerPCBase != 0, "OpenLibrary(\"powerpc.library\", 15)");
    if (!PowerPCBase) {
        printf("warpos_test: %d failed\n", ++failures);
        return 20;
    }
    printf("warpos_test: %s", (char *)PowerPCBase->lib_IdString);
    check(GetCPU() == 1ul << 16, "GetCPU() is CPUF_604E");

    args_for(&a, PPC_add);
    a.PP_Regs[0] = 40;
    a.PP_Regs[1] = 2;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 42, "RunPPC: add(40, 2) = 42");

    args_for(&a, PPC_mapping);
    a.PP_Regs[0] = 1;         /* d0 r3 */
    a.PP_Regs[1] = 10;        /* d1 r4 */
    a.PP_Regs[8] = 100;       /* a0 r5 */
    a.PP_Regs[9] = 1000;      /* a1 r6 */
    a.PP_Regs[2] = 10000;     /* d2 r22 */
    a.PP_Regs[10] = 100000;   /* a2 r28 */
    a.PP_Regs[12] = 1000000;  /* a4 r2 */
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 1 + 20 + 300 + 4000 + 50000 + 600000 + 7000000,
          "the register mapping: d0 d1 a0 a1 d2 a2 a4 in r3 r4 r5 r6 r22 r28 r2");

    args_for(&a, PPC_linear);
    a.PP_Flags = PPF_LINEAR;
    for (int i = 0; i < 8; ++i)
        a.PP_Regs[i] = (ULONG)i + 1;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 1 + 4 + 9 + 16 + 25 + 36 + 49 + 64, "PPF_LINEAR: d0-d7 in r3-r10");

    args_for(&a, PPC_fmadd);
    a.PP_FRegs[0] = 1.5;
    a.PP_FRegs[1] = 4.0;
    a.PP_FRegs[2] = 0.25;
    status = RunPPC(&a);
    u.d = a.PP_FRegs[0];
    check(status == 0 && u.l[0] == 0x40190000 && u.l[1] == 0, "fp0-fp2 in f1-f3, f1 back in fp0: 1.5 * 4 + 0.25");

    args_for(&a, PPC_stack_arguments);
    a.PP_Stack = (APTR)stack;
    a.PP_StackSize = sizeof(stack);
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 1468, "stack arguments at 24(r1)");

    args_for(&a, PPC_call_68k);
    a.PP_Regs[0] = (ULONG)PowerPCBase;
    a.PP_Regs[1] = (ULONG)times_1000;
    a.PP_Regs[8] = 12;
    a.PP_Regs[9] = 34;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 12034, "Run68K from the PPC: 12 * 1000 + 34");

    a.PP_Regs[0] = (ULONG)PowerPCBase;
    a.PP_Regs[1] = (ULONG)nested;
    a.PP_Regs[8] = 7;
    a.PP_Regs[9] = 8;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 16, "RunPPC inside Run68K inside RunPPC: 7 + 8 + 1");

    args_for(&a, PPC_low);
    RunPPC(&a);
    check(a.PP_Regs[0] == *(ULONG *)4, "low memory: a write through a null pointer, ExecBase at 4");

    args_for(&a, PPC_memory);
    a.PP_Regs[0] = (ULONG)PowerPCBase;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] > 16 && (a.PP_Regs[0] & 63) == 0,
          "AllocVecPPC(1000, MEMF_CLEAR, 64): cleared, aligned, written, freed");
    if (a.PP_Regs[0] <= 16)
        printf("warpos_test:      memory() says %u\n", a.PP_Regs[0]);

    space = AllocVec(1024, MEMF_PUBLIC | MEMF_CLEAR);
    args_for(&a, PPC_lists);
    a.PP_Regs[0] = (ULONG)PowerPCBase;
    a.PP_Regs[1] = (ULONG)space;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 123, "NewListPPC, AddTailPPC, RemHeadPPC");

    args_for(&a, PPC_semaphores);
    a.PP_Regs[0] = (ULONG)PowerPCBase;
    a.PP_Regs[1] = (ULONG)space;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 15, "InitSemaphorePPC, Obtain, Attempt (nested), Release");

    args_for(&a, PPC_tasks);
    a.PP_Regs[0] = (ULONG)PowerPCBase;
    a.PP_Regs[1] = code(PPC_child);
    a.PP_Regs[8] = (ULONG)"warpos_test child";
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 1, "CreateTaskPPC: the child signals, WaitPPC sees it");

    {
        /* from the 68k: a PPC task that stores a value where we look */
        static volatile ULONG flag;
        ULONG tags[] = {0x80100000ul, code(PPC_store), 0x80100002ul, (ULONG)"warpos_test 68k child",
                        0x80100006ul, (ULONG)&flag, 0x80100007ul, 0x600dcafeul, 0};
        APTR task;
        int i;

        flag = 0;
        task = CreatePPCTask(tags);
        for (i = 0; i < 100 && flag != 0x600dcafeul; ++i)
            Delay(1);
        check(task != 0 && flag == 0x600dcafeul, "CreatePPCTask from the 68k: the task runs");
    }

    args_for(&a, PPC_info);
    a.PP_Regs[0] = (ULONG)PowerPCBase;
    a.PP_Regs[1] = (ULONG)"ppc: SPrintF from the PPC, GetInfo(PPCINFO_CPU) = 0x%lx\n";
    a.PP_Regs[8] = (ULONG)space;
    status = RunPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 1ul << 16 && ((ULONG *)space)[0] > 900000000ul,
          "GetInfo, GetSysTimePPC, SPrintF");

    args_for(&a, PPC_loop);
    a.PP_Flags = PPF_ASYNC;
    a.PP_Regs[0] = 1000;
    status = RunPPC(&a);
    check(status == 0, "RunPPC(PPF_ASYNC) returns at once");
    status = WaitForPPC(&a);
    check(status == 0 && a.PP_Regs[0] == 0x26799aa9ul, "WaitForPPC: loop(1000)");
    if (a.PP_Regs[0] != 0x26799aa9ul)
        printf("warpos_test:      loop(1000) = 0x%08x\n", a.PP_Regs[0]);

    {
        UBYTE *m = AllocVec32(100, MEMF_PUBLIC);

        check(m && ((ULONG)m & 31) == 0, "AllocVec32 is 32-byte aligned");
        FreeVec32(m);
    }

    /* the speed: a loop of 3 instructions a round, near enough */
    args_for(&a, PPC_loop);
    a.PP_Regs[0] = rounds;
    DateStamp(&t0);
    status = RunPPC(&a);
    DateStamp(&t1);
    before = (ULONG)t0.ds_Minute * 3000 + (ULONG)t0.ds_Tick;
    after = (ULONG)t1.ds_Minute * 3000 + (ULONG)t1.ds_Tick;
    printf("warpos_test: loop(%u) took %u ticks of 1/50 s\n", rounds, after - before);

    FreeVec(space);
    CloseLibrary(PowerPCBase);
    if (failures)
        printf("warpos_test: %d failed\n", failures);
    else
        printf("warpos_test: PASS\n");
    return failures ? 10 : 0;
}
