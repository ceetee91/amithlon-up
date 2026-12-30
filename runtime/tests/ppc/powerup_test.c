/* SPDX-License-Identifier: MIT */
/* The test of ppc.library (PowerUp) on amithlon-ppc: loads powerup_ppc.elf,
 * a PowerUp ELF object (tests/ppc/powerup_ppc.c), and runs it in the ways
 * PowerUp programs are run.
 *
 *     powerup_test [powerup_ppc.elf]
 *
 * Prints "ok" or "FAIL" for every check, and PASS at the end if all are ok. */
#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <utility/tagitem.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

struct Library *PPCLibBase;
static struct Library *PowerPCBase;
static int failures;

/* to the serial log, through powerpc.library's SPrintF68K: it survives a crash */
static void trace(const char *text)
{
    static const char *value;
    register const char *r_a0 __asm("a0") = "%s\n";
    register APTR r_a1 __asm("a1") = &value;

    value = text;
    register struct Library *r_a6 __asm("a6") = PowerPCBase;

    if (PowerPCBase)
        __asm volatile("jsr -66(%%a6)" : "+r"(r_a0), "+r"(r_a1) : "r"(r_a6) : "d0", "d1", "fp0", "fp1", "cc", "memory");
}

static void check(int ok, const char *what)
{
    printf("powerup_test: %s %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    trace(ok ? "powerup_test: ok" : "powerup_test: FAIL");
    trace(what);
    if (!ok)
        ++failures;
}

/* ppc.library, by hand: d0-d1, a0-a2 */
static ULONG call(LONG lvo, ULONG d0, ULONG d1, APTR a0, APTR a1, APTR a2)
{
    register ULONG r_d0 __asm("d0") = d0;
    register ULONG r_d1 __asm("d1") = d1;
    register APTR r_a0 __asm("a0") = a0;
    register APTR r_a1 __asm("a1") = a1;
    register APTR r_a2 __asm("a2") = a2;
    register struct Library *r_a6 __asm("a6") = PPCLibBase;
    register LONG r_lvo __asm("a3") = lvo;

    __asm volatile("jsr 0(%%a6,%%a3.l)"
                   : "+r"(r_d0), "+r"(r_d1), "+r"(r_a0), "+r"(r_a1)
                   : "r"(r_a2), "r"(r_a6), "r"(r_lvo)
                   : "fp0", "fp1", "cc", "memory");
    return r_d0;
}

#define PPCLoadObject(name) (APTR) call(-30, 0, 0, (APTR)(name), 0, 0)
#define PPCUnLoadObject(o) call(-36, 0, 0, (o), 0, 0)
#define PPCRunObject(o, m) call(-42, 0, 0, (o), (APTR)(m), 0)
#define PPCCreateTask(o, tags) call(-84, 0, 0, (o), (tags), 0)
#define PPCDeleteTask(t) call(-90, 0, 0, (t), 0, 0)
#define PPCSignalTask(t, s) call(-96, (s), 0, (t), 0, 0)
#define PPCFindTask(n) (APTR) call(-102, 0, 0, (APTR)(n), 0, 0)
#define PPCRunKernelObject(o, m) call(-114, 0, 0, (o), (m), 0)
#define PPCGetAttrs(tags) call(-138, 0, 0, (tags), 0, 0)
#define PPCSetAttrs(tags) call(-414, 0, 0, (tags), 0, 0)
#define PPCINFOTAG_EXCEPTIONHOOK 0x8001f005ul
#define PPCINFOTAG_TASKHOOK 0x8001f006ul
#define PPCINFOTAG_REMTASKHOOK 0x8001f007ul
#define PPCTASKTAG_EXCEPTIONHOOK 0x80020013ul
#define PPCGetTaskAttrs(t, tags) call(-132, 0, 0, (t), (tags), 0)
#define PPCGetLibSymbol(o, n) (APTR) call(-450, 0, 0, (o), (APTR)(n), 0)
#define PPCLoadObjectTagList(tags) (APTR) call(-408, 0, 0, (tags), 0, 0)
#define PPCCreatePort(tags) (APTR) call(-270, 0, 0, (tags), 0, 0)
#define PPCDeletePort(p) call(-276, 0, 0, (p), 0, 0)
#define PPCGetMessageAttr(m, a) call(-306, (a), 0, (m), 0, 0)
#define PPCGetMessage(p) (APTR) call(-312, 0, 0, (p), 0, 0)
#define PPCCreateMessage(p, n) (APTR) call(-294, (n), 0, (p), 0, 0)
#define PPCDeleteMessage(m) call(-300, 0, 0, (m), 0, 0)
#define PPCSendMessage(p, m, d, n, id) call(-330, (n), (id), (p), (m), (d))
#define PPCReplyMessage(m) call(-324, 0, 0, (m), 0, 0)
#define PPCCreatePortList(ports, s) (APTR) call(-366, (s), 0, (ports), 0, 0)
#define PPCDeletePortList(l) call(-372, 0, 0, (l), 0, 0)
#define PPCWaitPortList(l) (APTR) call(-390, 0, 0, (l), 0, 0)
#define PPCPORTTAG_NAME 0x80024000ul
#define PPCMSGTAG_DATA 0x80025000ul
#define PPCMSGTAG_MSGID 0x80025002ul

/* PPCRunKernelObjectFPU returns a DOUBLE in d0:d1 */
static double run_fpu(APTR o, APTR m)
{
    register ULONG r_d0 __asm("d0");
    register ULONG r_d1 __asm("d1");
    register APTR r_a0 __asm("a0") = o;
    register APTR r_a1 __asm("a1") = m;
    register struct Library *r_a6 __asm("a6") = PPCLibBase;
    union {
        double d;
        ULONG l[2];
    } u;

    __asm volatile("jsr -150(%%a6)" : "=r"(r_d0), "=r"(r_d1), "+r"(r_a0), "+r"(r_a1) : "r"(r_a6)
                   : "fp0", "fp1", "cc", "memory");
    u.l[0] = r_d0;
    u.l[1] = r_d1;
    return u.d;
}

#define PPCTASKTAG_ELFOBJECT 0x80020001ul
#define PPCTASKTAG_NAME 0x80020002ul
#define PPCTASKTAG_ARG1 0x80020003ul
#define PPCTASKTAG_ARG2 0x80020004ul
#define PPCTASKTAG_ARG3 0x80020005ul
#define PPCTASKTAG_ERROR 0x8002000cul
#define PPCTASKTAG_WAITFINISH 0x80020031ul
#define PPCTASKINFOTAG_NAME 0x80021001ul
#define PPCTASKTAG_MSGPORT 0x80020014ul
#define PPCTASKINFOTAG_MSGPORT 0x80021013ul
#define PPCINFOTAG_CPU 0x8001f001ul
#define PPCELFLOADTAG_ELFADDRESS 0x80023301ul
#define PPCELFLOADTAG_ELFLENGTH 0x80023302ul

struct ModuleArgs {
    ULONG M68kCacheMode;
    APTR M68kStart;
    ULONG M68kLength;
    ULONG PPCCacheMode;
    APTR PPCStart;
    ULONG PPCLength;
    ULONG Arg[8];
    double FArg[8];
};

static ULONG run_waiting(APTR o, ULONG what, ULONG x, ULONG y)
{
    ULONG error = 99, result;
    struct TagItem tags[] = {
        {PPCTASKTAG_ARG1, what}, {PPCTASKTAG_ARG2, x}, {PPCTASKTAG_ARG3, y},
        {PPCTASKTAG_ERROR, (ULONG)&error}, {PPCTASKTAG_WAITFINISH, TRUE}, {TAG_DONE, 0},
    };

    result = PPCCreateTask(o, tags);
    if (error != 0)
        printf("powerup_test: PPCCreateTask: error %u\n", (unsigned int)error);
    return result;
}

/* The hooks: h_Entry gets a0 the hook, a2 the object, a1 the message; the
 * stubs pass them on to C. */
static ULONG exceptions, last_type, last_dar, last_srr0, last_version, creates, deletes, task_exceptions;
static APTR last_object;

ULONG exception_c(struct Hook *h, APTR object, ULONG *m)
{
    ++exceptions;
    if (h->h_Data)
        ++task_exceptions;
    last_object = object;
    last_version = m[0];
    last_type = m[1];
    last_dar = m[556 / 4];
    last_srr0 = m[564 / 4];
    return 0;
}

ULONG task_c(struct Hook *h, APTR object, ULONG *m)
{
    (void)h, (void)object;
    if (m[0] == 0)
        ++creates;
    else if (m[0] == 1)
        ++deletes;
    return 0;
}

ULONG exception_entry(void);
ULONG task_entry(void);
__asm__("    .text\n    .even\n"
        "_exception_entry:\n    move.l %a1,-(%sp)\n    move.l %a2,-(%sp)\n    move.l %a0,-(%sp)\n"
        "    jsr _exception_c\n    lea 12(%sp),%sp\n    rts\n"
        "_task_entry:\n    move.l %a1,-(%sp)\n    move.l %a2,-(%sp)\n    move.l %a0,-(%sp)\n"
        "    jsr _task_c\n    lea 12(%sp),%sp\n    rts\n");

static struct Hook exception_hook = {{0, 0}, (ULONG(*)())exception_entry, 0, 0};
static struct Hook own_exception_hook = {{0, 0}, (ULONG(*)())exception_entry, 0, (APTR)1};
static struct Hook task_hook = {{0, 0}, (ULONG(*)())task_entry, 0, 0};

/* PowerUp's exception and task hooks; the object crashes for what 9 */
static void hooks_test(APTR o)
{
    struct TagItem add[] = {{PPCINFOTAG_EXCEPTIONHOOK, (ULONG)&exception_hook}, {TAG_DONE, 0}};
    struct TagItem add_task[] = {{PPCINFOTAG_TASKHOOK, (ULONG)&task_hook}, {TAG_DONE, 0}};
    struct TagItem remove_task[] = {{PPCINFOTAG_REMTASKHOOK, (ULONG)&task_hook}, {TAG_DONE, 0}};
    ULONG error = 99, result;

    check(PPCSetAttrs(add) == 1 && PPCSetAttrs(add_task) == 1, "PPCSetAttrs: an exception hook and a task hook");
    check(run_waiting(o, 0, 1, 0) != 0 && creates == 1 && deletes == 1,
          "the task hook: PPCTASKHOOKMETHOD_CREATE, then _DELETE");
    check(exceptions == 1 && last_type == 0x80000001ul && last_version == 1,
          "the exception hook: EXCEPTION_FINISHTASK at the end of a task");
    result = run_waiting(o, 9, 0xfffff000ul, 0);
    check(result == 0 && exceptions == 2 && last_type == 3 && last_dar == 0xfffff000ul && last_srr0 != 0,
          "a crash: EXCEPTION_DACCESS with DAR and SRR0");
    {
        struct TagItem tags[] = {
            {PPCTASKTAG_ARG1, 9}, {PPCTASKTAG_ARG2, 0xfffff000ul}, {PPCTASKTAG_ERROR, (ULONG)&error},
            {PPCTASKTAG_EXCEPTIONHOOK, (ULONG)&own_exception_hook}, {PPCTASKTAG_WAITFINISH, TRUE}, {TAG_DONE, 0},
        };

        PPCCreateTask(o, tags);
        check(task_exceptions == 1 && exceptions == 4, "PPCTASKTAG_EXCEPTIONHOOK: the task's own hook, and the global one");
    }
    check(PPCSetAttrs(add) == 1 && PPCSetAttrs(remove_task) == 1, "the hooks removed");
    run_waiting(o, 0, 1, 0);
    check(exceptions == 4 && creates == 3 && deletes == 3, "and not called any more");
    check(run_waiting(o, 0, 100, 0) > 300, "after the crashes the PPC still runs");
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "powerup_ppc.elf";
    char text[64];
    APTR o, copy, task;
    ULONG result;
    struct ModuleArgs m;
    double d;

    PPCLibBase = OpenLibrary("ppc.library", 46);
    check(PPCLibBase != 0, "OpenLibrary(\"ppc.library\", 46)");
    if (!PPCLibBase)
        return 20;
    PowerPCBase = OpenLibrary("powerpc.library", 15);
    trace("powerup_test: ppc.library is open");
    printf("powerup_test: %s", (char *)PPCLibBase->lib_IdString);
    {
        struct TagItem tags[] = {{PPCINFOTAG_CPU, 0}, {TAG_DONE, 0}};

        check(PPCGetAttrs(tags) == 9, "PPCGetAttrs(PPCINFOTAG_CPU) is CPU_604E");
    }

    o = PPCLoadObject(path);
    check(o != 0, "PPCLoadObject: the ELF object relocated, its imports resolved");
    if (!o) {
        CloseLibrary(PPCLibBase);
        return 20;
    }

    check(run_waiting(o, 0, 100, 0) == 305, "PPCCreateTask(WAITFINISH): 100 * 3 + a variable in .data");
    {
        /* vbcc's startup asks with PPCTASKTAG_STACKSIZE, others with PPCTASKINFOTAG_STACKSIZE */
        ULONG by_task_tag = run_waiting(o, 10, 0x8002000dul, 0), by_info_tag = run_waiting(o, 10, 0x80021004ul, 0);

        check(by_task_tag >= 8192 && by_task_tag == by_info_tag, "PPCGetTaskAttr: the stack size under both tags");
    }
    memset(text, 'x', sizeof(text));
    result = run_waiting(o, 1, 0, (ULONG)text);
    check(result == 18 && !strcmp(text, "abc -42 beef  2.50"), "PPCsprintf on the PPC");
    if (strcmp(text, "abc -42 beef  2.50"))
        printf("powerup_test: it wrote \"%.63s\" (%u)\n", text, (unsigned int)result);
    check(run_waiting(o, 2, 0, 0) == (ULONG)FindTask(0), "PPCCallOS(FindTask(0)) runs in the waiting task");
    result = run_waiting(o, 3, 0, 0);
    check(result == 1, "PPCAllocVec, lists, PPCMulu64, PPCDivu64, strlen");
    if (result != 1)
        printf("powerup_test: memory check %u\n", (unsigned int)result);
    fflush(stdout);
    result = run_waiting(o, 4, 0, 0);
    check(result > 40, "PPCprintf to Output()");
    check(PPCRunObject(o, 0) == 0 + 5 + 1, "PPCRunObject (r3 = the message): the variable went up");

    memset(&m, 0, sizeof(m));
    m.Arg[0] = 7;
    m.Arg[1] = 42;
    check(PPCRunKernelObject(o, &m) == 42 + 9, "PPCRunKernelObject: a common symbol");
    check(*(ULONG *)PPCGetLibSymbol(o, "common_thing") == 42, "PPCGetLibSymbol(\"common_thing\")");
    m.Arg[0] = 5;
    m.FArg[0] = 3.0;
    d = run_fpu(o, &m);
    check(d == 4.5, "PPCRunKernelObjectFPU: 3.0 * 1.5 in f1");
    if (d != 4.5) {
        union {
            double d;
            ULONG l[2];
        } u = {d};

        printf("powerup_test: it returned %08x %08x\n", (unsigned int)u.l[0], (unsigned int)u.l[1]);
    }

    /* a task of its own, which waits for CTRL-D and signals us */
    {
        struct TagItem tags[] = {
            {PPCTASKTAG_ARG1, 6}, {PPCTASKTAG_ARG2, (ULONG)FindTask(0)}, {PPCTASKTAG_NAME, (ULONG)"powerup child"},
            {TAG_DONE, 0},
        };
        struct TagItem name_tag[] = {{PPCTASKINFOTAG_NAME, 0}, {TAG_DONE, 0}};
        ULONG got;

        SetSignal(0, SIGBREAKF_CTRL_F);
        task = (APTR)PPCCreateTask(o, tags);
        check(task != 0, "PPCCreateTask: a task of its own");
        check(task && PPCFindTask("powerup child") == task &&
              !strcmp((char *)PPCGetTaskAttrs(task, name_tag), "powerup child"), "PPCFindTask, PPCGetTaskAttrs");
        Delay(10);
        PPCSignalTask(task, SIGBREAKF_CTRL_D);
        got = Wait(SIGBREAKF_CTRL_F | SIGBREAKF_CTRL_C);
        check(got & SIGBREAKF_CTRL_F, "PPCSignalTask to it; PPCSignal from it to a 68k task");
        while (task && !PPCDeleteTask(task))
            Delay(5);
    }

    /* PowerUp ports on the 68k side: a PPC task sends to ours, we reply */
    {
        struct TagItem port_tags[] = {{PPCPORTTAG_NAME, (ULONG)"powerup_test port"}, {TAG_DONE, 0}};
        APTR port = PPCCreatePort(port_tags), ports[2], list, from, m;
        struct TagItem tags[] = {
            {PPCTASKTAG_ARG1, 8}, {PPCTASKTAG_ARG2, (ULONG)"powerup_test port"},
            {PPCTASKTAG_ARG3, (ULONG)FindTask(0)}, {PPCTASKTAG_NAME, (ULONG)"powerup sender"}, {TAG_DONE, 0},
        };
        ULONG got;

        check(port != 0, "PPCCreatePort on the 68k");
        ports[0] = port;
        ports[1] = 0;
        list = port ? PPCCreatePortList(ports, SIGBREAKF_CTRL_C) : 0;
        SetSignal(0, SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_C);
        task = list ? (APTR)PPCCreateTask(o, tags) : 0;
        from = task ? PPCWaitPortList(list) : 0;
        m = from == port ? PPCGetMessage(port) : 0;
        check(m && PPCGetMessageAttr(m, PPCMSGTAG_DATA) == 0xfeedf00dul && PPCGetMessageAttr(m, PPCMSGTAG_MSGID) == 0x1234,
              "PPCWaitPortList, PPCGetMessage: a message from a PPC task");
        if (m)
            PPCReplyMessage(m);
        got = task ? Wait(SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_C) : 0;
        check(got & SIGBREAKF_CTRL_E, "PPCReplyMessage: the PPC task got the reply");
        if (list)
            PPCDeletePortList(list);
        while (task && !PPCDeleteTask(task))
            Delay(5);
        check(port && PPCDeletePort(port), "PPCDeletePort on the 68k");
    }

    /* the other way: to the port PowerUp makes for a task, asked for at once */
    {
        struct TagItem tags[] = {
            {PPCTASKTAG_ARG1, 11}, {PPCTASKTAG_ARG3, (ULONG)FindTask(0)}, {PPCTASKTAG_MSGPORT, TRUE},
            {PPCTASKTAG_NAME, (ULONG)"powerup receiver"}, {TAG_DONE, 0},
        };
        struct TagItem port_tag[] = {{PPCTASKINFOTAG_MSGPORT, 0}, {TAG_DONE, 0}};
        APTR reply = PPCCreatePort(0), m = reply ? PPCCreateMessage(reply, 4) : 0, port;
        ULONG got = 0;

        SetSignal(0, SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_C);
        task = m ? (APTR)PPCCreateTask(o, tags) : 0;
        port = task ? (APTR)PPCGetTaskAttrs(task, port_tag) : 0;
        check(port != 0, "PPCGetTaskAttrs(MSGPORT): a new task's own port");
        if (port && PPCSendMessage(port, m, m, 4, 0x4321))
            got = Wait(SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_C);
        check(got & SIGBREAKF_CTRL_E, "PPCSendMessage to it");
        while (port && task && !PPCDeleteTask(task))
            Delay(5);
        if (port && m)
            PPCDeleteMessage(m);
        if (port && reply)
            PPCDeletePort(reply);
    }

    /* the same object again, from memory */
    {
        BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
        LONG size = 0;
        UBYTE *file = 0;

        if (fh) {
            Seek(fh, 0, OFFSET_END);
            size = Seek(fh, 0, OFFSET_BEGINNING);
            file = AllocVec((ULONG)size, MEMF_ANY);
            if (file && Read(fh, file, size) != size)
                size = 0;
            Close(fh);
        }
        {
            struct TagItem tags[] = {
                {PPCELFLOADTAG_ELFADDRESS, (ULONG)file}, {PPCELFLOADTAG_ELFLENGTH, (ULONG)size}, {TAG_DONE, 0},
            };

            copy = file && size ? PPCLoadObjectTagList(tags) : 0;
        }
        check(copy && run_waiting(copy, 0, 1, 0) == 8, "PPCLoadObjectTagList(ELFADDRESS): its own .data");
        if (copy)
            PPCUnLoadObject(copy);
        {
            /* as Drowned Offshore's va3dppc.library does */
            struct TagItem tags[] = {{PPCELFLOADTAG_ELFADDRESS, (ULONG)file}, {TAG_DONE, 0}};

            copy = file && size ? PPCLoadObjectTagList(tags) : 0;
        }
        FreeVec(file);
        check(copy && run_waiting(copy, 0, 1, 0) == 8, "PPCLoadObjectTagList(ELFADDRESS) without its length");
        if (copy)
            PPCUnLoadObject(copy);
    }

    hooks_test(o);
    PPCUnLoadObject(o);
    trace("powerup_test: the end");
    if (PowerPCBase)
        CloseLibrary(PowerPCBase);
    CloseLibrary(PPCLibBase);
    printf("powerup_test: %s\n", failures ? "FAIL" : "PASS");
    return failures ? 10 : 0;
}
