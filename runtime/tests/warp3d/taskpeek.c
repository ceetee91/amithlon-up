/* SPDX-License-Identifier: GPL-2.0-only */
/* taskpeek SECONDS COMMAND: after SECONDS, prints every task (state, the
 * signals it waits for, pc) and, for the process whose command name
 * contains COMMAND, where its hunks lie and which longwords on its stack point
 * into them, as "hunk+offset": a rough call trace, to set against
 * m68k-amigaos-nm. For finding out what a program that hangs waits for. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>

static struct { struct Task *t; char name[40]; ULONG wait, recvd; UBYTE state, type; ULONG *sp, *upper; LONG cli; } list[100];

static int collect(struct List *l, int n)
{
    for (struct Node *x = l->lh_Head; x->ln_Succ && n < 100; x = x->ln_Succ, ++n) {
        struct Task *t = (struct Task *)x;

        list[n].t = t;
        strncpy(list[n].name, x->ln_Name ? x->ln_Name : "-", 39);
        list[n].wait = t->tc_SigWait;
        list[n].recvd = t->tc_SigRecvd;
        list[n].state = t->tc_State;
        list[n].type = x->ln_Type;
        list[n].sp = (ULONG *)t->tc_SPReg;
        list[n].upper = (ULONG *)t->tc_SPUpper;
    }
    return n;
}

int main(int argc, char **argv)
{
    int n;

    if (argc < 3)
        return 20;
    Delay(50 * atoi(argv[1]));
    Forbid();
    Disable();
    n = collect(&SysBase->TaskReady, 0);
    n = collect(&SysBase->TaskWait, n);
    Enable();
    for (int i = 0; i < n; ++i) {
        struct Process *p = (struct Process *)list[i].t;
        struct CommandLineInterface *cli = list[i].type == NT_PROCESS ? BADDR(p->pr_CLI) : 0;
        char command[64] = "";
        ULONG at[16], size[16];
        int hunks = 0;

        if (cli && cli->cli_CommandName) {
            UBYTE *b = BADDR(cli->cli_CommandName);
            int len = b[0] < 63 ? b[0] : 63;

            memcpy(command, b + 1, len);
            command[len] = 0;
        }
        printf("task %08lx %-28s state %d wait %08lx got %08lx sp %08lx upper %08lx %s\n", (ULONG)list[i].t, list[i].name,
               list[i].state, list[i].wait, list[i].recvd, (ULONG)list[i].sp, (ULONG)list[i].upper, command);
        if (!command[0] || !strstr(command, argv[2]) || !cli->cli_Module)
            continue;
        for (BPTR s = cli->cli_Module; s && hunks < 16; s = *(BPTR *)BADDR(s), ++hunks) {
            at[hunks] = (ULONG)BADDR(s) + 4;
            size[hunks] = ((ULONG *)BADDR(s))[-1] - 8;
            printf("  hunk %d at %08lx, %lu bytes\n", hunks, at[hunks], size[hunks]);
        }
        /* the stack may be one of the program's own (clib2, StackSwap): no trust in tc_SPUpper */
        for (int k = 0, shown = 0; k < 6000 && shown < 120; ++k) {
            ULONG v = list[i].sp[k];

            for (int h = 0; h < hunks; ++h)
                if (v >= at[h] && v < at[h] + size[h]) {
                    printf("  sp+%-5d %d+%06lx\n", k * 4, h, v - at[h]);
                    ++shown;
                }
        }
        printf("  top:");
        for (int k = 0; k < 40; ++k)
            printf(" %08lx", list[i].sp[k]);
        printf("\n");
    }
    Permit();
    fflush(stdout);
    return 0;
}
