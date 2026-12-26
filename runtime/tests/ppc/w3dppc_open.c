/* SPDX-License-Identifier: MIT */
/* Opens Warp3D.library, Warp3DPPC.library and cybergraphics.library as
 * a WarpOS program would, and says what came back: for tests/ppc/run_gears.sh.
 * When an open fails it says whether LoadSeg can load the file and
 * whether the library got into exec's list. */
#include <stdio.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

extern struct ExecBase *SysBase;

static void why(const char *name)
{
    char path[64];
    BPTR segments;
    struct Node *node;
    struct Resident *romtag = 0;

    snprintf(path, sizeof(path), "LIBS:%s", name);
    segments = LoadSeg((CONST_STRPTR)path);
    printf("w3dppc_open:   LoadSeg(%s) = %lx (IoErr %ld)\n", path, (unsigned long)segments, (long)IoErr());
    if (segments) {
        /* the romtag, as ramlib looks for it */
        for (BPTR s = segments; s; s = *(BPTR *)BADDR(s)) {
            ULONG *start = (ULONG *)BADDR(s), size = start[-1];
            UWORD *w = (UWORD *)(start + 1);

            for (ULONG i = 0; i + 1 < (size - 8) / 2; ++i)
                if (w[i] == RTC_MATCHWORD && *(UWORD **)&w[i + 1] == &w[i]) {
                    struct Resident *r = (struct Resident *)&w[i];

                    printf("w3dppc_open:   romtag: %s v%u flags %x type %u\n", r->rt_Name, r->rt_Version,
                           r->rt_Flags, r->rt_Type);
                    if (!romtag)
                        romtag = r;
                }
        }
        if (romtag) {
            /* what ramlib does: InitResident, then the open */
            struct Library *l = InitResident(romtag, segments);
            struct Library *o;

            printf("w3dppc_open:   InitResident = %lx\n", (unsigned long)l);
            fflush(stdout);
            o = l ? OpenLibrary((CONST_STRPTR)name, 0) : 0;
            printf("w3dppc_open:   then OpenLibrary = %lx\n", (unsigned long)o);
            if (o)
                CloseLibrary(o);
            if (!l)
                UnLoadSeg(segments);
        } else {
            UnLoadSeg(segments);
        }
    }
    Forbid();
    node = FindName(&SysBase->LibList, (CONST_STRPTR)name);
    Permit();
    printf("w3dppc_open:   in exec's list: %s\n", node ? "yes" : "no");
    if (node) {
        struct Library *l = (struct Library *)node;

        printf("w3dppc_open:   v%u.%u open count %u flags %x\n", l->lib_Version, l->lib_Revision, l->lib_OpenCnt,
               l->lib_Flags);
    }
}

int main(void)
{
    static const char *const names[] = {"Warp3D.library", "Warp3DPPC.library", "cybergraphics.library",
                                        "powerpc.library"};
    static const ULONG versions[] = {3, 2, 41, 15};

    for (int i = 0; i < 4; ++i) {
        struct Library *l = OpenLibrary((CONST_STRPTR)names[i], versions[i]);

        printf("w3dppc_open: %s %lu: %s", names[i], (unsigned long)versions[i], l ? "opened" : "FAILED");
        if (l)
            printf(" (%u.%u)", l->lib_Version, l->lib_Revision);
        printf("\n");
        if (!l)
            why(names[i]);
        fflush(stdout);
        if (l)
            CloseLibrary(l);
    }
    return 0;
}
