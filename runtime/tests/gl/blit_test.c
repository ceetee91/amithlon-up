/* SPDX-License-Identifier: MIT */
/* blit_test [frames] [b]: does the screen show every frame written into a
 * window, all of it? No GL: frames of one pen each are written into a
 * window on the Workbench as the GL libraries present their pictures on a
 * colour-mapped screen (WriteChunkyPixels), or with "b" from a bitmap of
 * the screen's kind (BltBitMapRastPort), as fast as they can go; the last
 * frame is white, and stays for a screenshot, which should then show no
 * other colour in the window. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#define W 600
#define H 400

int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 100, bitmap = argc > 2 && argv[2][0] == 'b';
    struct Window *w;
    UBYTE *chunky;
    struct BitMap *bm = 0;
    struct RastPort brp;
    LONG pens[3];

    w = OpenWindowTags(0, WA_InnerWidth, W, WA_InnerHeight, H, WA_Title, (ULONG) "blit_test", WA_DragBar, TRUE,
                       WA_Activate, TRUE, TAG_DONE);
    chunky = AllocVec(W * H, MEMF_ANY);
    if (!w || !chunky) {
        printf("blit_test: no window\n");
        return 10;
    }
    pens[0] = ObtainBestPen(w->WScreen->ViewPort.ColorMap, 0xffffffff, 0, 0, TAG_DONE);       /* red */
    pens[1] = ObtainBestPen(w->WScreen->ViewPort.ColorMap, 0, 0, 0xffffffff, TAG_DONE);       /* blue */
    pens[2] = ObtainBestPen(w->WScreen->ViewPort.ColorMap, 0xffffffff, 0xffffffff, 0xffffffff, TAG_DONE);
    if (bitmap) {
        bm = AllocBitMap(W, H, GetBitMapAttr(w->RPort->BitMap, BMA_DEPTH), BMF_MINPLANES | BMF_DISPLAYABLE,
                         w->RPort->BitMap);
        InitRastPort(&brp);
        brp.BitMap = bm;
    }
    printf("blit_test: %d frames by %s, pens %ld %ld %ld\n", frames, bitmap ? "BltBitMapRastPort" : "WriteChunkyPixels",
           (long)pens[0], (long)pens[1], (long)pens[2]);
    for (int f = 0; f <= frames; ++f) {
        UBYTE pen = (UBYTE)pens[f == frames ? 2 : f & 1];

        if (bm) {
            SetRast(&brp, pen);
            BltBitMapRastPort(bm, 0, 0, w->RPort, w->BorderLeft, w->BorderTop, W, H, 0xc0);
        } else {
            memset(chunky, pen, W * H);
            WriteChunkyPixels(w->RPort, w->BorderLeft, w->BorderTop, w->BorderLeft + W - 1, w->BorderTop + H - 1,
                              chunky, W);
        }
    }
    if (argc > 2 && argv[2][0] == 'a') {
        /* does WriteChunkyPixels read its source after it returns? Stripes
         * drawn, then the source overwritten at once with red: any red on
         * the screen says so */
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                chunky[y * W + x] = (UBYTE)pens[(x / 40) & 1 ? 2 : 1];
        WriteChunkyPixels(w->RPort, w->BorderLeft, w->BorderTop, w->BorderLeft + W - 1, w->BorderTop + H - 1,
                          chunky, W);
        memset(chunky, (int)pens[0], W * H);
        printf("blit_test: blue and white stripes; red would be a late read\n");
    }
    WaitBlit();
    printf("blit_test: done; white from now on\n");
    Delay(50 * 600);
    if (bm)
        FreeBitMap(bm);
    for (int i = 0; i < 3; ++i)
        ReleasePen(w->WScreen->ViewPort.ColorMap, pens[i]);
    CloseWindow(w);
    FreeVec(chunky);
    return 0;
}
