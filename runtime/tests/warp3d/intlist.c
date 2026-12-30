/* SPDX-License-Identifier: GPL-2.0-only */
/* intlist SECONDS FILE: writes exec's chain of vertical-blank interrupt servers
 * to FILE, and again whenever it changes, for SECONDS. For a crash in the chain
 * (the supervisor's "68k registers then" with a0 dff000 and a wild pc). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <proto/dos.h>
#include <proto/exec.h>

struct entry { struct Interrupt *at; APTR data, code; BYTE pri; char name[32]; };
static struct entry now[40], before[40];

int main(int argc, char **argv)
{
    int ticks, last = -1;

    if (argc < 3)
        return 20;
    ticks = atoi(argv[1]) * 10;
    for (int t = 0; t < ticks; ++t) {
        int n = 0;

        memset(now, 0, sizeof(now));
        Disable();
        for (struct Node *x = ((struct List *)SysBase->IntVects[INTB_VERTB].iv_Data)->lh_Head; x->ln_Succ && n < 40;
             x = x->ln_Succ, ++n) {
            struct Interrupt *i = (struct Interrupt *)x;

            now[n].at = i, now[n].data = i->is_Data, now[n].code = (APTR)i->is_Code, now[n].pri = x->ln_Pri;
            if (x->ln_Name)
                strncpy(now[n].name, x->ln_Name, 31);
        }
        Enable();
        if (n != last || memcmp(now, before, sizeof(now))) {
            FILE *f = fopen(argv[2], "a");

            if (!f)
                return 20;
            fprintf(f, "at %d.%d s: %d servers\n", t / 10, t % 10, n);
            for (int k = 0; k < n; ++k)
                fprintf(f, "  %08x pri %4d data %08x code %08x %s\n", (unsigned)now[k].at, now[k].pri,
                        (unsigned)now[k].data, (unsigned)now[k].code, now[k].name);
            fclose(f);
            last = n;
            memcpy(before, now, sizeof(now));
        }
        Delay(5);
    }
    return 0;
}
