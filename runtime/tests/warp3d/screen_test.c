/* SPDX-License-Identifier: GPL-2.0-only */
/* screen_test DEPTH [SECONDS]: opens a 640x480 screen of DEPTH bits (8, 15,
 * 16, 24 or 32) with an active borderless window on it, as a game would,
 * and says once a second which screen Intuition has in front, and the
 * screen's pixel format. Several programs' screens ended up behind the
 * Workbench under Amithlon (Wipeout 2097, ImuBox, Bounce; 2026-12-27).
 */
#include <stdio.h>
#include <stdlib.h>
#include <exec/types.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <inline/macros.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

struct Library *CyberGfxBase;

#define CYBRMATTR_PIXFMT 0x80000004
#define CYBRMATTR_DEPTH 0x80000007
#define GetCyberMapAttr(b, a) LP2(96, ULONG, GetCyberMapAttr, struct BitMap *, b, a0, ULONG, a, d0, , CyberGfxBase)
#define GetCyberIDAttr(a, i) LP2(102, ULONG, GetCyberIDAttr, ULONG, a, d0, ULONG, i, d1, , CyberGfxBase)
#define CYBRIDATTR_PIXFMT 0x80000001
#define CYBRIDATTR_WIDTH 0x80000002
#define CYBRIDATTR_HEIGHT 0x80000003
#define PIXFMT_RGB15 1
#define PIXFMT_RGB15PC 3
#define PIXFMT_RGB16 5

/* BestModeID prefers 16 bits to 15 and the PC formats: a mode of 640x480
 * in the given pixel format, found in the display database. */
static ULONG mode_of(ULONG pixfmt)
{
    for (ULONG id = NextDisplayInfo(INVALID_ID); id != INVALID_ID; id = NextDisplayInfo(id))
        if (GetCyberIDAttr(CYBRIDATTR_PIXFMT, id) == pixfmt && GetCyberIDAttr(CYBRIDATTR_WIDTH, id) == 640 &&
            GetCyberIDAttr(CYBRIDATTR_HEIGHT, id) == 480)
            return id;
    return INVALID_ID;
}

static const char *front(void)
{
    struct Screen *s = ((struct IntuitionBase *)IntuitionBase)->FirstScreen;

    return s ? (s->Title ? (const char *)s->Title : "(no title)") : "(none)";
}

int main(int argc, char **argv)
{
    /* DEPTH may be 15be or 16be: the big-endian formats */
    ULONG depth = argc > 1 ? strtoul(argv[1], 0, 10) : 16, seconds = argc > 2 ? strtoul(argv[2], 0, 10) : 10;
    int big = argc > 1 && argv[1][2] == 'b';
    ULONG id;
    struct Screen *screen;
    struct Window *window;

    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    printf("screen_test: depth %u; in front before: %s\n", depth, front());
    id = big && CyberGfxBase              ? mode_of(depth == 15 ? PIXFMT_RGB15 : PIXFMT_RGB16)
         : depth == 15 && CyberGfxBase ? mode_of(PIXFMT_RGB15PC)
                                     : BestModeID(BIDTAG_NominalWidth, 640, BIDTAG_NominalHeight, 480, BIDTAG_Depth,
                                                  depth, TAG_DONE);
    printf("BestModeID: 0x%08x\n", id);
    if (id == INVALID_ID)
        return 20;
    screen = OpenScreenTags(0, SA_DisplayID, id, SA_Width, 640, SA_Height, 480, SA_Depth, depth,
                            SA_Title, (ULONG)"screen_test", SA_ShowTitle, FALSE, SA_Quiet, TRUE, TAG_DONE);
    if (!screen) {
        printf("OpenScreen failed\n");
        return 20;
    }
    if (CyberGfxBase)
        printf("pixel format %u, depth %u\n", GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_PIXFMT),
               GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_DEPTH));
    window = OpenWindowTags(0, WA_CustomScreen, (ULONG)screen, WA_Width, 640, WA_Height, 480,
                            WA_Borderless, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE, TAG_DONE);
    printf("window %s\n", window ? "open" : "not open");
    /* four bands, red, green, blue and white, from the top: for checking
     * the colours on a screenshot */
    SetRGB32(&screen->ViewPort, 1, 0xffffffff, 0, 0);
    SetRGB32(&screen->ViewPort, 2, 0, 0xffffffff, 0);
    SetRGB32(&screen->ViewPort, 3, 0, 0, 0xffffffff);
    SetRGB32(&screen->ViewPort, 4, 0xffffffff, 0xffffffff, 0xffffffff);
    for (ULONG i = 0; i < 4 && window; ++i) {
        SetAPen(window->RPort, i + 1);
        RectFill(window->RPort, 0, i * 120, 639, i * 120 + 119);
    }
    if (window && CyberGfxBase) {   /* as many red squares in the white band as the pixel format's number */
        ULONG format = GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_PIXFMT);

        SetAPen(window->RPort, 1);
        for (ULONG i = 0; i < format; ++i)
            RectFill(window->RPort, 20 + i * 40, 400, 49 + i * 40, 440);
    }
    if (window) {       /* text, white on red, in the blue band: a template blit */
        SetAPen(window->RPort, 4);
        SetBPen(window->RPort, 1);
        SetDrMd(window->RPort, JAM2);
        Move(window->RPort, 20, 300);
        Text(window->RPort, "screen_test: white on red", 25);
    }
    for (ULONG t = 0; t < seconds; ++t) {
        printf("%u s: in front: %s\n", t, front());
        Delay(50);
    }
    if (window)
        CloseWindow(window);
    CloseScreen(screen);
    printf("closed; in front: %s\n", front());
    if (CyberGfxBase)
        CloseLibrary(CyberGfxBase);
    return 0;
}
