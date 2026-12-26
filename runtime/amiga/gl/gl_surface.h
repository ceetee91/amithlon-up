/* SPDX-License-Identifier: MIT */
/* The picture of an Amithlon GL context: see gl_surface.c */
#ifndef GL_SURFACE_H
#define GL_SURFACE_H

struct gl_surface {
    struct Window *window;
    struct RastPort *rp;
    struct Screen *screen;
    ULONG id;                           /* the context's number on the PC */
    LONG left, bottom, width, height;   /* the drawing area in the rastport, from its bottom left */
    BOOL fixed_size;                    /* the program gave the size */
    struct BitMap *bitmap;              /* the picture, before it goes into the rastport */
    ULONG format;                       /* the bitmap's W3D_FMT_* */
    /* on a colour-mapped screen, the picture as pens instead: */
    struct ColorMap *colormap;          /* whose pens */
    UBYTE pens[256];                    /* for RGB 3-3-2 */
    BOOL have_pens;
    UBYTE *argb, *chunky;               /* AllocVec'ed */
    ULONG chunky_row;
};

#define FAILED_BITMAP 5         /* no Picasso96 bitmap like the rastport's */
#define FAILED_FORMAT 6

#endif
