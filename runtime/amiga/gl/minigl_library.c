/* SPDX-License-Identifier: MIT */
/* minigl.library for Amithlon: the shared MiniGL of the PiStorm3D SDK
 * (minigl.library 29.1, dispatch ABI 5) for 68k programs, drawn by the PC's
 * graphics card. A new implementation of that library interface, from the
 * SDK's headers (the order of the dispatch table, its prototypes, the
 * tokens), not derived from MiniGL or PiStorm3D.
 *
 * The library has one vector of its own: -30 gives the dispatch table. Its
 * entries take their arguments on the stack, as a C compiler for the 68k
 * passes them; most have the context first. The table's header points at
 * the current context, which MiniGLOpen's inlines read and set.
 *
 * MiniGL is OpenGL 1.x: most entries are stubs (mgl_stubs.auto.s,
 * generated from minigl.order) that give the address of their arguments to
 * warp3d.elf's GL client, which Amithlon's Warp3D.library loaded
 * (include/amithlon_gl_lib.h), for a compatibility-profile context on the
 * PC, as agl.library's. This file has the rest: the library, the MGL*
 * and mglChoose* functions (contexts on screens and windows of their own,
 * on the program's windows and bitmaps), what MiniGL has that OpenGL has
 * not (its own tokens and texture formats, paletted textures), GLU and GLUT.
 * The picture goes into the window as agl.library's does (gl_surface.c).
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <graphics/rastport.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/inputevent.h>
#include <utility/tagitem.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include <proto/utility.h>

#include "../../include/amithlon_gl_lib.h"
#include "../../include/amithlon_gl_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "gl_surface.h"
#include "mgl_table.auto.h"     /* first: the stubs, with their arguments' types */

#define VERSION 29
#define REVISION 1

/* The file starts here: run as a program, it only returns. */
int start(void)
{
    return -1;
}

static const char name[] = "minigl.library";
static const char id[] = "minigl.library 29.1 (27.12.2026) Amithlon, MiniGL through Mesa\r\n";

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;
struct Library *UtilityBase;
struct Device *TimerBase;
static struct Library *Warp3DBase, *P96Base;

struct MglBase {
    struct Library library;
    UWORD pad;
    BPTR segments;
    ULONG reserved;
    ULONG failed;               /* at 44: why the last context could not be made (FAILED_*), for tests */
};

#define FAILED_NATIVE 1         /* no warp3d.elf through Warp3D.library */
#define FAILED_MAGIC 2          /* a Warp3D.library that is not Amithlon's */
#define FAILED_RASTPORT 3
#define FAILED_SIZE 4
#define FAILED_CONTEXT 7        /* the renderer made none */
#define FAILED_DISPLAY 8        /* no screen or window */
static struct MglBase *base;

typedef unsigned int (*native_fn)(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"),
                                  unsigned int d2 __asm("d2"));
static unsigned int no_native(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"), unsigned int d2 __asm("d2"))
{
    return 0;
}

/* Until a context has been made there is no warp3d.elf: GL calls do nothing */
static native_fn native_control = no_native;
native_fn mgl_native = no_native;           /* the stubs call it */
static int native_state;                    /* 0 not tried, 1 there, -1 not to be had */

static int native_ready(void);

/* ---- the stubs' common part ---- */

/* On entry the stub has put its number into d0.w; the arguments are on the
 * stack above the return address. warp3d.elf may change d0-d2 and a0-a1. */
__asm__(
    "\t.text\n"
    "\t.even\n"
    "\t.globl\t_mgl_common_stub\n"
    "_mgl_common_stub:\n"
    "\tmove.l\t%d2,-(%sp)\n"
    "\tmove.l\t%sp,%d1\n"
    "\taddq.l\t#8,%d1\n"
    "\tand.l\t#0xffff,%d0\n"
    "\tmove.l\t_mgl_native,%a0\n"
    "\tjsr\t(%a0)\n"
    "\tmove.l\t(%sp)+,%d2\n"
    "\tmove.l\t%d0,%a0\n"
    "\trts\n");

/* gln_control with up to nine longwords */
static ULONG control(ULONG op, const ULONG *args)
{
    return native_control(op, (ULONG)args, 0);
}

#include "gl_surface.c"

/* ---- OpenGL's numbers, and MiniGL's own ---- */

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_LINE_LOOP 0x0002
#define GL_LINE_STRIP 0x0003
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_TRIANGLE_FAN 0x0006
#define GL_QUADS 0x0007
#define GL_QUAD_STRIP 0x0008
#define GL_POLYGON 0x0009
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_FRONT_AND_BACK 0x0408
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_COLOR_INDEX 0x1900
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_INVALID_ENUM 0x0500
#define GL_INVALID_VALUE 0x0501
#define GL_INVALID_OPERATION 0x0502
#define GL_STACK_OVERFLOW 0x0503
#define GL_STACK_UNDERFLOW 0x0504
#define GL_OUT_OF_MEMORY 0x0505
#define GL_MODELVIEW_MATRIX 0x0BA6
#define GL_PROJECTION_MATRIX 0x0BA7
#define GL_TEXTURE_MATRIX 0x0BA8
#define GL_MODELVIEW_STACK_DEPTH 0x0BA3
#define GL_PROJECTION_STACK_DEPTH 0x0BA4
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_BGRA 0x80E1
#define GL_COLOR_TABLE 0x80D0
#define GL_COLOR_INDEX8_EXT 0x80E5
#define GL_SHARED_TEXTURE_PALETTE_EXT 0x81FB
#define GL_PACK_ALIGNMENT 0x0D05

#define MGL_GL_POLYGON_OFFSET 0x7001        /* gl.h's GL_POLYGON_OFFSET */
#define MGL_LOCK_AUTOMATIC 0x7010
#define MGL_LOCK_MANUAL 0x7011
#define MGL_LOCK_SMART 0x7012
#define MGL_PERSPECTIVE_MAPPING 0x7015
#define MGL_W_ONE_HINT 0x7016
#define MGL_Z_OFFSET 0x7017
#define MGL_UBYTE_BGRA 0x7018
#define MGL_UBYTE_ARGB 0x7019
#define MGL_UNSIGNED_SHORT_5_6_5 0x701A
#define MGL_UNSIGNED_SHORT_4_4_4_4 0x701B
#define MGL_FIXPOINTTRANS_HINT 0x701C
#define MGL_ARRAY_TRANSFORMATIONS 0x701D
#define MGL_BUTTON_LEFT 1
#define MGL_BUTTON_RIGHT 2
#define MGL_BUTTON_MID 4
#define MGL_SM_BESTMODE 0xFFFFFFFFUL
#define MGL_SM_WINDOWMODE 0
#define MGL_MAX_MODE 80

/* MGLspecial */
enum { MGLKEY_F1, MGLKEY_F2, MGLKEY_F3, MGLKEY_F4, MGLKEY_F5, MGLKEY_F6, MGLKEY_F7, MGLKEY_F8, MGLKEY_F9, MGLKEY_F10,
       MGLKEY_CUP, MGLKEY_CDOWN, MGLKEY_CLEFT, MGLKEY_CRIGHT };

typedef struct {
    LONG id;
    LONG width, height;
    LONG bit_depth;
    char mode_name[MGL_MAX_MODE];
} MGLScreenMode;

typedef struct {
    ULONG width, height, depth;
    ULONG pixel_format;
    void *base_address;
    ULONG pitch;
} MGLLockInfo;

typedef void (*KeyHandlerFn)(char key);
typedef void (*SpecialHandlerFn)(ULONG special_key);
typedef void (*MouseHandlerFn)(LONG x, LONG y, ULONG buttons);
typedef void (*IdleFn)(void);
typedef ULONG (*MGLScreenModeCallback)(MGLScreenMode *mode);

/* ---- the FPU's ---- */

static double m_sin(double x)
{
    double r;

    __asm__("fsin.x %1,%0" : "=f"(r) : "f"(x));
    return r;
}

static double m_cos(double x)
{
    double r;

    __asm__("fcos.x %1,%0" : "=f"(r) : "f"(x));
    return r;
}

static double m_sqrt(double x)
{
    double r;

    __asm__("fsqrt.x %1,%0" : "=f"(r) : "f"(x));
    return r;
}

static double m_tan(double x)
{
    double r;

    __asm__("ftan.x %1,%0" : "=f"(r) : "f"(x));
    return r;
}

#define PI 3.14159265358979323846

/* ---- what is chosen before a context ---- */

static struct {
    BOOL window_mode;
    ULONG depth;            /* the screen's, 0: what the mode has */
    ULONG z_bits;
    BOOL close_desktop;
} choose = {FALSE, 0, 32, FALSE};

/* ---- contexts ---- */

struct mgl_context {
    ULONG id;                   /* first: the number warp3d.elf knows it by (gl_client.c, es_context) */
    struct gl_surface s;
    struct RastPort bitmap_rp;  /* for MGLCreateContextFromBitMap */
    struct Window *own_window;
    struct Screen *own_screen;
    BOOL sync;
    ULONG lock_mode;
    KeyHandlerFn key;
    SpecialHandlerFn special;
    MouseHandlerFn mouse;
    IdleFn idle;
    BOOL running;
    UWORD *empty_pointer;       /* chip memory: MGLClearPointer's */
    float z_offset;
    BOOL z_offset_on;
    ULONG palette[256];         /* glColorTable's, as RGBA bytes */
    BOOL have_palette;
};

/* the context the dispatch table's header points at: the program's inlines
 * read it for every call and set it when they make one */
static struct mgl_context *current_context;

static void make_current(struct mgl_context *c)
{
    ULONG args[3] = {c->id, (ULONG)c->s.width, (ULONG)c->s.height};

    control(GLN_CURRENT, args);
}

static void close_own(struct mgl_context *c)
{
    if (c->own_window) {
        if (c->empty_pointer)
            ClearPointer(c->own_window);
        CloseWindow(c->own_window);
    }
    if (c->own_screen)
        CloseScreen(c->own_screen);
    c->own_window = 0;
    c->own_screen = 0;
}

static void destroy(struct mgl_context *c)
{
    if (c->id) {
        ULONG args[1] = {c->id};

        control(GLN_FREE, args);
    }
    free_surface(&c->s);
    close_own(c);
    if (c->empty_pointer)
        FreeVec(c->empty_pointer);
    if (current_context == c)
        current_context = 0;
    FreeVec(c);
}

#define IDCMP_MGL (IDCMP_RAWKEY | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_CLOSEWINDOW | \
                   IDCMP_NEWSIZE | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW)

/* a window on the Workbench (or the public screen in front) */
static struct Window *open_window(LONG x, LONG y, LONG w, LONG h, const char *title)
{
    struct TagItem tags[] = {
        {WA_Left, (ULONG)x}, {WA_Top, (ULONG)y}, {WA_InnerWidth, (ULONG)w}, {WA_InnerHeight, (ULONG)h},
        {WA_Title, (ULONG)title}, {WA_DragBar, TRUE}, {WA_DepthGadget, TRUE}, {WA_CloseGadget, TRUE},
        {WA_Activate, TRUE}, {WA_RMBTrap, TRUE}, {WA_ReportMouse, TRUE}, {WA_IDCMP, IDCMP_MGL},
        {TAG_DONE, 0},
    };

    return OpenWindowTagList(0, tags);
}

/* a screen of its own, mode by number, with a window over all of it */
static int open_screen(struct mgl_context *c, ULONG mode, LONG w, LONG h)
{
    ULONG depth = choose.depth;
    struct DimensionInfo dims;

    if (!depth && GetDisplayInfoData(0, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, mode))
        depth = dims.MaxDepth;
    if (!depth || depth < 15)
        depth = 16;
    {
        struct TagItem screen_tags[] = {
            {SA_DisplayID, mode}, {SA_Depth, depth}, {SA_Quiet, TRUE}, {SA_ShowTitle, FALSE},
            {SA_Width, (ULONG)w}, {SA_Height, (ULONG)h}, {SA_Type, CUSTOMSCREEN}, {TAG_DONE, 0},
        };

        c->own_screen = OpenScreenTagList(0, screen_tags);
    }
    if (!c->own_screen)
        return 0;
    {
        struct TagItem window_tags[] = {
            {WA_CustomScreen, (ULONG)c->own_screen}, {WA_Backdrop, TRUE}, {WA_Borderless, TRUE},
            {WA_Activate, TRUE}, {WA_RMBTrap, TRUE}, {WA_ReportMouse, TRUE},
            {WA_Width, c->own_screen->Width}, {WA_Height, c->own_screen->Height}, {WA_IDCMP, IDCMP_MGL},
            {TAG_DONE, 0},
        };

        c->own_window = OpenWindowTagList(0, window_tags);
    }
    if (!c->own_window)
        return 0;
    c->s.screen = c->own_screen;
    return 1;
}

/* a mode of w by h, a Picasso96 one of 15 bits or more if there is one */
static ULONG best_mode(LONG w, LONG h)
{
    ULONG depth = choose.depth ? choose.depth : 16;
    struct TagItem tags[] = {
        {BIDTAG_NominalWidth, (ULONG)w}, {BIDTAG_NominalHeight, (ULONG)h}, {BIDTAG_DesiredWidth, (ULONG)w},
        {BIDTAG_DesiredHeight, (ULONG)h}, {BIDTAG_Depth, depth}, {TAG_DONE, 0},
    };

    return BestModeIDA(tags);
}

static struct mgl_context *new_context(void)
{
    struct mgl_context *c;

    if (!native_ready())
        return 0;
    c = AllocVec(sizeof(*c), MEMF_PUBLIC | MEMF_CLEAR);
    if (c)
        c->lock_mode = MGL_LOCK_SMART;
    return c;
}

/* the renderer's context, once the picture's size is known */
static struct mgl_context *finish_context(struct mgl_context *c)
{
    ULONG args[3];

    if (c->s.window) {
        c->s.rp = c->s.window->RPort;
        window_area(&c->s);
    }
    if (c->s.width < 1 || c->s.height < 1) {
        base->failed = FAILED_SIZE;
        destroy(c);
        return 0;
    }
    if (!make_bitmap(&c->s)) {
        destroy(c);
        return 0;
    }
    args[0] = R3D_GL_API_COMPAT;
    args[1] = R3D_GL_DEPTH | R3D_GL_STENCIL | R3D_GL_ALPHA;
    args[2] = 0;
    c->id = control(GLN_NEW, args);
    if (!c->id) {
        base->failed = FAILED_CONTEXT;
        destroy(c);
        return 0;
    }
    make_current(c);
    mgl_glViewport(c, 0, 0, (ULONG)c->s.width, (ULONG)c->s.height);
    current_context = c;
    base->failed = 0;
    return c;
}

static struct mgl_context *context_on_mode(ULONG mode, LONG x, LONG y, LONG w, LONG h)
{
    struct mgl_context *c = new_context();

    if (!c)
        return 0;
    if (mode == (ULONG)INVALID_ID || !open_screen(c, mode, w, h)) {
        close_own(c);
        c->own_window = open_window(x, y, w, h, "MiniGL");
    }
    if (!c->own_window) {
        base->failed = FAILED_DISPLAY;
        destroy(c);
        return 0;
    }
    c->s.window = c->own_window;
    return finish_context(c);
}

static void *mgl_MGLCreateContext(int offx, int offy, int w, int h)
{
    if (w < 1 || h < 1)
        return 0;
    if (choose.window_mode)
        return context_on_mode((ULONG)INVALID_ID, offx, offy, w, h);
    return context_on_mode(best_mode(w, h), offx, offy, w, h);
}

static void *mgl_MGLCreateContextFromID(LONG mode, LONG *w, LONG *h)
{
    LONG width = w && *w > 0 ? *w : 640, height = h && *h > 0 ? *h : 480;
    struct mgl_context *c;
    struct DimensionInfo dims;

    if ((ULONG)mode == MGL_SM_WINDOWMODE)
        c = context_on_mode((ULONG)INVALID_ID, 0, 0, width, height);
    else {
        if ((ULONG)mode == MGL_SM_BESTMODE)
            mode = (LONG)best_mode(width, height);
        else if (GetDisplayInfoData(0, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, (ULONG)mode)) {
            width = dims.Nominal.MaxX - dims.Nominal.MinX + 1;
            height = dims.Nominal.MaxY - dims.Nominal.MinY + 1;
        }
        c = context_on_mode((ULONG)mode, 0, 0, width, height);
    }
    if (c) {
        if (w)
            *w = c->s.width;
        if (h)
            *h = c->s.height;
    }
    return c;
}

static void *mgl_MGLCreateContextFromWindow(struct Window *window)
{
    struct mgl_context *c;

    if (!window)
        return 0;
    c = new_context();
    if (!c)
        return 0;
    c->s.window = window;
    return finish_context(c);
}

static void *mgl_MGLCreateContextFromBitMap(struct BitMap *bitmap)
{
    struct mgl_context *c;

    if (!bitmap)
        return 0;
    c = new_context();
    if (!c)
        return 0;
    InitRastPort(&c->bitmap_rp);
    c->bitmap_rp.BitMap = bitmap;
    c->s.rp = &c->bitmap_rp;
    c->s.left = c->s.bottom = 0;
    c->s.width = (LONG)GetBitMapAttr(bitmap, BMA_WIDTH);
    c->s.height = (LONG)bitmap->Rows;
    c->s.fixed_size = TRUE;
    return finish_context(c);
}

static void mgl_MGLDeleteContext(struct mgl_context *c)
{
    if (c)
        destroy(c);
}

static void mgl_MGLSwitchDisplay(struct mgl_context *c)
{
    if (!c)
        return;
    make_current(c);
    if (c->sync)
        WaitTOF();
    present(&c->s);
}

static ULONG mgl_MGLResizeContext(struct mgl_context *c, LONG width, LONG height)
{
    if (!c || width < 1 || height < 1)
        return GL_FALSE;
    if (c->own_window && !c->own_screen) {
        struct Window *w = c->own_window;

        ChangeWindowBox(w, w->LeftEdge, w->TopEdge, width + w->BorderLeft + w->BorderRight,
                        height + w->BorderTop + w->BorderBottom);
    }
    c->s.width = width;
    c->s.height = height;
    if (!make_bitmap(&c->s))
        return GL_FALSE;
    make_current(c);
    mgl_glViewport(c, 0, 0, (ULONG)width, (ULONG)height);
    return GL_TRUE;
}

static void mgl_MGLEnableSync(struct mgl_context *c, ULONG enable)
{
    if (c)
        c->sync = enable != 0;
}

static void *mgl_MGLGetWindowHandle(struct mgl_context *c)
{
    return c ? c->s.window : 0;
}

static void *mgl_MGLGetInputWindowHandle(struct mgl_context *c)
{
    return c ? c->s.window : 0;
}

/* no direct access to the picture: it is on the PC until it is presented */
static ULONG mgl_MGLLockBack(struct mgl_context *c, MGLLockInfo *info)
{
    return GL_FALSE;
}

static ULONG mgl_MGLLockDisplay(struct mgl_context *c)
{
    return c ? GL_TRUE : GL_FALSE;
}

static void mgl_MGLUnlockDisplay(struct mgl_context *c)
{
}

static void mgl_MGLLockMode(struct mgl_context *c, ULONG mode)
{
    if (c)
        c->lock_mode = mode;
}

static void mgl_MGLDrawMultitexBuffer(struct mgl_context *c, ULONG source, ULONG dest, ULONG env)
{
}

static void mgl_MGLMinTriArea(struct mgl_context *c, float area)
{
}

static void mgl_MGLTexMemStat(struct mgl_context *c, LONG *now, LONG *peak)
{
    if (now)
        *now = 0;
    if (peak)
        *peak = 0;
}

static void mgl_MGLSetPointer(struct mgl_context *c)
{
    if (c && c->s.window && c->empty_pointer)
        ClearPointer(c->s.window);
}

static void mgl_MGLClearPointer(struct mgl_context *c)
{
    if (!c || !c->s.window)
        return;
    if (!c->empty_pointer)
        c->empty_pointer = AllocVec(16, MEMF_CHIP | MEMF_CLEAR);
    if (c->empty_pointer)
        SetPointer(c->s.window, c->empty_pointer, 1, 16, 0, 0);
}

/* MiniGL's depth offset: a constant one, in polygon offset's units */
static void z_offset_apply(struct mgl_context *c)
{
    if (c->z_offset_on) {
        mgl_glPolygonOffset(c, 0.0f, -c->z_offset);
        mgl_glEnable(c, GL_POLYGON_OFFSET_FILL);
    }
}

static void mgl_MGLSetZOffset(struct mgl_context *c, float offset)
{
    if (!c)
        return;
    c->z_offset = offset;
    z_offset_apply(c);
}

/* glEnable and glDisable */
static void mgl_MGLSetState(struct mgl_context *c, ULONG cap, ULONG state)
{
    if (!c)
        return;
    switch (cap) {
    case MGL_GL_POLYGON_OFFSET:
        cap = GL_POLYGON_OFFSET_FILL;
        break;
    case MGL_Z_OFFSET:
        c->z_offset_on = state != 0;
        if (state)
            z_offset_apply(c);
        else
            mgl_glDisable(c, GL_POLYGON_OFFSET_FILL);
        return;
    case MGL_PERSPECTIVE_MAPPING:
    case MGL_ARRAY_TRANSFORMATIONS:
        return;     /* always so */
    default:
        break;
    }
    if (state)
        mgl_glEnable(c, cap);
    else
        mgl_glDisable(c, cap);
}

static ULONG mgl_GLIsEnabled(struct mgl_context *c, ULONG cap)
{
    switch (cap) {
    case MGL_GL_POLYGON_OFFSET:
        cap = GL_POLYGON_OFFSET_FILL;
        break;
    case MGL_Z_OFFSET:
        return c && c->z_offset_on;
    case MGL_PERSPECTIVE_MAPPING:
    case MGL_ARRAY_TRANSFORMATIONS:
        return GL_TRUE;
    default:
        break;
    }
    return c ? mgl_glIsEnabled(c, cap) & 0xff : GL_FALSE;
}

static void mgl_GLHint(struct mgl_context *c, ULONG target, ULONG mode)
{
    if (c && (target < 0x7000 || target > 0x70ff))
        mgl_glHint(c, target, mode);
}

/* there is one buffer to draw into and read from, the context's */
static void mgl_GLDrawBuffer(struct mgl_context *c, ULONG mode)
{
}

static void mgl_GLReadBuffer(struct mgl_context *c, ULONG mode)
{
}

/* compiled vertex arrays: the arrays are read at each draw anyway */
static void mgl_GLLockArrays(struct mgl_context *c, ULONG first, LONG count)
{
}

static void mgl_GLUnlockArrays(struct mgl_context *c)
{
}

static void mgl_GLMultiDrawArrays(struct mgl_context *c, ULONG mode, const LONG *first, const LONG *count, LONG n)
{
    if (!c || !first || !count)
        return;
    for (LONG i = 0; i < n; ++i)
        if (count[i] > 0)
            mgl_glDrawArrays(c, mode, (ULONG)first[i], (ULONG)count[i]);
}

/* about an axis: xyz 0 x, 1 y, 2 z */
static void mgl_GLRotatefEXTs(struct mgl_context *c, float s, float co, LONG xyz)
{
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    if (!c)
        return;
    switch (xyz) {
    case 0: m[5] = co; m[6] = s; m[9] = -s; m[10] = co; break;
    case 1: m[0] = co; m[2] = -s; m[8] = s; m[10] = co; break;
    default: m[0] = co; m[1] = s; m[4] = -s; m[5] = co; break;
    }
    mgl_glMultMatrixf(c, m);
}

static void mgl_GLRotatefEXT(struct mgl_context *c, float angle, LONG xyz)
{
    double a = angle * PI / 180.0;

    mgl_GLRotatefEXTs(c, (float)m_sin(a), (float)m_cos(a), xyz);
}

static const char extensions[] =
    "GL_ARB_multitexture GL_EXT_compiled_vertex_array GL_EXT_blend_func_separate GL_EXT_blend_minmax "
    "GL_EXT_blend_subtract GL_EXT_texture_env_add GL_EXT_polygon_offset GL_EXT_paletted_texture "
    "GL_EXT_shared_texture_palette GL_EXT_bgra GL_EXT_texture_edge_clamp GL_SGIS_texture_edge_clamp "
    "GL_MGL_ARB_multitexture";

static const char *mgl_GLGetString(struct mgl_context *c, ULONG which)
{
    switch (which) {
    case GL_VENDOR: return "Amithlon";
    case GL_RENDERER: return "Amithlon: MiniGL through Mesa on the PC";
    case GL_VERSION: return "1.3 MiniGL 29.1 Amithlon";
    case GL_EXTENSIONS: return extensions;
    default: return 0;
    }
}

/* ---- textures: MiniGL's formats, and paletted ones ---- */

static void mgl_GLColorTable(struct mgl_context *c, ULONG target, ULONG internal, LONG width, ULONG format,
                             ULONG type, const UBYTE *data)
{
    LONG n = width < 256 ? width : 256;

    if (!c || !data || type != GL_UNSIGNED_BYTE || (target != GL_COLOR_TABLE && target != GL_SHARED_TEXTURE_PALETTE_EXT))
        return;
    for (LONG i = 0; i < n; ++i) {
        const UBYTE *p = data + i * (format == GL_RGB ? 3 : 4);

        c->palette[i] = (ULONG)p[0] << 24 | (ULONG)p[1] << 16 | (ULONG)p[2] << 8 | (format == GL_RGB ? 255 : p[3]);
    }
    c->have_palette = TRUE;
}

/* the image as RGBA bytes, in memory of its own (0 if not needed); the
 * format and type to give OpenGL in *format and *type */
static UBYTE *convert_image(struct mgl_context *c, LONG width, LONG height, ULONG *format, ULONG *type,
                            const UBYTE *pixels)
{
    ULONG n = (ULONG)width * (ULONG)height;
    UBYTE *out;

    switch (*type) {
    case MGL_UBYTE_BGRA:
        *format = GL_BGRA;
        *type = GL_UNSIGNED_BYTE;
        return 0;
    case MGL_UNSIGNED_SHORT_5_6_5:
        *format = GL_RGB;
        *type = GL_UNSIGNED_SHORT_5_6_5;
        return 0;
    case MGL_UNSIGNED_SHORT_4_4_4_4:
        *format = GL_RGBA;
        *type = GL_UNSIGNED_SHORT_4_4_4_4;
        return 0;
    case MGL_UBYTE_ARGB:
        if (!pixels || !(out = AllocVec(n * 4, MEMF_ANY)))
            return 0;
        for (ULONG i = 0; i < n; ++i) {
            out[i * 4] = pixels[i * 4 + 1];
            out[i * 4 + 1] = pixels[i * 4 + 2];
            out[i * 4 + 2] = pixels[i * 4 + 3];
            out[i * 4 + 3] = pixels[i * 4];
        }
        *format = GL_RGBA;
        *type = GL_UNSIGNED_BYTE;
        return out;
    default:
        break;
    }
    if (*format == GL_COLOR_INDEX && *type == GL_UNSIGNED_BYTE) {
        if (!pixels || !(out = AllocVec(n * 4, MEMF_ANY)))
            return 0;
        for (ULONG i = 0; i < n; ++i) {
            ULONG v = c->have_palette ? c->palette[pixels[i]] : (ULONG)pixels[i] * 0x01010100UL | 255;

            out[i * 4] = v >> 24;
            out[i * 4 + 1] = v >> 16;
            out[i * 4 + 2] = v >> 8;
            out[i * 4 + 3] = v;
        }
        *format = GL_RGBA;
        return out;
    }
    return 0;
}

static ULONG internal_format(ULONG internal)
{
    return internal == GL_COLOR_INDEX8_EXT || internal == GL_COLOR_INDEX ? GL_RGBA : internal;
}

static void mgl_GLTexImage2D(struct mgl_context *c, ULONG target, LONG level, LONG internal, LONG width, LONG height,
                             LONG border, ULONG format, ULONG type, const void *pixels)
{
    UBYTE *image;

    if (!c)
        return;
    image = convert_image(c, width, height, &format, &type, pixels);
    mgl_glTexImage2D(c, target, (ULONG)level, internal_format((ULONG)internal), (ULONG)width, (ULONG)height,
                     (ULONG)border, format, type, image ? image : pixels);
    if (image)
        FreeVec(image);
}

static void mgl_GLTexSubImage2D(struct mgl_context *c, ULONG target, LONG level, LONG x, LONG y, LONG width,
                                LONG height, ULONG format, ULONG type, const void *pixels)
{
    UBYTE *image;

    if (!c)
        return;
    image = convert_image(c, width, height, &format, &type, pixels);
    mgl_glTexSubImage2D(c, target, (ULONG)level, (ULONG)x, (ULONG)y, (ULONG)width, (ULONG)height, format, type,
                        image ? image : pixels);
    if (image)
        FreeVec(image);
}

/* ---- input: MGLMainLoop and GLUT's ---- */

static void (*glut_keyboard)(unsigned char key, int x, int y);
static void (*glut_display)(void), (*glut_idle)(void), (*glut_reshape)(int w, int h);
static BOOL glut_redisplay;

/* one message; 0 when the window is to close */
static int input(struct mgl_context *c, struct IntuiMessage *m, ULONG *buttons)
{
    ULONG class = m->Class;
    UWORD code = m->Code;
    LONG x = m->MouseX - c->s.left, y = m->MouseY;

    if (c->s.window && !(c->s.window->Flags & WFLG_GIMMEZEROZERO))
        y -= c->s.window->BorderTop;
    switch (class) {
    case IDCMP_CLOSEWINDOW:
        return 0;
    case IDCMP_VANILLAKEY:
        if (c->key)
            c->key((char)code);
        if (glut_keyboard)
            glut_keyboard((unsigned char)code, (int)x, (int)y);
        break;
    case IDCMP_RAWKEY:
        if (!(code & IECODE_UP_PREFIX) && c->special) {
            if (code >= 0x50 && code <= 0x59)
                c->special(MGLKEY_F1 + (code - 0x50));
            else if (code == 0x4c)
                c->special(MGLKEY_CUP);
            else if (code == 0x4d)
                c->special(MGLKEY_CDOWN);
            else if (code == 0x4f)
                c->special(MGLKEY_CLEFT);
            else if (code == 0x4e)
                c->special(MGLKEY_CRIGHT);
        }
        break;
    case IDCMP_MOUSEBUTTONS:
        switch (code) {
        case SELECTDOWN: *buttons |= MGL_BUTTON_LEFT; break;
        case SELECTUP: *buttons &= ~MGL_BUTTON_LEFT; break;
        case MENUDOWN: *buttons |= MGL_BUTTON_RIGHT; break;
        case MENUUP: *buttons &= ~MGL_BUTTON_RIGHT; break;
        case MIDDLEDOWN: *buttons |= MGL_BUTTON_MID; break;
        case MIDDLEUP: *buttons &= ~MGL_BUTTON_MID; break;
        default: break;
        }
        /* fall through */
    case IDCMP_MOUSEMOVE:
        if (c->mouse)
            c->mouse(x, y, *buttons);
        break;
    case IDCMP_NEWSIZE:
        glut_redisplay = TRUE;
        break;
    default:
        break;
    }
    return 1;
}

/* the messages there are; 0 when the window is to close */
static int all_input(struct mgl_context *c, ULONG *buttons)
{
    struct IntuiMessage *m;
    int going = 1;

    if (!c->s.window || !c->s.window->UserPort)
        return 1;
    while ((m = (struct IntuiMessage *)GetMsg(c->s.window->UserPort))) {
        struct IntuiMessage copy = *m;

        ReplyMsg(&m->ExecMessage);
        if (!input(c, &copy, buttons))
            going = 0;
    }
    return going;
}

static void mgl_MGLMainLoop(struct mgl_context *c)
{
    ULONG buttons = 0;

    if (!c)
        return;
    c->running = TRUE;
    while (c->running) {
        if (!all_input(c, &buttons))
            break;
        if (!c->running)
            break;
        if (c->idle)
            c->idle();
        else if (c->s.window)
            WaitPort(c->s.window->UserPort);
        else
            break;
    }
    c->running = FALSE;
}

static void mgl_MGLExit(struct mgl_context *c)
{
    if (c)
        c->running = FALSE;
}

static void mgl_MGLIdleFunc(struct mgl_context *c, IdleFn f)
{
    if (c)
        c->idle = f;
}

static void mgl_MGLKeyFunc(struct mgl_context *c, KeyHandlerFn f)
{
    if (c)
        c->key = f;
}

static void mgl_MGLMouseFunc(struct mgl_context *c, MouseHandlerFn f)
{
    if (c)
        c->mouse = f;
}

static void mgl_MGLSpecialFunc(struct mgl_context *c, SpecialHandlerFn f)
{
    if (c)
        c->special = f;
}

/* ---- debugging ---- */

static void print_float(float f)
{
    LONG v = (LONG)(f * 1000.0f + (f < 0 ? -0.5f : 0.5f));
    LONG args[3] = {v < 0 ? '-' : ' ', (v < 0 ? -v : v) / 1000, (v < 0 ? -v : v) % 1000};

    VPrintf("%lc%ld.%03ld ", args);
}

static ULONG matrix_of(int mode)
{
    return mode == 1 ? GL_PROJECTION_MATRIX : mode == 2 ? GL_TEXTURE_MATRIX : GL_MODELVIEW_MATRIX;
}

static void mgl_MGLPrintMatrix(struct mgl_context *c, int mode)
{
    float m[16];

    if (!c)
        return;
    mgl_glGetFloatv(c, matrix_of(mode), m);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col)
            print_float(m[col * 4 + row]);
        PutStr("\n");
    }
}

static void mgl_MGLPrintMatrixStack(struct mgl_context *c, int mode)
{
    LONG depth = 0;

    if (!c)
        return;
    mgl_glGetIntegerv(c, mode == 1 ? GL_PROJECTION_STACK_DEPTH : GL_MODELVIEW_STACK_DEPTH, &depth);
    VPrintf("matrix stack depth %ld, top:\n", &depth);
    mgl_MGLPrintMatrix(c, mode);
}

static ULONG length(const char *s)
{
    ULONG n = 0;

    while (s[n])
        ++n;
    return n;
}

/* the picture as a PPM file (P6) */
static void mgl_MGLWriteShotPPM(struct mgl_context *c, char *filename)
{
    ULONG row, w, h;
    UBYTE *pixels;
    BPTR file;
    char header[32];
    ULONG args[2];

    if (!c || !filename)
        return;
    w = (ULONG)c->s.width;
    h = (ULONG)c->s.height;
    row = w * 3;
    pixels = AllocVec(row * h, MEMF_ANY);
    if (!pixels)
        return;
    mgl_glPixelStorei(c, GL_PACK_ALIGNMENT, 1);
    mgl_glReadPixels(c, 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    file = Open(filename, MODE_NEWFILE);
    if (file) {
        args[0] = w;
        args[1] = h;
        RawDoFmt((STRPTR)"P6\n%ld %ld\n255\n", args, (void (*)(void))"\x16\xc0\x4e\x75", header);
        Write(file, header, (LONG)length(header));
        for (ULONG y = h; y-- > 0;)     /* GL's rows go up */
            Write(file, pixels + y * row, (LONG)row);
        Close(file);
    }
    FreeVec(pixels);
}

/* ---- mglChoose* ---- */

static void mgl_mglChooseGuardBand(ULONG flag) {}
static void mgl_mglChooseMtexBufferSize(int size) {}
static void mgl_mglChooseNumberOfBuffers(int number) {}
static void mgl_mglChooseTextureBufferSize(int size) {}
static void mgl_mglChooseVertexBufferSize(int size) {}
static void mgl_mglProhibitAlphaFallback(ULONG flag) {}
static void mgl_mglProhibitMipMapping(ULONG flag) {}

static void mgl_mglChoosePixelDepth(int depth)
{
    choose.depth = depth >= 15 ? (ULONG)depth : 0;
}

static void mgl_mglChooseWindowMode(ULONG flag)
{
    choose.window_mode = flag != 0;
}

static void mgl_mglChooseZBufferDepth(int bits)
{
    choose.z_bits = bits == 16 ? 16 : 32;
}

static void mgl_mglProposeCloseDesktop(ULONG flag)
{
    choose.close_desktop = flag != 0;
}

/* the display modes a context can have: Picasso96's of 15 bits or more */
static LONG mgl_mglGetSupportedScreenModes(MGLScreenModeCallback callback)
{
    ULONG mode = INVALID_ID;

    if (!callback)
        return (LONG)MGL_SM_BESTMODE;
    while ((mode = NextDisplayInfo(mode)) != (ULONG)INVALID_ID) {
        struct DimensionInfo dims;
        struct NameInfo names;
        MGLScreenMode m;

        if (!GetDisplayInfoData(0, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, mode) || dims.MaxDepth < 15)
            continue;
        m.id = (LONG)mode;
        m.width = dims.Nominal.MaxX - dims.Nominal.MinX + 1;
        m.height = dims.Nominal.MaxY - dims.Nominal.MinY + 1;
        m.bit_depth = dims.MaxDepth;
        m.mode_name[0] = 0;
        if (GetDisplayInfoData(0, (UBYTE *)&names, sizeof(names), DTAG_NAME, mode)) {
            int i;

            for (i = 0; i < MGL_MAX_MODE - 1 && names.Name[i]; ++i)
                m.mode_name[i] = names.Name[i];
            m.mode_name[i] = 0;
        }
        if (callback(&m) & 0xff)
            return (LONG)mode;
    }
    return (LONG)MGL_SM_BESTMODE;
}

/* ---- GLU ---- */

#define GLU_SMOOTH 100000
#define GLU_FLAT 100001
#define GLU_NONE 100002
#define GLU_POINT 100010
#define GLU_LINE 100011
#define GLU_FILL 100012
#define GLU_SILHOUETTE 100013
#define GLU_OUTSIDE 100020
#define GLU_INSIDE 100021
#define GLU_INVALID_ENUM 100900
#define GLU_INVALID_VALUE 100901
#define GLU_OUT_OF_MEMORY 100902
#define GLU_INCOMPATIBLE_GL_VERSION 100903
#define GLU_INVALID_OPERATION 100904
#define GLU_ERROR 100103

#define CTX current_context

static void mgl_GLUPerspective(float fovy, float aspect, float znear, float zfar)
{
    double ymax = znear * m_tan(fovy * PI / 360.0), xmax = ymax * aspect;

    if (CTX)
        mgl_glFrustum(CTX, -xmax, xmax, -ymax, ymax, znear, zfar);
}

static void normalize(float *v)
{
    double l = m_sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    if (l > 0) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
}

static void cross(const float *a, const float *b, float *out)
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static void mgl_GLULookAt(float ex, float ey, float ez, float cx, float cy, float cz, float ux, float uy, float uz)
{
    float f[3] = {cx - ex, cy - ey, cz - ez}, up[3] = {ux, uy, uz}, s[3], u[3];

    if (!CTX)
        return;
    normalize(f);
    cross(f, up, s);
    normalize(s);
    cross(s, f, u);
    {
        float m[16] = {s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0, 0, 0, 0, 1};

        mgl_glMultMatrixf(CTX, m);
    }
    mgl_glTranslatef(CTX, -ex, -ey, -ez);
}

static LONG mgl_GLUBuild2DMipmaps(struct mgl_context *c, ULONG target, LONG internal, LONG width, LONG height,
                                  ULONG format, ULONG type, const void *data)
{
    if (!c)
        return GLU_INVALID_OPERATION;
    if (width < 1 || height < 1)
        return GLU_INVALID_VALUE;
    mgl_GLTexImage2D(c, target, 0, internal, width, height, 0, format, type, data);
    mgl_glGenerateMipmap(c, target);
    return 0;
}

static const UBYTE *mgl_GLUErrorString(ULONG error)
{
    switch (error) {
    case 0: return (const UBYTE *)"no error";
    case GL_INVALID_ENUM: return (const UBYTE *)"invalid enumerant";
    case GL_INVALID_VALUE: return (const UBYTE *)"invalid value";
    case GL_INVALID_OPERATION: return (const UBYTE *)"invalid operation";
    case GL_STACK_OVERFLOW: return (const UBYTE *)"stack overflow";
    case GL_STACK_UNDERFLOW: return (const UBYTE *)"stack underflow";
    case GL_OUT_OF_MEMORY: return (const UBYTE *)"out of memory";
    case GLU_INVALID_ENUM: return (const UBYTE *)"invalid enumerant";
    case GLU_INVALID_VALUE: return (const UBYTE *)"invalid value";
    case GLU_OUT_OF_MEMORY: return (const UBYTE *)"out of memory";
    case GLU_INCOMPATIBLE_GL_VERSION: return (const UBYTE *)"incompatible gl version";
    case GLU_INVALID_OPERATION: return (const UBYTE *)"invalid operation";
    default: return 0;
    }
}

struct quadric {
    ULONG normals, style, orientation;
    BOOL texture;
    void (*error)(ULONG);
};

static struct quadric *mgl_GLUNewQuadric(void)
{
    struct quadric *q = AllocVec(sizeof(*q), MEMF_PUBLIC | MEMF_CLEAR);

    if (q) {
        q->normals = GLU_SMOOTH;
        q->style = GLU_FILL;
        q->orientation = GLU_OUTSIDE;
    }
    return q;
}

static void mgl_GLUDeleteQuadric(struct quadric *q)
{
    if (q)
        FreeVec(q);
}

static void quadric_error(struct quadric *q, ULONG error)
{
    if (q && q->error)
        q->error(error);
}

static void mgl_GLUQuadricNormals(struct quadric *q, ULONG normals)
{
    if (!q)
        return;
    if (normals == GLU_SMOOTH || normals == GLU_FLAT || normals == GLU_NONE)
        q->normals = normals;
    else
        quadric_error(q, GLU_INVALID_ENUM);
}

static void mgl_GLUQuadricTexture(struct quadric *q, ULONG texture)
{
    if (q)
        q->texture = texture != 0;
}

static void mgl_GLUQuadricDrawStyle(struct quadric *q, ULONG style)
{
    if (!q)
        return;
    if (style >= GLU_POINT && style <= GLU_SILHOUETTE)
        q->style = style;
    else
        quadric_error(q, GLU_INVALID_ENUM);
}

static void mgl_GLUQuadricOrientation(struct quadric *q, ULONG orientation)
{
    if (!q)
        return;
    if (orientation == GLU_OUTSIDE || orientation == GLU_INSIDE)
        q->orientation = orientation;
    else
        quadric_error(q, GLU_INVALID_ENUM);
}

static void mgl_GLUQuadricCallback(struct quadric *q, ULONG which, void (*fn)(ULONG))
{
    if (q && which == GLU_ERROR)
        q->error = fn;
}

static void vertex(struct mgl_context *c, const struct quadric *q, float nx, float ny, float nz, float s, float t,
                   float x, float y, float z)
{
    float sign = q && q->orientation == GLU_INSIDE ? -1.0f : 1.0f;

    if (!q || q->normals != GLU_NONE)
        mgl_glNormal3f(c, nx * sign, ny * sign, nz * sign);
    if (q && q->texture)
        mgl_glTexCoord2f(c, s, t);
    mgl_glVertex3f(c, x, y, z);
}

static ULONG strip_mode(const struct quadric *q)
{
    return q->style == GLU_POINT ? GL_POINTS : q->style == GLU_FILL ? GL_QUAD_STRIP : GL_LINE_STRIP;
}

static void mgl_GLUCylinder(struct quadric *q, double base_r, double top_r, double height, LONG slices, LONG stacks)
{
    struct mgl_context *c = CTX;
    double slope;

    if (!q || !c)
        return;
    if (slices < 2 || stacks < 1 || base_r < 0 || top_r < 0 || height < 0) {
        quadric_error(q, GLU_INVALID_VALUE);
        return;
    }
    slope = height > 0 ? (base_r - top_r) / height : 0;
    for (LONG j = 0; j < stacks; ++j) {
        double z0 = height * j / stacks, z1 = height * (j + 1) / stacks;
        double r0 = base_r + (top_r - base_r) * j / stacks, r1 = base_r + (top_r - base_r) * (j + 1) / stacks;

        mgl_glBegin(c, strip_mode(q));
        for (LONG i = 0; i <= slices; ++i) {
            double a = 2 * PI * (i == slices ? 0 : i) / slices;
            float x = (float)m_sin(a), y = (float)m_cos(a), nz = (float)slope;
            float l = (float)m_sqrt(1 + slope * slope);

            vertex(c, q, x / l, y / l, nz / l, (float)i / slices, (float)j / stacks, x * (float)r0, y * (float)r0,
                   (float)z0);
            vertex(c, q, x / l, y / l, nz / l, (float)i / slices, (float)(j + 1) / stacks, x * (float)r1,
                   y * (float)r1, (float)z1);
        }
        mgl_glEnd(c);
    }
}

static void mgl_GLUSphere(struct quadric *q, double radius, LONG slices, LONG stacks)
{
    struct mgl_context *c = CTX;

    if (!q || !c)
        return;
    if (slices < 2 || stacks < 1 || radius < 0) {
        quadric_error(q, GLU_INVALID_VALUE);
        return;
    }
    for (LONG j = 0; j < stacks; ++j) {
        double p0 = PI * j / stacks, p1 = PI * (j + 1) / stacks;

        mgl_glBegin(c, strip_mode(q));
        for (LONG i = 0; i <= slices; ++i) {
            double a = 2 * PI * (i == slices ? 0 : i) / slices;
            float sa = (float)m_sin(a), ca = (float)m_cos(a);
            float x0 = -sa * (float)m_sin(p0), y0 = ca * (float)m_sin(p0), z0 = (float)m_cos(p0);
            float x1 = -sa * (float)m_sin(p1), y1 = ca * (float)m_sin(p1), z1 = (float)m_cos(p1);
            float s = 1.0f - (float)i / slices;

            vertex(c, q, x0, y0, z0, s, 1.0f - (float)j / stacks, x0 * (float)radius, y0 * (float)radius,
                   z0 * (float)radius);
            vertex(c, q, x1, y1, z1, s, 1.0f - (float)(j + 1) / stacks, x1 * (float)radius, y1 * (float)radius,
                   z1 * (float)radius);
        }
        mgl_glEnd(c);
    }
}

static void mgl_GLUDisk(struct quadric *q, double inner, double outer, LONG slices, LONG loops)
{
    struct mgl_context *c = CTX;

    if (!q || !c)
        return;
    if (slices < 2 || loops < 1 || inner < 0 || outer < inner) {
        quadric_error(q, GLU_INVALID_VALUE);
        return;
    }
    for (LONG j = 0; j < loops; ++j) {
        double r0 = inner + (outer - inner) * j / loops, r1 = inner + (outer - inner) * (j + 1) / loops;

        mgl_glBegin(c, strip_mode(q));
        for (LONG i = 0; i <= slices; ++i) {
            double a = 2 * PI * (i == slices ? 0 : i) / slices;
            float sa = (float)m_sin(a), ca = (float)m_cos(a);

            vertex(c, q, 0, 0, 1, (float)(0.5 + sa * r1 / outer / 2), (float)(0.5 + ca * r1 / outer / 2),
                   sa * (float)r1, ca * (float)r1, 0);
            vertex(c, q, 0, 0, 1, (float)(0.5 + sa * r0 / outer / 2), (float)(0.5 + ca * r0 / outer / 2),
                   sa * (float)r0, ca * (float)r0, 0);
        }
        mgl_glEnd(c);
    }
}

/* ---- GLUT ---- */

#define GLUT_WINDOW_X 100
#define GLUT_WINDOW_Y 101
#define GLUT_WINDOW_WIDTH 102
#define GLUT_WINDOW_HEIGHT 103
#define GLUT_WINDOW_BUFFER_SIZE 104
#define GLUT_WINDOW_STENCIL_SIZE 105
#define GLUT_WINDOW_DEPTH_SIZE 106
#define GLUT_WINDOW_RED_SIZE 107
#define GLUT_WINDOW_GREEN_SIZE 108
#define GLUT_WINDOW_BLUE_SIZE 109
#define GLUT_WINDOW_ALPHA_SIZE 110
#define GLUT_WINDOW_DOUBLEBUFFER 115
#define GLUT_WINDOW_RGBA 116
#define GLUT_SCREEN_WIDTH 200
#define GLUT_SCREEN_HEIGHT 201
#define GLUT_INIT_WINDOW_X 500
#define GLUT_INIT_WINDOW_Y 501
#define GLUT_INIT_WINDOW_WIDTH 502
#define GLUT_INIT_WINDOW_HEIGHT 503
#define GLUT_INIT_DISPLAY_MODE 504
#define GLUT_ELAPSED_TIME 0x02BC
#define GLUT_GAME_MODE_ACTIVE 0
#define GLUT_GAME_MODE_POSSIBLE 1
#define GLUT_GAME_MODE_WIDTH 2
#define GLUT_GAME_MODE_HEIGHT 3
#define GLUT_GAME_MODE_PIXEL_DEPTH 4
#define GLUT_GAME_MODE_REFRESH_RATE 5
#define GLUT_GAME_MODE_DISPLAY_CHANGED 6

static struct {
    LONG x, y, width, height;
    ULONG mode;
    LONG game_width, game_height, game_depth, game_rate;
    BOOL game_active;
} glut = {-1, -1, 300, 300, 0, 640, 480, 16, 60, FALSE};

static struct {
    struct timerequest request;
    BOOL open;
    struct timeval start;
} timer;

static void glut_timer(void)
{
    if (timer.open)
        return;
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_MICROHZ, &timer.request.tr_node, 0) == 0) {
        timer.open = TRUE;
        TimerBase = timer.request.tr_node.io_Device;
        GetSysTime(&timer.start);
    }
}

static void mgl_GLUTInit(int *argc, char **argv)
{
    glut_timer();
}

static void mgl_GLUTInitDisplayMode(unsigned int mode)
{
    glut.mode = mode;
}

static void mgl_GLUTInitWindowSize(int width, int height)
{
    if (width > 0 && height > 0) {
        glut.width = width;
        glut.height = height;
    }
}

static void mgl_GLUTInitWindowPosition(int x, int y)
{
    glut.x = x;
    glut.y = y;
}

static int mgl_GLUTCreateWindow(const char *title)
{
    struct mgl_context *c = new_context();

    glut_timer();
    if (!c)
        return 0;
    c->own_window = open_window(glut.x < 0 ? 0 : glut.x, glut.y < 0 ? 0 : glut.y, glut.width, glut.height,
                                title ? title : "MiniGL");
    if (!c->own_window) {
        base->failed = FAILED_DISPLAY;
        destroy(c);
        return 0;
    }
    SetWindowTitles(c->own_window, (STRPTR)(title ? title : "MiniGL"), (STRPTR)-1);
    c->s.window = c->own_window;
    if (!finish_context(c))
        return 0;
    glut_redisplay = TRUE;
    return 1;
}

static void mgl_GLUTDisplayFunc(void (*f)(void))
{
    glut_display = f;
    glut_redisplay = TRUE;
}

static void mgl_GLUTIdleFunc(void (*f)(void))
{
    glut_idle = f;
}

static void mgl_GLUTKeyboardFunc(void (*f)(unsigned char, int, int))
{
    glut_keyboard = f;
}

static void mgl_GLUTReshapeFunc(void (*f)(int, int))
{
    glut_reshape = f;
}

static void mgl_GLUTSwapBuffers(void)
{
    mgl_MGLSwitchDisplay(CTX);
}

static void mgl_GLUTPostRedisplay(void)
{
    glut_redisplay = TRUE;
}

/* until the window is closed (GLUT's never returns; this one does then) */
static void mgl_GLUTMainLoop(void)
{
    struct mgl_context *c = CTX;
    ULONG buttons = 0;
    LONG w = 0, h = 0;

    if (!c)
        return;
    for (;;) {
        if (!all_input(c, &buttons))
            break;
        if (c->s.window && !c->s.fixed_size) {
            window_area(&c->s);
        }
        if (w != c->s.width || h != c->s.height) {
            w = c->s.width;
            h = c->s.height;
            if (glut_reshape)
                glut_reshape((int)w, (int)h);
            else
                mgl_glViewport(c, 0, 0, (ULONG)w, (ULONG)h);
            glut_redisplay = TRUE;
        }
        if (glut_redisplay && glut_display) {
            glut_redisplay = FALSE;
            glut_display();
        }
        if (glut_idle)
            glut_idle();
        else if (!glut_redisplay && c->s.window)
            WaitPort(c->s.window->UserPort);
        c = CTX;
        if (!c)
            break;
    }
}

static LONG elapsed_ms(void)
{
    struct timeval now;

    if (!timer.open)
        return 0;
    GetSysTime(&now);
    return (LONG)((now.tv_secs - timer.start.tv_secs) * 1000 + ((LONG)now.tv_micro - (LONG)timer.start.tv_micro) / 1000);
}

static int mgl_GLUTGet(ULONG what)
{
    struct mgl_context *c = CTX;

    switch (what) {
    case GLUT_WINDOW_X: return c && c->s.window ? c->s.window->LeftEdge : 0;
    case GLUT_WINDOW_Y: return c && c->s.window ? c->s.window->TopEdge : 0;
    case GLUT_WINDOW_WIDTH: return c ? c->s.width : 0;
    case GLUT_WINDOW_HEIGHT: return c ? c->s.height : 0;
    case GLUT_WINDOW_BUFFER_SIZE: return 32;
    case GLUT_WINDOW_STENCIL_SIZE: return 8;
    case GLUT_WINDOW_DEPTH_SIZE: return 24;
    case GLUT_WINDOW_RED_SIZE:
    case GLUT_WINDOW_GREEN_SIZE:
    case GLUT_WINDOW_BLUE_SIZE:
    case GLUT_WINDOW_ALPHA_SIZE: return 8;
    case GLUT_WINDOW_DOUBLEBUFFER:
    case GLUT_WINDOW_RGBA: return 1;
    case GLUT_SCREEN_WIDTH: return c && c->s.window ? c->s.window->WScreen->Width : 640;
    case GLUT_SCREEN_HEIGHT: return c && c->s.window ? c->s.window->WScreen->Height : 480;
    case GLUT_INIT_WINDOW_X: return glut.x;
    case GLUT_INIT_WINDOW_Y: return glut.y;
    case GLUT_INIT_WINDOW_WIDTH: return glut.width;
    case GLUT_INIT_WINDOW_HEIGHT: return glut.height;
    case GLUT_INIT_DISPLAY_MODE: return (int)glut.mode;
    case GLUT_ELAPSED_TIME: return elapsed_ms();
    default: return -1;
    }
}

static LONG number(const char **s)
{
    LONG n = -1;

    while (**s >= '0' && **s <= '9')
        n = (n < 0 ? 0 : n * 10) + *(*s)++ - '0';
    return n;
}

/* "WxH:D@R", every part optional */
static void mgl_GLUTGameModeString(const char *s)
{
    LONG n;

    if (!s)
        return;
    if ((n = number(&s)) > 0)
        glut.game_width = n;
    if (*s == 'x' && (++s, n = number(&s)) > 0)
        glut.game_height = n;
    if (*s == ':' && (++s, n = number(&s)) > 0)
        glut.game_depth = n;
    if (*s == '@' && (++s, n = number(&s)) > 0)
        glut.game_rate = n;
}

static int mgl_GLUTEnterGameMode(void)
{
    ULONG depth = choose.depth;
    struct mgl_context *c;

    glut_timer();
    choose.depth = (ULONG)glut.game_depth;
    c = context_on_mode(best_mode(glut.game_width, glut.game_height), 0, 0, glut.game_width, glut.game_height);
    choose.depth = depth;
    if (!c)
        return 0;
    glut.game_active = TRUE;
    glut_redisplay = TRUE;
    return 1;
}

static void mgl_GLUTLeaveGameMode(void)
{
    if (glut.game_active && CTX)
        destroy(CTX);
    glut.game_active = FALSE;
}

static int mgl_GLUTGameModeGet(ULONG what)
{
    switch (what) {
    case GLUT_GAME_MODE_ACTIVE: return glut.game_active;
    case GLUT_GAME_MODE_POSSIBLE: return best_mode(glut.game_width, glut.game_height) != (ULONG)INVALID_ID;
    case GLUT_GAME_MODE_WIDTH: return glut.game_width;
    case GLUT_GAME_MODE_HEIGHT: return glut.game_height;
    case GLUT_GAME_MODE_PIXEL_DEPTH: return glut.game_depth;
    case GLUT_GAME_MODE_REFRESH_RATE: return glut.game_rate;
    case GLUT_GAME_MODE_DISPLAY_CHANGED: return glut.game_active;
    default: return -1;
    }
}

static void mgl_GLUTSolidCube(double size)
{
    static const signed char normals[6][3] = {{-1, 0, 0}, {0, 1, 0}, {1, 0, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const UBYTE faces[6][4] = {{0, 1, 2, 3}, {3, 2, 6, 7}, {7, 6, 5, 4}, {4, 5, 1, 0}, {5, 6, 2, 1},
                                      {7, 4, 0, 3}};
    struct mgl_context *c = CTX;
    float v[8][3], h = (float)size / 2;

    if (!c)
        return;
    for (int i = 0; i < 8; ++i) {
        v[i][0] = i == 0 || i == 1 || i == 2 || i == 3 ? -h : h;
        v[i][1] = i == 0 || i == 1 || i == 4 || i == 5 ? -h : h;
        v[i][2] = i == 0 || i == 3 || i == 4 || i == 7 ? -h : h;
    }
    for (int f = 5; f >= 0; --f) {
        mgl_glBegin(c, GL_QUADS);
        mgl_glNormal3f(c, normals[f][0], normals[f][1], normals[f][2]);
        for (int k = 0; k < 4; ++k)
            mgl_glVertex3fv(c, v[faces[f][k]]);
        mgl_glEnd(c);
    }
}

static void mgl_GLUTSolidSphere(double radius, LONG slices, LONG stacks)
{
    struct quadric q = {GLU_SMOOTH, GLU_FILL, GLU_OUTSIDE, FALSE, 0};

    mgl_GLUSphere(&q, radius, slices, stacks);
}

static void mgl_GLUTSolidCone(double base_r, double height, LONG slices, LONG stacks)
{
    struct quadric q = {GLU_SMOOTH, GLU_FILL, GLU_OUTSIDE, FALSE, 0};
    struct quadric bottom = {GLU_SMOOTH, GLU_FILL, GLU_INSIDE, FALSE, 0};

    mgl_GLUCylinder(&q, base_r, 0.0, height, slices, stacks);
    mgl_GLUDisk(&bottom, 0.0, base_r, slices, 1);
}

static void mgl_GLUTSolidTorus(double inner, double outer, LONG sides, LONG rings)
{
    struct mgl_context *c = CTX;

    if (!c || sides < 3 || rings < 3)
        return;
    for (LONG i = 0; i < rings; ++i) {
        double t0 = 2 * PI * i / rings, t1 = 2 * PI * (i + 1) / rings;

        mgl_glBegin(c, GL_QUAD_STRIP);
        for (LONG j = 0; j <= sides; ++j) {
            double p = 2 * PI * (j == sides ? 0 : j) / sides;
            float cp = (float)m_cos(p), sp = (float)m_sin(p);
            float r = (float)(outer + inner * cp);

            mgl_glNormal3f(c, (float)m_cos(t1) * cp, (float)m_sin(t1) * cp, sp);
            mgl_glVertex3f(c, (float)m_cos(t1) * r, (float)m_sin(t1) * r, (float)inner * sp);
            mgl_glNormal3f(c, (float)m_cos(t0) * cp, (float)m_sin(t0) * cp, sp);
            mgl_glVertex3f(c, (float)m_cos(t0) * r, (float)m_sin(t0) * r, (float)inner * sp);
        }
        mgl_glEnd(c);
    }
}

/* a dodecahedron of radius sqrt(3): its corners (+-1, +-1, +-1),
 * (0, +-1/phi, +-phi), (+-1/phi, +-phi, 0), (+-phi, 0, +-1/phi) */
static void mgl_GLUTSolidDodecahedron(void)
{
    static const signed char corners[20][3] = {
        {1, 1, 1}, {1, 1, -1}, {1, -1, 1}, {1, -1, -1}, {-1, 1, 1}, {-1, 1, -1}, {-1, -1, 1}, {-1, -1, -1},
        {0, 2, 3}, {0, 2, -3}, {0, -2, 3}, {0, -2, -3},     /* 2: 1/phi, 3: phi */
        {2, 3, 0}, {2, -3, 0}, {-2, 3, 0}, {-2, -3, 0},
        {3, 0, 2}, {3, 0, -2}, {-3, 0, 2}, {-3, 0, -2},
    };
    static const UBYTE faces[12][5] = {
        {0, 8, 10, 2, 16}, {0, 16, 17, 1, 12}, {0, 12, 14, 4, 8}, {1, 17, 3, 11, 9}, {1, 9, 5, 14, 12},
        {2, 10, 6, 15, 13}, {2, 13, 3, 17, 16}, {3, 13, 15, 7, 11}, {4, 14, 5, 19, 18}, {4, 18, 6, 10, 8},
        {5, 9, 11, 7, 19}, {6, 18, 19, 7, 15},
    };
    struct mgl_context *c = CTX;
    const float phi = 1.6180340f, value[4] = {0, 1, 1 / phi, phi};
    float v[20][3];

    if (!c)
        return;
    for (int i = 0; i < 20; ++i)
        for (int k = 0; k < 3; ++k) {
            int n = corners[i][k];

            v[i][k] = n < 0 ? -value[-n] : value[n];
        }
    for (int f = 0; f < 12; ++f) {
        float n[3] = {0, 0, 0}, a[3], b[3];
        const float *p0 = v[faces[f][0]], *p1 = v[faces[f][1]], *p2 = v[faces[f][2]];

        for (int k = 0; k < 3; ++k) {
            a[k] = p1[k] - p0[k];
            b[k] = p2[k] - p0[k];
        }
        cross(a, b, n);
        normalize(n);
        /* outwards */
        if (n[0] * p0[0] + n[1] * p0[1] + n[2] * p0[2] < 0) {
            n[0] = -n[0];
            n[1] = -n[1];
            n[2] = -n[2];
            mgl_glBegin(c, GL_POLYGON);
            mgl_glNormal3fv(c, n);
            for (int k = 4; k >= 0; --k)
                mgl_glVertex3fv(c, v[faces[f][k]]);
        } else {
            mgl_glBegin(c, GL_POLYGON);
            mgl_glNormal3fv(c, n);
            for (int k = 0; k < 5; ++k)
                mgl_glVertex3fv(c, v[faces[f][k]]);
        }
        mgl_glEnd(c);
    }
}

#undef CTX

/* ---- the dispatch table ---- */

static const struct {
    ULONG abi_version, struct_size, backend_flags, reserved;
    struct mgl_context **current;
    APTR entries[MGL_ENTRIES];
} dispatch = {
    5, 20 + 4 * MGL_ENTRIES, 0, 0, &current_context,
    {
#include "mgl_table.auto.h"     /* second: the entries */
    },
};

static const void *MiniGLGetDispatchTable(void)
{
    return &dispatch;
}

/* ---- the library ---- */

#define R(reg) __asm(#reg)

static struct Library *LibOpen(struct MglBase *b R(a6))
{
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static void close_libraries(void)
{
    if (timer.open)
        CloseDevice(&timer.request.tr_node);
    timer.open = FALSE;
    if (Warp3DBase)
        CloseLibrary(Warp3DBase);
    if (P96Base)
        CloseLibrary(P96Base);
    if (UtilityBase)
        CloseLibrary(UtilityBase);
    if (IntuitionBase)
        CloseLibrary(&IntuitionBase->LibNode);
    if (GfxBase)
        CloseLibrary(&GfxBase->LibNode);
    if (DOSBase)
        CloseLibrary(&DOSBase->dl_lib);
}

static BPTR expunge(struct MglBase *b)
{
    BPTR segments;

    if (b->library.lib_OpenCnt) {
        b->library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    segments = b->segments;
    Remove(&b->library.lib_Node);
    close_libraries();
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct MglBase *b R(a6))
{
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct MglBase *b R(a6))
{
    return expunge(b);
}

static ULONG LibNull(void)
{
    return 0;
}

static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull, MiniGLGetDispatchTable, (APTR)-1,
};

/* W3D_CheckDriver: loads warp3d.elf and says whether the renderer is there */
static ULONG check_driver(void)
{
    register ULONG d0 __asm("d0");
    register struct Library *a6 __asm("a6") = Warp3DBase;

    __asm volatile("jsr -54(%%a6)" : "=r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return d0;
}

/* warp3d.elf, through Warp3D.library, the first time a context is made: in
 * the program's task, as loading it (a slowcall) cannot be done in
 * LibInit, under ramlib. */
static int native_ready(void)
{
    struct amithlon_gl_entry *entry;

    if (native_state)
        return native_state > 0;
    native_state = -1;
    if (check_driver() != W3D_DRIVER_3DHW) {
        base->failed = FAILED_NATIVE;
        return 0;
    }
    entry = (struct amithlon_gl_entry *)((UBYTE *)Warp3DBase + AMITHLON_GL_OFFSET);
    if (entry->magic != AMITHLON_GL_MAGIC || entry->version < AMITHLON_GL_VERSION || !entry->es) {
        base->failed = FAILED_MAGIC;
        return 0;       /* not Amithlon's Warp3D.library, or an older one */
    }
    native_control = (native_fn)entry->control;
    mgl_native = (native_fn)entry->es;
    native_state = 1;
    return 1;
}

static struct Library *LibInit(struct MglBase *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
{
    SysBase = exec;
    base = b;
    surface_failed = &b->failed;
    b->segments = segments;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = VERSION;
    b->library.lib_Revision = REVISION;
    b->library.lib_IdString = (APTR)id;
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    P96Base = OpenLibrary("Picasso96API.library", 2);
    Warp3DBase = OpenLibrary("Warp3D.library", 3);
    if (!DOSBase || !GfxBase || !IntuitionBase || !UtilityBase || !P96Base || !Warp3DBase) {
        close_libraries();
        FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
        return 0;
    }
    return &b->library;
}

static const ULONG init_table[4] = {sizeof(struct MglBase), (ULONG)functions, 0, (ULONG)LibInit};

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
