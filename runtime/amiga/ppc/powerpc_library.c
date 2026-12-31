/* SPDX-License-Identifier: MIT */
/* powerpc.library for Amithlon: WarpOS (WarpUp V15) without a PowerPC
 * card. A new implementation from the WarpUp SDK's autodocs and headers,
 * not derived from WarpOS or from Sonnet.
 *
 * The PPC is amithlon-ppc, a Linux program next to the emulator with a
 * PPC CPU that works on the Amiga's memory (userspace/ppc). This is the
 * 68k half: the 68k functions (RunPPC, WaitForPPC, AllocVec32...), and a
 * jump table whose PPC entries (LVO -300 and below) point to PPC code
 * that is one native call each, which amithlon-ppc carries out itself.
 *
 * RunPPC writes a call block (include/amithlon_ppc.h) and has ppc.elf, the
 * library's native half, tell amithlon-ppc; then it waits for its signal.
 * When it comes, the PPC has either finished or wants something run on
 * the 68k (Run68K, memory): that is done here, in the waiting task, as on
 * a real card, and the PPC is told to go on.
 *
 * Built with bebbo's m68k-amigaos-gcc, without startup code.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <exec/semaphores.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "../include/amithlon_elf.h"
#include "../../include/amithlon_ppc.h"

#define VERSION 15
#define REVISION 1
#define R(reg) __asm(#reg)

int start(void)
{
    return -1;
}

static const char name[] = "powerpc.library";
static const char id[] = "powerpc.library 15.1 (26.12.2026) Amithlon, a PowerPC 604e emulated by amithlon-ppc\r\n";

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;

/* struct PPCBase of powerpc/powerpc.h, then ours */
struct PPCBase {
    struct Library library;
    struct ExecBase *PPC_SysLib;
    struct DosLibrary *PPC_DosLib;
    UWORD pad;
    BPTR PPC_SegList;
    APTR PPC_NearBase;
    UBYTE PPC_Flags;
    UBYTE PPC_DosVer;
    APTR PPC_PPCLib;
};
static struct PPCBase *base;
_Static_assert(__builtin_offsetof(struct PPCBase, PPC_DosLib) == AMITHLON_PPC_BASE_DOSLIB, "PPC_DosLib");
_Static_assert(__builtin_offsetof(struct PPCBase, PPC_PPCLib) == AMITHLON_PPC_BASE_PPCLIB, "PPC_PPCLib");

struct PPCArgs {
    APTR PP_Code;
    LONG PP_Offset;
    ULONG PP_Flags;
    APTR PP_Stack;
    ULONG PP_StackSize;
    ULONG PP_Regs[15];
    double PP_FRegs[8];
};

#define CPUF_604E (1ul << 16)
#define PPCSTATEF_APPRUNNING 4
#define POOL_BYTES (8ul << 20)

/* --- the native half -------------------------------------------------------------- */

static void *elf;
static struct {
    native_fn ppcn_version, ppcn_open, ppcn_send, ppcn_log, ppcn_close;
} native;
static struct amithlon_ppc_control *control;
static APTR pool;
static struct SignalSemaphore lock;
static int state;           /* 0 not tried, 1 ready, -1 not to be had */
static ULONG running;       /* RunPPCs in progress */
static int have_fpu;

typedef volatile struct amithlon_ppc_call call_block;

static void send(ULONG type, call_block *c)
{
    native.ppcn_send(type, (ULONG)c, 0);
}

/* --- running 68k code for the PPC -------------------------------------------------- */

/* Run68K: d0-a6 and fp0-fp7 from the PPCArgs, the arguments from the
 * PPC's stack (PP_Stack + 24, at most 1024 bytes), the call, and all
 * registers back. a0 = PPCArgs, d1 = with the FPU.
 *
 * The frame, from the top: d2-d7/a2-a6, fp2-fp7 (with the FPU), the FPU
 * flag, the PPCArgs; below it a fixed area of 1024 bytes whose low end
 * holds the arguments, right above the return address. After the call sp
 * is at the area again, so the frame is at sp + 1024. */
void run68k_args(struct PPCArgs *args R(a0), ULONG fpu R(d1));
__asm__(
    "    .text\n"
    "    .even\n"
    "    .globl  _run68k_args\n"
    "_run68k_args:\n"
    "    movem.l %d2-%d7/%a2-%a6,-(%sp)\n"
    "    tst.l   %d1\n"
    "    beq.s   1f\n"
    "    fmovem.x %fp2-%fp7,-(%sp)\n"
    "1:  move.l  %d1,-(%sp)\n"
    "    move.l  %a0,-(%sp)\n"
    "    lea     -1024(%sp),%sp\n"
    "    move.l  16(%a0),%d0\n"            /* PP_StackSize */
    "    cmp.l   #1024,%d0\n"
    "    bls.s   2f\n"
    "    move.l  #1024,%d0\n"
    "2:  addq.l  #3,%d0\n"
    "    lsr.l   #2,%d0\n"
    "    move.l  12(%a0),%d2\n"            /* PP_Stack */
    "    beq.s   4f\n"
    "    movea.l %d2,%a1\n"
    "    lea     24(%a1),%a1\n"
    "    movea.l %sp,%a2\n"
    "    bra.s   3f\n"
    "5:  move.l  (%a1)+,(%a2)+\n"
    "3:  subq.l  #1,%d0\n"
    "    bcc.s   5b\n"
    "4:  movea.l (%a0),%a1\n"              /* PP_Code */
    "    move.l  4(%a0),%d0\n"             /* PP_Offset */
    "    beq.s   6f\n"
    "    adda.l  %d0,%a1\n"
    "6:  pea     7f(%pc)\n"
    "    move.l  %a1,-(%sp)\n"
    "    tst.l   %d1\n"
    "    beq.s   8f\n"
    "    fmove.d 80(%a0),%fp0\n"
    "    fmove.d 88(%a0),%fp1\n"
    "    fmove.d 96(%a0),%fp2\n"
    "    fmove.d 104(%a0),%fp3\n"
    "    fmove.d 112(%a0),%fp4\n"
    "    fmove.d 120(%a0),%fp5\n"
    "    fmove.d 128(%a0),%fp6\n"
    "    fmove.d 136(%a0),%fp7\n"
    "8:  movem.l 20(%a0),%d0-%d7\n"
    "    movem.l 56(%a0),%a1-%a6\n"
    "    movea.l 52(%a0),%a0\n"
    "    rts\n"                            /* into the function */
    "7:  move.l  %a0,-(%sp)\n"
    "    movea.l 1028(%sp),%a0\n"
    "    movem.l %d0-%d7,20(%a0)\n"
    "    move.l  (%sp)+,52(%a0)\n"
    "    movem.l %a1-%a6,56(%a0)\n"
    "    lea     1024(%sp),%sp\n"
    "    movea.l (%sp)+,%a0\n"
    "    tst.l   (%sp)+\n"
    "    beq.s   9f\n"
    "    fmove.d %fp0,80(%a0)\n"
    "    fmove.d %fp1,88(%a0)\n"
    "    fmove.d %fp2,96(%a0)\n"
    "    fmove.d %fp3,104(%a0)\n"
    "    fmove.d %fp4,112(%a0)\n"
    "    fmove.d %fp5,120(%a0)\n"
    "    fmove.d %fp6,128(%a0)\n"
    "    fmove.d %fp7,136(%a0)\n"
    "    fmovem.x (%sp)+,%fp2-%fp7\n"
    "9:  movem.l (%sp)+,%d2-%d7/%a2-%a6\n"
    "    rts\n");

/* What the PPC has asked of the 68k, in the task that waits for it. */
static void serve(call_block *c)
{
    switch (c->kind) {
    case AMITHLON_PPC_RUN68K:
        run68k_args((struct PPCArgs *)c->call, have_fpu);
        break;
    case AMITHLON_PPC_ALLOC:
        c->result = (ULONG)AllocVec(c->a, c->b);
        break;
    case AMITHLON_PPC_FREE_MEMORY:
        FreeVec((APTR)c->a);
        break;
    }
    c->state = AMITHLON_PPC_RUNNING;
    send(AMITHLON_PPC_REPLY, c);
}

static void trace(const char *format, ULONG a, ULONG b, ULONG c);

/* Until the PPC has finished: one signal for every change of state. The
 * state is looked at before each Wait: the program may have cleared or
 * taken the signal between an asynchronous RunPPC and WaitForPPC (with
 * SetSignal or a Wait of its own), and the PPC may have finished then. */
static ULONG finish(call_block *c)
{
    for (;;) {
        if (c->state == AMITHLON_PPC_DONE)
            return c->status;
        if (c->state == AMITHLON_PPC_CALL68K) {
            serve(c);
            continue;
        }
        Wait(c->mask);
    }
}

/* --- the library's own 68k process: 68k calls of independent PPC tasks ----------- */

static call_block *server_block;
static struct Task *server_parent;
static BYTE server_ready_signal;

/* It also takes the 68k's replies to messages of PutXMsgPPC: their reply
 * port is this process's "xreply" port (amithlon_ppc.h), and each goes on
 * to the MsgPortPPC that was theirs. */
static void xreplies(struct MsgPort *port)
{
    struct Message *m;

    while ((m = GetMsg(port))) {
        ULONG *header = (ULONG *)((UBYTE *)m - AMITHLON_XMSG_HEADER);

        if (header[0] != AMITHLON_XMSG_MAGIC)
            continue;
        m->mn_ReplyPort = (struct MsgPort *)header[1];
        native.ppcn_send(AMITHLON_PPC_XREPLY, header[1], (ULONG)m);
    }
}

static void server_main(void)
{
    call_block *c = server_block;
    BYTE s = AllocSignal(-1);
    struct MsgPort *port = CreateMsgPort();

    if (s >= 0 && port) {
        c->task = (ULONG)FindTask(0);
        c->mask = 1ul << s;
        control->xreply = (ULONG)port;
    }
    Signal(server_parent, 1ul << server_ready_signal);
    if (s < 0 || !port)
        return;
    for (;;) {
        Wait(c->mask | 1ul << port->mp_SigBit);
        if (c->state == AMITHLON_PPC_CALL68K)
            serve(c);
        xreplies(port);
    }
}

static int server_start(void)
{
    struct Process *process;

    server_block = AllocVec(sizeof(struct amithlon_ppc_call), MEMF_PUBLIC | MEMF_CLEAR);
    if (!server_block)
        return 0;
    server_parent = FindTask(0);
    server_ready_signal = AllocSignal(-1);
    if (server_ready_signal < 0)
        return 0;
    SetSignal(0, 1ul << server_ready_signal);
    process = CreateNewProcTags(NP_Entry, (ULONG)server_main, NP_Name, (ULONG)"powerpc.library 68k server",
                                NP_Priority, 1, NP_StackSize, 16384, TAG_DONE);
    if (process)
        Wait(1ul << server_ready_signal);
    FreeSignal(server_ready_signal);
    return process && server_block->task;
}

/* --- getting ready ---------------------------------------------------------------- */

static int ready(void);

static int ready_here(void)
{
    native_fn *table = (native_fn *)&native;
    static const char *const names[] = {"ppcn_version", "ppcn_open", "ppcn_send", "ppcn_log", "ppcn_close"};
    unsigned int i;

    if (state)
        return state > 0;
    state = -1;
    if (amithlon_resolver() == 0 || amithlon_resolver() == 0xffffffffu)
        return 0;
    elf = amithlon_open_elf("LIBS:powerpc.elf");
    if (!elf)
        elf = amithlon_open_elf("powerpc.elf");
    if (!elf)
        return 0;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        table[i] = amithlon_fastcall(amithlon_find_symbol(elf, names[i]));
        if (!table[i])
            return 0;
    }
    if (native.ppcn_version(0, 0, 0) != AMITHLON_PPC_VERSION)
        return 0;
    have_fpu = (SysBase->AttnFlags & (AFF_68881 | AFF_68882 | AFF_FPU40)) != 0;
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    control = AllocVec(sizeof(*control), MEMF_PUBLIC | MEMF_CLEAR);
    pool = AllocVec(POOL_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
    if (!DOSBase || !control || !pool || !server_start())
        return 0;
    base->PPC_DosLib = DOSBase;
    control->magic = AMITHLON_PPC_MAGIC;
    control->version = AMITHLON_PPC_VERSION;
    control->library = (ULONG)base;
    control->sysbase = (ULONG)SysBase;
    control->pool = (ULONG)pool;
    control->pool_size = POOL_BYTES;
    control->server = (ULONG)server_block;
    if (native.ppcn_open((ULONG)control, 0, 0))
        return 0;
    state = 1;
    return 1;
}

/* --- the 68k functions --------------------------------------------------------------- */

/* PPF_ASYNC calls, waiting for WaitForPPC */
struct pending {
    struct MinNode node;
    struct PPCArgs *args;
    struct Task *task;
    call_block *c;
    BYTE signal;
};
static struct MinList pendings;

static ULONG RunPPC(struct PPCArgs *args R(a0), struct PPCBase *b R(a6))
{
    struct Task *me = FindTask(0);
    call_block *c;
    struct pending *p;
    BYTE s;
    ULONG status;

    if (!ready())
        return PPERR_MISCERR;
    ObtainSemaphore(&lock);
    for (p = (struct pending *)pendings.mlh_Head; p->node.mln_Succ; p = (struct pending *)p->node.mln_Succ)
        if (p->task == me) {
            ReleaseSemaphore(&lock);
            return PPERR_ASYNCERR;
        }
    ReleaseSemaphore(&lock);
    s = AllocSignal(-1);
    if (s < 0)
        return PPERR_MISCERR;
    c = AllocVec(sizeof(*c), MEMF_PUBLIC | MEMF_CLEAR);
    p = args->PP_Flags & PPF_ASYNC ? AllocVec(sizeof(*p), MEMF_PUBLIC | MEMF_CLEAR) : 0;
    if (!c || (args->PP_Flags & PPF_ASYNC && !p)) {
        FreeVec((APTR)c);
        FreeSignal(s);
        return PPERR_MISCERR;
    }
    SetSignal(0, 1ul << s);
    c->task = (ULONG)me;
    c->mask = 1ul << s;
    c->args = (ULONG)args;
    c->state = AMITHLON_PPC_QUEUED;
    Forbid();
    ++running;
    Permit();
    if (p) {
        p->args = args;
        p->task = me;
        p->c = c;
        p->signal = s;
        ObtainSemaphore(&lock);
        AddTail((struct List *)&pendings, (struct Node *)p);
        ReleaseSemaphore(&lock);
        send(AMITHLON_PPC_RUN, c);
        return PPERR_SUCCESS;
    }
    trace("ppc68k: RunPPC by %lx, args %lx, signal %ld\n", (ULONG)me, (ULONG)args, (ULONG)s);
    send(AMITHLON_PPC_RUN, c);
    status = finish(c);
    trace("ppc68k: RunPPC back in %lx, status %ld, r3 %lx\n", (ULONG)me, status, args->PP_Regs[0]);
    FreeVec((APTR)c);
    FreeSignal(s);
    Forbid();
    --running;
    Permit();
    return status;
}

static ULONG WaitForPPC(struct PPCArgs *args R(a0), struct PPCBase *b R(a6))
{
    struct Task *me = FindTask(0);
    struct pending *p;
    ULONG status;

    ObtainSemaphore(&lock);
    for (p = (struct pending *)pendings.mlh_Head; p->node.mln_Succ; p = (struct pending *)p->node.mln_Succ)
        if (p->args == args && p->task == me)
            break;
    if (!p->node.mln_Succ) {
        ReleaseSemaphore(&lock);
        return PPERR_WAITERR;
    }
    Remove((struct Node *)p);
    ReleaseSemaphore(&lock);
    trace("ppc68k: WaitForPPC by %lx, args %lx\n", (ULONG)me, (ULONG)args, 0);
    status = finish(p->c);
    trace("ppc68k: WaitForPPC back in %lx, status %ld\n", (ULONG)me, status, 0);
    FreeVec((APTR)p->c);
    FreeSignal(p->signal);
    FreeVec(p);
    Forbid();
    --running;
    Permit();
    return status;
}

static ULONG GetCPU(void)
{
    return CPUF_604E;
}

static void PowerDebugMode(ULONG level R(d0))
{
}

/* 32-byte aligned; the real block's address in the long before */
static APTR AllocVec32(ULONG size R(d0), ULONG attributes R(d1))
{
    UBYTE *real = AllocVec(size + 32 + 4, attributes);
    ULONG aligned;

    if (!real)
        return 0;
    aligned = ((ULONG)real + 4 + 31) & ~31ul;
    ((ULONG *)aligned)[-1] = (ULONG)real;
    return (APTR)aligned;
}

static void FreeVec32(APTR block R(a1))
{
    if (block)
        FreeVec((APTR)((ULONG *)block)[-1]);
}

/* RawDoFmt's PutChProc: d0 the character, a3 the buffer position */
static const UWORD put_character[] = {0x16c0, 0x4e75};     /* move.b d0,(a3)+; rts */

static void SPrintF68K(const char *format R(a0), APTR values R(a1))
{
    char text[512];
    ULONG length = 0;
    const char *f;

    /* a rough bound, so that RawDoFmt cannot run past the buffer */
    for (f = format; *f; ++f)
        length += *f == '%' ? 64 : 1;
    if (length >= sizeof(text) || !ready())
        return;
    RawDoFmt((CONST_STRPTR)format, values, (void (*)(void))put_character, text);
    native.ppcn_log((ULONG)text, 0, 0);
}

/* With amithlon.ppc_trace: the library's own steps, in the serial log */
static void trace(const char *format, ULONG a, ULONG b, ULONG c)
{
    ULONG values[3];

    if (!control || !control->trace)
        return;
    values[0] = a;
    values[1] = b;
    values[2] = c;
    SPrintF68K(format, values);
}

static struct Message *AllocXMsg(ULONG body R(d0), struct MsgPort *reply R(a0))
{
    struct Message *m = AllocVec(sizeof(struct Message) + body, MEMF_PUBLIC | MEMF_CLEAR);

    if (m) {
        m->mn_ReplyPort = reply;
        m->mn_Length = (UWORD)(sizeof(struct Message) + body);
    }
    return m;
}

static void FreeXMsg(struct Message *m R(a0))
{
    FreeVec(m);
}

static void PutXMsg(APTR port R(a0), struct Message *m R(a1))
{
    if (ready())
        native.ppcn_send(AMITHLON_PPC_PUTMSG, (ULONG)port, (ULONG)m);
}

static ULONG GetPPCState(void)
{
    return running ? PPCSTATEF_APPRUNNING : 0;
}

static void SetCache68K(ULONG flags R(d0), APTR start R(a0), ULONG length R(d1))
{
    /* There is one memory; only the 68k's own caches can matter. */
    CacheClearU();
}

static void AmithlonKernel(volatile struct amithlon_ppc_kernel *k R(a0));

/* CreateTaskPPC's tags, from the 68k: amithlon-ppc starts the task as it does for the
 * PPC's CreateTaskPPC (with no r2 to inherit); its TaskPPC, or 0. */
static APTR CreatePPCTask(struct TagItem *tags R(a0))
{
    struct amithlon_ppc_kernel k;
    int i;

    k.function = AMITHLON_KERNEL_CREATETASKPPC;
    k.args[0] = (ULONG)tags;
    for (i = 1; i < 6; ++i)
        k.args[i] = 0;
    AmithlonKernel(&k);
    return (APTR)k.result;
}

static void CausePPCInterrupt(void)
{
}

/* Private, at -114, for ppc.library: signals to a PPC task, given by its
 * TaskPPC or by the 68k task it mirrors. */
static void AmithlonSignalPPC(APTR task R(a0), ULONG mask R(d0))
{
    if (ready())
        native.ppcn_send(AMITHLON_PPC_SIGNAL, (ULONG)task, mask);
}

/* Private, at -120, for ppc.library: a PowerUp kernel call (its ports)
 * that amithlon-ppc carries out at once (include/amithlon_ppc.h). */
static void AmithlonKernel(volatile struct amithlon_ppc_kernel *k R(a0))
{
    BYTE s;

    k->result = 0;
    k->result2 = 0;
    if (!ready() || (s = AllocSignal(-1)) < 0)
        return;
    SetSignal(0, 1ul << s);
    k->task = (ULONG)FindTask(0);
    k->mask = 1ul << s;
    k->done = 0;
    native.ppcn_send(AMITHLON_PPC_KERNEL, (ULONG)k, 0);
    while (!k->done)
        Wait(1ul << s);
    FreeSignal(s);
}

/* --- the library ------------------------------------------------------------------------ */

/* The first OpenLibrary loads powerpc.elf and starts the server: DOS calls,
 * whose packets are replied to the opener's process port. A program that
 * Workbench started has its WBStartup message there until its startup takes
 * it, and WarpOS startups open powerpc.library first: dos.library took the
 * message for a packet (alert 87000004). On real WarpOS the library is
 * resident and an open does no I/O. So the messages waiting at the port are
 * set aside while the library gets ready, and put back in their order. (Not
 * in a process of its own: amithlon-ppc keeps the task that opened it.)
 *
 * Getting ready waits (the file, the server's start), and a wait lets other
 * tasks run even in OpenLibrary's Forbid(). A second program that opened the
 * library meanwhile found it "not to be had" and gave up: wipEout 2097
 * started while AmiDock's first open was under way, and ended without a
 * word, one start in three. So the others wait here until the first is done. */
static struct SignalSemaphore ready_lock;

static int ready(void)
{
    struct Process *me = (struct Process *)FindTask(0);
    struct List aside;
    struct Node *n;

    if (state > 0)
        return 1;
    ObtainSemaphore(&ready_lock);
    if (state) {
        ReleaseSemaphore(&ready_lock);
        return state > 0;
    }
    aside.lh_Head = (struct Node *)&aside.lh_Tail;
    aside.lh_Tail = 0;
    aside.lh_TailPred = (struct Node *)&aside.lh_Head;
    if (me->pr_Task.tc_Node.ln_Type == NT_PROCESS) {
        Forbid();
        while ((n = (struct Node *)GetMsg(&me->pr_MsgPort)) != 0)
            AddTail(&aside, n);
        Permit();
    }
    ready_here();
    if (aside.lh_Head->ln_Succ) {
        Forbid();
        while ((n = RemTail(&aside)) != 0)
            AddHead(&me->pr_MsgPort.mp_MsgList, n);
        Permit();
        Signal(&me->pr_Task, 1ul << me->pr_MsgPort.mp_SigBit);
    }
    ReleaseSemaphore(&ready_lock);
    return state > 0;
}

static struct Library *LibOpen(struct PPCBase *b R(a6))
{
    if (!ready())
        return 0;
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static BPTR expunge(struct PPCBase *b)
{
    BPTR segments = b->PPC_SegList;

    /* PPC tasks may use the pool and the server: the library stays. */
    b->library.lib_Flags |= LIBF_DELEXP;
    if (b->library.lib_OpenCnt || state > 0)
        return 0;
    Remove(&b->library.lib_Node);
    if (elf)
        amithlon_close_elf(elf);
    if (DOSBase)
        CloseLibrary(&DOSBase->dl_lib);
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct PPCBase *b R(a6))
{
    trace("ppc68k: CloseLibrary by %lx, %ld left\n", (ULONG)FindTask(0), b->library.lib_OpenCnt - 1, 0);
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct PPCBase *b R(a6))
{
    return expunge(b);
}

static ULONG LibNull(void)
{
    return 0;
}

/* The PPC side: for slot n (LVO -300 - 6n), a native call n and blr. */
#define STUB(n) PPC_NATIVE_OPCODE | (n), 0x4e800020ul
#define PPC_NATIVE_OPCODE 0x04000000ul
#define STUBS10(n) STUB(n), STUB(n + 1), STUB(n + 2), STUB(n + 3), STUB(n + 4), STUB(n + 5), STUB(n + 6), \
                   STUB(n + 7), STUB(n + 8), STUB(n + 9)
static const ULONG ppc_code[2 * AMITHLON_PPC_SLOTS] __attribute__((aligned(4))) = {
    STUBS10(0), STUBS10(10), STUBS10(20), STUBS10(30), STUBS10(40), STUBS10(50), STUBS10(60), STUBS10(70),
    STUBS10(80), STUB(90), STUB(91), STUB(92), STUB(93), STUB(94), STUB(95), STUB(96), STUB(97), STUB(98),
};
_Static_assert(sizeof(ppc_code) == 8 * AMITHLON_PPC_SLOTS, "one stub for every slot");

#define P(n) (APTR)&ppc_code[2 * (n)]
#define P10(n) P(n), P(n + 1), P(n + 2), P(n + 3), P(n + 4), P(n + 5), P(n + 6), P(n + 7), P(n + 8), P(n + 9)
#define NULL10 LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull

static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull,
    RunPPC,             /*  -30 */
    WaitForPPC,         /*  -36 */
    GetCPU,             /*  -42 */
    PowerDebugMode,     /*  -48 */
    AllocVec32,         /*  -54 */
    FreeVec32,          /*  -60 */
    SPrintF68K,         /*  -66 */
    AllocXMsg,          /*  -72 */
    FreeXMsg,           /*  -78 */
    PutXMsg,            /*  -84 */
    GetPPCState,        /*  -90 */
    SetCache68K,        /*  -96 */
    CreatePPCTask,      /* -102 */
    CausePPCInterrupt,  /* -108 */
    AmithlonSignalPPC,  /* -114, private */
    AmithlonKernel,     /* -120, private */
    LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull, LibNull,
    NULL10, NULL10,     /* -126 to -294 */
    P10(0), P10(10), P10(20), P10(30), P10(40), P10(50), P10(60), P10(70), P10(80),
    P(90), P(91), P(92), P(93), P(94), P(95), P(96), P(97), P(98),     /* -300 to -888 */
    (APTR)-1,
};
_Static_assert(sizeof(functions) / sizeof(functions[0]) == 4 + 14 + 31 + AMITHLON_PPC_SLOTS + 1,
               "the jump table's layout");

static struct Library *LibInit(struct PPCBase *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
{
    SysBase = exec;
    base = b;
    b->PPC_SegList = segments;
    b->PPC_SysLib = exec;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = VERSION;
    b->library.lib_Revision = REVISION;
    b->library.lib_IdString = (APTR)id;
    InitSemaphore(&lock);
    InitSemaphore(&ready_lock);
    pendings.mlh_Head = (struct MinNode *)&pendings.mlh_Tail;
    pendings.mlh_Tail = 0;
    pendings.mlh_TailPred = (struct MinNode *)&pendings.mlh_Head;
    return &b->library;
}

static const ULONG init_table[4] = {sizeof(struct PPCBase), (ULONG)functions, 0, (ULONG)LibInit};

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
