/* SPDX-License-Identifier: MIT */
/* agl.library in Amithlon: contexts on a window of the Workbench (pens, on
 * a colour-mapped Workbench) and on a window of a 16-bit screen (a
 * Picasso96 bitmap), answers read back, and an animated, textured scene
 * shown on each for a while, for screenshots. Prints "agl_test: N of M
 * checks passed".
 *
 *     agl_test [seconds of each scene, default 40]
 */
#include <exec/types.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *aglBase;
static int checks, failures;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok)
        failures++;
    printf("agl_test: %s %s\n", ok ? "ok  " : "FAIL", what);
}

/* ---- any entry, by LVO, with the registers agl.lvo gives it ---- */

struct regs {
    ULONG d[8];         /* 0 */
    ULONG a[2];         /* 32 */
    double fp[6];       /* 40 */
};

static ULONG call(int lvo, struct regs *r)
{
    register struct regs *a2 __asm("a2") = r;
    register ULONG a3 __asm("a3") = (ULONG)aglBase - (ULONG)lvo;
    register struct Library *a6 __asm("a6") = aglBase;
    register ULONG d0 __asm("d0");

    __asm volatile("fmove.d 40(%%a2),%%fp0\n\t"
                   "fmove.d 48(%%a2),%%fp1\n\t"
                   "fmove.d 56(%%a2),%%fp2\n\t"
                   "fmove.d 64(%%a2),%%fp3\n\t"
                   "fmove.d 72(%%a2),%%fp4\n\t"
                   "fmove.d 80(%%a2),%%fp5\n\t"
                   "movem.l (%%a2),%%d0-%%d7/%%a0-%%a1\n\t"
                   "jsr (%%a3)"
                   : "=r"(d0)
                   : "r"(a2), "r"(a3), "r"(a6)
                   : "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a0", "a1", "fp0", "fp1", "fp2", "fp3", "fp4",
                     "fp5", "cc", "memory");
    return d0;
}

/* regs: as in agl.lvo, e.g. "d0/a0" or "fp0/fp1"; integers and pointers
 * as ULONG, fp registers as double */
static ULONG gl(int lvo, const char *regs, ...)
{
    struct regs r;
    va_list list;
    const char *p = regs;

    memset(&r, 0, sizeof(r));
    va_start(list, regs);
    while (*p && *p != '-') {
        if (p[0] == 'f')
            r.fp[p[2] - '0'] = va_arg(list, double), p += 3;
        else if (p[0] == 'a')
            r.a[p[1] - '0'] = va_arg(list, ULONG), p += 2;
        else
            r.d[p[1] - '0'] = va_arg(list, ULONG), p += 2;
        if (*p == '/')
            p++;
    }
    va_end(list);
    return call(lvo, &r);
}

#define AmigaMesaCreateContext(t) ((void *)gl(36, "a0", (ULONG)(t)))
#define AmigaMesaDestroyContext(c) gl(42, "a0", (ULONG)(c))
#define AmigaMesaMakeCurrent(c, b) gl(60, "a0/a1", (ULONG)(c), (ULONG)(b))
#define AmigaMesaSwapBuffers(c) gl(66, "a0", (ULONG)(c))
#define glClearColor(r, g, b, a) gl(186, "fp0/fp1/fp2/fp3", (double)(r), (double)(g), (double)(b), (double)(a))
#define glClear(m) gl(192, "d0", (ULONG)(m))
#define glEnable(c) gl(324, "d0", (ULONG)(c))
#define glDisable(c) gl(330, "d0", (ULONG)(c))
#define glGetError() gl(408, "-")
#define glGetString(n) ((const char *)gl(414, "d0", (ULONG)(n)))
#define glMatrixMode(m) gl(474, "d0", (ULONG)(m))
#define glOrtho(l, r, b, t, n, f) \
    gl(480, "fp0/fp1/fp2/fp3/fp4/fp5", (double)(l), (double)(r), (double)(b), (double)(t), (double)(n), (double)(f))
#define glLoadIdentity() gl(510, "-")
#define glRotatef(a, x, y, z) gl(546, "fp0/fp1/fp2/fp3", (double)(a), (double)(x), (double)(y), (double)(z))
#define glBegin(m) gl(624, "d0", (ULONG)(m))
#define glEnd() gl(630, "-")
#define glVertex2f(x, y) gl(642, "fp0/fp1", (double)(x), (double)(y))
#define glColor3f(r, g, b) gl(912, "fp0/fp1/fp2", (double)(r), (double)(g), (double)(b))
#define glTexCoord2f(s, t) gl(1122, "fp0/fp1", (double)(s), (double)(t))
#define glReadPixels(x, y, w, h, f, t, p)                                                                     \
    gl(1722, "d0/d1/d2/d3/d4/d5/a0", (ULONG)(x), (ULONG)(y), (ULONG)(w), (ULONG)(h), (ULONG)(f), (ULONG)(t), \
       (ULONG)(p))
#define glTexParameteri(t, n, v) gl(1860, "d0/d1/d2", (ULONG)(t), (ULONG)(n), (ULONG)(v))
#define glTexImage2D(t, l, i, w, h, b, f, ty, p)                                                                   \
    gl(1908, "d0/d1/d2/d3/d4/d5/d6/d7/a0", (ULONG)(t), (ULONG)(l), (ULONG)(i), (ULONG)(w), (ULONG)(h), (ULONG)(b), \
       (ULONG)(f), (ULONG)(ty), (ULONG)(p))
#define glGenTextures(n, p) gl(1920, "d0/a0", (ULONG)(n), (ULONG)(p))
#define glBindTexture(t, n) gl(1932, "d0/d1", (ULONG)(t), (ULONG)(n))

#define GL_TRIANGLES 4
#define GL_QUADS 7
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_TEXTURE_2D 0x0DE1
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_NEAREST 0x2600
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_PROJECTION 0x1701
#define GL_MODELVIEW 0x1700
#define GL_RENDERER 0x1F01

#define AMA_Dummy (TAG_USER + 32)
#define AMA_Window (AMA_Dummy + 0x0007)
#define AMA_DoubleBuf (AMA_Dummy + 0x0030)
#define AMA_RGBMode (AMA_Dummy + 0x0031)

/* 64x64 RGB: 8x8 squares of red and yellow */
static UBYTE texels[64 * 64 * 3];

static void scene(double angle)
{
    glClearColor(0.1, 0.2, 0.4, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-1.0, 1.0, -1.0, 1.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    /* the texture, on the left half */
    glEnable(GL_TEXTURE_2D);
    glColor3f(1.0, 1.0, 1.0);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0, 0.0);
    glVertex2f(-0.9, -0.8);
    glTexCoord2f(1.0, 0.0);
    glVertex2f(-0.1, -0.8);
    glTexCoord2f(1.0, 1.0);
    glVertex2f(-0.1, 0.8);
    glTexCoord2f(0.0, 1.0);
    glVertex2f(-0.9, 0.8);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    /* a shaded triangle turning on the right half */
    glRotatef(angle, 0.0, 0.0, 1.0);
    glBegin(GL_TRIANGLES);
    glColor3f(1.0, 0.0, 0.0);
    glVertex2f(0.15, -0.5);
    glColor3f(0.0, 1.0, 0.0);
    glVertex2f(0.85, -0.5);
    glColor3f(0.0, 0.0, 1.0);
    glVertex2f(0.5, 0.6);
    glEnd();
}

static int hold;    /* seconds the big window's still frame stays */

/* One window: a context, checks, and the scene for some seconds */
static void run(const char *where, struct Window *w, int seconds)
{
    struct TagItem tags[4];
    void *c;
    UBYTE px[8];
    ULONG name = 0, frames = 0;
    struct DateStamp start, now;
    char what[120];

    tags[0].ti_Tag = AMA_Window, tags[0].ti_Data = (ULONG)w;
    tags[1].ti_Tag = AMA_DoubleBuf, tags[1].ti_Data = TRUE;
    tags[2].ti_Tag = AMA_RGBMode, tags[2].ti_Data = TRUE;
    tags[3].ti_Tag = TAG_DONE;
    c = AmigaMesaCreateContext(tags);
    sprintf(what, "%s: AmigaMesaCreateContext", where);
    check(what, c != 0);
    if (!c) {
        printf("agl_test: agl.library says why: %u; the screen has depth %u\n", (unsigned)((ULONG *)aglBase)[11],
               (unsigned)w->WScreen->RastPort.BitMap->Depth);
        return;
    }
    AmigaMesaMakeCurrent(c, ((void **)c)[2]);
    glGenTextures(1, (ULONG)&name);
    glBindTexture(GL_TEXTURE_2D, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 64, 64, 0, GL_RGB, GL_UNSIGNED_BYTE, texels);
    scene(0.0);
    if (w->Width - w->BorderLeft - w->BorderRight != 300)
        goto animate;
    /* the drawing area is 300x200: the texture covers x 15..135, y 20..180 from the bottom, 2.5 rows a texel */
    glReadPixels(20, 25, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    sprintf(what, "%s: texel at the texture's bottom left is red: %d %d %d", where, px[0], px[1], px[2]);
    check(what, px[0] > 240 && px[1] < 16 && px[2] < 16);
    glReadPixels(20, 25 + 20, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    sprintf(what, "%s: a square up it is yellow: %d %d %d", where, px[0], px[1], px[2]);
    check(what, px[0] > 240 && px[1] > 240 && px[2] < 16);
    glReadPixels(290, 190, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    sprintf(what, "%s: the clear colour in the corner: %d %d %d", where, px[0], px[1], px[2]);
    check(what, px[0] >= 24 && px[0] <= 28 && px[1] >= 49 && px[1] <= 53 && px[2] >= 100 && px[2] <= 104);
    sprintf(what, "%s: glGetError", where);
    check(what, glGetError() == 0);
animate:
    DateStamp(&start);
    do {
        scene(frames * 10.0);
        AmigaMesaSwapBuffers(c);
        frames++;
        DateStamp(&now);
    } while ((now.ds_Days - start.ds_Days) * 86400 + (now.ds_Minute - start.ds_Minute) * 60 +
                 (now.ds_Tick - start.ds_Tick) / TICKS_PER_SECOND < seconds);
    printf("agl_test: %s: %lu frames in %d seconds\n", where, (unsigned long)frames, seconds);
    /* after the animation a still frame, white on the left, black on the
     * right, read back from the window: every row must be all of it */
    {
        LONG width = w->Width - w->BorderLeft - w->BorderRight, height = w->Height - w->BorderTop - w->BorderBottom;
        LONG bad_rows = 0, first_bad = -1;
        ULONG white, black;

        glClearColor(0.0, 0.0, 0.0, 1.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(-1.0, 1.0, -1.0, 1.0, -1.0, 1.0);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glColor3f(1.0, 1.0, 1.0);
        glBegin(GL_QUADS);
        glVertex2f(-1.0, -1.0);
        glVertex2f(0.0, -1.0);
        glVertex2f(0.0, 1.0);
        glVertex2f(-1.0, 1.0);
        glEnd();
        AmigaMesaSwapBuffers(c);
        white = (ULONG)ReadPixel(w->RPort, w->BorderLeft + 2, w->BorderTop + 2);
        black = (ULONG)ReadPixel(w->RPort, w->BorderLeft + width - 3, w->BorderTop + 2);
        for (LONG y = 0; y < height; ++y)
            for (LONG x = 0; x < width; x += 7) {
                ULONG pen = (ULONG)ReadPixel(w->RPort, w->BorderLeft + x, w->BorderTop + y);

                if ((x < width / 2 - 4 && pen != white) || (x > width / 2 + 4 && pen != black)) {
                    if (first_bad < 0)
                        first_bad = y;
                    bad_rows++;
                    break;
                }
            }
        sprintf(what, "%s: the still frame in the window (%ldx%ld, pens %lu %lu): %ld wrong rows, the first %ld",
                where, (long)width, (long)height, (unsigned long)white, (unsigned long)black, (long)bad_rows,
                (long)first_bad);
        check(what, bad_rows == 0 && white != black);
        if (hold && w->Width >= 600) {
            printf("agl_test: holding the still frame for %d seconds\n", hold);
            Delay(hold * 50);
        }
    }
    AmigaMesaDestroyContext(c);
}

int main(int argc, char **argv)
{
    int seconds = argc > 1 ? atoi(argv[1]) : 40;

    hold = argc > 2 ? atoi(argv[2]) : 0;
    struct Window *w;
    struct Screen *s;
    ULONG mode;
    const char *r;

    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            UBYTE *t = texels + (y * 64 + x) * 3;

            t[0] = 255;
            t[1] = ((x / 8 + y / 8) & 1) ? 255 : 0;
            t[2] = 0;
        }
    aglBase = OpenLibrary("agl.library", 0);
    check("agl.library opens", aglBase != 0);
    if (!aglBase)
        return 20;
    r = glGetString(GL_RENDERER);
    printf("agl_test: renderer %s\n", r ? r : "(none)");
    check("glGetString(GL_RENDERER)", r != 0);

    w = OpenWindowTags(0, WA_Left, 40, WA_Top, 40, WA_InnerWidth, 300, WA_InnerHeight, 200, WA_Title,
                       (ULONG) "agl_test: Workbench", WA_DragBar, TRUE, WA_Activate, TRUE, TAG_DONE);
    check("a window on the Workbench", w != 0);
    if (w) {
        run("Workbench", w, seconds);
        CloseWindow(w);
    }
    /* a big one, as games and demos have: bigger than a 640x480 Workbench,
     * which Intuition makes smaller */
    w = OpenWindowTags(0, WA_Left, 0, WA_Top, 0, WA_InnerWidth, 640, WA_InnerHeight, 480, WA_Title,
                       (ULONG) "agl_test: Workbench, big", WA_DragBar, TRUE, WA_Activate, TRUE, TAG_DONE);
    if (w) {
        run("Workbench, too big", w, seconds);
        CloseWindow(w);
    }

    mode = BestModeID(BIDTAG_NominalWidth, 640, BIDTAG_NominalHeight, 480, BIDTAG_Depth, 16, TAG_DONE);
    s = mode != INVALID_ID ? OpenScreenTags(0, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 16,
                                            SA_Title, (ULONG) "agl_test: 16 bits", SA_Type, CUSTOMSCREEN, TAG_DONE)
                           : 0;
    check("a 16-bit screen", s != 0);
    if (s) {
        w = OpenWindowTags(0, WA_CustomScreen, (ULONG)s, WA_Left, 100, WA_Top, 60, WA_InnerWidth, 300,
                           WA_InnerHeight, 200, WA_Title, (ULONG) "agl_test: 16 bits", WA_DragBar, TRUE,
                           WA_Activate, TRUE, TAG_DONE);
        check("a window on it", w != 0);
        if (w) {
            run("16 bits", w, seconds);
            CloseWindow(w);
        }
        CloseScreen(s);
    }
    CloseLibrary(aglBase);
    printf("agl_test: %d of %d checks passed\n", checks - failures, checks);
    return failures ? 10 : 0;
}
