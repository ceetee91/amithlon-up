/* SPDX-License-Identifier: GPL-2.0-only */
/* trapcatch PROGRAM [ARGUMENTS]: runs a 68k program and, when a CPU
 * exception stops it (what exec shows as "Program failed, error
 * #8000000x"), prints where: the exception's number, the PC, the hunk and
 * offset it lies in, the code around it, the registers and the stack.
 * It goes to RAM:trapcatch-PROGRAM, closed at once, so that it can be read
 * while the stopped program still waits. The program runs as a part of
 * this one: put trapcatch into its drawer, as PROGDIR: is trapcatch's. For bebbo's m68k-amigaos-gcc (libnix). */
#include <stdio.h>
#include <string.h>
#include <exec/types.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>

ULONG trap_regs[16], trap_number, trap_pc, trap_sp;
UWORD trap_sr;
static ULONG seg_start[64], seg_size[64];
static int segs;
static FILE *out;

/* exec calls it in supervisor mode, with the number on the stack above the exception's frame */
__asm__("\t.globl _trap_code\n_trap_code:\n"
        "\tmoveml d0-d7/a0-a6,_trap_regs\n"
        "\tmovel sp@+,_trap_number\n"
        "\tmovew sp@,_trap_sr\n"
        "\tmovel sp@(2),_trap_pc\n"
        "\tmovel usp,a0\n\tmovel a0,_trap_sp\n"
        "\tmovel #_trap_after,sp@(2)\n"
        "\trte\n");
extern void trap_code(void);

static void words(const char *what, ULONG at, int n)
{
    int i;

    fprintf(out, "trapcatch: %s %08x:", what, at);
    for (i = 0; i < n && TypeOfMem((APTR)(at + i * 2)); ++i)
        fprintf(out, " %04x", ((UWORD *)at)[i]);
    fprintf(out, "\n");
}

static void place(const char *what, ULONG at)
{
    int i;

    for (i = 0; i < segs; ++i)
        if (at >= seg_start[i] && at < seg_start[i] + seg_size[i])
            fprintf(out, "trapcatch: %s %08x is hunk %d + 0x%x\n", what, at, i, at - seg_start[i]);
}

void trap_after(void)     /* in user mode again, on the program's stack */
{
    ULONG *sp;
    int i;

    fprintf(out, "trapcatch: exception %u at %08x, SR %04x, SP %08x\n", trap_number, trap_pc, trap_sr, trap_sp);
    place("PC", trap_pc);
    if (!(trap_pc & 1) && TypeOfMem((APTR)trap_pc))
        words("code before", trap_pc - 32, 16), words("code", trap_pc, 16);
    for (i = 0; i < 15; ++i)
        fprintf(out, "%s%c%d %08x%s", i % 8 ? " " : "trapcatch: ", i < 8 ? 'd' : 'a', i & 7, trap_regs[i], i % 8 == 7 || i == 14 ? "\n" : "");
    sp = (ULONG *)trap_sp;
    for (i = 0; i < 48 && TypeOfMem(sp + i); ++i)
        fprintf(out, "%s%08x%s", i % 8 ? " " : "trapcatch: stack ", sp[i], i % 8 == 7 ? "\n" : "");
    for (i = 0; i < 48 && TypeOfMem(sp + i); ++i)
        place("a return address?", sp[i]);
    fclose(out);
    for (;;)
        Wait(SIGBREAKF_CTRL_C);     /* nothing can be freed safely */
}

int main(int argc, char **argv)
{
    static char args[512];
    BPTR seg, s;
    LONG rc;
    int i;

    char name[80];

    if (argc < 2 || !(seg = LoadSeg(argv[1]))) {
        printf("usage: trapcatch PROGRAM [ARGUMENTS]\n");
        return 20;
    }
    snprintf(name, sizeof(name), "RAM:trapcatch-%s", (char *)FilePart((STRPTR)argv[1]));
    if (!(out = fopen(name, "w")))
        return 20;
    for (i = 2; i < argc; ++i) {
        strncat(args, argv[i], sizeof(args) - strlen(args) - 3);
        strcat(args, " ");
    }
    strcat(args, "\n");
    for (s = seg; s && segs < 64; s = *(BPTR *)BADDR(s)) {
        seg_start[segs] = (ULONG)BADDR(s) + 4;
        seg_size[segs] = ((ULONG *)BADDR(s))[-1] - 8;
        fprintf(out, "trapcatch: hunk %d at %08x, %u bytes\n", segs, seg_start[segs], seg_size[segs]);
        ++segs;
    }
    fflush(out);
    SetProgramName((STRPTR)argv[1]);
    FindTask(0)->tc_TrapCode = (APTR)trap_code;
    {
        register LONG d0 __asm("d0") = (LONG)strlen(args);
        register char *a0 __asm("a0") = args;
        register void *a1 __asm("a1") = (char *)BADDR(seg) + 4;

        __asm__ volatile("moveml d2-d7/a2-a6,sp@-\n\tjsr a1@\n\tmoveml sp@+,d2-d7/a2-a6"
                         : "+r"(d0), "+r"(a0), "+r"(a1) : : "d1", "cc", "memory");
        rc = d0;
    }
    fprintf(out, "trapcatch: it returned %d\n", rc);
    fclose(out);
    return 0;
}
