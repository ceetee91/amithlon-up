/* SPDX-License-Identifier: MIT */
/* The picture of an Amithlon GL context (agl.library, ogles2.library), and
 * how it gets into a window, a rastport or a screen: included by the
 * libraries, after their control() and the library bases. */

static ULONG *surface_failed;   /* the library's "failed" */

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

/* ---- sizes and bitmaps ---- */

/* The rastport's height, for turning AMA_Bottom into a row */
static LONG rastport_height(struct gl_surface *c)
{
    if (c->window)
        return (c->window->Flags & WFLG_GIMMEZEROZERO) ? c->window->GZZHeight : c->window->Height;
    if (c->rp && c->rp->BitMap)
        return c->rp->BitMap->Rows;
    return c->height;
}

/* Left, bottom, width and height from a window, when the program does not give them */
static void window_area(struct gl_surface *c)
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

static void free_bitmap(struct gl_surface *c)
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

static void free_pens(struct gl_surface *c)
{
    if (c->have_pens)
        for (int i = 0; i < 256; ++i)
            ReleasePen(c->colormap, c->pens[i]);
    c->have_pens = FALSE;
}

/* The screen's colour map, for a rastport of 8 bits or fewer */
static struct ColorMap *colormap_of(struct gl_surface *c)
{
    if (c->window)
        return c->window->WScreen->ViewPort.ColorMap;
    if (c->screen)
        return c->screen->ViewPort.ColorMap;
    return 0;
}

/* Pens for 256 colours, RGB 3-3-2, the nearest the screen has or can give */
static int get_pens(struct gl_surface *c)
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
static int make_chunky(struct gl_surface *c)
{
    free_bitmap(c);
    if (!get_pens(c)) {
        *surface_failed = FAILED_BITMAP;
        return 0;
    }
    c->chunky_row = ((ULONG)c->width + 15) & ~15u;
    c->argb = AllocVec((ULONG)c->width * (ULONG)c->height * 4, MEMF_PUBLIC);
    c->chunky = AllocVec(c->chunky_row * (ULONG)c->height, MEMF_PUBLIC);
    if (!c->argb || !c->chunky) {
        free_bitmap(c);
        *surface_failed = FAILED_BITMAP;
        return 0;
    }
    c->format = W3D_FMT_CLUT;
    return 1;
}

/* The context's bitmap, the size of its area, like the rastport's (in
 * video memory, a friend of its bitmap); 0 if it cannot be had. */
static int make_bitmap(struct gl_surface *c)
{
    struct BitMap *friend = c->rp ? c->rp->BitMap : 0;
    ULONG depth = friend ? GetBitMapAttr(friend, BMA_DEPTH) : 16, rgb;

    if (depth <= 8)
        return make_chunky(c);
    free_bitmap(c);
    c->bitmap = AllocBitMap((ULONG)c->width, (ULONG)c->height, depth, BMF_MINPLANES | BMF_DISPLAYABLE, friend);
    if (!c->bitmap) {
        *surface_failed = FAILED_BITMAP;
        return 0;
    }
    if (!P96Base || !p96GetBitMapAttr(c->bitmap, P96BMA_ISP96)) {
        *surface_failed = FAILED_BITMAP;
        free_bitmap(c);
        return 0;
    }
    rgb = p96GetBitMapAttr(c->bitmap, P96BMA_RGBFORMAT);
    c->format = rgb < 14 ? formats[rgb] : 0;
    if (!c->format || c->format == W3D_FMT_CLUT) {
        *surface_failed = FAILED_FORMAT;
        free_bitmap(c);
        return 0;
    }
    return 1;
}

static void make_current_size(struct gl_surface *c)
{
    ULONG args[3] = {c->id, (ULONG)c->width, (ULONG)c->height};

    control(GLN_CURRENT, args);
}

/* The picture into the rastport */
static void present(struct gl_surface *c)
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
        if (native_control(GLN_SWAP_PENS, (ULONG)args, c->id))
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
    native_control(GLN_SWAP, (ULONG)args, c->id);
    p96UnlockBitMap(c->bitmap, lock);
    BltBitMapRastPort(c->bitmap, 0, 0, c->rp, c->left, top, c->width, c->height, 0xc0);
}

static void free_surface(struct gl_surface *c)
{
    free_bitmap(c);
    free_pens(c);
}
