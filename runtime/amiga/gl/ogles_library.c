/* SPDX-License-Identifier: MIT */
/* ogles2.library and ogles3.library for Amithlon (built from this file with
 * ES_VERSION 2 and 3): OpenGL ES 2.0 and 3.1 for 68k programs, drawn by the
 * PC's graphics card. A new implementation of the library interface of the
 * PiStorm3D ogles2 and ogles3 SDKs (their MIT headers: libraries/ogles2.h,
 * libraries/ogles3.h, the dispatch table of gen/abi_order.txt), not
 * derived from any ogles2 or ogles3.library. ogles3's table is ogles2's
 * with more entries after it.
 *
 * The library has two vectors: -30 OGLES2GetDispatchTable gives the table
 * of entries, every one of which takes its arguments on the stack, the
 * context first; -36 OGLES2PrivateLogFlush has nothing to do here.
 *
 * Most entries are stubs (es_stubs.auto.s, generated) that give the
 * address of their arguments to warp3d.elf's GL client, which Amithlon's
 * Warp3D.library loaded (include/amithlon_gl_lib.h). This file has the rest:
 * the library, the agl* functions (contexts in windows, bitmaps, screens of
 * their own), glGetString(i), the buffer mappings; the
 * picture goes into the window as agl.library's does (gl_surface.c).
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>

#include "../../include/amithlon_gl_lib.h"
#include "../../include/amithlon_gl_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "gl_surface.h"
#ifndef ES_VERSION
#define ES_VERSION 2
#endif
#if ES_VERSION >= 3
#define ES_TABLE_ENTRIES ES_ENTRIES
#else
#define ES_TABLE_ENTRIES ES2_ENTRIES
#endif
#include "es_table.auto.h"      /* first: the stubs' declarations, ES_NUMBER_* */

#define VERSION 1
#define REVISION 0

/* The file starts here: run as a program, it only returns. */
int start(void)
{
    return -1;
}

#if ES_VERSION >= 3
static const char name[] = "ogles3.library";
static const char id[] = "ogles3.library 1.0 (26.12.2026) Amithlon, OpenGL ES 3.1 through Mesa\r\n";
#else
static const char name[] = "ogles2.library";
static const char id[] = "ogles2.library 1.0 (26.12.2026) Amithlon, OpenGL ES 2.0 through Mesa\r\n";
#endif

struct ExecBase *SysBase;
struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;
struct Library *UtilityBase;
static struct Library *Warp3DBase, *P96Base;

struct Es2Base {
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
static struct Es2Base *base;

typedef unsigned int (*native_fn)(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"),
                                  unsigned int d2 __asm("d2"));
static unsigned int no_native(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"), unsigned int d2 __asm("d2"))
{
    return 0;
}

/* Until a context has been made there is no warp3d.elf: GL calls do nothing */
static native_fn native_control = no_native;
native_fn es_native = no_native;           /* the stubs call it */
static int native_state;                    /* 0 not tried, 1 there, -1 not to be had */

static int native_ready(void);

/* ---- the stubs' common part ---- */

/* On entry the stub has put its number into d0.w; the arguments are on the
 * stack above the return address. warp3d.elf may change d0-d2 and a0-a1. */
__asm__(
    "\t.text\n"
    "\t.even\n"
    "\t.globl\t_es_common_stub\n"
    "_es_common_stub:\n"
    "\tmove.l\t%d2,-(%sp)\n"
    "\tmove.l\t%sp,%d1\n"
    "\taddq.l\t#8,%d1\n"
    "\tand.l\t#0xffff,%d0\n"
    "\tmove.l\t_es_native,%a0\n"
    "\tjsr\t(%a0)\n"
    "\tmove.l\t(%sp)+,%d2\n"
    "\tmove.l\t%d0,%a0\n"
    "\trts\n");

/* gln_control with up to nine longwords */
static ULONG control(ULONG op, const ULONG *args)
{
    return native_control(op, (ULONG)args, 0);
}

/* an entry of warp3d.elf, from here: its arguments, the context first */
static ULONG es_call(ULONG number, const ULONG *args)
{
    return es_native(number, (ULONG)args, 0);
}

#include "gl_surface.c"

/* ---- contexts ---- */

#define OGLES2_CCT_MIN (TAG_USER + 0x4f4c0000UL)
#define OGLES2_CCT_WINDOW (OGLES2_CCT_MIN + 1)
#define OGLES2_CCT_MODEID (OGLES2_CCT_MIN + 2)
#define OGLES2_CCT_DEPTH (OGLES2_CCT_MIN + 3)
#define OGLES2_CCT_STENCIL (OGLES2_CCT_MIN + 4)
#define OGLES2_CCT_VSYNC (OGLES2_CCT_MIN + 5)
#define OGLES2_CCT_GET_WIDTH (OGLES2_CCT_MIN + 7)
#define OGLES2_CCT_GET_HEIGHT (OGLES2_CCT_MIN + 8)
#define OGLES2_CCT_BITMAP (OGLES2_CCT_MIN + 9)
#define OGLES2_CCT_RESIZE_VIEWPORT (OGLES2_CCT_MIN + 12)
#define OGLES2_CCT_SHARE_WITH (OGLES2_CCT_MIN + 17)
#define OGLES2_CCT_PISTORM_MIN (OGLES2_CCT_MIN + 0x1000)
#define OGLES2_CCT_PISTORM_STATE_ONLY (OGLES2_CCT_PISTORM_MIN + 1)
#define OGLES2_CCT_PISTORM_WIDTH (OGLES2_CCT_PISTORM_MIN + 2)
#define OGLES2_CCT_PISTORM_HEIGHT (OGLES2_CCT_PISTORM_MIN + 3)
#define OGLES2_CCT_PISTORM_GET_WINDOW (OGLES2_CCT_PISTORM_MIN + 4)

#define OGLES2_CCE_OK 0
#define OGLES2_CCE_NOMEM 1
#define OGLES2_CCE_NO_GPU 2
#define OGLES2_CCE_BAD_TAGS 3
#define OGLES2_CCE_NO_DISPLAY 4

#define OGLES2_CCE_UNSUPPORTED 5
#define OGLES3_CCT_PISTORM_ES_VERSION (OGLES2_CCT_PISTORM_MIN + 6)

#define GL_BUFFER_SIZE 0x8764
#define GL_BUFFER_MAP_POINTER 0x88BD
#define GL_MAP_READ_BIT 0x0001
#define GL_MAP_WRITE_BIT 0x0002
#define GL_MAP_INVALIDATE_RANGE_BIT 0x0004
#define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008
#define GL_MAP_FLUSH_EXPLICIT_BIT 0x0010
#define GL_NUM_EXTENSIONS 0x821D
#define GL_MAJOR_VERSION 0x821B
#define GL_MINOR_VERSION 0x821C

/* a mapped buffer: memory of the program's, filled with what the buffer
 * holds, which goes into the buffer when it is flushed or unmapped */
#define MAPPINGS 4

struct mapping {
    ULONG target, offset, size, access;
    UBYTE *memory;
};

/* gl_client.c: an entry of the libraries' own, past the table's */
#define ES_PRIVATE_GET_BUFFER 0x8000

struct es_context {
    ULONG id;                   /* first: the number warp3d.elf knows it by (gl_client.c, es_context) */
    struct gl_surface s;
    struct RastPort bitmap_rp;  /* for OGLES2_CCT_BITMAP */
    struct Window *own_window;
    struct Screen *own_screen;
    BOOL state_only, resize_viewport, vsync;
    ULONG version;              /* OpenGL ES: 20, 30, 31 */
    struct mapping maps[MAPPINGS];
};

static void make_current(struct es_context *c)
{
    ULONG args[3] = {c->id, (ULONG)c->s.width, (ULONG)c->s.height};

    control(GLN_CURRENT, args);
}

static void close_own(struct es_context *c)
{
    if (c->own_window)
        CloseWindow(c->own_window);
    if (c->own_screen)
        CloseScreen(c->own_screen);
    c->own_window = 0;
    c->own_screen = 0;
}

/* Where the picture goes, from the tags; an OGLES2_CCE_* */
static ULONG set_target(struct es_context *c, struct TagItem *tags)
{
    struct Window *window = (struct Window *)GetTagData(OGLES2_CCT_WINDOW, 0, tags);
    struct BitMap *bitmap = (struct BitMap *)GetTagData(OGLES2_CCT_BITMAP, 0, tags);
    ULONG mode = GetTagData(OGLES2_CCT_MODEID, (ULONG)INVALID_ID, tags);
    LONG width = (LONG)GetTagData(OGLES2_CCT_PISTORM_WIDTH, 0, tags);
    LONG height = (LONG)GetTagData(OGLES2_CCT_PISTORM_HEIGHT, 0, tags);

    c->s.window = 0;
    c->s.rp = 0;
    c->s.screen = 0;
    c->s.fixed_size = FALSE;
    if (c->state_only) {
        c->s.width = width > 0 ? width : 640;
        c->s.height = height > 0 ? height : 480;
        return OGLES2_CCE_OK;
    }
    if (window) {
        c->s.window = window;
        c->s.rp = window->RPort;
        window_area(&c->s);
    } else if (bitmap) {
        InitRastPort(&c->bitmap_rp);
        c->bitmap_rp.BitMap = bitmap;
        c->s.rp = &c->bitmap_rp;
        c->s.left = c->s.bottom = 0;
        c->s.width = (LONG)GetBitMapAttr(bitmap, BMA_WIDTH);
        c->s.height = (LONG)bitmap->Rows;
        c->s.fixed_size = TRUE;
    } else if (mode != (ULONG)INVALID_ID) {
        struct TagItem screen_tags[] = {
            {SA_DisplayID, mode}, {SA_Depth, 16}, {SA_Quiet, TRUE}, {SA_ShowTitle, FALSE},
            {width > 0 ? SA_Width : TAG_IGNORE, (ULONG)width}, {height > 0 ? SA_Height : TAG_IGNORE, (ULONG)height},
            {TAG_DONE, 0},
        };

        c->own_screen = OpenScreenTagList(0, screen_tags);
        if (!c->own_screen)
            return OGLES2_CCE_NO_DISPLAY;
        {
            struct TagItem window_tags[] = {
                {WA_CustomScreen, (ULONG)c->own_screen}, {WA_Backdrop, TRUE}, {WA_Borderless, TRUE},
                {WA_Activate, TRUE}, {WA_RMBTrap, TRUE}, {WA_ReportMouse, TRUE},
                {WA_Width, c->own_screen->Width}, {WA_Height, c->own_screen->Height},
                {WA_IDCMP, IDCMP_RAWKEY | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE},
                {TAG_DONE, 0},
            };

            c->own_window = OpenWindowTagList(0, window_tags);
        }
        if (!c->own_window)
            return OGLES2_CCE_NO_DISPLAY;
        c->s.window = c->own_window;
        c->s.screen = c->own_screen;
        c->s.rp = c->own_window->RPort;
        window_area(&c->s);
    } else {
        struct TagItem window_tags[] = {
            {WA_InnerWidth, (ULONG)(width > 0 ? width : 640)}, {WA_InnerHeight, (ULONG)(height > 0 ? height : 480)},
            {WA_Title, (ULONG)"OpenGL ES"}, {WA_DragBar, TRUE}, {WA_DepthGadget, TRUE}, {WA_CloseGadget, TRUE},
            {WA_Activate, TRUE}, {WA_RMBTrap, TRUE}, {WA_ReportMouse, TRUE},
            {WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE},
            {TAG_DONE, 0},
        };

        c->own_window = OpenWindowTagList(0, window_tags);
        if (!c->own_window)
            return OGLES2_CCE_NO_DISPLAY;
        c->s.window = c->own_window;
        c->s.rp = c->own_window->RPort;
        window_area(&c->s);
    }
    if (c->s.width < 1 || c->s.height < 1) {
        base->failed = FAILED_SIZE;
        return OGLES2_CCE_NO_DISPLAY;
    }
    if (!make_bitmap(&c->s))
        return OGLES2_CCE_NO_DISPLAY;
    return OGLES2_CCE_OK;
}

/* the answers some tags ask for */
static void answer_tags(struct es_context *c, struct TagItem *tags)
{
    ULONG *w = (ULONG *)GetTagData(OGLES2_CCT_GET_WIDTH, 0, tags);
    ULONG *h = (ULONG *)GetTagData(OGLES2_CCT_GET_HEIGHT, 0, tags);
    struct Window **window = (struct Window **)GetTagData(OGLES2_CCT_PISTORM_GET_WINDOW, 0, tags);

    if (w)
        *w = (ULONG)c->s.width;
    if (h)
        *h = (ULONG)c->s.height;
    if (window)
        *window = c->s.window;
}

static void destroy(struct es_context *c)
{
    if (c->id) {
        ULONG args[1] = {c->id};

        control(GLN_FREE, args);
    }
    for (int i = 0; i < MAPPINGS; ++i)
        if (c->maps[i].memory)
            FreeVec(c->maps[i].memory);
    free_surface(&c->s);
    close_own(c);
    FreeVec(c);
}

static struct es_context *es_aglCreateContext2(ULONG *errcode, struct TagItem *tags)
{
    struct es_context *c;
    ULONG error, args[3], flags = 0;

#if ES_VERSION >= 3
    ULONG version = GetTagData(OGLES3_CCT_PISTORM_ES_VERSION, 20, tags);

    if (version != 20 && version != 30 && version != 31) {
        if (errcode)
            *errcode = version > 31 && version < 100 ? OGLES2_CCE_UNSUPPORTED : OGLES2_CCE_BAD_TAGS;
        return 0;
    }
#else
    ULONG version = 20;
#endif
    if (!native_ready()) {
        if (errcode)
            *errcode = OGLES2_CCE_NO_GPU;
        return 0;
    }
    c = AllocVec(sizeof(*c), MEMF_PUBLIC | MEMF_CLEAR);
    if (!c) {
        if (errcode)
            *errcode = OGLES2_CCE_NOMEM;
        return 0;
    }
    c->state_only = GetTagData(OGLES2_CCT_PISTORM_STATE_ONLY, FALSE, tags) != 0;
    c->resize_viewport = GetTagData(OGLES2_CCT_RESIZE_VIEWPORT, FALSE, tags) != 0;
    c->vsync = GetTagData(OGLES2_CCT_VSYNC, FALSE, tags) != 0;
    c->version = version;
    error = set_target(c, tags);
    if (error != OGLES2_CCE_OK) {
        destroy(c);
        if (errcode)
            *errcode = error;
        return 0;
    }
    if (GetTagData(OGLES2_CCT_DEPTH, 16, tags))
        flags |= R3D_GL_DEPTH;
    if (GetTagData(OGLES2_CCT_STENCIL, 8, tags))
        flags |= R3D_GL_STENCIL;
    flags |= R3D_GL_ALPHA;
    args[0] = c->version >= 30 ? R3D_GL_API_ES3 : R3D_GL_API_ES2;
    args[1] = flags;
    {
        struct es_context *share = (struct es_context *)GetTagData(OGLES2_CCT_SHARE_WITH, 0, tags);

        args[2] = share ? share->id : 0;
    }
    c->id = control(GLN_NEW, args);
    if (!c->id) {
        base->failed = FAILED_CONTEXT;
        destroy(c);
        if (errcode)
            *errcode = OGLES2_CCE_NO_GPU;
        return 0;
    }
    /* its size, once; it is made current again whenever a call has another context */
    make_current(c);
    {
        /* The PC's graphics chip may have OpenGL ES 3.0 only, or (drawn with
         * OpenGL 2.1, amithlon.gl21) none at all: then the renderer made no
         * context, and answers 0. */
        LONG major = 0, minor = 0;
        ULONG get[3] = {(ULONG)c, GL_MAJOR_VERSION, (ULONG)&major};

        es_call(ES_NUMBER_glGetIntegerv, get);
        if (major && c->version == 31) {
            get[1] = GL_MINOR_VERSION;
            get[2] = (ULONG)&minor;
            es_call(ES_NUMBER_glGetIntegerv, get);
        }
        if (!major || (c->version == 31 && major == 3 && !minor)) {
            base->failed = FAILED_CONTEXT;
            destroy(c);
            if (errcode)
                *errcode = major ? OGLES2_CCE_UNSUPPORTED : OGLES2_CCE_NO_GPU;
            return 0;
        }
    }
    answer_tags(c, tags);
    base->failed = 0;
    if (errcode)
        *errcode = OGLES2_CCE_OK;
    return c;
}

static void es_aglDestroyContext(struct es_context *c)
{
    if (c)
        destroy(c);
}

static void es_aglMakeCurrent(struct es_context *c)
{
    if (c)
        make_current(c);
}

static void es_aglSwapBuffers(struct es_context *c)
{
    LONG width, height;

    if (!c || c->state_only)
        return;
    width = c->s.width;
    height = c->s.height;
    make_current(c);
    if (c->vsync)
        WaitTOF();
    present(&c->s);
    if (c->resize_viewport && (width != c->s.width || height != c->s.height)) {
        ULONG args[5] = {(ULONG)c, 0, 0, (ULONG)c->s.width, (ULONG)c->s.height};

        es_call(ES_NUMBER_glViewport, args);
    }
}

static void es_aglSetParams2(struct es_context *c, struct TagItem *tags)
{
    struct TagItem *t;

    if (!c)
        return;
    if (FindTagItem(OGLES2_CCT_WINDOW, tags) || FindTagItem(OGLES2_CCT_BITMAP, tags)) {
        free_surface(&c->s);
        close_own(c);
        if (set_target(c, tags) == OGLES2_CCE_OK)
            make_current(c);
    }
    if ((t = FindTagItem(OGLES2_CCT_VSYNC, tags)))
        c->vsync = t->ti_Data != 0;
    if ((t = FindTagItem(OGLES2_CCT_RESIZE_VIEWPORT, tags)))
        c->resize_viewport = t->ti_Data != 0;
    answer_tags(c, tags);
}

static void es_aglSetBitmap(struct es_context *c, struct BitMap *bitmap)
{
    struct TagItem tags[] = {{OGLES2_CCT_BITMAP, (ULONG)bitmap}, {TAG_DONE, 0}};

    if (c && bitmap)
        es_aglSetParams2(c, tags);
}

/* ---- GL entries done here ---- */

#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C

/* the extensions offered: Mesa has them all on the PC, and the library has
 * their entries or needs none */
static const char *const extension_list[] = {
    "GL_OES_mapbuffer", "GL_OES_element_index_uint", "GL_OES_texture_npot", "GL_OES_depth24",
    "GL_OES_packed_depth_stencil", "GL_OES_rgb8_rgba8", "GL_OES_standard_derivatives", "GL_OES_vertex_half_float",
    "GL_OES_draw_elements_base_vertex", "GL_OES_get_program_binary", "GL_EXT_texture_format_BGRA8888",
    "GL_EXT_blend_minmax", "GL_EXT_texture_filter_anisotropic", "GL_EXT_discard_framebuffer",
#if ES_VERSION >= 3
    "GL_OES_vertex_array_object", "GL_OES_texture_3D", "GL_EXT_map_buffer_range", "GL_EXT_instanced_arrays",
    "GL_EXT_draw_instanced", "GL_EXT_texture_storage", "GL_EXT_occlusion_query_boolean", "GL_EXT_multi_draw_arrays",
    "GL_EXT_draw_elements_base_vertex", "GL_EXT_draw_buffers", "GL_KHR_debug", "GL_OES_primitive_bounding_box",
#endif
};
#define EXTENSIONS (sizeof(extension_list) / sizeof(extension_list[0]))

static char extensions[1024];   /* the list as one string, made in LibInit */

static void make_extensions(void)
{
    char *p = extensions;

    for (unsigned i = 0; i < EXTENSIONS; ++i) {
        const char *e = extension_list[i];

        if (i)
            *p++ = ' ';
        while (*e)
            *p++ = *e++;
    }
    *p = 0;
}

static const char *es_glGetString(struct es_context *c, ULONG which)
{
    switch (which) {
    case GL_VENDOR: return "Amithlon";
    case GL_RENDERER: return "Amithlon: OpenGL ES through Mesa on the PC";
    case GL_VERSION:
        return c && c->version >= 31 ? "OpenGL ES 3.1 Amithlon" : c && c->version >= 30 ? "OpenGL ES 3.0 Amithlon"
                                                                                       : "OpenGL ES 2.0 Amithlon";
    case GL_SHADING_LANGUAGE_VERSION:
        return c && c->version >= 31 ? "OpenGL ES GLSL ES 3.10" : c && c->version >= 30 ? "OpenGL ES GLSL ES 3.00"
                                                                                       : "OpenGL ES GLSL ES 1.00";
    case GL_EXTENSIONS: return extensions;
    default: return 0;
    }
}

/* the number of extensions is the library's, not the PC's */
static void es_glGetIntegerv(struct es_context *c, ULONG pname, LONG *data)
{
    ULONG args[3] = {(ULONG)c, pname, (ULONG)data};

    if (pname == GL_NUM_EXTENSIONS && data)
        *data = EXTENSIONS;
    else
        es_call(ES_NUMBER_glGetIntegerv, args);
}

static struct mapping *mapping_of(struct es_context *c, ULONG target, int make)
{
    struct mapping *free_one = 0;

    if (!c)
        return 0;
    for (int i = 0; i < MAPPINGS; ++i) {
        if (c->maps[i].memory && c->maps[i].target == target)
            return &c->maps[i];
        if (!c->maps[i].memory && !free_one)
            free_one = &c->maps[i];
    }
    return make ? free_one : 0;
}

static ULONG buffer_size(struct es_context *c, ULONG target)
{
    ULONG size = 0, args[4] = {(ULONG)c, target, GL_BUFFER_SIZE, (ULONG)&size};

    es_call(ES_NUMBER_glGetBufferParameteriv, args);
    return size;
}

/* bytes of a buffer into the program's memory, as the program wrote them */
static void buffer_read(struct es_context *c, ULONG target, ULONG offset, ULONG size, APTR to)
{
    ULONG args[5] = {(ULONG)c, target, offset, size, (ULONG)to};

    es_call(ES_PRIVATE_GET_BUFFER, args);
}

static void buffer_write(struct es_context *c, ULONG target, ULONG offset, ULONG size, const void *from)
{
    ULONG args[5] = {(ULONG)c, target, offset, size, (ULONG)from};

    es_call(ES_NUMBER_glBufferSubData, args);
}

static APTR map_range(struct es_context *c, ULONG target, ULONG offset, ULONG length, ULONG access)
{
    struct mapping *m;
    ULONG size;

    if (!c || mapping_of(c, target, 0) || !(m = mapping_of(c, target, 1)))
        return 0;
    size = buffer_size(c, target);
    if (!length || offset + length > size)
        return 0;
    m->memory = AllocVec(length, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m->memory)
        return 0;
    m->target = target;
    m->offset = offset;
    m->size = length;
    m->access = access;
    if (!(access & (GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT)))
        buffer_read(c, target, offset, length, m->memory);
    return m->memory;
}

static ULONG unmap(struct es_context *c, ULONG target)
{
    struct mapping *m = mapping_of(c, target, 0);

    if (!m)
        return 0;
    if ((m->access & GL_MAP_WRITE_BIT) && !(m->access & GL_MAP_FLUSH_EXPLICIT_BIT))
        buffer_write(c, target, m->offset, m->size, m->memory);
    FreeVec(m->memory);
    m->memory = 0;
    return 1;
}

static void buffer_pointer(struct es_context *c, ULONG target, ULONG pname, APTR *params)
{
    struct mapping *m = mapping_of(c, target, 0);

    if (params && pname == GL_BUFFER_MAP_POINTER)
        *params = m ? m->memory : 0;
}

/* OES_mapbuffer: all of the buffer, for writing */
static APTR es_glMapBufferOES(struct es_context *c, ULONG target, ULONG access)
{
    (void)access;
    return map_range(c, target, 0, c ? buffer_size(c, target) : 0, GL_MAP_WRITE_BIT);
}

static ULONG es_glUnmapBufferOES(struct es_context *c, ULONG target)
{
    return unmap(c, target);
}

static void es_glGetBufferPointervOES(struct es_context *c, ULONG target, ULONG pname, APTR *params)
{
    buffer_pointer(c, target, pname, params);
}

#if ES_VERSION >= 3
static const char *es_glGetStringi(struct es_context *c, ULONG which, ULONG index)
{
    (void)c;
    return which == GL_EXTENSIONS && index < EXTENSIONS ? extension_list[index] : 0;
}

static APTR es_glMapBufferRange(struct es_context *c, ULONG target, ULONG offset, ULONG length, ULONG access)
{
    return map_range(c, target, offset, length, access);
}

static APTR es_glMapBufferRangeEXT(struct es_context *c, ULONG target, ULONG offset, ULONG length, ULONG access)
{
    return map_range(c, target, offset, length, access);
}

static void es_glFlushMappedBufferRange(struct es_context *c, ULONG target, ULONG offset, ULONG length)
{
    struct mapping *m = mapping_of(c, target, 0);

    if (m && offset + length <= m->size)
        buffer_write(c, target, m->offset + offset, length, m->memory + offset);
}

static void es_glFlushMappedBufferRangeEXT(struct es_context *c, ULONG target, ULONG offset, ULONG length)
{
    es_glFlushMappedBufferRange(c, target, offset, length);
}

static ULONG es_glUnmapBuffer(struct es_context *c, ULONG target)
{
    return unmap(c, target);
}

static void es_glGetBufferPointerv(struct es_context *c, ULONG target, ULONG pname, APTR *params)
{
    buffer_pointer(c, target, pname, params);
}

/* KHR_debug: the messages are not called back (the PC cannot call a 68k
 * function); the program can still read them with glGetDebugMessageLogKHR */
static void es_glDebugMessageCallbackKHR(struct es_context *c, APTR callback, APTR data)
{
    (void)c, (void)callback, (void)data;
}

static void es_glGetPointervKHR(struct es_context *c, ULONG pname, APTR *params)
{
    (void)c, (void)pname;
    if (params)
        *params = 0;
}

static void es_glObjectPtrLabelKHR(struct es_context *c, APTR object, LONG length, const char *label)
{
    (void)c, (void)object, (void)length, (void)label;
}

static void es_glGetObjectPtrLabelKHR(struct es_context *c, APTR object, LONG size, LONG *length, char *label)
{
    (void)c, (void)object;
    if (length)
        *length = 0;
    if (label && size > 0)
        *label = 0;
}
#endif

/* ---- the dispatch table ---- */

static const struct {
    ULONG abi_version, struct_size, backend_flags, reserved;
    APTR entries[ES_TABLE_ENTRIES];
} dispatch = {
    1, 16 + 4 * ES_TABLE_ENTRIES, 0, 0,
    {
#include "es_table.auto.h"      /* second: the entries */
    },
};

static const void *OGLES2GetDispatchTable(void)
{
    return &dispatch;
}

static ULONG OGLES2PrivateLogFlush(void)
{
    return 0;
}

/* ---- the library ---- */

#define R(reg) __asm(#reg)

static struct Library *LibOpen(struct Es2Base *b R(a6))
{
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static BPTR expunge(struct Es2Base *b)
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
    CloseLibrary(&IntuitionBase->LibNode);
    CloseLibrary(&GfxBase->LibNode);
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct Es2Base *b R(a6))
{
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct Es2Base *b R(a6))
{
    return expunge(b);
}

static ULONG LibNull(void)
{
    return 0;
}

static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull, OGLES2GetDispatchTable, OGLES2PrivateLogFlush, (APTR)-1,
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
    es_native = (native_fn)entry->es;
    native_state = 1;
    return 1;
}

static struct Library *LibInit(struct Es2Base *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
{
    SysBase = exec;
    base = b;
    surface_failed = &b->failed;
    make_extensions();
    b->segments = segments;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = VERSION;
    b->library.lib_Revision = REVISION;
    b->library.lib_IdString = (APTR)id;
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    P96Base = OpenLibrary("Picasso96API.library", 2);
    Warp3DBase = OpenLibrary("Warp3D.library", 3);
    if (!GfxBase || !IntuitionBase || !UtilityBase || !P96Base || !Warp3DBase)
        goto fail;
    return &b->library;
fail:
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
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return 0;
}

static const ULONG init_table[4] = {sizeof(struct Es2Base), (ULONG)functions, 0, (ULONG)LibInit};

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
