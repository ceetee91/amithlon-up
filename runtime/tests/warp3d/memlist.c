/* SPDX-License-Identifier: GPL-2.0-only */
/* memlist: exec's memory headers, for bebbo's m68k-amigaos-gcc (libnix). */
#include <stdio.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>

extern struct ExecBase *SysBase;

int main(void)
{
    struct MemHeader *h;

    Forbid();
    for (h = (struct MemHeader *)SysBase->MemList.lh_Head; h->mh_Node.ln_Succ;
         h = (struct MemHeader *)h->mh_Node.ln_Succ)
        printf("memlist: %-20s pri %4d attributes %04x  %08lx-%08lx free %lu\n",
               h->mh_Node.ln_Name ? h->mh_Node.ln_Name : "-", h->mh_Node.ln_Pri, h->mh_Attributes,
               (unsigned long)h->mh_Lower, (unsigned long)h->mh_Upper, (unsigned long)h->mh_Free);
    Permit();
    printf("memlist: fast %lu largest %lu, chip %lu, any %lu\n", (unsigned long)AvailMem(MEMF_FAST),
           (unsigned long)AvailMem(MEMF_FAST | MEMF_LARGEST), (unsigned long)AvailMem(MEMF_CHIP),
           (unsigned long)AvailMem(MEMF_ANY));
    return 0;
}
