/* SPDX-License-Identifier: MIT */
/* agl.library for Amithlon: the OpenGL 1.2 of StormMESA 3.1 for 68k
 * programs, drawn by the PC's graphics card. A new implementation of
 * StormMESA's library interface (agl.lvo), not derived from StormMESA.
 *
 * The GL functions are stubs (agl_stubs.auto.s, generated): each saves the
 * registers into a frame and calls warp3d.elf's GL client, which Amithlon's
 * Warp3D.library loaded (include/amithlon_gl_lib.h). This file has the
 * rest: the library, the AmigaMesa* functions (contexts on windows,
 * rastports and screens), glGetString, and presenting the picture.
 *
 * A context draws on the PC into a picture of its own; AmigaMesaSwapBuffers
 * (and glFlush/glFinish of a single-buffered context) has it written into
 * a bitmap of the context, in the screen's pixel format, which is then
 * copied into the window or rastport with BltBitMapRastPort, so that the
 * layers library clips it as any other drawing.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <graphics/view.h>

#include "../../include/amithlon_gl_lib.h"
#include "../../include/amithlon_gl_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "agl_table.auto.h"     /* first: the stubs' declarations, AGL_NUMBER_* */

#define VERSION 4
#define REVISION 0
#define R(reg) __asm(#reg)

/* The file starts here: run as a program, it only returns. */
int start(void)
{
    return -1;
}

static const char name[] = "agl.library";
static const char id[] = "agl.library 4.0 (26.12.2026) Amithlon, OpenGL through Mesa\r\n";

struct ExecBase *SysBase;
struct GfxBase *GfxBase;
struct Library *UtilityBase;
static struct Library *Warp3DBase, *P96Base;

struct AglBase {
    struct Library library;
    UWORD pad;
    BPTR segments;
    ULONG callback;             /* registerGL */
    ULONG failed;               /* at 44: why the last context could not be made (FAILED_*), for tests */
};

#define FAILED_NATIVE 1         /* no warp3d.elf through Warp3D.library */
#define FAILED_MAGIC 2          /* a Warp3D.library that is not Amithlon's */
#define FAILED_RASTPORT 3
#define FAILED_SIZE 4
#define FAILED_BITMAP 5         /* no Picasso96 bitmap like the rastport's */
#define FAILED_FORMAT 6
#define FAILED_CONTEXT 7        /* the renderer made none */
static struct AglBase *base;

typedef unsigned int (*native_fn)(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"),
                                  unsigned int d2 __asm("d2"));
static unsigned int no_native(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"), unsigned int d2 __asm("d2"))
{
    return 0;
}

/* Until a context has been made there is no warp3d.elf: GL calls do nothing */
static native_fn native_control = no_native;
native_fn agl_native = no_native;           /* the stubs call it */
static int native_state;                    /* 0 not tried, 1 there, -1 not to be had */

static int native_ready(void);

/* ---- the stubs' common part ---- */

/* On entry the stub has pushed d0-d7/a0-a6 and put its number into d0.w.
 * The frame for warp3d.elf: fp0..fp5 as doubles, then those registers. */
__asm__(
    "\t.text\n"
    "\t.even\n"
    "\t.globl\t_agl_common_stub\n"
    "_agl_common_stub:\n"
    "\tfmove.d\t%fp5,-(%sp)\n"
    "\tfmove.d\t%fp4,-(%sp)\n"
    "\tfmove.d\t%fp3,-(%sp)\n"
    "\tfmove.d\t%fp2,-(%sp)\n"
    "\tfmove.d\t%fp1,-(%sp)\n"
    "\tfmove.d\t%fp0,-(%sp)\n"
    "\tmove.l\t%sp,%d1\n"
    "\tand.l\t#0xffff,%d0\n"
    "\tmove.l\t_agl_native,%a0\n"
    "\tjsr\t(%a0)\n"
    "\tlea\t48(%sp),%sp\n"
    "\tmove.l\t%d0,(%sp)\n"
    "\tmovem.l\t(%sp)+,%d0-%d7/%a0-%a6\n"
    "\trts\n");

/* gln_control with up to nine longwords */
static ULONG control(ULONG op, const ULONG *args)
{
    return native_control(op, (ULONG)args, 0);
}

/* ---- Picasso96 ---- */

#define P96BMA_MEMORY 3
#define P96BMA_BYTESPERROW 4
#define P96BMA_RGBFORMAT 7
#define P96BMA_ISP96 8

struct RenderInfo {
    APTR Memory;
    WORD BytesPerRow, pad;
    ULONG RGBFormat;
};

static ULONG p96GetBitMapAttr(struct BitMap *bitmap, ULONG attribute)
{
    register ULONG d0 __asm("d0") = attribute;
    register struct BitMap *a0 __asm("a0") = bitmap;
    register struct Library *a6 __asm("a6") = P96Base;

    __asm volatile("jsr -42(%%a6)" : "+r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    return d0;
}

static ULONG p96LockBitMap(struct BitMap *bitmap, struct RenderInfo *info)
{
    register ULONG d0 __asm("d0") = sizeof(*info);
    register struct BitMap *a0 __asm("a0") = bitmap;
    register struct RenderInfo *a1 __asm("a1") = info;
    register struct Library *a6 __asm("a6") = P96Base;

    __asm volatile("jsr -48(%%a6)" : "+r"(d0), "+r"(a0), "+r"(a1) : "r"(a6) : "d1", "cc", "memory");
    return d0;
}

static void p96UnlockBitMap(struct BitMap *bitmap, ULONG held)
{
    register ULONG d0 __asm("d0") = held;
    register struct BitMap *a0 __asm("a0") = bitmap;
    register struct Library *a6 __asm("a6") = P96Base;

    __asm volatile("jsr -54(%%a6)" : "+r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
}

/* RGBFB_* (Picasso96's pixel formats, 1 .. 13) as W3D_FMT_* */
static const ULONG formats[14] = {
    0, W3D_FMT_CLUT, W3D_FMT_R8G8B8, W3D_FMT_B8G8R8, W3D_FMT_R5G6B5PC, W3D_FMT_R5G5B5PC, W3D_FMT_A8R8G8B8,
    W3D_FMT_A8B8G8R8, W3D_FMT_R8G8B8A8, W3D_FMT_B8G8R8A8, W3D_FMT_R5G6B5, W3D_FMT_R5G5B5, W3D_FMT_B5G6R5PC,
    W3D_FMT_B5G5R5PC,
};

/* ---- StormMESA's structures (GL/Amigamesa.h); programs read ->buffer ---- */

#define AMA_Dummy (TAG_USER + 32)
#define AMA_Left (AMA_Dummy + 0x0001)
#define AMA_Bottom (AMA_Dummy + 0x0002)
#define AMA_Width (AMA_Dummy + 0x0003)
#define AMA_Height (AMA_Dummy + 0x0004)
#define AMA_DrawMode (AMA_Dummy + 0x0005)
#define AMA_Screen (AMA_Dummy + 0x0006)
#define AMA_Window (AMA_Dummy + 0x0007)
#define AMA_RastPort (AMA_Dummy + 0x0008)
#define AMA_DoubleBuf (AMA_Dummy + 0x0030)
#define AMA_RGBMode (AMA_Dummy + 0x0031)
#define AMA_AlphaFlag (AMA_Dummy + 0x0032)
#define AMA_Forbid3DHW (AMA_Dummy + 0x0033)
#define AMA_Fullscreen (AMA_Dummy + 0x0034)
#define AMA_DirectRender (AMA_Dummy + 0x0035)
#define AMA_TwoBuffers (AMA_Dummy + 0x0036)
#define AMA_Fast (AMA_Dummy + 0x0037)
#define AMA_VeryFast (AMA_Dummy + 0x0038)
#define AMA_NoDepth (AMA_Dummy + 0x0039)
#define AMA_NoStencil (AMA_Dummy + 0x003a)
#define AMA_NoAccum (AMA_Dummy + 0x003b)
#define AMA_Visual (AMA_Dummy + 0x0041)
#define AMA_Buffer (AMA_Dummy + 0x0042)
#define AMA_WindowID (AMA_Dummy + 0x0043)

#define GL_DEPTH_BITS 0x0D56
#define GL_STENCIL_BITS 0x0D57
#define GL_RED_BITS 0x0D52
#define GL_GREEN_BITS 0x0D53
#define GL_BLUE_BITS 0x0D54
#define GL_ALPHA_BITS 0x0D55
#define GL_INDEX_BITS 0x0D51
#define GL_ACCUM_RED_BITS 0x0D58
#define GL_ACCUM_GREEN_BITS 0x0D59
#define GL_ACCUM_BLUE_BITS 0x0D5A
#define GL_ACCUM_ALPHA_BITS 0x0D5B
#define GL_DOUBLEBUFFER 0x0C32
#define GL_RGBA_MODE 0x0C31
#define GL_STEREO 0x0C33
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03

struct amigamesa_visual {
    void *gl_visual;
    UBYTE db_flag, rgb_flag, alpha_flag, pad;
    ULONG depth, stencil, accum;
};

struct amigamesa_buffer {
    void *gl_buffer;
};

struct amigamesa_context {
    /* as StormMESA has them */
    void *gl_ctx;                       /* here: the context's number on the PC */
    struct amigamesa_visual *visual;
    struct amigamesa_buffer *buffer;
    struct amigamesa_context *share;
    ULONG flags;
    ULONG pixel, clearpixel;
    struct Window *window;
    struct RastPort *front_rp, *back_rp;
    LONG swap_counter;
    UBYTE *front_array;
    struct RastPort *rp;
    /* ours */
    struct amigamesa_buffer own_buffer;
    ULONG id;
    LONG left, bottom, width, height;   /* the drawing area in the rastport, from its bottom left */
    BOOL fixed_size;                    /* the program gave the size */
    struct Screen *screen;              /* AMA_Screen */
    struct BitMap *bitmap;              /* the picture, before it goes into the rastport */
    ULONG format;                       /* the bitmap's W3D_FMT_* */
    /* on a colour-mapped screen, the picture as pens instead: */
    struct ColorMap *colormap;          /* whose pens */
    UBYTE pens[256];                    /* for RGB 3-3-2 */
    BOOL have_pens;
    UBYTE *argb, *chunky;               /* AllocVec'ed */
    ULONG chunky_row;
};

#define FLAG_OWNVISUAL 0x01
#define FLAG_OWNBUFFER 0x02
#define FLAG_FORBID3DHW 0x04
#define FLAG_FULLSCREEN 0x08

static struct amigamesa_context *current;

/* ---- sizes and bitmaps ---- */

/* The rastport's height, for turning AMA_Bottom into a row */
static LONG rastport_height(struct amigamesa_context *c)
{
    if (c->window)
        return (c->window->Flags & WFLG_GIMMEZEROZERO) ? c->window->GZZHeight : c->window->Height;
    if (c->rp && c->rp->BitMap)
        return c->rp->BitMap->Rows;
    return c->height;
}

/* Left, bottom, width and height from a window, when the program does not give them */
static void window_area(struct amigamesa_context *c)
{
    struct Window *w = c->window;

    if (!w || c->fixed_size)
        return;
    if (w->Flags & WFLG_GIMMEZEROZERO) {
        c->left = 0;
        c->bottom = 0;
        c->width = w->GZZWidth;
        c->height = w->GZZHeight;
    } else {
        c->left = w->BorderLeft;
        c->bottom = w->BorderBottom;
        c->width = w->Width - w->BorderLeft - w->BorderRight;
        c->height = w->Height - w->BorderTop - w->BorderBottom;
    }
    if (c->width < 1)
        c->width = 1;
    if (c->height < 1)
        c->height = 1;
}

static void free_bitmap(struct amigamesa_context *c)
{
    if (c->bitmap) {
        WaitBlit();
        FreeBitMap(c->bitmap);
    }
    c->bitmap = 0;
    if (c->argb)
        FreeVec(c->argb);
    if (c->chunky)
        FreeVec(c->chunky);
    c->argb = c->chunky = 0;
}

static void free_pens(struct amigamesa_context *c)
{
    if (c->have_pens)
        for (int i = 0; i < 256; ++i)
            ReleasePen(c->colormap, c->pens[i]);
    c->have_pens = FALSE;
}

/* The screen's colour map, for a rastport of 8 bits or fewer */
static struct ColorMap *colormap_of(struct amigamesa_context *c)
{
    if (c->window)
        return c->window->WScreen->ViewPort.ColorMap;
    if (c->screen)
        return c->screen->ViewPort.ColorMap;
    return 0;
}

/* Pens for 256 colours, RGB 3-3-2, the nearest the screen has or can give */
static int get_pens(struct amigamesa_context *c)
{
    static const struct TagItem tags[] = {{OBP_Precision, PRECISION_IMAGE}, {TAG_DONE, 0}};
    struct ColorMap *map = colormap_of(c);

    if (c->have_pens && map == c->colormap)
        return 1;
    free_pens(c);
    if (!map)
        return 0;
    c->colormap = map;
    for (int i = 0; i < 256; ++i) {
        ULONG r = (ULONG)((i >> 5) * 255 / 7), g = (ULONG)((i >> 2 & 7) * 255 / 7), b = (ULONG)((i & 3) * 255 / 3);
        LONG pen = ObtainBestPenA(map, r * 0x01010101u, g * 0x01010101u, b * 0x01010101u, (struct TagItem *)tags);

        if (pen < 0) {
            while (--i >= 0)
                ReleasePen(map, c->pens[i]);
            return 0;
        }
        c->pens[i] = (UBYTE)pen;
    }
    c->have_pens = TRUE;
    return 1;
}

/* Buffers for the picture as pens */
static int make_chunky(struct amigamesa_context *c)
{
    free_bitmap(c);
    if (!get_pens(c)) {
        base->failed = FAILED_BITMAP;
        return 0;
    }
    c->chunky_row = ((ULONG)c->width + 15) & ~15u;
    c->argb = AllocVec((ULONG)c->width * (ULONG)c->height * 4, MEMF_PUBLIC);
    c->chunky = AllocVec(c->chunky_row * (ULONG)c->height, MEMF_PUBLIC);
    if (!c->argb || !c->chunky) {
        free_bitmap(c);
        base->failed = FAILED_BITMAP;
        return 0;
    }
    c->format = W3D_FMT_CLUT;
    return 1;
}

/* The context's bitmap, the size of its area, like the rastport's (in
 * video memory, a friend of its bitmap); 0 if it cannot be had. */
static int make_bitmap(struct amigamesa_context *c)
{
    struct BitMap *friend = c->rp ? c->rp->BitMap : 0;
    ULONG depth = friend ? GetBitMapAttr(friend, BMA_DEPTH) : 16, rgb;

    if (depth <= 8)
        return make_chunky(c);
    free_bitmap(c);
    c->bitmap = AllocBitMap((ULONG)c->width, (ULONG)c->height, depth, BMF_MINPLANES | BMF_DISPLAYABLE, friend);
    if (!c->bitmap) {
        base->failed = FAILED_BITMAP;
        return 0;
    }
    if (!P96Base || !p96GetBitMapAttr(c->bitmap, P96BMA_ISP96)) {
        base->failed = FAILED_BITMAP;
        free_bitmap(c);
        return 0;
    }
    rgb = p96GetBitMapAttr(c->bitmap, P96BMA_RGBFORMAT);
    c->format = rgb < 14 ? formats[rgb] : 0;
    if (!c->format || c->format == W3D_FMT_CLUT) {
        base->failed = FAILED_FORMAT;
        free_bitmap(c);
        return 0;
    }
    return 1;
}

static void make_current_size(struct amigamesa_context *c)
{
    ULONG args[3] = {c->id, (ULONG)c->width, (ULONG)c->height};

    control(GLN_CURRENT, args);
}

/* The picture into the rastport */
static void present(struct amigamesa_context *c)
{
    struct RenderInfo info;
    ULONG lock, args[9];
    LONG top;

    if (!c->rp)
        return;
    if (c->window && !c->fixed_size) {
        LONG w = c->width, h = c->height;

        window_area(c);
        if (w != c->width || h != c->height) {
            /* the window changed its size: a new picture, as StormMESA's
             * buffers follow the window */
            if (!make_bitmap(c))
                return;
            make_current_size(c);
        }
    }
    top = rastport_height(c) - c->bottom - c->height;
    if (c->chunky) {
        args[0] = (ULONG)c->argb;
        args[1] = (ULONG)c->chunky;
        args[2] = c->chunky_row;
        args[3] = (ULONG)c->pens;
        args[4] = (ULONG)c->width;
        args[5] = (ULONG)c->height;
        if (control(GLN_SWAP_PENS, args))
            WriteChunkyPixels(c->rp, (ULONG)c->left, (ULONG)top, (ULONG)(c->left + c->width - 1),
                              (ULONG)(top + c->height - 1), c->chunky, (LONG)c->chunky_row);
        return;
    }
    if (!c->bitmap)
        return;
    lock = p96LockBitMap(c->bitmap, &info);
    args[0] = (ULONG)info.Memory;
    args[1] = (ULONG)(UWORD)info.BytesPerRow;
    args[2] = c->format;
    args[3] = 0;
    args[4] = 0;
    args[5] = (ULONG)c->width;
    args[6] = (ULONG)c->height;
    args[7] = 0;
    args[8] = 0;
    control(GLN_SWAP, args);
    p96UnlockBitMap(c->bitmap, lock);
    BltBitMapRastPort(c->bitmap, 0, 0, c->rp, c->left, top, c->width, c->height, 0xc0);
}

/* ---- the AmigaMesa functions ---- */

static void registerGL(ULONG *what R(a0))
{
    base->callback = what ? what[1] : 0;
}

static struct amigamesa_visual *new_visual(struct TagItem *tags)
{
    struct amigamesa_visual *v = AllocVec(sizeof(*v), MEMF_PUBLIC | MEMF_CLEAR);

    if (!v)
        return 0;
    v->db_flag = GetTagData(AMA_DoubleBuf, FALSE, tags) != 0;
    v->rgb_flag = GetTagData(AMA_RGBMode, TRUE, tags) != 0;
    v->alpha_flag = GetTagData(AMA_AlphaFlag, FALSE, tags) != 0;
    v->depth = GetTagData(AMA_NoDepth, FALSE, tags) ? 0 : 24;
    v->stencil = GetTagData(AMA_NoStencil, FALSE, tags) ? 0 : 8;
    v->accum = GetTagData(AMA_NoAccum, FALSE, tags) ? 0 : 16;
    return v;
}

static struct amigamesa_visual *AmigaMesaCreateVisual(struct TagItem *tags R(a0))
{
    return new_visual(tags);
}

static void AmigaMesaDestroyVisual(struct amigamesa_visual *v R(a0))
{
    if (v)
        FreeVec(v);
}

static void AmigaMesaDestroyContext(struct amigamesa_context *c R(a0))
{
    ULONG args[1];

    if (!c)
        return;
    if (current == c) {
        ULONG none[3] = {0, 0, 0};

        control(GLN_CURRENT, none);
        current = 0;
    }
    if (c->id) {
        args[0] = c->id;
        control(GLN_FREE, args);
    }
    free_bitmap(c);
    free_pens(c);
    if (c->flags & FLAG_OWNVISUAL)
        AmigaMesaDestroyVisual(c->visual);
    FreeVec(c);
}

static void set_rast(struct amigamesa_context *c, struct TagItem *tags)
{
    struct Window *w = (struct Window *)GetTagData(AMA_Window, 0, tags);
    struct RastPort *rp = (struct RastPort *)GetTagData(AMA_RastPort, 0, tags);

    c->window = w;
    c->rp = w ? w->RPort : rp;
}

static struct amigamesa_context *AmigaMesaCreateContext(struct TagItem *tags R(a0))
{
    struct amigamesa_context *c = AllocVec(sizeof(*c), MEMF_PUBLIC | MEMF_CLEAR);
    struct Screen *screen;
    ULONG args[3], flags = 0;

    if (!c)
        return 0;
    if (!native_ready())
        goto fail;
    set_rast(c, tags);
    screen = (struct Screen *)GetTagData(AMA_Screen, 0, tags);
    c->screen = screen;
    if (!c->rp && screen)
        c->rp = &screen->RastPort;
    if (!c->rp) {
        base->failed = FAILED_RASTPORT;
        goto fail;
    }
    c->visual = (struct amigamesa_visual *)GetTagData(AMA_Visual, 0, tags);
    if (!c->visual) {
        c->visual = new_visual(tags);
        if (!c->visual)
            goto fail;
        c->flags |= FLAG_OWNVISUAL;
    }
    if (GetTagData(AMA_Fullscreen, FALSE, tags))
        c->flags |= FLAG_FULLSCREEN;
    c->buffer = &c->own_buffer;
    c->own_buffer.gl_buffer = c;
    c->front_rp = c->rp;
    window_area(c);
    if (!c->window) {
        c->left = 0;
        c->bottom = 0;
        c->width = c->rp->BitMap ? (LONG)GetBitMapAttr(c->rp->BitMap, BMA_WIDTH) : 320;
        c->height = c->rp->BitMap ? c->rp->BitMap->Rows : 200;
    }
    c->left = (LONG)GetTagData(AMA_Left, (ULONG)c->left, tags);
    c->bottom = (LONG)GetTagData(AMA_Bottom, (ULONG)c->bottom, tags);
    if (GetTagData(AMA_Width, 0, tags) || GetTagData(AMA_Height, 0, tags)) {
        c->width = (LONG)GetTagData(AMA_Width, (ULONG)c->width, tags);
        c->height = (LONG)GetTagData(AMA_Height, (ULONG)c->height, tags);
        c->fixed_size = TRUE;
    }
    if (c->width < 1 || c->height < 1) {
        base->failed = FAILED_SIZE;
        goto fail;
    }
    if (!make_bitmap(c))
        goto fail;
    if (c->visual->depth)
        flags |= R3D_GL_DEPTH;
    if (c->visual->stencil)
        flags |= R3D_GL_STENCIL;
    if (c->visual->alpha_flag)
        flags |= R3D_GL_ALPHA;
    args[0] = R3D_GL_API_COMPAT;
    args[1] = flags;
    args[2] = 0;
    {
        struct amigamesa_context *share = (struct amigamesa_context *)GetTagData(AMA_Dummy + 0x0044, 0, tags);

        (void)share;
    }
    c->id = control(GLN_NEW, args);
    if (!c->id) {
        base->failed = FAILED_CONTEXT;
        goto fail;
    }
    base->failed = 0;
    c->gl_ctx = (void *)c->id;
    return c;
fail:
    AmigaMesaDestroyContext(c);
    return 0;
}

static void AmigaMesaMakeCurrent(struct amigamesa_context *c R(a0), struct amigamesa_buffer *b R(a1))
{
    (void)b;
    current = c;
    if (c) {
        make_current_size(c);
    } else {
        ULONG none[3] = {0, 0, 0};

        control(GLN_CURRENT, none);
    }
}

static void AmigaMesaSwapBuffers(struct amigamesa_context *c R(a0))
{
    if (!c)
        return;
    if (c != current)
        AmigaMesaMakeCurrent(c, c->buffer);
    present(c);
}

static void AmigaMesaSetOneColor(struct amigamesa_context *c R(a0), LONG index R(d0))
{
    /* colour index mode is not drawn: contexts are RGBA */
    (void)c;
    (void)index;
}

static void AmigaMesaSetRast(struct amigamesa_context *c R(a0), struct TagItem *tags R(a1))
{
    if (!c)
        return;
    set_rast(c, tags);
    c->front_rp = c->rp;
    if (!c->rp)
        return;
    if (c->window)
        window_area(c);
    if (make_bitmap(c) && current == c)
        make_current_size(c);
}

static void AmigaMesaGetConfig(struct amigamesa_visual *v R(a0), ULONG what R(d0), LONG *value R(a1))
{
    LONG answer = 0;

    if (!v || !value)
        return;
    switch (what) {
    case GL_STENCIL_BITS: answer = (LONG)v->stencil; break;
    case GL_DEPTH_BITS: answer = (LONG)v->depth; break;
    case GL_RED_BITS: case GL_GREEN_BITS: case GL_BLUE_BITS: answer = 8; break;
    case GL_ALPHA_BITS: answer = v->alpha_flag ? 8 : 0; break;
    case GL_INDEX_BITS: answer = 0; break;
    case GL_ACCUM_RED_BITS: case GL_ACCUM_GREEN_BITS: case GL_ACCUM_BLUE_BITS: case GL_ACCUM_ALPHA_BITS:
        answer = 0;     /* there is no accumulation buffer */
        break;
    case GL_DOUBLEBUFFER: answer = v->db_flag; break;
    case GL_RGBA_MODE: answer = v->rgb_flag; break;
    case GL_STEREO: answer = 0; break;
    default: break;
    }
    *value = answer;
}

/* ---- GL entries done here ---- */

static const char extensions[] =
    "GL_EXT_abgr GL_EXT_blend_color GL_EXT_blend_minmax GL_EXT_blend_logic_op GL_EXT_blend_subtract "
    "GL_EXT_polygon_offset GL_EXT_vertex_array GL_EXT_texture_object GL_EXT_texture3D GL_EXT_paletted_texture "
    "GL_EXT_shared_texture_palette GL_EXT_point_parameters GL_EXT_rescale_normal GL_MESA_window_pos "
    "GL_SGIS_multitexture GL_EXT_multitexture GL_SGIS_texture_edge_clamp GL_EXT_texture_env_add";

static const char *agl_glGetString(ULONG which R(d0))
{
    switch (which) {
    case GL_VENDOR: return "Amithlon";
    case GL_RENDERER: return "Amithlon: OpenGL through Mesa on the PC";
    case GL_VERSION: return "1.2 Amithlon";
    case GL_EXTENSIONS: return extensions;
    default: return 0;
    }
}

static ULONG empty_frame[(48 + 60) / 4];

static void agl_glFinish(void)
{
    agl_native(AGL_NUMBER_glFinish, (ULONG)empty_frame, 0);
    if (current && !current->visual->db_flag)
        present(current);
    else {
        ULONG none[1] = {0};

        control(GLN_FINISH, none);
    }
}

static void agl_glFlush(void)
{
    agl_native(AGL_NUMBER_glFlush, (ULONG)empty_frame, 0);
    if (current && !current->visual->db_flag)
        present(current);
}

/* ---- the library ---- */

static struct Library *LibOpen(struct AglBase *b R(a6))
{
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static BPTR expunge(struct AglBase *b)
{
    BPTR segments;

    if (b->library.lib_OpenCnt) {
        b->library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    segments = b->segments;
    Remove(&b->library.lib_Node);
    if (P96Base)
        CloseLibrary(P96Base);
    if (Warp3DBase)
        CloseLibrary(Warp3DBase);
    CloseLibrary(UtilityBase);
    CloseLibrary(&GfxBase->LibNode);
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct AglBase *b R(a6))
{
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct AglBase *b R(a6))
{
    return expunge(b);
}

static ULONG LibNull(void)
{
    return 0;
}


static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull,
#include "agl_table.auto.h"     /* second: the table */
    (APTR)-1,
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
    if (entry->magic != AMITHLON_GL_MAGIC || entry->version < AMITHLON_GL_VERSION) {
        base->failed = FAILED_MAGIC;
        return 0;       /* not Amithlon's Warp3D.library */
    }
    native_control = (native_fn)entry->control;
    agl_native = (native_fn)entry->agl;
    native_state = 1;
    return 1;
}

static struct Library *LibInit(struct AglBase *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
{
    SysBase = exec;
    base = b;
    b->segments = segments;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = VERSION;
    b->library.lib_Revision = REVISION;
    b->library.lib_IdString = (APTR)id;
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    P96Base = OpenLibrary("Picasso96API.library", 2);
    Warp3DBase = OpenLibrary("Warp3D.library", 3);
    if (!GfxBase || !UtilityBase || !P96Base || !Warp3DBase)
        goto fail;
    return &b->library;
fail:
    if (Warp3DBase)
        CloseLibrary(Warp3DBase);
    if (P96Base)
        CloseLibrary(P96Base);
    if (UtilityBase)
        CloseLibrary(UtilityBase);
    if (GfxBase)
        CloseLibrary(&GfxBase->LibNode);
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return 0;
}

static const ULONG init_table[4] = {sizeof(struct AglBase), (ULONG)functions, 0, (ULONG)LibInit};

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
