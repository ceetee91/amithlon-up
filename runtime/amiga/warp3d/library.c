/* SPDX-License-Identifier: MIT */
/* Warp3D.library for Amithlon: the 68k half. A new implementation of the
 * Warp3D API (V3), not derived from the original library.
 *
 * Every function keeps the AmigaOS side here: memory, the public
 * structures programs read, bitmaps through Picasso96, screen modes. The
 * drawing goes to warp3d.elf (warp3d_native.c), native x86 code that the
 * emulator loads from LIBS: and that sends it, through a ring and
 * /dev/amithlon_3d, to the renderer in amithlon-gl, which draws with
 * OpenGL ES on the PC's graphics card.
 *
 * Built with bebbo's m68k-amigaos-gcc, without startup code: the first
 * function only returns, for anyone who runs the file; the romtag makes it
 * a library.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/initializers.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <exec/semaphores.h>
#include <dos/dos.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <graphics/view.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <libraries/asl.h>
#include <utility/tagitem.h>
#include <proto/asl.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>

#include "../include/amithlon_elf.h"
#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_gl_lib.h"
#include "warp3d_types.h"

#define VERSION 4
#define REVISION 2      /* 4.2: programs of 2001 on (MadWizards, Encore) ask for it */
#define R(reg) __asm(#reg)

int start(void)
{
    return -1;
}

static const char name[] = "Warp3D.library";
static const char id[] = "Warp3D.library 4.2 (27.12.2026) Amithlon, OpenGL ES through Mesa\r\n";

struct ExecBase *SysBase;
struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;
struct Library *UtilityBase;
struct Library *AslBase;
static struct Library *P96Base;

struct W3DBase {
    struct Library library;
    UWORD pad;
    BPTR segments;
    struct amithlon_gl_entry gl;    /* at AMITHLON_GL_OFFSET: for the GL libraries */
};
static struct W3DBase *base;
static struct SignalSemaphore lock;

/* ---- Picasso96 (Picasso96API.library: LVOs and attributes as it has them) ---- */

#define P96BMA_WIDTH 0
#define P96BMA_HEIGHT 1
#define P96BMA_MEMORY 3
#define P96BMA_BYTESPERROW 4
#define P96BMA_BITSPERPIXEL 6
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

/* ---- warp3d.elf -------------------------------------------------------------------- */

static struct {
#define FIELD(name) native_fn name;
    W3DN_FUNCTIONS(FIELD)
#undef FIELD
} native;
static void *elf;
static int native_state;        /* 0 not tried, 1 there, -1 not to be had */
static APTR ring;

/* Loads warp3d.elf and gives it the ring, the first time; 1 if it is there. */
static int native_ready(void)
{
    static const char *const names[] = {
#define NAME(name) #name,
        W3DN_FUNCTIONS(NAME)
#undef NAME
    };
    native_fn *table = (native_fn *)&native;
    unsigned int i;

    if (native_state)
        return native_state > 0;
    native_state = -1;
    if (amithlon_resolver() == 0 || amithlon_resolver() == 0xffffffffu)
        return 0;           /* not Amithlon */
    elf = amithlon_open_elf("LIBS:warp3d.elf");
    if (!elf)
        elf = amithlon_open_elf("warp3d.elf");
    if (!elf)
        return 0;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        table[i] = amithlon_fastcall(amithlon_find_symbol(elf, names[i]));
        if (!table[i])
            return 0;
    }
    if (native.w3dn_version(0, 0, 0) != W3DN_VERSION)
        return 0;
    ring = AllocMem(W3DN_RING_BYTES + W3DN_REPLY_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
    if (!ring)
        return 0;
    if (native.w3dn_init((ULONG)ring, W3DN_RING_BYTES, 0)) {
        FreeMem(ring, W3DN_RING_BYTES + W3DN_REPLY_BYTES);
        ring = 0;
        return 0;
    }
    native_state = 1;
    base->gl.control = (void *)native.gln_control;
    base->gl.agl = (void *)native.gln_agl;
    base->gl.es = (void *)native.gln_es;
    base->gl.version = AMITHLON_GL_VERSION;
    base->gl.magic = AMITHLON_GL_MAGIC;
    return 1;
}

static int renderer_there(void)
{
    return native_ready() && native.w3dn_available(0, 0, 0);
}

static void NewList(struct List *list)
{
    list->lh_Head = (struct Node *)&list->lh_Tail;
    list->lh_Tail = 0;
    list->lh_TailPred = (struct Node *)&list->lh_Head;
}

#define N(name, a, b, c) native.name((ULONG)(a), (ULONG)(b), (ULONG)(c))

/* ---- contexts --------------------------------------------------------------------- */

/* What the library keeps of a context, besides W3D_Context and the native part. */
struct private {
    ULONG native;
    struct BitMap *locked;      /* p96LockBitMap'ed while the hardware is locked */
    ULONG p96lock;
    W3D_Color current;
    int doubleheight;
    /* an 8-bit target: its screen's colours for the renderer (0x00RRGGBB),
     * and GetRGB32's three longwords a colour */
    ULONG palette[256];
    ULONG rgb32[3 * 256];
};

#define CONTEXT_BYTES (sizeof(W3D_Context) + sizeof(struct private) + 8 + W3DN_CONTEXT_BYTES)
#define TEXTURE_BYTES (sizeof(W3D_Texture) + 8 + W3DN_TEXTURE_BYTES)

static struct private *private_of(W3D_Context *c)
{
    return (struct private *)(c + 1);
}

static ULONG native_of(W3D_Context *c)
{
    return c ? private_of(c)->native : 0;
}

static ULONG texture_native(W3D_Texture *t)
{
    return t ? (ULONG)t->driver : 0;
}

static ULONG bits_of(ULONG format)
{
    if (format & (W3D_FMT_CLUT))
        return 8;
    if (format & (W3D_FMT_R8G8B8 | W3D_FMT_B8G8R8))
        return 24;
    if (format & (W3D_FMT_A8R8G8B8 | W3D_FMT_A8B8G8R8 | W3D_FMT_R8G8B8A8 | W3D_FMT_B8G8R8A8))
        return 32;
    if (format & (W3D_FMT_R5G5B5 | W3D_FMT_B5G5R5 | W3D_FMT_R5G5B5PC | W3D_FMT_B5G5R5PC))
        return 15;
    return 16;
}

/* The colours of the screen whose bitmap the context draws into (or, for a
 * bitmap of no screen, such as one of a screen's double buffers, of the
 * frontmost screen) into the context's palette. */
static void palette_read(W3D_Context *c)
{
    struct private *p = private_of(c);
    struct ColorMap *map = 0;
    ULONG lock;

    if (!IntuitionBase)
        return;
    lock = LockIBase(0);
    for (struct Screen *s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        if (s->RastPort.BitMap == c->drawregion) {
            map = s->ViewPort.ColorMap;
            break;
        }
    if (!map && IntuitionBase->FirstScreen)
        map = IntuitionBase->FirstScreen->ViewPort.ColorMap;
    if (map) {
        ULONG n = map->Count < 256 ? map->Count : 256;

        GetRGB32(map, 0, n, p->rgb32);
        for (ULONG i = 0; i < n; ++i)
            p->palette[i] = (p->rgb32[3 * i] >> 24) << 16 | (p->rgb32[3 * i + 1] >> 24) << 8 | p->rgb32[3 * i + 2] >> 24;
    }
    UnlockIBase(lock);
}

/* The bitmap where the context draws: its memory, size and format, into
 * the context and to the native side. */
/* "memory" and "memory_bpr": where p96LockBitMap says the bitmap is now, and its rows
 * there (a displayed bitmap may be elsewhere, with another pitch); 0 for P96's attributes */
static LONG set_region(W3D_Context *c, struct BitMap *bitmap, W3D_Bitmap *w3dbm, LONG yoffset, APTR memory,
                       ULONG memory_bpr)
{
    ULONG address, bpr, width, height, format, a[6];
    LONG result;

    if (w3dbm) {
        address = (ULONG)w3dbm->dest;
        bpr = (ULONG)w3dbm->bprow;
        width = (ULONG)w3dbm->width;
        height = (ULONG)w3dbm->height;
        format = w3dbm->format;
    } else {
        ULONG rgb;

        if (!bitmap || !P96Base || !p96GetBitMapAttr(bitmap, P96BMA_ISP96))
            return W3D_ILLEGALBITMAP;
        rgb = p96GetBitMapAttr(bitmap, P96BMA_RGBFORMAT);
        format = rgb < 14 ? formats[rgb] : 0;
        address = memory ? (ULONG)memory : p96GetBitMapAttr(bitmap, P96BMA_MEMORY);
        bpr = memory && memory_bpr ? memory_bpr : p96GetBitMapAttr(bitmap, P96BMA_BYTESPERROW);
        width = p96GetBitMapAttr(bitmap, P96BMA_WIDTH);
        height = p96GetBitMapAttr(bitmap, P96BMA_HEIGHT);
    }
    if (!format)
        return W3D_UNSUPPORTEDFMT;
    if (!address || !width || !height || yoffset < 0 || (ULONG)yoffset >= height)
        return W3D_ILLEGALBITMAP;
    c->drawregion = w3dbm ? (struct BitMap *)w3dbm : bitmap;
    c->w3dbitmap = w3dbm != 0;
    c->format = format;
    c->yoffset = yoffset;
    c->bprow = (int)bpr;
    c->width = (int)width;
    c->height = (int)height;
    c->depth = (int)bits_of(format);
    c->destalpha = c->depth == 32;
    c->drawmem = (void *)address;
    /* the drawing area: from the Y offset on; with W3D_DOUBLEHEIGHT the
     * bitmap holds two of them, one above the other */
    a[0] = address + (ULONG)yoffset * bpr;
    a[1] = bpr;
    a[2] = width;
    a[3] = private_of(c)->doubleheight ? height / 2 : height - (ULONG)yoffset;
    a[4] = format;
    a[5] = 0;
    if (format == W3D_FMT_CLUT) {
        palette_read(c);
        a[5] = (ULONG)private_of(c)->palette;
    }
    result = (LONG)N(w3dn_set_target, native_of(c), a, 0);
    return result;
}

static W3D_Context *W3D_CreateContext(ULONG *error R(a0), struct TagItem *tags R(a1))
{
    W3D_Context *c;
    struct private *p;
    struct BitMap *bitmap = (struct BitMap *)GetTagData(W3D_CC_BITMAP, 0, tags);
    ULONG yoffset = GetTagData(W3D_CC_YOFFSET, 0, tags);
    ULONG w3dbm = GetTagData(W3D_CC_W3DBM, FALSE, tags);
    LONG result = W3D_SUCCESS;

    ObtainSemaphore(&lock);
    if (!renderer_there()) {
        result = W3D_NODRIVER;
        c = 0;
        goto done;
    }
    c = AllocVec(CONTEXT_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
    if (!c) {
        result = W3D_NOMEMORY;
        goto done;
    }
    p = private_of(c);
    p->native = ((ULONG)(p + 1) + 7) & ~7u;
    p->doubleheight = GetTagData(W3D_CC_DOUBLEHEIGHT, FALSE, tags) != 0;
    N(w3dn_context_new, p->native, 0, 0);
    c->driver = p;
    c->drivertype = W3D_DRIVER_3DHW;
    c->supportedfmt = W3D_FMT_DRAWABLE | W3D_FMT_CLUT;
    NewList((struct List *)&c->restex);
    NewList((struct List *)&c->tex);
    c->maxtexwidth = c->maxtexheight = c->maxtexwidthp = c->maxtexheightp = 2048;
    c->envsupmask = 1 << W3D_REPLACE | 1 << W3D_DECAL | 1 << W3D_MODULATE | 1 << W3D_BLEND;
    c->globaltexenvmode = W3D_MODULATE;
    c->DriverBase = &base->library;
    c->EnableMask = c->DisableMask = 0x0ffffffeu & ~(W3D_TEXMAPPING3D);
    /* Warp3D 4.2a clears the context (AllocVec MEMF_CLEAR) and leaves
     * FrontFaceOrder at 0, W3D_CW; its Permedia2 driver then draws the
     * triangles that are clockwise on the screen. ReBirth enables
     * W3D_CULLFACE with that default, and lost all its quads under CCW. */
    c->FrontFaceOrder = W3D_CW;
    c->CurrentChip = W3D_CHIP_UNKNOWN;
    c->DriverVersion = VERSION;
    if (!bitmap) {
        result = W3D_ILLEGALINPUT;
    } else {
        result = set_region(c, w3dbm ? 0 : bitmap, w3dbm ? (W3D_Bitmap *)bitmap : 0, (LONG)yoffset, 0, 0);
    }
    if (result != W3D_SUCCESS) {
        N(w3dn_context_free, p->native, 0, 0);
        FreeVec(c);
        c = 0;
        goto done;
    }
    c->scissor.width = c->width;
    c->scissor.height = c->height;
    if (GetTagData(W3D_CC_INDIRECT, FALSE, tags))
        N(w3dn_set_state, p->native, W3D_INDIRECT, W3D_ENABLE);
    if (GetTagData(W3D_CC_GLOBALTEXENV, FALSE, tags))
        N(w3dn_set_state, p->native, W3D_GLOBALTEXENV, W3D_ENABLE);
    if (GetTagData(W3D_CC_FAST, FALSE, tags))
        N(w3dn_set_state, p->native, W3D_FAST, W3D_ENABLE);
    if (p->doubleheight)
        N(w3dn_set_state, p->native, W3D_DOUBLEHEIGHT, W3D_ENABLE);
    c->state = W3D_AUTOTEXMANAGEMENT | W3D_GOURAUD | W3D_PERSPECTIVE | W3D_ZBUFFERUPDATE;
done:
    ReleaseSemaphore(&lock);
    if (error)
        *error = (ULONG)result;
    return c;
}

static void texture_free(W3D_Texture *t)
{
    Remove(&t->link);
    N(w3dn_texture_free, texture_native(t), 0, 0);
    FreeVec(t);
}

static void unlock_bitmap(W3D_Context *c)
{
    struct private *p = private_of(c);

    if (p->locked) {
        p96UnlockBitMap(p->locked, p->p96lock);
        p->locked = 0;
    }
    c->HWlocked = FALSE;
}

static void W3D_DestroyContext(W3D_Context *c R(a0))
{
    if (!c)
        return;
    ObtainSemaphore(&lock);
    N(w3dn_flush, native_of(c), 1, 0);
    while (c->restex.mlh_Head->mln_Succ)
        texture_free((W3D_Texture *)c->restex.mlh_Head);
    unlock_bitmap(c);
    N(w3dn_context_free, native_of(c), 0, 0);
    ReleaseSemaphore(&lock);
    FreeVec(c);
}

static ULONG W3D_GetState(W3D_Context *c R(a0), ULONG state R(d1))
{
    ULONG result;

    ObtainSemaphore(&lock);
    result = N(w3dn_get_state, native_of(c), state, 0);
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_SetState(W3D_Context *c R(a0), ULONG state R(d0), ULONG action R(d1))
{
    ULONG result;

    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    ObtainSemaphore(&lock);
    result = N(w3dn_set_state, native_of(c), state, action);
    if (result == W3D_SUCCESS)
        c->state = action == W3D_ENABLE ? c->state | state : c->state & ~state;
    ReleaseSemaphore(&lock);
    return result;
}

/* ---- the driver ---------------------------------------------------------------------- */

static W3D_Driver driver = {W3D_CHIP_UNKNOWN, W3D_FMT_DRAWABLE | W3D_FMT_CLUT, "Amithlon: OpenGL ES through Mesa", FALSE};
static W3D_Driver *drivers[2] = {&driver, 0};

static ULONG W3D_CheckDriver(void)
{
    int there;

    ObtainSemaphore(&lock);
    there = renderer_there();
    ReleaseSemaphore(&lock);
    return there ? W3D_DRIVER_3DHW : W3D_DRIVER_UNAVAILABLE;
}

static ULONG W3D_LockHardware(W3D_Context *c R(a0))
{
    struct private *p;
    ULONG result = W3D_SUCCESS;

    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    p = private_of(c);
    ObtainSemaphore(&lock);
    if (!c->HWlocked && !c->w3dbitmap && P96Base) {
        struct RenderInfo info;
        ULONG held = p96LockBitMap(c->drawregion, &info);

        if (held) {
            p->locked = c->drawregion;
            p->p96lock = held;
            /* where the bitmap is now: it may have moved */
            if (info.Memory && (info.Memory != c->drawmem || (info.BytesPerRow > 0 && info.BytesPerRow != c->bprow)))
                result = (ULONG)set_region(c, c->drawregion, 0, c->yoffset, info.Memory, (ULONG)info.BytesPerRow);
        }
    }
    if (result == W3D_SUCCESS && c->format == W3D_FMT_CLUT)
        palette_read(c);        /* the program may have changed them */
    if (result == W3D_SUCCESS)
        c->HWlocked = TRUE;
    ReleaseSemaphore(&lock);
    return result;
}

static void W3D_UnLockHardware(W3D_Context *c R(a0))
{
    if (!c)
        return;
    ObtainSemaphore(&lock);
    N(w3dn_flush, native_of(c), 1, 0);
    unlock_bitmap(c);
    ReleaseSemaphore(&lock);
}

static void W3D_WaitIdle(W3D_Context *c R(a0))
{
    ObtainSemaphore(&lock);
    N(w3dn_flush, native_of(c), 1, 0);
    ReleaseSemaphore(&lock);
}

static ULONG W3D_CheckIdle(W3D_Context *c R(a0))
{
    ULONG idle;

    ObtainSemaphore(&lock);
    idle = native_state > 0 ? N(w3dn_idle, 0, 0, 0) : 1;
    ReleaseSemaphore(&lock);
    return idle ? W3D_SUCCESS : (ULONG)W3D_BUSY;
}

static ULONG query(ULONG what, ULONG destination)
{
    (void)destination;
    switch (what) {
    case W3D_Q_MAXTEXWIDTH: case W3D_Q_MAXTEXHEIGHT: case W3D_Q_MAXTEXWIDTH_P: case W3D_Q_MAXTEXHEIGHT_P:
        return 2048;
    case W3D_Q_DRAW_LINE_ST: case W3D_Q_DRAW_POLY_ST: case W3D_Q_TEXMAPPING3D: case W3D_Q_ANTIALIASING:
    case W3D_Q_ANTI_POINT: case W3D_Q_ANTI_LINE: case W3D_Q_ANTI_POLYGON: case W3D_Q_ANTI_FULLSCREEN:
    case W3D_Q_ENV_BLEND:       /* see W3D_SetTexEnv */
    case W3D_Q_PALETTECONV: case W3D_Q_LOGICOP: case W3D_Q_DITHERING:
        return W3D_NOT_SUPPORTED;
    case W3D_Q_INTERPOLATED:
        return W3D_PARTIALLY_SUPPORTED;
    case W3D_Q_CULLFACE:
        return W3D_FULLY_SUPPORTED;
    default:
        return what >= W3D_Q_DRAW_POINT && what <= W3D_Q_DRAW_LINE_TEX ? W3D_FULLY_SUPPORTED : W3D_NOT_SUPPORTED;
    }
}

static ULONG W3D_Query(W3D_Context *c R(a0), ULONG what R(d0), ULONG destination R(d1))
{
    return query(what, destination ? destination : c ? c->format : 0);
}

static ULONG texture_format_info(ULONG format, ULONG destination)
{
    if (format < W3D_CHUNKY || format >= W3D_TEXFORMATS)
        return W3D_TEXFMT_UNSUPPORTED;
    (void)destination;
    return W3D_TEXFMT_SUPPORTED | W3D_TEXFMT_FAST | W3D_TEXFMT_ARGBFAST;
}

static ULONG W3D_GetTexFmtInfo(W3D_Context *c R(a0), ULONG format R(d0), ULONG destination R(d1))
{
    return texture_format_info(format, destination ? destination : c ? c->format : 0);
}

/* ---- textures ------------------------------------------------------------------------- */

static const UBYTE texel_bytes[W3D_TEXFORMATS] = {0, 1, 2, 2, 3, 2, 4, 1, 1, 2, 1, 4};

static int exponent(int n)
{
    int e = 0;

    while ((1 << e) < n)
        ++e;
    return e;
}

static W3D_Texture *W3D_AllocTexObj(W3D_Context *c R(a0), ULONG *error R(a1), struct TagItem *tags R(a2))
{
    W3D_Texture *t = 0;
    ULONG format = GetTagData(W3D_ATO_FORMAT, 0, tags), width = GetTagData(W3D_ATO_WIDTH, 0, tags);
    ULONG height = GetTagData(W3D_ATO_HEIGHT, 0, tags), image = GetTagData(W3D_ATO_IMAGE, 0, tags);
    ULONG palette = GetTagData(W3D_ATO_PALETTE, 0, tags), mask = GetTagData(W3D_ATO_MIPMAP, 0, tags);
    ULONG mipmaps = GetTagData(W3D_ATO_MIPMAPPTRS, 0, tags);
    ULONG a[7];
    LONG result;

    if (!c) {
        result = W3D_ILLEGALINPUT;
        goto done;
    }
    t = AllocVec(TEXTURE_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t) {
        result = W3D_NOMEMORY;
        goto done;
    }
    t->driver = (void *)(((ULONG)(t + 1) + 7) & ~7u);
    a[0] = format, a[1] = width, a[2] = height, a[3] = image, a[4] = palette, a[5] = mask, a[6] = mipmaps;
    ObtainSemaphore(&lock);
    result = (LONG)N(w3dn_texture_new, t->driver, a, 0);
    if (result == W3D_SUCCESS)
        AddTail((struct List *)&c->restex, &t->link);
    ReleaseSemaphore(&lock);
    if (result != W3D_SUCCESS) {
        FreeVec(t);
        t = 0;
        goto done;
    }
    t->resident = TRUE;
    t->mipmap = mask != 0 || mipmaps != 0;
    t->matchfmt = TRUE;
    t->mipmapmask = mask;
    t->texsource = (void *)image;
    if (mipmaps)
        for (int i = 0; i < 16 && ((void **)mipmaps)[i]; ++i)
            t->mipmaps[i] = ((void **)mipmaps)[i];
    t->texfmtsrc = (int)format;
    t->palette = (ULONG *)palette;
    t->texwidth = (int)width;
    t->texheight = (int)height;
    t->texwidthexp = exponent((int)width);
    t->texheightexp = exponent((int)height);
    t->bytesperpix = texel_bytes[format];
    t->bytesperrow = (int)(width * texel_bytes[format]);
done:
    if (error)
        *error = (ULONG)result;
    return t;
}

static void W3D_FreeTexObj(W3D_Context *c R(a0), W3D_Texture *t R(a1))
{
    if (!c || !t)
        return;
    ObtainSemaphore(&lock);
    texture_free(t);
    ReleaseSemaphore(&lock);
}

static void W3D_ReleaseTexture(W3D_Context *c R(a0), W3D_Texture *t R(a1))
{
    /* textures stay on the card: nothing to do */
    (void)c, (void)t;
}

static void W3D_FlushTextures(W3D_Context *c R(a0))
{
    (void)c;
}

static ULONG W3D_SetFilter(W3D_Context *c R(a0), W3D_Texture *t R(a1), ULONG min R(d0), ULONG mag R(d1))
{
    ULONG result;

    (void)c;
    ObtainSemaphore(&lock);
    result = N(w3dn_texture_filter, texture_native(t), min, mag);
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_SetTexEnv(W3D_Context *c R(a0), W3D_Texture *t R(a1), ULONG env R(d1), W3D_Color *color R(a2))
{
    ULONG result, a[2] = {env & ~AMITHLON_TEXENV, (ULONG)color};

    /* W3D_BLEND is refused, and the mode before it kept, as Warp3D 4.2a's
     * drivers do (W3D_Permedia2.library returns -11; the ViRGE has REPLACE and
     * DECAL only). Programs were made on those cards: New Age asks for it for
     * its lights and its title, which must come out as W3D_MODULATE; done as
     * OpenGL describes it the lights vanish and the title is inverted. Our
     * own MiniGL, which knows what it asks for, sets AMITHLON_TEXENV. */
    if (env == W3D_BLEND)
        return (ULONG)W3D_UNSUPPORTEDTEXENV;
    env &= ~AMITHLON_TEXENV;
    ObtainSemaphore(&lock);
    result = N(w3dn_tex_env, native_of(c), texture_native(t), a);
    if (result == W3D_SUCCESS && c && (!t || (c->state & W3D_GLOBALTEXENV))) {
        c->globaltexenvmode = env;
        if (color) {
            c->globaltexenvcolor[0] = color->r, c->globaltexenvcolor[1] = color->g;
            c->globaltexenvcolor[2] = color->b, c->globaltexenvcolor[3] = color->a;
        }
    }
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_SetWrapMode(W3D_Context *c R(a0), W3D_Texture *t R(a1), ULONG s R(d0), ULONG tmode R(d1),
                             W3D_Color *border R(a2))
{
    ULONG result;

    (void)c, (void)border;
    ObtainSemaphore(&lock);
    result = N(w3dn_texture_wrap, texture_native(t), s, tmode);
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_UpdateTexImage(W3D_Context *c R(a0), W3D_Texture *t R(a1), void *image R(a2), int level R(d1),
                                ULONG *palette R(a3))
{
    ULONG result, a[5] = {(ULONG)image, (ULONG)level, (ULONG)palette, 0, 0};

    (void)c;
    if (!t)
        return (ULONG)W3D_ILLEGALINPUT;
    ObtainSemaphore(&lock);
    result = N(w3dn_texture_image, texture_native(t), a, 0);
    ReleaseSemaphore(&lock);
    if (result == W3D_SUCCESS) {
        if (!level)
            t->texsource = image;
        else if (level < 17)
            t->mipmaps[level - 1] = image;
        if (palette)
            t->palette = palette;
    }
    return result;
}

static ULONG W3D_UploadTexture(W3D_Context *c R(a0), W3D_Texture *t R(a1))
{
    (void)c, (void)t;
    return W3D_SUCCESS;
}

/* ---- drawing ------------------------------------------------------------------------ */

static ULONG draw(W3D_Context *c, ULONG kind, APTR what)
{
    ULONG result;

    ObtainSemaphore(&lock);
    result = N(w3dn_draw, native_of(c), kind, what);
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_DrawLine(W3D_Context *c R(a0), W3D_Line *line R(a1)) { return draw(c, W3DN_LINE, line); }
static ULONG W3D_DrawPoint(W3D_Context *c R(a0), W3D_Point *point R(a1)) { return draw(c, W3DN_POINT, point); }
static ULONG W3D_DrawTriangle(W3D_Context *c R(a0), W3D_Triangle *t R(a1)) { return draw(c, W3DN_TRIANGLE, t); }
static ULONG W3D_DrawTriFan(W3D_Context *c R(a0), W3D_Triangles *t R(a1)) { return draw(c, W3DN_TRIFAN, t); }
static ULONG W3D_DrawTriStrip(W3D_Context *c R(a0), W3D_Triangles *t R(a1)) { return draw(c, W3DN_TRISTRIP, t); }

/* ---- effects ------------------------------------------------------------------------- */

#define SIMPLE(function, args) \
    { ULONG result; ObtainSemaphore(&lock); result = function args; ReleaseSemaphore(&lock); return result; }

static ULONG W3D_SetAlphaMode(W3D_Context *c R(a0), ULONG mode R(d1), W3D_Float *reference R(a1))
SIMPLE(N, (w3dn_alpha_mode, native_of(c), mode, reference))

static ULONG W3D_SetBlendMode(W3D_Context *c R(a0), ULONG source R(d0), ULONG destination R(d1))
SIMPLE(N, (w3dn_blend_mode, native_of(c), source, destination))

/* The scissor rectangle, or none, into the context and to the native side. */
static ULONG set_scissor(W3D_Context *c, W3D_Scissor *scissor)
{
    if (scissor)
        c->scissor = *scissor;
    else
        c->scissor.left = c->scissor.top = 0, c->scissor.width = c->width, c->scissor.height = c->height;
    return N(w3dn_scissor, native_of(c), scissor, 0);
}

static ULONG W3D_SetDrawRegion(W3D_Context *c R(a0), struct BitMap *bitmap R(a1), int yoffset R(d1),
                               W3D_Scissor *scissor R(a2))
{
    struct RenderInfo info = {0, 0, 0, 0};
    LONG result;

    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    ObtainSemaphore(&lock);
    /* no bitmap: the one there is stays, with the new offset and scissor */
    if (!bitmap && c->w3dbitmap) {
        result = set_region(c, 0, (W3D_Bitmap *)c->drawregion, yoffset, 0, 0);
        goto done;
    }
    if (!bitmap)
        bitmap = c->drawregion;
    if (c->HWlocked && private_of(c)->locked == bitmap) {
        /* where W3D_LockHardware found it */
        info.Memory = c->drawmem;
        info.BytesPerRow = (WORD)c->bprow;
    } else if (c->HWlocked) {
        /* the hardware stays locked, on the new bitmap */
        N(w3dn_flush, native_of(c), 1, 0);
        unlock_bitmap(c);
        c->HWlocked = TRUE;
        if (P96Base && p96GetBitMapAttr(bitmap, P96BMA_ISP96)) {
            ULONG held = p96LockBitMap(bitmap, &info);

            if (held) {
                private_of(c)->locked = bitmap;
                private_of(c)->p96lock = held;
            } else
                info.Memory = 0;
        }
    }
    result = set_region(c, bitmap, 0, yoffset, info.Memory, info.BytesPerRow > 0 ? (ULONG)info.BytesPerRow : 0);
done:
    if (result == W3D_SUCCESS)
        set_scissor(c, scissor);
    ReleaseSemaphore(&lock);
    return (ULONG)result;
}

static ULONG W3D_SetFogParams(W3D_Context *c R(a0), W3D_Fog *fog R(a1), ULONG mode R(d1))
{
    ULONG result;

    ObtainSemaphore(&lock);
    result = N(w3dn_fog, native_of(c), fog, mode);
    if (result == W3D_SUCCESS && fog && c)
        c->fog = *fog;
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_SetColorMask(W3D_Context *c R(a0), W3D_Bool red R(d0), W3D_Bool green R(d1), W3D_Bool blue R(d2),
                              W3D_Bool alpha R(d3))
SIMPLE(N, (w3dn_color_mask, native_of(c), (red ? 1 : 0) | (green ? 2 : 0) | (blue ? 4 : 0) | (alpha ? 8 : 0), 0))

static ULONG W3D_SetStencilFunc(W3D_Context *c R(a0), ULONG function R(d0), ULONG reference R(d1), ULONG mask R(d2))
{
    ULONG a[3] = {function, reference, mask};

    SIMPLE(N, (w3dn_stencil_func, native_of(c), a, 0))
}

/* ---- Z buffer --------------------------------------------------------------------------- */

static ULONG buffers(W3D_Context *c)
{
    N(w3dn_buffers, native_of(c), c->zbufferalloc, c->stbufferalloc);
    return W3D_SUCCESS;
}

static ULONG W3D_AllocZBuffer(W3D_Context *c R(a0))
{
    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    c->zbufferalloc = TRUE;
    SIMPLE(buffers, (c))
}

static ULONG W3D_FreeZBuffer(W3D_Context *c R(a0))
{
    if (!c || !c->zbufferalloc)
        return (ULONG)W3D_NOZBUFFER;
    c->zbufferalloc = FALSE;
    SIMPLE(buffers, (c))
}

static ULONG W3D_ClearZBuffer(W3D_Context *c R(a0), W3D_Double *value R(a1))
{
    ULONG a[3] = {0, (ULONG)value, 0};

    if (!c || !c->zbufferalloc)
        return (ULONG)W3D_NOZBUFFER;
    SIMPLE(N, (w3dn_clear, native_of(c), R3D_CLEAR_DEPTH, a))
}

static ULONG span_read(W3D_Context *c, ULONG buffer, ULONG x, ULONG y, ULONG n, APTR to)
{
    ULONG a[5] = {buffer, x, y, n, (ULONG)to};

    SIMPLE(N, (w3dn_span_read, native_of(c), a, 0))
}

static ULONG span_write(W3D_Context *c, ULONG buffer, ULONG x, ULONG y, ULONG n, APTR values, APTR mask, ULONG one)
{
    ULONG a[7] = {buffer, x, y, n, (ULONG)values, (ULONG)mask, one};

    SIMPLE(N, (w3dn_span_write, native_of(c), a, 0))
}

static ULONG W3D_ReadZPixel(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), W3D_Double *z R(a1))
{
    return span_read(c, R3D_SPAN_DEPTH, x, y, 1, z);
}

static ULONG W3D_ReadZSpan(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG n R(d2), W3D_Double *z R(a1))
{
    return span_read(c, R3D_SPAN_DEPTH, x, y, n, z);
}

static ULONG W3D_SetZCompareMode(W3D_Context *c R(a0), ULONG mode R(d1))
SIMPLE(N, (w3dn_zcompare, native_of(c), mode, 0))

/* ---- stencil buffer ----------------------------------------------------------------------- */

static ULONG W3D_AllocStencilBuffer(W3D_Context *c R(a0))
{
    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    c->stbufferalloc = TRUE;
    SIMPLE(buffers, (c))
}

static ULONG W3D_ClearStencilBuffer(W3D_Context *c R(a0), ULONG *value R(a1))
{
    ULONG a[3] = {0, 0, value ? *value : 0};

    if (!c || !c->stbufferalloc)
        return (ULONG)W3D_NOSTENCILBUFFER;
    SIMPLE(N, (w3dn_clear, native_of(c), R3D_CLEAR_STENCIL, a))
}

static ULONG W3D_FillStencilBuffer(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG width R(d2),
                                   ULONG height R(d3), ULONG depth R(d4), void *data R(a1))
{
    ULONG *row, result = W3D_SUCCESS;
    const UBYTE *bytes = data;

    if (!c || !c->stbufferalloc)
        return (ULONG)W3D_NOSTENCILBUFFER;
    if (depth != 8 || !width || width > 4096)
        return (ULONG)W3D_UNSUPPORTED;
    row = AllocVec(width * 4, MEMF_ANY);
    if (!row)
        return (ULONG)W3D_NOMEMORY;
    for (ULONG j = 0; j < height && result == W3D_SUCCESS; ++j) {
        for (ULONG i = 0; i < width; ++i)
            row[i] = bytes[j * width + i];
        result = span_write(c, R3D_SPAN_STENCIL, x, y + j, width, row, 0, 0);
    }
    FreeVec(row);
    return result;
}

static ULONG W3D_FreeStencilBuffer(W3D_Context *c R(a0))
{
    if (!c || !c->stbufferalloc)
        return (ULONG)W3D_NOSTENCILBUFFER;
    c->stbufferalloc = FALSE;
    SIMPLE(buffers, (c))
}

static ULONG W3D_ReadStencilPixel(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG *st R(a1))
{
    return span_read(c, R3D_SPAN_STENCIL, x, y, 1, st);
}

static ULONG W3D_ReadStencilSpan(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG n R(d2), ULONG *st R(a1))
{
    return span_read(c, R3D_SPAN_STENCIL, x, y, n, st);
}

/* ---- functions of V1 added later ---------------------------------------------------------- */

static ULONG W3D_SetLogicOp(W3D_Context *c R(a0), ULONG operation R(d1))
SIMPLE(N, (w3dn_logic_op, native_of(c), operation, 0))

static ULONG W3D_Hint(W3D_Context *c R(a0), ULONG mode R(d0), ULONG quality R(d1))
{
    (void)c, (void)mode, (void)quality;
    return W3D_SUCCESS;
}

static ULONG W3D_SetDrawRegionWBM(W3D_Context *c R(a0), W3D_Bitmap *bitmap R(a1), W3D_Scissor *scissor R(a2))
{
    LONG result;

    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    if (!bitmap && !c->w3dbitmap)
        return W3D_SetDrawRegion(c, 0, c->yoffset, scissor);
    if (!bitmap)
        bitmap = (W3D_Bitmap *)c->drawregion;
    ObtainSemaphore(&lock);
    if (c->HWlocked)
        N(w3dn_flush, native_of(c), 1, 0);
    result = set_region(c, 0, bitmap, 0, 0, 0);
    if (result == W3D_SUCCESS)
        set_scissor(c, scissor);
    ReleaseSemaphore(&lock);
    return (ULONG)result;
}

static ULONG W3D_GetDriverState(W3D_Context *c R(a0))
{
    int there;

    (void)c;
    ObtainSemaphore(&lock);
    there = renderer_there();
    ReleaseSemaphore(&lock);
    return there ? W3D_SUCCESS : (ULONG)W3D_NOTVISIBLE;
}

static ULONG W3D_Flush(W3D_Context *c R(a0))
SIMPLE(N, (w3dn_flush, native_of(c), 0, 0))

static ULONG W3D_SetPenMask(W3D_Context *c R(a0), ULONG pen R(d1))
{
    (void)c, (void)pen;
    return W3D_SUCCESS;
}

static ULONG W3D_SetStencilOp(W3D_Context *c R(a0), ULONG sfail R(d0), ULONG dpfail R(d1), ULONG dppass R(d2))
{
    ULONG a[3] = {sfail, dpfail, dppass};

    SIMPLE(N, (w3dn_stencil_op, native_of(c), a, 0))
}

static ULONG W3D_SetWriteMask(W3D_Context *c R(a0), ULONG mask R(d1))
SIMPLE(N, (w3dn_write_mask, native_of(c), mask, 0))

static ULONG W3D_WriteStencilPixel(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG st R(d2))
{
    return span_write(c, R3D_SPAN_STENCIL, x, y, 1, 0, 0, st);
}

static ULONG W3D_WriteStencilSpan(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG n R(d2), ULONG *st R(a1),
                                  UBYTE *mask R(a2))
{
    return span_write(c, R3D_SPAN_STENCIL, x, y, n, st, mask, 0);
}

static ULONG W3D_WriteZPixel(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), W3D_Double *z R(a1))
{
    return span_write(c, R3D_SPAN_DEPTH, x, y, 1, z, 0, 0);
}

static ULONG W3D_WriteZSpan(W3D_Context *c R(a0), ULONG x R(d0), ULONG y R(d1), ULONG n R(d2), W3D_Double *z R(a1),
                            UBYTE *mask R(a2))
{
    return span_write(c, R3D_SPAN_DEPTH, x, y, n, z, mask, 0);
}

static ULONG W3D_SetCurrentColor(W3D_Context *c R(a0), W3D_Color *color R(a1))
{
    ULONG result = W3D_SUCCESS;

    if (c && color) {
        private_of(c)->current = *color;
        ObtainSemaphore(&lock);
        result = N(w3dn_current_color, native_of(c), color, 0);
        ReleaseSemaphore(&lock);
    }
    return result;
}

static ULONG W3D_SetCurrentPen(W3D_Context *c R(a0), ULONG pen R(d1))
{
    (void)c, (void)pen;
    return W3D_SUCCESS;
}

static ULONG W3D_UpdateTexSubImage(W3D_Context *c R(a0), W3D_Texture *t R(a1), void *image R(a2), ULONG level R(d1),
                                   ULONG *palette R(a3), W3D_Scissor *scissor R(a4), ULONG source_bpr R(d0))
{
    ULONG a[5] = {(ULONG)image, level, (ULONG)palette, (ULONG)scissor, source_bpr};

    (void)c;
    if (!t || !scissor)
        return (ULONG)W3D_ILLEGALINPUT;
    SIMPLE(N, (w3dn_texture_image, texture_native(t), a, 0))
}

static ULONG W3D_FreeAllTexObj(W3D_Context *c R(a0))
{
    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    ObtainSemaphore(&lock);
    while (c->restex.mlh_Head->mln_Succ)
        texture_free((W3D_Texture *)c->restex.mlh_Head);
    ReleaseSemaphore(&lock);
    return W3D_SUCCESS;
}

static ULONG W3D_GetDestFmt(void)
{
    return W3D_FMT_DRAWABLE | W3D_FMT_CLUT;
}

/* ---- V2 --------------------------------------------------------------------------------- */

static ULONG W3D_DrawLineStrip(W3D_Context *c R(a0), W3D_Lines *l R(a1)) { return draw(c, W3DN_LINESTRIP, l); }
static ULONG W3D_DrawLineLoop(W3D_Context *c R(a0), W3D_Lines *l R(a1)) { return draw(c, W3DN_LINELOOP, l); }

static W3D_Driver **W3D_GetDrivers(void)
{
    return drivers;
}

static ULONG W3D_QueryDriver(W3D_Driver *d R(a0), ULONG what R(d0), ULONG destination R(d1))
{
    (void)d;
    return query(what, destination);
}

static ULONG W3D_GetDriverTexFmtInfo(W3D_Driver *d R(a0), ULONG format R(d0), ULONG destination R(d1))
{
    (void)d;
    return texture_format_info(format, destination);
}

/* Is this a mode we draw in: 15 bits or more? */
static int mode_drawable(ULONG mode, struct DimensionInfo *dims)
{
    return mode != (ULONG)INVALID_ID && GetDisplayInfoData(0, (UBYTE *)dims, sizeof(*dims), DTAG_DIMS, mode) &&
           dims->MaxDepth >= 15;
}

static ULONG W3D_RequestMode(struct TagItem *tags R(a0))
{
    struct ScreenModeRequester *requester;
    ULONG mode = (ULONG)INVALID_ID;
    struct TagItem filter[] = {{ASLSM_MinDepth, 15}, {TAG_MORE, (ULONG)tags}};

    if (!AslBase)
        AslBase = OpenLibrary("asl.library", 38);
    if (!AslBase)
        return (ULONG)INVALID_ID;
    requester = AllocAslRequest(ASL_ScreenModeRequest, filter);
    if (requester) {
        if (AslRequest(requester, 0))
            mode = requester->sm_DisplayID;
        FreeAslRequest(requester);
    }
    return mode;
}

static ULONG W3D_SetScissor(W3D_Context *c R(a0), W3D_Scissor *scissor R(a1))
{
    ULONG result;

    if (!c)
        return (ULONG)W3D_ILLEGALINPUT;
    ObtainSemaphore(&lock);
    result = set_scissor(c, scissor);
    ReleaseSemaphore(&lock);
    return result;
}

static void W3D_FlushFrame(W3D_Context *c R(a0))
{
    ObtainSemaphore(&lock);
    N(w3dn_flush, native_of(c), 0, 0);
    ReleaseSemaphore(&lock);
}

static W3D_Driver *W3D_TestMode(ULONG mode R(d0))
{
    struct DimensionInfo dims;

    return mode_drawable(mode, &dims) ? &driver : 0;
}

static ULONG W3D_SetChromaTestBounds(W3D_Context *c R(a0), W3D_Texture *t R(a1), ULONG low R(d0), ULONG high R(d1),
                                     ULONG mode R(d2))
{
    ULONG a[3] = {low, high, mode};

    (void)c;
    SIMPLE(N, (w3dn_chroma, texture_native(t), a, 0))
}

static ULONG W3D_ClearDrawRegion(W3D_Context *c R(a0), ULONG color R(d0))
{
    ULONG a[3] = {color, 0, 0};

    SIMPLE(N, (w3dn_clear, native_of(c), R3D_CLEAR_COLOR, a))
}

/* ---- V3 ---------------------------------------------------------------------------------- */

static ULONG W3D_DrawTriangleV(W3D_Context *c R(a0), W3D_TriangleV *t R(a1)) { return draw(c, W3DN_TRIANGLEV, t); }
static ULONG W3D_DrawTriFanV(W3D_Context *c R(a0), W3D_TrianglesV *t R(a1)) { return draw(c, W3DN_TRIFANV, t); }
static ULONG W3D_DrawTriStripV(W3D_Context *c R(a0), W3D_TrianglesV *t R(a1)) { return draw(c, W3DN_TRISTRIPV, t); }

static W3D_ScreenMode *W3D_GetScreenmodeList(void)
{
    W3D_ScreenMode *first = 0, *last = 0;
    ULONG mode = (ULONG)INVALID_ID;

    while ((mode = NextDisplayInfo(mode)) != (ULONG)INVALID_ID) {
        struct DimensionInfo dims;
        struct NameInfo names;
        W3D_ScreenMode *m;

        if (!mode_drawable(mode, &dims))
            continue;
        m = AllocVec(sizeof(*m), MEMF_PUBLIC | MEMF_CLEAR);
        if (!m)
            break;
        m->ModeID = mode;
        m->Width = (ULONG)(dims.Nominal.MaxX - dims.Nominal.MinX + 1);
        m->Height = (ULONG)(dims.Nominal.MaxY - dims.Nominal.MinY + 1);
        m->Depth = dims.MaxDepth;
        if (GetDisplayInfoData(0, (UBYTE *)&names, sizeof(names), DTAG_NAME, mode))
            for (int i = 0; i < DISPLAYNAMELEN - 1 && names.Name[i]; ++i)
                m->DisplayName[i] = (char)names.Name[i];
        m->Driver = &driver;
        if (last)
            last->Next = m;
        else
            first = m;
        last = m;
    }
    return first;
}

/* ---- V4: vertex arrays ---------------------------------------------------------------- */

static ULONG W3D_VertexPointer(W3D_Context *c R(a0), void *pointer R(a1), int stride R(d0), ULONG mode R(d1),
                               ULONG flags R(d2))
{
    if (!c || mode > W3D_VERTEX_D_D_D)
        return (ULONG)W3D_ILLEGALINPUT;
    c->VertexPointer = pointer;
    c->VPStride = stride;
    c->VPMode = mode;
    c->VPFlags = flags;
    return W3D_SUCCESS;
}

static ULONG W3D_TexCoordPointer(W3D_Context *c R(a0), void *pointer R(a1), int stride R(d0), int unit R(d1),
                                 int off_v R(d2), int off_w R(d3), ULONG flags R(d4))
{
    if (!c || unit < 0 || unit >= W3D_MAX_TMU)
        return (ULONG)W3D_ILLEGALINPUT;
    c->TexCoordPointer[unit] = pointer;
    c->TPStride[unit] = stride;
    c->TPVOffs[unit] = off_v;
    c->TPWOffs[unit] = off_w;
    c->TPFlags[unit] = (int)flags;
    return W3D_SUCCESS;
}

static ULONG W3D_ColorPointer(W3D_Context *c R(a0), void *pointer R(a1), int stride R(d0), ULONG format R(d1),
                              ULONG mode R(d2), ULONG flags R(d3))
{
    if (!c || (pointer && format != W3D_COLOR_FLOAT && format != W3D_COLOR_UBYTE))
        return (ULONG)W3D_ILLEGALINPUT;
    if (pointer && mode != W3D_CMODE_RGB && mode != W3D_CMODE_BGR && mode != W3D_CMODE_RGBA &&
        mode != W3D_CMODE_ARGB && mode != W3D_CMODE_BGRA)
        return (ULONG)W3D_ILLEGALINPUT;
    c->ColorPointer = pointer;
    c->CPStride = stride;
    c->CPMode = format | mode;
    c->CPFlags = flags;
    return W3D_SUCCESS;
}

static ULONG W3D_BindTexture(W3D_Context *c R(a0), ULONG tmu R(d0), W3D_Texture *t R(a1))
{
    if (!c || tmu >= W3D_MAX_TMU)
        return (ULONG)W3D_ILLEGALINPUT;
    c->CurrentTex[tmu] = t;
    return W3D_SUCCESS;
}

/* the arrays as w3dn_draw_array has them; only unit 0's texture is drawn */
static ULONG draw_array(W3D_Context *c, ULONG primitive, ULONG base_vertex, ULONG count, ULONG type, void *indices)
{
    ULONG a[W3DN_ARRAY_BYTES / 4], result;

    if (!c || !c->VertexPointer)
        return (ULONG)W3D_ILLEGALINPUT;
    a[W3DN_ARRAY_PRIMITIVE / 4] = primitive;
    a[W3DN_ARRAY_BASE / 4] = base_vertex;
    a[W3DN_ARRAY_COUNT / 4] = count;
    a[W3DN_ARRAY_INDEX_TYPE / 4] = type;
    a[W3DN_ARRAY_INDICES / 4] = (ULONG)indices;
    a[W3DN_ARRAY_VERTICES / 4] = (ULONG)c->VertexPointer;
    a[W3DN_ARRAY_VSTRIDE / 4] = (ULONG)c->VPStride;
    a[W3DN_ARRAY_VMODE / 4] = c->VPMode;
    a[W3DN_ARRAY_TEXCOORDS / 4] = (ULONG)c->TexCoordPointer[0];
    a[W3DN_ARRAY_TSTRIDE / 4] = (ULONG)c->TPStride[0];
    a[W3DN_ARRAY_TOFF_V / 4] = (ULONG)c->TPVOffs[0];
    a[W3DN_ARRAY_TOFF_W / 4] = (ULONG)c->TPWOffs[0];
    a[W3DN_ARRAY_TFLAGS / 4] = (ULONG)c->TPFlags[0];
    a[W3DN_ARRAY_COLORS / 4] = (ULONG)c->ColorPointer;
    a[W3DN_ARRAY_CSTRIDE / 4] = (ULONG)c->CPStride;
    a[W3DN_ARRAY_CFORMAT / 4] = c->CPMode & (W3D_COLOR_FLOAT | W3D_COLOR_UBYTE);
    a[W3DN_ARRAY_CMODE / 4] = c->CPMode & ~(W3D_COLOR_FLOAT | W3D_COLOR_UBYTE);
    a[W3DN_ARRAY_TEXTURE / 4] = (ULONG)c->CurrentTex[0];
    CopyMem(&private_of(c)->current, &a[W3DN_ARRAY_COLOR / 4], sizeof(W3D_Color));
    ObtainSemaphore(&lock);
    result = N(w3dn_draw_array, native_of(c), (ULONG)a, 0);
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG W3D_DrawArray(W3D_Context *c R(a0), ULONG primitive R(d0), ULONG base_vertex R(d1), ULONG count R(d2))
{
    return draw_array(c, primitive, base_vertex, count, 0xffffffffu, 0);
}

static ULONG W3D_DrawElements(W3D_Context *c R(a0), ULONG primitive R(d0), ULONG type R(d1), ULONG count R(d2),
                              void *indices R(a1))
{
    if (type > W3D_INDEX_ULONG || !indices)
        return (ULONG)W3D_ILLEGALINPUT;
    return draw_array(c, primitive, 0, count, type, indices);
}

static void W3D_SetFrontFace(W3D_Context *c R(a0), ULONG direction R(d0))
{
    if (!c)
        return;
    ObtainSemaphore(&lock);
    if (N(w3dn_front_face, native_of(c), direction, 0) == W3D_SUCCESS)
        c->FrontFaceOrder = direction;
    ReleaseSemaphore(&lock);
}

static void W3D_FreeScreenmodeList(W3D_ScreenMode *list R(a0))
{
    while (list) {
        W3D_ScreenMode *next = list->Next;

        FreeVec(list);
        list = next;
    }
}

static ULONG W3D_BestModeID(struct TagItem *tags R(a0))
{
    ULONG depth = GetTagData(W3D_BMI_DEPTH, 16, tags);
    struct TagItem best[] = {
        {BIDTAG_NominalWidth, GetTagData(W3D_BMI_WIDTH, 640, tags)},
        {BIDTAG_NominalHeight, GetTagData(W3D_BMI_HEIGHT, 480, tags)},
        {BIDTAG_Depth, depth < 15 ? 15 : depth},
        {TAG_DONE, 0},
    };

    return BestModeIDA(best);
}

/* ---- the library ---------------------------------------------------------------------- */

static struct Library *LibOpen(struct W3DBase *b R(a6))
{
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static BPTR expunge(struct W3DBase *b)
{
    BPTR segments;

    if (b->library.lib_OpenCnt) {
        b->library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    segments = b->segments;
    Remove(&b->library.lib_Node);
    if (ring && native_state > 0)
        N(w3dn_flush, 0, 1, 0);
    if (ring)
        FreeMem(ring, W3DN_RING_BYTES + W3DN_REPLY_BYTES);
    ring = 0;
    if (P96Base)
        CloseLibrary(P96Base);
    if (AslBase)
        CloseLibrary(AslBase);
    CloseLibrary(UtilityBase);
    if (IntuitionBase)
        CloseLibrary(&IntuitionBase->LibNode);
    CloseLibrary(&GfxBase->LibNode);
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct W3DBase *b R(a6))
{
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct W3DBase *b R(a6))
{
    return expunge(b);
}

static ULONG LibNull(void)
{
    return 0;
}

/* In the order of the LVOs: Warp3D.fd, bias 30. */
static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull,
    W3D_CreateContext,          /*  -30 */
    W3D_DestroyContext,         /*  -36 */
    W3D_GetState,               /*  -42 */
    W3D_SetState,               /*  -48 */
    W3D_CheckDriver,            /*  -54 */
    W3D_LockHardware,           /*  -60 */
    W3D_UnLockHardware,         /*  -66 */
    W3D_WaitIdle,               /*  -72 */
    W3D_CheckIdle,              /*  -78 */
    W3D_Query,                  /*  -84 */
    W3D_GetTexFmtInfo,          /*  -90 */
    W3D_AllocTexObj,            /*  -96 */
    W3D_FreeTexObj,             /* -102 */
    W3D_ReleaseTexture,         /* -108 */
    W3D_FlushTextures,          /* -114 */
    W3D_SetFilter,              /* -120 */
    W3D_SetTexEnv,              /* -126 */
    W3D_SetWrapMode,            /* -132 */
    W3D_UpdateTexImage,         /* -138 */
    W3D_UploadTexture,          /* -144 */
    W3D_DrawLine,               /* -150 */
    W3D_DrawPoint,              /* -156 */
    W3D_DrawTriangle,           /* -162 */
    W3D_DrawTriFan,             /* -168 */
    W3D_DrawTriStrip,           /* -174 */
    W3D_SetAlphaMode,           /* -180 */
    W3D_SetBlendMode,           /* -186 */
    W3D_SetDrawRegion,          /* -192 */
    W3D_SetFogParams,           /* -198 */
    W3D_SetColorMask,           /* -204 */
    W3D_SetStencilFunc,         /* -210 */
    W3D_AllocZBuffer,           /* -216 */
    W3D_FreeZBuffer,            /* -222 */
    W3D_ClearZBuffer,           /* -228 */
    W3D_ReadZPixel,             /* -234 */
    W3D_ReadZSpan,              /* -240 */
    W3D_SetZCompareMode,        /* -246 */
    W3D_AllocStencilBuffer,     /* -252 */
    W3D_ClearStencilBuffer,     /* -258 */
    W3D_FillStencilBuffer,      /* -264 */
    W3D_FreeStencilBuffer,      /* -270 */
    W3D_ReadStencilPixel,       /* -276 */
    W3D_ReadStencilSpan,        /* -282 */
    W3D_SetLogicOp,             /* -288 */
    W3D_Hint,                   /* -294 */
    W3D_SetDrawRegionWBM,       /* -300 */
    W3D_GetDriverState,         /* -306 */
    W3D_Flush,                  /* -312 */
    W3D_SetPenMask,             /* -318 */
    W3D_SetStencilOp,           /* -324 */
    W3D_SetWriteMask,           /* -330 */
    W3D_WriteStencilPixel,      /* -336 */
    W3D_WriteStencilSpan,       /* -342 */
    W3D_WriteZPixel,            /* -348 */
    W3D_WriteZSpan,             /* -354 */
    W3D_SetCurrentColor,        /* -360 */
    W3D_SetCurrentPen,          /* -366 */
    W3D_UpdateTexSubImage,      /* -372 */
    W3D_FreeAllTexObj,          /* -378 */
    W3D_GetDestFmt,             /* -384 */
    W3D_DrawLineStrip,          /* -390 */
    W3D_DrawLineLoop,           /* -396 */
    W3D_GetDrivers,             /* -402 */
    W3D_QueryDriver,            /* -408 */
    W3D_GetDriverTexFmtInfo,    /* -414 */
    W3D_RequestMode,            /* -420 */
    W3D_SetScissor,             /* -426 */
    W3D_FlushFrame,             /* -432 */
    W3D_TestMode,               /* -438 */
    W3D_SetChromaTestBounds,    /* -444 */
    W3D_ClearDrawRegion,        /* -450 */
    W3D_DrawTriangleV,          /* -456 */
    W3D_DrawTriFanV,            /* -462 */
    W3D_DrawTriStripV,          /* -468 */
    W3D_GetScreenmodeList,      /* -474 */
    W3D_FreeScreenmodeList,     /* -480 */
    W3D_BestModeID,             /* -486 */
    W3D_VertexPointer,          /* -492, V4 */
    W3D_TexCoordPointer,        /* -498 */
    W3D_ColorPointer,           /* -504 */
    W3D_BindTexture,            /* -510 */
    W3D_DrawArray,              /* -516 */
    W3D_DrawElements,           /* -522 */
    W3D_SetFrontFace,           /* -528 */
    (APTR)-1,
};

/* The names, in the same order, for reference */
const char lvo_names[] =
    "W3D_CreateContext W3D_DestroyContext W3D_GetState W3D_SetState W3D_CheckDriver W3D_LockHardware "
    "W3D_UnLockHardware W3D_WaitIdle W3D_CheckIdle W3D_Query W3D_GetTexFmtInfo W3D_AllocTexObj W3D_FreeTexObj "
    "W3D_ReleaseTexture W3D_FlushTextures W3D_SetFilter W3D_SetTexEnv W3D_SetWrapMode W3D_UpdateTexImage "
    "W3D_UploadTexture W3D_DrawLine W3D_DrawPoint W3D_DrawTriangle W3D_DrawTriFan W3D_DrawTriStrip "
    "W3D_SetAlphaMode W3D_SetBlendMode W3D_SetDrawRegion W3D_SetFogParams W3D_SetColorMask W3D_SetStencilFunc "
    "W3D_AllocZBuffer W3D_FreeZBuffer W3D_ClearZBuffer W3D_ReadZPixel W3D_ReadZSpan W3D_SetZCompareMode "
    "W3D_AllocStencilBuffer W3D_ClearStencilBuffer W3D_FillStencilBuffer W3D_FreeStencilBuffer "
    "W3D_ReadStencilPixel W3D_ReadStencilSpan W3D_SetLogicOp W3D_Hint W3D_SetDrawRegionWBM W3D_GetDriverState "
    "W3D_Flush W3D_SetPenMask W3D_SetStencilOp W3D_SetWriteMask W3D_WriteStencilPixel W3D_WriteStencilSpan "
    "W3D_WriteZPixel W3D_WriteZSpan W3D_SetCurrentColor W3D_SetCurrentPen W3D_UpdateTexSubImage "
    "W3D_FreeAllTexObj W3D_GetDestFmt W3D_DrawLineStrip W3D_DrawLineLoop W3D_GetDrivers W3D_QueryDriver "
    "W3D_GetDriverTexFmtInfo W3D_RequestMode W3D_SetScissor W3D_FlushFrame W3D_TestMode "
    "W3D_SetChromaTestBounds W3D_ClearDrawRegion W3D_DrawTriangleV W3D_DrawTriFanV W3D_DrawTriStripV "
    "W3D_GetScreenmodeList W3D_FreeScreenmodeList W3D_BestModeID W3D_VertexPointer W3D_TexCoordPointer "
    "W3D_ColorPointer W3D_BindTexture W3D_DrawArray W3D_DrawElements W3D_SetFrontFace";

static struct Library *LibInit(struct W3DBase *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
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
    InitSemaphore(&lock);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    if (!GfxBase || !UtilityBase) {
        if (GfxBase)
            CloseLibrary(&GfxBase->LibNode);
        if (UtilityBase)
            CloseLibrary(UtilityBase);
        FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
        return 0;
    }
    /* without Picasso96 only W3D_Bitmap targets */
    P96Base = OpenLibrary("Picasso96API.library", 2);
    return &b->library;
}

static const ULONG init_table[4] = {sizeof(struct W3DBase), (ULONG)functions, 0, (ULONG)LibInit};

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
