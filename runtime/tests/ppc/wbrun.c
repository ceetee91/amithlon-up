/* wbrun: starts a program as Workbench does, with a WBStartup message, so
 * that it reads the tooltypes of its icon:  wbrun DRAWER NAME [STACK]
 * Waits for the program to end and prints its result (tests/ppc: the MKD demo,
 * which reads its screen and AHI modes only from tooltypes). */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <workbench/startup.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    struct MsgPort *port;
    struct WBStartup *wb;
    struct WBArg *arg;
    BPTR dir, old, seg;
    struct Process *child;
    LONG stack = argc > 3 ? atol(argv[3]) : 65536;

    if (argc < 3) {
        printf("usage: wbrun DRAWER NAME [STACK]\n");
        return 20;
    }
    dir = Lock((STRPTR)argv[1], SHARED_LOCK);
    if (!dir) {
        printf("wbrun: no drawer %s\n", argv[1]);
        return 20;
    }
    old = CurrentDir(dir);
    seg = LoadSeg((STRPTR)argv[2]);
    CurrentDir(old);
    if (!seg) {
        printf("wbrun: cannot load %s (%ld)\n", argv[2], (long)IoErr());
        UnLock(dir);
        return 20;
    }
    port = CreateMsgPort();
    wb = AllocVec(sizeof(*wb) + sizeof(*arg), MEMF_PUBLIC | MEMF_CLEAR);
    arg = (struct WBArg *)(wb + 1);
    arg->wa_Lock = dir;
    arg->wa_Name = (void *)argv[2];
    /* the message must be on the new process's port before it runs, as Workbench does it:
     * a startup that calls DOS first would take it for a packet (alert 87000004) */
    Forbid();
    child = CreateNewProcTags(NP_Seglist, (ULONG)seg, NP_FreeSeglist, FALSE, NP_Name, (ULONG)argv[2],
                              NP_StackSize, (ULONG)stack, NP_CurrentDir, 0, NP_HomeDir, (ULONG)dir,
                              NP_Input, 0, NP_Output, 0, NP_CloseInput, FALSE, NP_CloseOutput, FALSE,
                              TAG_DONE);
    if (!child) {
        Permit();
        printf("wbrun: no process\n");
        return 20;
    }
    wb->sm_Message.mn_ReplyPort = port;
    wb->sm_Message.mn_Length = sizeof(*wb);
    wb->sm_Process = &child->pr_MsgPort;
    wb->sm_Segment = seg;
    wb->sm_NumArgs = 1;
    wb->sm_ArgList = arg;
    PutMsg(&child->pr_MsgPort, &wb->sm_Message);
    Permit();
    printf("wbrun: %s started\n", argv[2]);
    fflush(stdout);
    WaitPort(port);
    GetMsg(port);
    printf("wbrun: %s ended\n", argv[2]);
    UnLoadSeg(seg);
    UnLock(dir);
    FreeVec(wb);
    DeleteMsgPort(port);
    return 0;
}
