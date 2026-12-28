/* SPDX-License-Identifier: MIT */
/* runelf: starts a PowerUp program from the Shell, the way SAS/C's runelf
 * and PPCLoad do. It loads the ELF object with ppc.library, runs it as a
 * PPC task that this process waits for, with the command line (program
 * name first, as Phase 5's runelf has it) in ARG1 (r3) for SAS/C's
 * startup, and argc, argv and the handles in a startup message for vbcc's,
 * and returns the task's result.
 *
 *     runelf PROGRAM [ARGUMENTS...]
 *     runelf                         ppc.library opened, so that PowerUp
 *                                    programs then start by name
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

#define PPCTASKTAG_NAME 0x80020002ul
#define PPCTASKTAG_ARG1 0x80020003ul
#define PPCTASKTAG_ERROR 0x8002000cul
#define PPCTASKTAG_STACKSIZE 0x8002000dul
#define PPCTASKTAG_INPUTHANDLE 0x8002000ful
#define PPCTASKTAG_OUTPUTHANDLE 0x80020010ul
#define PPCTASKTAG_STARTUP_MSG 0x80020015ul
#define PPCTASKTAG_STARTUP_MSGDATA 0x80020016ul
#define PPCTASKTAG_STARTUP_MSGLENGTH 0x80020017ul
#define PPCTASKTAG_WAITFINISH 0x80020031ul

struct Library *PPCLibBase;

static ULONG call(LONG lvo, APTR a0, APTR a1)
{
    register ULONG r_d0 __asm("d0");
    register APTR r_a0 __asm("a0") = a0;
    register APTR r_a1 __asm("a1") = a1;
    register struct Library *r_a6 __asm("a6") = PPCLibBase;
    register LONG r_lvo __asm("a3") = lvo;

    __asm volatile("jsr 0(%%a6,%%a3.l)" : "=r"(r_d0), "+r"(r_a0), "+r"(r_a1) : "r"(r_a6), "r"(r_lvo)
                   : "d1", "fp0", "fp1", "cc", "memory");
    return r_d0;
}

/* Which layout a program's startup wants in its startup data. vbcc's
 * PowerUp startups that read it (V2.10 of vbcc 0.6, marked "VBCC 0.6", and
 * V3.30 of vbcc 0.8, which Glare links with GCC code) take stdin, stdout
 * and stderr from +4, +8 and +12: their code loads them one after the
 * other, lwz r4,4(r3); lwz r5,8(r3); lwz r6,12(r3), with a store or two in
 * between. vbcc 0.7's startup does not read it and gets the layout below,
 * argc and argv first. */
static int old_vbcc(const char *path)
{
    static unsigned char buffer[8192];
    BPTR file = Open((STRPTR)path, MODE_OLDFILE);
    LONG n, i;
    int found = 0;

    if (!file)
        return 0;
    n = Read(file, buffer, sizeof(buffer));
    for (i = 0; i + 8 <= n && !found; ++i)
        if (!memcmp(buffer + i, "VBCC 0.", 7) && buffer[i + 7] >= '0' && buffer[i + 7] <= '6')
            found = 1;
    for (i = 0; i + 4 <= n && !found; i += 4)
        if (buffer[i] == 0x80 && buffer[i + 1] == 0x83 && buffer[i + 2] == 0 && buffer[i + 3] == 4) {
            /* lwz r4,4(r3): then lwz r5,8(r3) and lwz r6,12(r3) within 4 words each */
            static const unsigned char next[2][4] = {{0x80, 0xa3, 0, 8}, {0x80, 0xc3, 0, 12}};
            LONG at = i;
            int k;

            for (k = 0; k < 2; ++k) {
                LONG j;

                for (j = at + 4; j <= at + 16 && j + 4 <= n; j += 4)
                    if (!memcmp(buffer + j, next[k], 4))
                        break;
                if (j > at + 16 || j + 4 > n)
                    break;
                at = j;
            }
            found = k == 2;
        }
    Close(file);
    return found;
}

int main(int argc, char **argv)
{
    static char line[1024];
    APTR object;
    ULONG error = 0, result;

    /* The first OpenLibrary of ppc.library patches LoadSeg: after that,
     * PowerUp programs start by name too. "runelf" alone just does that,
     * for S:User-Startup. */
    PPCLibBase = OpenLibrary("ppc.library", 46);
    if (!PPCLibBase) {
        printf("runelf: no ppc.library 46 (is amithlon-ppc running?)\n");
        return RETURN_FAIL;
    }
    if (argc < 2) {
        CloseLibrary(PPCLibBase);
        return RETURN_OK;
    }
    object = (APTR)call(-30, argv[1], 0);       /* PPCLoadObject */
    if (!object) {
        printf("runelf: %s is not a PowerUp ELF object that can be loaded\n", argv[1]);
        CloseLibrary(PPCLibBase);
        return RETURN_FAIL;
    }
    {
        /* As Phase 5's runelf does: ARG1 is the whole argument line,
         * program name first (PowerUp C startups take argv[0] from it),
         * without the newline; GetArgStr() stays as it is. */
        const char *arguments = (const char *)GetArgStr();
        size_t n;

        strncpy(line, arguments ? arguments : argv[1], sizeof(line) - 1);
        n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == ' '))
            line[--n] = 0;
    }
    {
        /* vbcc's PowerUp startup: when the task has a startup message, its
         * data gives argc (+4), argv (+8), stdin, stdout, stderr (+16 to
         * +24), and the exit code goes to +28. Without one it opens
         * CONSOLE: and leaves stderr bad. */
        struct Process *self = (struct Process *)FindTask(0);
        static ULONG startup[8];

        startup[1] = (ULONG)(argc - 1);
        startup[2] = (ULONG)&argv[1];
        startup[3] = (ULONG)line;
        startup[4] = (ULONG)Input();
        startup[5] = (ULONG)Output();
        startup[6] = self->pr_CES ? (ULONG)self->pr_CES : (ULONG)Output();
        if (old_vbcc(argv[1])) {
            startup[1] = startup[4];
            startup[2] = startup[5];
            startup[3] = startup[6];
        }
        struct TagItem tags[] = {
            {PPCTASKTAG_NAME, (ULONG)FilePart((STRPTR)argv[1])}, {PPCTASKTAG_ARG1, (ULONG)line},
            {PPCTASKTAG_INPUTHANDLE, (ULONG)Input()}, {PPCTASKTAG_OUTPUTHANDLE, (ULONG)Output()},
            {PPCTASKTAG_STACKSIZE, 20000}, {PPCTASKTAG_ERROR, (ULONG)&error},
            {PPCTASKTAG_STARTUP_MSG, (ULONG)startup}, {PPCTASKTAG_STARTUP_MSGDATA, (ULONG)startup},
            {PPCTASKTAG_STARTUP_MSGLENGTH, sizeof(startup)},
            {PPCTASKTAG_WAITFINISH, TRUE}, {TAG_DONE, 0},
        };

        result = call(-84, object, tags);       /* PPCCreateTask */
    }
    call(-36, object, 0);                       /* PPCUnLoadObject */
    CloseLibrary(PPCLibBase);
    if (error) {
        printf("runelf: the PPC task could not be made (error %u)\n", (unsigned int)error);
        return RETURN_FAIL;
    }
    return (int)result;
}
