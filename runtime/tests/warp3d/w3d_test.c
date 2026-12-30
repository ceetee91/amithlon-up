/* SPDX-License-Identifier: GPL-2.0-only */
/* 68k: Warp3D as a program uses it, on our Warp3D.library. Opens a 16-bit
 * screen, draws through Warp3D (clear, a triangle, shading, the Z buffer,
 * a texture), and checks the pixels in the screen's bitmap. Prints
 * "w3d_test: PASS" or the failed checks; with a number of seconds as its
 * argument it leaves the picture on the screen that long (screenshots).
 * For bebbo's m68k-amigaos-gcc (libnix). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/libraries.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include "../../amiga/warp3d/warp3d_calls.h"

struct Library *Warp3DBase, *P96Base;

#define p96GetBitMapAttr(b, a) LP2(42, ULONG, p96GetBitMapAttr, struct BitMap *, b, a0, ULONG, a, d0, , P96Base)

static int failures, checks;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok)
        failures++;
    printf("w3d_test: %s %s\n", ok ? "ok  " : "FAIL", what);
}

/* A pixel of the context's bitmap as 0xRRGGBB. */
static ULONG pixel(W3D_Context *c, int x, int y)
{
    const UBYTE *p = (const UBYTE *)c->drawmem + y * c->bprow;
    ULONG v;

    switch (c->format) {
    case W3D_FMT_R5G6B5PC:
        p += 2 * x, v = p[0] | p[1] << 8;
        return ((v >> 11) << 19) | (((v >> 5) & 63) << 10) | ((v & 31) << 3);
    case W3D_FMT_R5G6B5:
        p += 2 * x, v = p[0] << 8 | p[1];
        return ((v >> 11) << 19) | (((v >> 5) & 63) << 10) | ((v & 31) << 3);
    case W3D_FMT_R5G5B5PC:
        p += 2 * x, v = p[0] | p[1] << 8;
        return (((v >> 10) & 31) << 19) | (((v >> 5) & 31) << 11) | ((v & 31) << 3);
    case W3D_FMT_B8G8R8A8:
        p += 4 * x;
        return (ULONG)p[2] << 16 | p[1] << 8 | p[0];
    case W3D_FMT_A8R8G8B8:
        p += 4 * x;
        return (ULONG)p[1] << 16 | p[2] << 8 | p[3];
    default:
        return 0xdeadbe;
    }
}

static int near(ULONG rgb, ULONG want)
{
    for (int shift = 0; shift < 24; shift += 8) {
        int a = (int)(rgb >> shift & 255), b = (int)(want >> shift & 255);

        if (a - b > 24 || b - a > 24)
            return 0;
    }
    return 1;
}

static void set(W3D_Vertex *v, float x, float y, double z, float u, float t, float r, float g, float b)
{
    v->x = x, v->y = y, v->z = z, v->w = 1.0f, v->u = u, v->v = t;
    v->color.r = r, v->color.g = g, v->color.b = b, v->color.a = 1.0f;
}

int main(int argc, char **argv)
{
    int hold = argc > 1 ? atoi(argv[1]) : 0;
    struct Screen *screen = 0;
    W3D_Context *c = 0;
    ULONG error = 0, mode;
    W3D_Triangle tri;
    char line[96];

    Warp3DBase = OpenLibrary("Warp3D.library", 3);
    check("Warp3D.library 3 opens", Warp3DBase != 0);
    if (!Warp3DBase)
        goto end;
    printf("w3d_test: %s", (char *)Warp3DBase->lib_IdString);
    check("a 3D driver is there", W3D_CheckDriver() == W3D_DRIVER_3DHW);
    printf("w3d_test: driver \"%s\"\n", W3D_GetDrivers()[0]->name);
    {
        struct TagItem best[] = {{W3D_BMI_WIDTH, 640}, {W3D_BMI_HEIGHT, 480}, {W3D_BMI_DEPTH, 16}, {TAG_DONE, 0}};

        mode = W3D_BestModeID(best);
    }
    printf("w3d_test: mode 0x%08x\n", mode);
    check("W3D_BestModeID finds a mode", mode != INVALID_ID);
    screen = OpenScreenTags(0, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 16, SA_Quiet, TRUE,
                            SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, TAG_DONE);
    check("a 16-bit screen opens", screen != 0);
    if (!screen)
        goto end;
    P96Base = OpenLibrary("Picasso96API.library", 2);
    if (P96Base) {
        struct BitMap *bm = screen->RastPort.BitMap;

        printf("w3d_test: P96 bitmap %ux%u, %u bits, %u bytes per row, RGB format %u, P96 %u, at 0x%08x\n",
               p96GetBitMapAttr(bm, 0), p96GetBitMapAttr(bm, 1), p96GetBitMapAttr(bm, 6), p96GetBitMapAttr(bm, 4),
               p96GetBitMapAttr(bm, 7), p96GetBitMapAttr(bm, 8), p96GetBitMapAttr(bm, 3));
        check("Picasso96's attributes: 640 wide, a P96 bitmap",
              p96GetBitMapAttr(bm, 0) >= 640 && p96GetBitMapAttr(bm, 8) != 0);
    }
    {
        struct TagItem tags[] = {{W3D_CC_BITMAP, (ULONG)screen->RastPort.BitMap}, {W3D_CC_YOFFSET, 0},
                                 {W3D_CC_DRIVERTYPE, W3D_DRIVER_BEST}, {TAG_DONE, 0}};

        c = W3D_CreateContext(&error, tags);
    }
    sprintf(line, "a context (error %ld)", (long)error);
    check(line, c != 0 && error == W3D_SUCCESS);
    if (!c)
        goto end;
    printf("w3d_test: context %dx%d, format 0x%x, %d bytes per row, memory 0x%08x\n", c->width, c->height,
           c->format, c->bprow, (unsigned int)c->drawmem);
    check("W3D_Query: triangles", W3D_Query(c, W3D_Q_DRAW_TRIANGLE, 0) == W3D_FULLY_SUPPORTED);
    check("Gouraud on at first", W3D_GetState(c, W3D_GOURAUD) == W3D_ENABLED);

    /* blue, and a red triangle at the top left */
    check("lock", W3D_LockHardware(c) == W3D_SUCCESS);
    W3D_ClearDrawRegion(c, 0xff0000ffu);
    memset(&tri, 0, sizeof(tri));
    set(&tri.v1, 0, 0, 0.5, 0, 0, 1, 0, 0);
    set(&tri.v2, 320, 0, 0.5, 0, 0, 1, 0, 0);
    set(&tri.v3, 0, 240, 0.5, 0, 0, 1, 0, 0);
    check("a triangle", W3D_DrawTriangle(c, &tri) == W3D_SUCCESS);
    W3D_UnLockHardware(c);
    sprintf(line, "red at (20, 20): %06x", pixel(c, 20, 20));
    check(line, near(pixel(c, 20, 20), 0xff0000));
    sprintf(line, "blue at (600, 450): %06x", pixel(c, 600, 450));
    check(line, near(pixel(c, 600, 450), 0x0000ff));

    /* shading: red, green and blue corners, at the top right */
    W3D_LockHardware(c);
    set(&tri.v1, 320, 0, 0.5, 0, 0, 1, 0, 0);
    set(&tri.v2, 640, 0, 0.5, 0, 0, 0, 1, 0);
    set(&tri.v3, 640, 240, 0.5, 0, 0, 0, 0, 1);
    W3D_DrawTriangle(c, &tri);
    W3D_UnLockHardware(c);
    sprintf(line, "shaded near the green corner: %06x", pixel(c, 630, 3));
    check(line, (pixel(c, 630, 3) >> 8 & 255) > 200);

    /* the Z buffer: green at 0.3 stays in front of red at 0.6 drawn later */
    {
        W3D_Double far = 1.0, z = 0;

        check("Z buffer", W3D_AllocZBuffer(c) == W3D_SUCCESS);
        W3D_LockHardware(c);
        W3D_ClearZBuffer(c, &far);
        W3D_SetState(c, W3D_ZBUFFER, W3D_ENABLE);
        W3D_SetState(c, W3D_ZBUFFERUPDATE, W3D_ENABLE);
        W3D_SetZCompareMode(c, W3D_Z_LESS);
        set(&tri.v1, 0, 240, 0.3, 0, 0, 0, 1, 0);
        set(&tri.v2, 320, 240, 0.3, 0, 0, 0, 1, 0);
        set(&tri.v3, 0, 480, 0.3, 0, 0, 0, 1, 0);
        W3D_DrawTriangle(c, &tri);
        set(&tri.v1, 0, 240, 0.6, 0, 0, 1, 0, 0);
        set(&tri.v2, 320, 240, 0.6, 0, 0, 1, 0, 0);
        set(&tri.v3, 0, 480, 0.6, 0, 0, 1, 0, 0);
        W3D_DrawTriangle(c, &tri);
        W3D_UnLockHardware(c);
        sprintf(line, "Z: the nearer one at (20, 260): %06x", pixel(c, 20, 260));
        check(line, near(pixel(c, 20, 260), 0x00ff00));
        check("W3D_ReadZPixel", W3D_ReadZPixel(c, 20, 260, &z) == W3D_SUCCESS);
        sprintf(line, "Z there is 0.3: %ld/1000", (long)(z * 1000 + 0.5));
        check(line, z > 0.29 && z < 0.31);
        W3D_SetState(c, W3D_ZBUFFER, W3D_DISABLE);
    }

    /* a 2x2 texture on the bottom right quarter */
    {
        static ULONG texels[4] = {0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffff00u};
        struct TagItem tags[] = {{W3D_ATO_IMAGE, (ULONG)texels}, {W3D_ATO_FORMAT, W3D_A8R8G8B8},
                                 {W3D_ATO_WIDTH, 2}, {W3D_ATO_HEIGHT, 2}, {TAG_DONE, 0}};
        W3D_Texture *t = W3D_AllocTexObj(c, &error, tags);

        sprintf(line, "a texture (error %ld)", (long)error);
        check(line, t != 0);
        if (t) {
            W3D_SetFilter(c, t, W3D_NEAREST, W3D_NEAREST);
            W3D_SetTexEnv(c, t, W3D_REPLACE, 0);
            check("W3D_SetTexEnv refuses W3D_BLEND, as Warp3D 4.2a's drivers do",
                  W3D_SetTexEnv(c, t, W3D_BLEND, 0) == (ULONG)W3D_UNSUPPORTEDTEXENV);
            W3D_SetState(c, W3D_TEXMAPPING, W3D_ENABLE);
            W3D_LockHardware(c);
            tri.tex = t;
            set(&tri.v1, 320, 240, 0.5, 0, 0, 1, 1, 1);
            set(&tri.v2, 640, 240, 0.5, 2, 0, 1, 1, 1);
            set(&tri.v3, 320, 480, 0.5, 0, 2, 1, 1, 1);
            W3D_DrawTriangle(c, &tri);
            set(&tri.v1, 640, 240, 0.5, 2, 0, 1, 1, 1);
            set(&tri.v2, 640, 480, 0.5, 2, 2, 1, 1, 1);
            set(&tri.v3, 320, 480, 0.5, 0, 2, 1, 1, 1);
            W3D_DrawTriangle(c, &tri);
            W3D_UnLockHardware(c);
            sprintf(line, "texels: %06x %06x %06x %06x", pixel(c, 400, 300), pixel(c, 560, 300),
                    pixel(c, 400, 420), pixel(c, 560, 420));
            check(line, near(pixel(c, 400, 300), 0xff0000) && near(pixel(c, 560, 300), 0x00ff00) &&
                            near(pixel(c, 400, 420), 0x0000ff) && near(pixel(c, 560, 420), 0xffff00));
            W3D_SetState(c, W3D_TEXMAPPING, W3D_DISABLE);
            W3D_FreeTexObj(c, t);
        }
    }
    /* V4: vertex arrays on the bottom left quarter: magenta, then a yellow
     * triangle by elements that is culled until the front faces are clockwise */
    if (Warp3DBase->lib_Version >= 4) {
        static float pos[4][3] = {{0, 240, 0.5f}, {320, 240, 0.5f}, {0, 480, 0.5f}, {320, 480, 0.5f}};
        static UBYTE colors[4][4] = {{255, 0, 255, 255}, {255, 0, 255, 255}, {255, 0, 255, 255}, {255, 0, 255, 255}};
        static float yellow[4][4] = {{1, 1, 0, 1}, {1, 1, 0, 1}, {1, 1, 0, 1}, {1, 1, 0, 1}};
        static UWORD elements[3] = {0, 1, 2};

        check("V4: W3D_Query: culling", W3D_Query(c, W3D_Q_CULLFACE, 0) == W3D_FULLY_SUPPORTED);
        check("V4: W3D_VertexPointer", W3D_VertexPointer(c, pos, 12, W3D_VERTEX_F_F_F, 0) == W3D_SUCCESS);
        check("V4: W3D_ColorPointer",
              W3D_ColorPointer(c, colors, 4, W3D_COLOR_UBYTE, W3D_CMODE_RGBA, 0) == W3D_SUCCESS);
        W3D_LockHardware(c);
        check("V4: W3D_DrawArray", W3D_DrawArray(c, W3D_PRIMITIVE_TRISTRIP, 0, 4) == W3D_SUCCESS);
        W3D_UnLockHardware(c);
        sprintf(line, "V4: magenta at (20, 300) and (300, 460): %06x %06x", pixel(c, 20, 300), pixel(c, 300, 460));
        check(line, near(pixel(c, 20, 300), 0xff00ff) && near(pixel(c, 300, 460), 0xff00ff));
        W3D_ColorPointer(c, yellow, 16, W3D_COLOR_FLOAT, W3D_CMODE_RGBA, 0);
        W3D_SetFrontFace(c, W3D_CCW);       /* a new context has W3D_CW, as in 4.2a */
        W3D_SetState(c, W3D_CULLFACE, W3D_ENABLE);
        W3D_LockHardware(c);
        W3D_DrawElements(c, W3D_PRIMITIVE_TRIANGLES, W3D_INDEX_UWORD, 3, elements);
        W3D_UnLockHardware(c);
        sprintf(line, "V4: clockwise culled while the front is counter-clockwise: %06x", pixel(c, 20, 260));
        check(line, near(pixel(c, 20, 260), 0xff00ff));
        W3D_SetFrontFace(c, W3D_CW);
        check("V4: front face in the context", c->FrontFaceOrder == W3D_CW);
        W3D_LockHardware(c);
        check("V4: W3D_DrawElements",
              W3D_DrawElements(c, W3D_PRIMITIVE_TRIANGLES, W3D_INDEX_UWORD, 3, elements) == W3D_SUCCESS);
        W3D_UnLockHardware(c);
        sprintf(line, "V4: now drawn, yellow: %06x", pixel(c, 20, 260));
        check(line, near(pixel(c, 20, 260), 0xffff00));
        W3D_SetState(c, W3D_CULLFACE, W3D_DISABLE);
    }
    if (hold)
        Delay(hold * 50);
end:
    if (c)
        W3D_DestroyContext(c);
    if (screen)
        CloseScreen(screen);
    if (P96Base)
        CloseLibrary(P96Base);
    if (Warp3DBase)
        CloseLibrary(Warp3DBase);
    printf("w3d_test: %d of %d checks failed\n", failures, checks);
    if (!failures)
        printf("w3d_test: PASS\n");
    return failures ? 10 : 0;
}
