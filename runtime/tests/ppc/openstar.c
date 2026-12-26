/* What AFinchWOS's PPC half does with the console, from plain 68k code:
 * openstar [MODE] [close|keep] [NAME]: Open(NAME, MODE), Write, maybe Close. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    LONG mode = argc > 1 ? atol(argv[1]) : MODE_NEWFILE;
    int close = argc > 2 ? strcmp(argv[2], "keep") != 0 : 1;
    const char *name = argc > 3 ? argv[3] : "*";
    BPTR f = Open((CONST_STRPTR)name, mode);

    Printf((CONST_STRPTR)"openstar: Open(%s, %ld) = %lx\n", (ULONG)name, mode, (ULONG)f);
    if (f) {
        Write(f, (APTR)"openstar: through the handle\n", 29);
        if (close)
            Close(f);
    }
    Printf((CONST_STRPTR)"openstar: back\n");
    return 0;
}
