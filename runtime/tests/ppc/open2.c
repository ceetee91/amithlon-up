/* SPDX-License-Identifier: MIT */
/* open2: two processes open powerpc.library at the same time, as the first
 * ones to open it (so: run it before Workbench and anything else that uses
 * the PPC). The first open loads powerpc.elf and starts the library's server
 * and waits meanwhile; the second one, coming in that wait, must wait too and
 * then get the library. It used to fail: wipEout 2097 ended without a word
 * when it started during AmiDock's first open. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dostags.h>
#include <stdio.h>
#include <string.h>

static struct Task *parent;
static struct Library *volatile child_base;
static volatile int child_done;

static void child(void)
{
    struct Library *b = OpenLibrary((STRPTR)"powerpc.library", 0);

    child_base = b;
    if (b)
        CloseLibrary(b);
    Forbid();
    child_done = 1;
    Signal(parent, SIGBREAKF_CTRL_F);
}

int main(void)
{
    struct Library *b;
    int ok;

    parent = FindTask(0);
    Forbid();
    for (struct Node *n = SysBase->LibList.lh_Head; n->ln_Succ; n = n->ln_Succ)
        if (n->ln_Name && !strcmp(n->ln_Name, "powerpc.library") && ((struct Library *)n)->lib_OpenCnt) {
            Permit();
            printf("open2: powerpc.library is open already: nothing tested\nFAIL\n");
            return 20;
        }
    Permit();
    if (!CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"open2 child", NP_StackSize, 16384, TAG_DONE)) {
        printf("open2: no second process\nFAIL\n");
        return 20;
    }
    b = OpenLibrary((STRPTR)"powerpc.library", 0);
    while (!child_done)
        Wait(SIGBREAKF_CTRL_F);
    ok = b && child_base;
    printf("open2: the first process %s the library, the second %s it\n", b ? "got" : "did not get",
           child_base ? "got" : "did not get");
    if (b)
        CloseLibrary(b);
    printf(ok ? "PASS\n" : "FAIL\n");
    return ok ? 0 : 20;
}
