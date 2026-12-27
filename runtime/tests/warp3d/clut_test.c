/* SPDX-License-Identifier: GPL-2.0-only */
/* 68k: Warp3D on 8-bit (CLUT) bitmaps. First a screen of its own with
 * colours it sets: a clear and a triangle must come out in the pens of
 * the nearest colours, and new colours must be seen. Then a window on the
 * Workbench (8 bits unless the Workbench is set otherwise): a triangle in
 * the window, drawn with the colour of a pen it obtained, must have that
 * pen. Prints "clut_test: PASS" or the failed checks; with a number of
 * seconds as its argument it leaves the window open that long.
 * For bebbo's m68k-amigaos-gcc (libnix). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/libraries.h>
#include <graphics/modeid.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "../../amiga/warp3d/warp3d_calls.h"

struct Library *Warp3DBase;

#ifndef W3D_GetDestFmt
#define W3D_GetDestFmt() LP0(384, ULONG, W3D_GetDestFmt, , Warp3DBase)
#endif

static int failures, checks;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok)
        failures++;
    printf("clut_test: %s %s\n", ok ? "ok  " : "FAIL", what);
}

static void set(W3D_Vertex *v, float x, float y, float r, float g, float b)
{
    memset(v, 0, sizeof(*v));
    v->x = x, v->y = y, v->z = 0.5, v->w = 1.0f;
    v->color.r = r, v->color.g = g, v->color.b = b, v->color.a = 1.0f;
}

static W3D_Context *context_on(struct BitMap *bitmap)
{
    ULONG error = 0;
    struct TagItem tags[] = {{W3D_CC_BITMAP, (ULONG)bitmap}, {W3D_CC_YOFFSET, 0},
                             {W3D_CC_DRIVERTYPE, W3D_DRIVER_BEST}, {TAG_DONE, 0}};
    W3D_Context *c = W3D_CreateContext(&error, tags);
    char line[80];

    sprintf(line, "a context on an 8-bit bitmap (error %ld)", (long)error);
    check(line, c != 0 && error == W3D_SUCCESS);
    if (c)
        printf("clut_test: context %dx%d, format 0x%x (W3D_FMT_CLUT is 1), %d bytes per row\n", c->width,
               c->height, c->format, c->bprow);
    return c;
}

static void own_screen(void)
{
    /* pens 1, 2, 3: red, green, blue; all others grey */
    static ULONG colours[1 + 3 * 256 + 1];
    struct Screen *screen;
    W3D_Context *c;
    W3D_Triangle tri;
    ULONG mode = BestModeID(BIDTAG_NominalWidth, 640, BIDTAG_NominalHeight, 480, BIDTAG_Depth, 8, TAG_DONE);
    char line[80];

    colours[0] = 256 << 16;
    for (int i = 0; i < 256; ++i)
        colours[1 + 3 * i] = colours[2 + 3 * i] = colours[3 + 3 * i] = 0x80808080u;
    colours[1 + 3 * 1] = 0xffffffffu, colours[2 + 3 * 1] = colours[3 + 3 * 1] = 0;
    colours[2 + 3 * 2] = 0xffffffffu, colours[1 + 3 * 2] = colours[3 + 3 * 2] = 0;
    colours[3 + 3 * 3] = 0xffffffffu, colours[1 + 3 * 3] = colours[2 + 3 * 3] = 0;
    screen = OpenScreenTags(0, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 8, SA_Quiet, TRUE,
                            SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Colors32, (ULONG)colours, TAG_DONE);
    check("an 8-bit screen of its own", screen != 0);
    if (!screen)
        return;
    c = context_on(screen->RastPort.BitMap);
    if (c) {
        check("W3D_Query: triangles on CLUT", W3D_Query(c, W3D_Q_DRAW_TRIANGLE, 0) == W3D_FULLY_SUPPORTED);
        W3D_LockHardware(c);
        W3D_ClearDrawRegion(c, 0xff0000ffu);
        set(&tri.v1, 0, 0, 1, 0, 0);
        set(&tri.v2, 320, 0, 1, 0, 0);
        set(&tri.v3, 0, 240, 1, 0, 0);
        tri.tex = 0;
        check("a triangle", W3D_DrawTriangle(c, &tri) == W3D_SUCCESS);
        W3D_UnLockHardware(c);
        W3D_WaitIdle(c);
        sprintf(line, "red has pen 1 at (20, 20): %ld", (long)ReadPixel(&screen->RastPort, 20, 20));
        check(line, ReadPixel(&screen->RastPort, 20, 20) == 1);
        sprintf(line, "blue has pen 3 at (600, 450): %ld", (long)ReadPixel(&screen->RastPort, 600, 450));
        check(line, ReadPixel(&screen->RastPort, 600, 450) == 3);
        /* green moves to pen 7 */
        SetRGB32(&screen->ViewPort, 2, 0x80808080u, 0x80808080u, 0x80808080u);
        SetRGB32(&screen->ViewPort, 7, 0, 0xffffffffu, 0);
        W3D_LockHardware(c);
        set(&tri.v1, 0, 240, 0, 1, 0);
        set(&tri.v2, 320, 240, 0, 1, 0);
        set(&tri.v3, 0, 480, 0, 1, 0);
        W3D_DrawTriangle(c, &tri);
        W3D_UnLockHardware(c);
        W3D_WaitIdle(c);
        sprintf(line, "new colours: green has pen 7 now: %ld", (long)ReadPixel(&screen->RastPort, 20, 260));
        check(line, ReadPixel(&screen->RastPort, 20, 260) == 7);
        W3D_DestroyContext(c);
    }
    CloseScreen(screen);
}

static void workbench_window(int hold)
{
    struct Window *w = OpenWindowTags(0, WA_Left, 40, WA_Top, 40, WA_InnerWidth, 200, WA_InnerHeight, 150,
                                      WA_Title, (ULONG)"Warp3D on the Workbench", WA_DragBar, TRUE,
                                      WA_Activate, TRUE, TAG_DONE);
    struct ColorMap *map;
    LONG red, white;
    W3D_Context *c;
    W3D_Triangle tri;
    ULONG rgb[3];
    char line[96];

    check("a window on the Workbench", w != 0);
    if (!w)
        return;
    printf("clut_test: the Workbench has %d bits\n", GetBitMapAttr(w->RPort->BitMap, BMA_DEPTH));
    map = w->WScreen->ViewPort.ColorMap;
    red = ObtainBestPen(map, 0xffffffffu, 0, 0, OBP_Precision, PRECISION_EXACT, TAG_DONE);
    white = ObtainBestPen(map, 0xffffffffu, 0xffffffffu, 0xffffffffu, OBP_Precision, PRECISION_EXACT, TAG_DONE);
    c = context_on(w->RPort->BitMap);
    if (c && red >= 0 && white >= 0) {
        int x0 = w->LeftEdge + w->BorderLeft, y0 = w->TopEdge + w->BorderTop;
        ULONG want_red, want_white;

        /* what the screen really has in those pens */
        GetRGB32(map, (ULONG)red, 1, rgb);
        want_red = (ULONG)red;
        GetRGB32(map, (ULONG)white, 1, rgb);
        want_white = (ULONG)white;
        W3D_LockHardware(c);
        set(&tri.v1, x0, y0, 1, 1, 1);
        set(&tri.v2, x0 + 200, y0, 1, 1, 1);
        set(&tri.v3, x0, y0 + 150, 1, 1, 1);
        tri.tex = 0;
        W3D_DrawTriangle(c, &tri);
        set(&tri.v1, x0 + 200, y0, 1, 0, 0);
        set(&tri.v2, x0 + 200, y0 + 150, 1, 0, 0);
        set(&tri.v3, x0, y0 + 150, 1, 0, 0);
        W3D_DrawTriangle(c, &tri);
        W3D_UnLockHardware(c);
        W3D_WaitIdle(c);
        sprintf(line, "in the window: white at the top left has pen %ld (%ld)",
                (long)ReadPixel(w->RPort, w->BorderLeft + 10, w->BorderTop + 10), (long)want_white);
        check(line, ReadPixel(w->RPort, w->BorderLeft + 10, w->BorderTop + 10) == (LONG)want_white);
        sprintf(line, "and red at the bottom right pen %ld (%ld)",
                (long)ReadPixel(w->RPort, w->BorderLeft + 190, w->BorderTop + 140), (long)want_red);
        check(line, ReadPixel(w->RPort, w->BorderLeft + 190, w->BorderTop + 140) == (LONG)want_red);
        sprintf(line, "the title bar is not drawn over: pen %ld", (long)ReadPixel(w->RPort, 2, 2));
        check(line, ReadPixel(w->RPort, 2, 2) != (LONG)want_red && ReadPixel(w->RPort, 2, 2) != (LONG)want_white);
        if (hold)
            Delay(50 * hold);
    }
    if (c)
        W3D_DestroyContext(c);
    if (red >= 0)
        ReleasePen(map, (ULONG)red);
    if (white >= 0)
        ReleasePen(map, (ULONG)white);
    CloseWindow(w);
}

int main(int argc, char **argv)
{
    int hold = argc > 1 ? atoi(argv[1]) : 0;

    Warp3DBase = OpenLibrary("Warp3D.library", 3);
    check("Warp3D.library 3 opens", Warp3DBase != 0);
    if (!Warp3DBase)
        goto end;
    check("W3D_GetDestFmt has W3D_FMT_CLUT", (W3D_GetDestFmt() & W3D_FMT_CLUT) != 0);
    own_screen();
    workbench_window(hold);
end:
    if (Warp3DBase)
        CloseLibrary(Warp3DBase);
    printf("clut_test: %s (%d of %d checks failed)\n", failures ? "FAIL" : "PASS", failures, checks);
    return failures ? 10 : 0;
}
