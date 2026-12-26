/* The last command of a run by tests/amiga_run.py --done: through
 * powerpc.library's SPrintF68K, the emulator syncs the disks and writes
 * "amithlon_run: synced" to the serial log, at which the run stops. */
#include <proto/exec.h>
#include <exec/libraries.h>
#include <proto/dos.h>

struct Library *PowerPCBase;

int main(void)
{
    PowerPCBase = OpenLibrary((CONST_STRPTR)"powerpc.library", 0);
    if (!PowerPCBase) {
        PutStr((CONST_STRPTR)"rundone: no powerpc.library\n");
        return 20;
    }
    PutStr((CONST_STRPTR)"rundone: asking for the sync\n");
    {
        register const char *format __asm("a0") = "amithlon_run: done\n";
        register APTR values __asm("a1") = 0;
        register struct Library *base __asm("a6") = PowerPCBase;

        __asm__ volatile("jsr -66(%%a6)" : "+r"(format), "+r"(values) : "r"(base) : "d0", "d1", "memory", "cc");
    }
    CloseLibrary(PowerPCBase);
    return 0;
}
