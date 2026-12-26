/* SPDX-License-Identifier: MIT */
/* agl.library in Amithlon: a context on a Workbench window, a picture,
 * answers read back, and the picture shown. Prints "agl_test: N of M
 * checks passed"; the window stays two seconds for a screenshot.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <utility/tagitem.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <stdio.h>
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

/* calls by LVO, registers as agl.lvo has them */
#define CALL_A0(lvo, a)                                                                                            \
    ({                                                                                                             \
        register ULONG _d0 __asm("d0");                                                                            \
        register ULONG _a0 __asm("a0") = (ULONG)(a);                                                               \
        register struct Library *_a6 __asm("a6") = aglBase;                                                        \
        __asm volatile("jsr -" #lvo "(%%a6)" : "=r"(_d0), "+r"(_a0) : "r"(_a6) : "d1", "a1", "fp0", "fp1", "cc", "memory"); \
        _d0;                                                                                                       \
    })

static void *AmigaMesaCreateContext(struct TagItem *tags) { return (void *)CALL_A0(36, tags); }
static void AmigaMesaDestroyContext(void *c) { CALL_A0(42, c); }
static void AmigaMesaSwapBuffers(void *c) { CALL_A0(66, c); }

static void AmigaMesaMakeCurrent(void *c, void *b)
{
    register ULONG a0 __asm("a0") = (ULONG)c;
    register ULONG a1 __asm("a1") = (ULONG)b;
    register struct Library *a6 __asm("a6") = aglBase;

    __asm volatile("jsr -60(%%a6)" : "+r"(a0), "+r"(a1) : "r"(a6) : "d0", "d1", "fp0", "fp1", "cc", "memory");
}

static ULONG gl_d(int lvo_index, ULONG d0)
{
    register ULONG r0 __asm("d0") = d0;
    register struct Library *a6 __asm("a6") = aglBase;

    switch (lvo_index) {
    case 192: __asm volatile("jsr -192(%%a6)" : "+r"(r0) : "r"(a6) : "d1", "a0", "a1", "fp0", "fp1", "cc", "memory"); break;
    case 408: __asm volatile("jsr -408(%%a6)" : "+r"(r0) : "r"(a6) : "d1", "a0", "a1", "fp0", "fp1", "cc", "memory"); break;
    case 414: __asm volatile("jsr -414(%%a6)" : "+r"(r0) : "r"(a6) : "d1", "a0", "a1", "fp0", "fp1", "cc", "memory"); break;
    case 420: __asm volatile("jsr -420(%%a6)" : "+r"(r0) : "r"(a6) : "d1", "a0", "a1", "fp0", "fp1", "cc", "memory"); break;
    case 624: __asm volatile("jsr -624(%%a6)" : "+r"(r0) : "r"(a6) : "d1", "a0", "a1", "fp0", "fp1", "cc", "memory"); break;
    case 630: __asm volatile("jsr -630(%%a6)" : "+r"(r0) : "r"(a6) : "d1", "a0", "a1", "fp0", "fp1", "cc", "memory"); break;
    }
    return r0;
}

#define glClear(m) gl_d(192, m)
#define glGetError() gl_d(408, 0)
#define glGetString(n) ((const char *)gl_d(414, n))
#define glFinish() gl_d(420, 0)
#define glBegin(m) gl_d(624, m)
#define glEnd() gl_d(630, 0)

static void glClearColor(double r, double g, double b, double a)
{
    register double f0 __asm("fp0") = r;
    register double f1 __asm("fp1") = g;
    register double f2 __asm("fp2") = b;
    register double f3 __asm("fp3") = a;
    register struct Library *a6 __asm("a6") = aglBase;

    __asm volatile("jsr -186(%%a6)" : "+f"(f0), "+f"(f1), "+f"(f2), "+f"(f3) : "r"(a6) : "d0", "d1", "a0", "a1", "cc", "memory");
}

static void glColor3f(double r, double g, double b)
{
    register double f0 __asm("fp0") = r;
    register double f1 __asm("fp1") = g;
    register double f2 __asm("fp2") = b;
    register struct Library *a6 __asm("a6") = aglBase;

    __asm volatile("jsr -912(%%a6)" : "+f"(f0), "+f"(f1), "+f"(f2) : "r"(a6) : "d0", "d1", "a0", "a1", "cc", "memory");
}

static void glVertex2f(double x, double y)
{
    register double f0 __asm("fp0") = x;
    register double f1 __asm("fp1") = y;
    register struct Library *a6 __asm("a6") = aglBase;

    __asm volatile("jsr -642(%%a6)" : "+f"(f0), "+f"(f1) : "r"(a6) : "d0", "d1", "a0", "a1", "cc", "memory");
}

static void glReadPixels(ULONG x, ULONG y, ULONG w, ULONG h, ULONG format, ULONG type, void *to)
{
    register ULONG d0 __asm("d0") = x;
    register ULONG d1 __asm("d1") = y;
    register ULONG d2 __asm("d2") = w;
    register ULONG d3 __asm("d3") = h;
    register ULONG d4 __asm("d4") = format;
    register ULONG d5 __asm("d5") = type;
    register void *a0 __asm("a0") = to;
    register struct Library *a6 __asm("a6") = aglBase;

    __asm volatile("jsr -1722(%%a6)" : "+r"(d0), "+r"(d1), "+r"(d2), "+r"(d3), "+r"(d4), "+r"(d5), "+r"(a0)
                   : "r"(a6) : "a1", "fp0", "fp1", "cc", "memory");
}

#define AMA_Dummy (TAG_USER + 32)
#define AMA_Window (AMA_Dummy + 0x0007)
#define AMA_DoubleBuf (AMA_Dummy + 0x0030)
#define AMA_RGBMode (AMA_Dummy + 0x0031)

int main(void)
{
    struct Window *w;
    struct TagItem tags[4];
    void *c;
    UBYTE px[16];
    const char *s;

    aglBase = OpenLibrary("agl.library", 0);
    check("agl.library opens", aglBase != 0);
    if (!aglBase)
        return 20;
    w = OpenWindowTags(0, WA_Left, 40, WA_Top, 40, WA_InnerWidth, 200, WA_InnerHeight, 150, WA_Title,
                       (ULONG) "agl_test", WA_DragBar, TRUE, WA_Activate, TRUE, TAG_DONE);
    check("a window", w != 0);
    if (!w)
        goto out;
    tags[0].ti_Tag = AMA_Window, tags[0].ti_Data = (ULONG)w;
    tags[1].ti_Tag = AMA_DoubleBuf, tags[1].ti_Data = TRUE;
    tags[2].ti_Tag = AMA_RGBMode, tags[2].ti_Data = TRUE;
    tags[3].ti_Tag = TAG_DONE;
    c = AmigaMesaCreateContext(tags);
    check("AmigaMesaCreateContext", c != 0);
    if (!c)
        printf("agl_test: agl.library says why: %u; the screen has depth %u\n", ((ULONG *)aglBase)[11],
               (unsigned)w->WScreen->RastPort.BitMap->Depth);
    if (c) {
        AmigaMesaMakeCurrent(c, ((void **)c)[2]);
        s = glGetString(0x1F01);
        printf("agl_test: renderer %s\n", s ? s : "(none)");
        check("glGetString(GL_RENDERER)", s != 0);
        glClearColor(0.0, 0.0, 0.5, 1.0);
        glClear(0x4000);
        glBegin(4);
        glColor3f(1.0, 0.0, 0.0);
        glVertex2f(-0.8, -0.8);
        glColor3f(0.0, 1.0, 0.0);
        glVertex2f(0.8, -0.8);
        glColor3f(0.0, 0.0, 1.0);
        glVertex2f(0.0, 0.8);
        glEnd();
        memset(px, 0x55, sizeof(px));
        glReadPixels(2, 2, 1, 1, 0x1908, 0x1401, px);
        printf("agl_test: corner %d %d %d %d\n", px[0], px[1], px[2], px[3]);
        check("glReadPixels: the clear colour", px[0] == 0 && px[1] == 0 && px[2] >= 125 && px[2] <= 130);
        glReadPixels(100, 50, 1, 1, 0x1908, 0x1401, px);
        printf("agl_test: middle %d %d %d\n", px[0], px[1], px[2]);
        check("glReadPixels: the triangle", px[0] + px[1] + px[2] > 200);
        check("glGetError", glGetError() == 0);
        AmigaMesaSwapBuffers(c);
        glFinish();
        Delay(50 * 60);     /* a minute, for screenshots */
        AmigaMesaDestroyContext(c);
    }
    CloseWindow(w);
out:
    CloseLibrary(aglBase);
    printf("agl_test: %d of %d checks passed\n", checks - failures, checks);
    return failures ? 10 : 0;
}
