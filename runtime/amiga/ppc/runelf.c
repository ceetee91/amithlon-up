/* SPDX-License-Identifier: MIT */
/* runelf: starts a PowerUp program from the Shell, the way SAS/C's runelf
 * and PPCLoad do. It loads the ELF object with ppc.library, runs it as a
 * PPC task that this process waits for, with the rest of the command line
 * in ARG1 (r3) and in GetArgStr(), and returns the task's result.
 *
 *     runelf PROGRAM [ARGUMENTS...]
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

#define PPCTASKTAG_NAME 0x80020002ul
#define PPCTASKTAG_ARG1 0x80020003ul
#define PPCTASKTAG_ERROR 0x8002000cul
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

int main(int argc, char **argv)
{
    static char line[1024];
    APTR object;
    ULONG error = 0, result;
    int i;

    if (argc < 2) {
        printf("usage: runelf PROGRAM [ARGUMENTS...]\n");
        return RETURN_WARN;
    }
    PPCLibBase = OpenLibrary("ppc.library", 46);
    if (!PPCLibBase) {
        printf("runelf: no ppc.library 46 (is amithlon-ppc running?)\n");
        return RETURN_FAIL;
    }
    object = (APTR)call(-30, argv[1], 0);       /* PPCLoadObject */
    if (!object) {
        printf("runelf: %s is not a PowerUp ELF object that can be loaded\n", argv[1]);
        CloseLibrary(PPCLibBase);
        return RETURN_FAIL;
    }
    for (i = 2; i < argc; ++i) {
        if (i > 2)
            strncat(line, " ", sizeof(line) - strlen(line) - 1);
        strncat(line, argv[i], sizeof(line) - strlen(line) - 1);
    }
    {
        struct TagItem tags[] = {
            {PPCTASKTAG_NAME, (ULONG)FilePart((STRPTR)argv[1])}, {PPCTASKTAG_ARG1, (ULONG)line},
            {PPCTASKTAG_ERROR, (ULONG)&error}, {PPCTASKTAG_WAITFINISH, TRUE}, {TAG_DONE, 0},
        };

        /* PowerUp C startups read GetArgStr and the program name: the
         * program's own while it runs, in this process (its mirror) */
        static char arguments[1026];
        static char old_name[256];
        STRPTR old_arguments;

        strncpy(arguments, line, sizeof(arguments) - 2);
        strcat(arguments, "\n");
        GetProgramName((STRPTR)old_name, sizeof(old_name));
        SetProgramName((STRPTR)FilePart((STRPTR)argv[1]));
        old_arguments = SetArgStr((STRPTR)arguments);
        result = call(-84, object, tags);       /* PPCCreateTask */
        SetArgStr(old_arguments);
        SetProgramName((STRPTR)old_name);
    }
    call(-36, object, 0);                       /* PPCUnLoadObject */
    CloseLibrary(PPCLibBase);
    if (error) {
        printf("runelf: the PPC task could not be made (error %u)\n", (unsigned int)error);
        return RETURN_FAIL;
    }
    return (int)result;
}
