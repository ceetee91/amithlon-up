/* SPDX-License-Identifier: GPL-2.0-only */
/* reqmode_test [asl|w3d|best]: opens a screen mode requester, ASL's own or
 * W3D_RequestMode with the tags WarpTest gives it, or asks W3D_BestModeID,
 * and says how far it got. A requester stays open until someone answers it,
 * so a run without a user ends with the requester on the screen; what
 * matters is that the machine is still alive. Both Warp3D demos of the
 * Warp3D 4 CD and Wipeout 2097's setup crashed the emulator in a screen
 * mode requester (2026-12-27).
 */
#include <stdio.h>
#include <string.h>
#include <exec/types.h>
#include <exec/libraries.h>
#include <libraries/asl.h>
#include <graphics/modeid.h>
#include <utility/tagitem.h>
#include <proto/asl.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "../../amiga/warp3d/warp3d_calls.h"

struct Library *Warp3DBase, *AslBase;

#define W3D_RequestMode(t) LP1(420, ULONG, W3D_RequestMode, struct TagItem *, t, a0, , Warp3DBase)
#define W3D_SMR_DESTFMT 0x80202001u
#define W3D_SMR_TYPE 0x80202002u
#define W3D_SMR_SIZEFILTER 0x80202003u
#define W3D_BMI_WIDTH 0x80203001u
#define W3D_BMI_HEIGHT 0x80203002u
#define W3D_BMI_DEPTH 0x80203003u

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "asl";
    ULONG mode = INVALID_ID;

    printf("reqmode_test: %s\n", what);
    fflush(stdout);
    if (!strcmp(what, "asl")) {
        struct ScreenModeRequester *r;

        AslBase = OpenLibrary("asl.library", 38);
        printf("asl.library at %p\n", (void *)AslBase);
        fflush(stdout);
        if (!AslBase)
            return 20;
        r = AllocAslRequestTags(ASL_ScreenModeRequest, ASLSM_MinDepth, 15, TAG_DONE);
        printf("requester at %p, opening it\n", (void *)r);
        fflush(stdout);
        if (r && AslRequest(r, 0))
            mode = r->sm_DisplayID;
        if (r)
            FreeAslRequest(r);
        CloseLibrary(AslBase);
    } else {
        struct TagItem tags[] = {
            {W3D_SMR_TYPE, 4}, {W3D_SMR_SIZEFILTER, 1}, {W3D_SMR_DESTFMT, (ULONG)-2},
            {TAG_IGNORE, 0}, {TAG_DONE, 0},
        };

        Warp3DBase = OpenLibrary("Warp3D.library", 2);
        printf("Warp3D.library at %p\n", (void *)Warp3DBase);
        fflush(stdout);
        if (!Warp3DBase)
            return 20;
        if (!strcmp(what, "best")) {
            struct TagItem best[] = {{W3D_BMI_WIDTH, 640}, {W3D_BMI_HEIGHT, 480}, {W3D_BMI_DEPTH, 16}, {TAG_DONE, 0}};

            mode = W3D_BestModeID(best);
        } else {
            mode = W3D_RequestMode(tags);
        }
        CloseLibrary(Warp3DBase);
    }
    printf("mode 0x%08lx\n", (unsigned long)mode);
    return 0;
}
