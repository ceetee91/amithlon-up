/* SPDX-License-Identifier: GPL-2.0-only */
/* screenwatch [SECONDS]: every fifth of a second, Intuition's list of
 * screens, front first, printed when it changes: each screen's title,
 * flags (0x80 SCREENBEHIND, 0x100 SCREENQUIET), size and depth, its
 * windows (title, position, size; front first by layer), and which window
 * is active. For finding out why programs' screens end up behind
 * the Workbench (Wipeout 2097; 2026-12-27).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

int main(int argc, char **argv)
{
    unsigned long seconds = argc > 1 ? strtoul(argv[1], 0, 10) : 600;
    static char last[4096] = "", now[4096];

    for (unsigned long tick = 0; tick < seconds * 5; ++tick) {
        struct IntuitionBase *ib = (struct IntuitionBase *)IntuitionBase;
        unsigned int used = 0;
        ULONG lock = LockIBase(0);

        for (struct Screen *s = ib->FirstScreen; s && used < sizeof(now) - 200; s = s->NextScreen) {
            used += (unsigned int)snprintf(now + used, sizeof(now) - used, "\n  [%.24s f%x %dx%dx%d]",
                                           s->Title ? (const char *)s->Title : "-", (unsigned int)s->Flags,
                                           s->Width, s->Height, s->RastPort.BitMap ? s->RastPort.BitMap->Depth : 0);
            /* front to back: the layers, from the top one */
            for (struct Layer *l = s->LayerInfo.top_layer; l && used < sizeof(now) - 120; l = l->back) {
                struct Window *w = (struct Window *)l->Window;

                if (w)
                    used += (unsigned int)snprintf(now + used, sizeof(now) - used, "\n    %.24s at %d,%d %dx%d flags %08x",
                                                   w->Title ? (const char *)w->Title : "(untitled)", w->LeftEdge,
                                                   w->TopEdge, w->Width, w->Height, (unsigned int)w->Flags);
            }
        }
        used += (unsigned int)snprintf(now + used, sizeof(now) - used, "\n  ");
        snprintf(now + used, sizeof(now) - used, "active: %.24s",
                 ib->ActiveWindow && ib->ActiveWindow->Title ? (const char *)ib->ActiveWindow->Title
                 : ib->ActiveWindow                          ? "(untitled)"
                                                             : "-");
        UnlockIBase(lock);
        if (strcmp(now, last)) {
            printf("%lu.%lu s: %s\n", tick / 5, (tick % 5) * 2, now);
            fflush(stdout);
            strcpy(last, now);
        }
        Delay(10);
    }
    return 0;
}
