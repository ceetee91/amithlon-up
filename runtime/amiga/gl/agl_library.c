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
#include "gl_surface.h"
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
    /* d2: the calling task's context (agl_owner: the entry of the task that
     * called last; another task's is looked up) */
    "\tmove.l\t_agl_owner,%a0\n"
    "\tmove.l\t_SysBase,%a1\n"
    "\tmove.l\t276(%a1),%a1\n"            /* ThisTask */
    "\tcmp.l\t(%a0),%a1\n"
    "\tbeq.s\t1f\n"
    "\tmovem.l\t%d0-%d1,-(%sp)\n"
    "\tjsr\t_agl_lookup\n"
    "\tmove.l\t%d0,%a0\n"
    "\tmovem.l\t(%sp)+,%d0-%d1\n"
    "1:\tmove.l\t4(%a0),%d2\n"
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
    struct gl_surface s;
};

#define FLAG_OWNVISUAL 0x01
#define FLAG_OWNBUFFER 0x02
#define FLAG_FORBID3DHW 0x04
#define FLAG_FULLSCREEN 0x08

/* The current context is each task's own, as in StormMESA: AmigaMesaMakeCurrent
 * sets it for the task that calls it, and the GL entries, which name no
 * context, are for it. (It was one for all: a second agl program's calls went
 * into the first one's context, or the other way round.) */
#define AGL_TASKS 16
struct agl_task {
    struct Task *task;
    ULONG id;                       /* the context's number on the PC, for the stubs */
    struct amigamesa_context *context;
};
static struct agl_task agl_tasks[AGL_TASKS + 1];    /* the last one: no task, no context */
struct agl_task *agl_owner = &agl_tasks[AGL_TASKS];

static struct agl_task *my_entry(void)
{
    struct Task *me = FindTask(0);

    for (int i = 0; i < AGL_TASKS; ++i)
        if (agl_tasks[i].task == me)
            return &agl_tasks[i];
    return 0;
}

/* for the stubs: the calling task's entry, which also becomes agl_owner */
struct agl_task *agl_lookup(void)
{
    struct agl_task *e = my_entry();

    if (!e)
        return &agl_tasks[AGL_TASKS];
    agl_owner = e;
    return e;
}

static struct amigamesa_context *current_of_me(void)
{
    struct agl_task *e = my_entry();

    return e ? e->context : 0;
}

static void set_current(struct amigamesa_context *c)
{
    struct agl_task *e;

    Forbid();
    e = my_entry();
    if (!e && c)
        for (int i = 0; i < AGL_TASKS && !e; ++i)
            if (!agl_tasks[i].task)
                e = &agl_tasks[i];
    if (e) {
        if (c) {
            e->context = c;
            e->id = c->s.id;
            e->task = FindTask(0);
        } else {
            if (agl_owner == e)
                agl_owner = &agl_tasks[AGL_TASKS];
            e->task = 0, e->id = 0, e->context = 0;
        }
    }
    Permit();
}

/* a context that goes away is nobody's current one */
static void forget_context(struct amigamesa_context *c)
{
    Forbid();
    for (int i = 0; i < AGL_TASKS; ++i)
        if (agl_tasks[i].context == c) {
            if (agl_owner == &agl_tasks[i])
                agl_owner = &agl_tasks[AGL_TASKS];
            agl_tasks[i].task = 0, agl_tasks[i].id = 0, agl_tasks[i].context = 0;
        }
    Permit();
}

#include "gl_surface.c"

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
    if (current_of_me() == c) {
        ULONG none[3] = {0, 0, 0};

        control(GLN_CURRENT, none);
    }
    forget_context(c);
    if (c->s.id) {
        args[0] = c->s.id;
        control(GLN_FREE, args);
    }
    free_surface(&c->s);
    if (c->flags & FLAG_OWNVISUAL)
        AmigaMesaDestroyVisual(c->visual);
    FreeVec(c);
}

static void set_rast(struct amigamesa_context *c, struct TagItem *tags)
{
    struct Window *w = (struct Window *)GetTagData(AMA_Window, 0, tags);
    struct RastPort *rp = (struct RastPort *)GetTagData(AMA_RastPort, 0, tags);

    c->window = c->s.window = w;
    c->rp = c->s.rp = w ? w->RPort : rp;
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
    c->s.screen = screen;
    if (!c->rp && screen)
        c->rp = c->s.rp = &screen->RastPort;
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
    window_area(&c->s);
    if (!c->window) {
        c->s.left = 0;
        c->s.bottom = 0;
        c->s.width = c->rp->BitMap ? (LONG)GetBitMapAttr(c->rp->BitMap, BMA_WIDTH) : 320;
        c->s.height = c->rp->BitMap ? c->rp->BitMap->Rows : 200;
    }
    c->s.left = (LONG)GetTagData(AMA_Left, (ULONG)c->s.left, tags);
    c->s.bottom = (LONG)GetTagData(AMA_Bottom, (ULONG)c->s.bottom, tags);
    if (GetTagData(AMA_Width, 0, tags) || GetTagData(AMA_Height, 0, tags)) {
        c->s.width = (LONG)GetTagData(AMA_Width, (ULONG)c->s.width, tags);
        c->s.height = (LONG)GetTagData(AMA_Height, (ULONG)c->s.height, tags);
        c->s.fixed_size = TRUE;
    }
    if (c->s.width < 1 || c->s.height < 1) {
        base->failed = FAILED_SIZE;
        goto fail;
    }
    if (!make_bitmap(&c->s))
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
    c->s.id = control(GLN_NEW, args);
    if (!c->s.id) {
        base->failed = FAILED_CONTEXT;
        goto fail;
    }
    base->failed = 0;
    c->gl_ctx = (void *)c->s.id;
    return c;
fail:
    AmigaMesaDestroyContext(c);
    return 0;
}

static void AmigaMesaMakeCurrent(struct amigamesa_context *c R(a0), struct amigamesa_buffer *b R(a1))
{
    (void)b;
    set_current(c);
    if (c) {
        make_current_size(&c->s);
    } else {
        ULONG none[3] = {0, 0, 0};

        control(GLN_CURRENT, none);
    }
}

static void AmigaMesaSwapBuffers(struct amigamesa_context *c R(a0))
{
    if (!c)
        return;
    if (c != current_of_me())
        AmigaMesaMakeCurrent(c, c->buffer);
    present(&c->s);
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
        window_area(&c->s);
    if (make_bitmap(&c->s) && current_of_me() == c)
        make_current_size(&c->s);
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
    struct amigamesa_context *c = current_of_me();

    agl_native(AGL_NUMBER_glFinish, (ULONG)empty_frame, c ? c->s.id : 0);
    if (c && !c->visual->db_flag)
        present(&c->s);
    else {
        ULONG none[1] = {0};

        control(GLN_FINISH, none);
    }
}

static void agl_glFlush(void)
{
    struct amigamesa_context *c = current_of_me();

    agl_native(AGL_NUMBER_glFlush, (ULONG)empty_frame, c ? c->s.id : 0);
    if (c && !c->visual->db_flag)
        present(&c->s);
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
    surface_failed = &b->failed;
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
