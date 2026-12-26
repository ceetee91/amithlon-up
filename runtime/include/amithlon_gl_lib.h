/* SPDX-License-Identifier: MIT */
/* How the GL libraries (agl.library, minigl.library, ogles2/ogles3.library)
 * reach the GL client in warp3d.elf: through Amithlon's Warp3D.library,
 * which loaded it and owns the ring.
 *
 * A GL library opens Warp3D.library (version 3 or later) and calls
 * W3D_CheckDriver(); if that says W3D_DRIVER_3DHW, the block below, right
 * after the library base's struct Library, a pad word and the segment
 * list, has the native functions (fastcall pointers, which take d0, d1
 * and d2 and give d0). Another Warp3D.library does not have the magic
 * there, and the GL library then does without.
 */
#ifndef AMITHLON_GL_LIB_H
#define AMITHLON_GL_LIB_H

#define AMITHLON_GL_MAGIC 0x414D474Cu       /* 'AMGL' */
#define AMITHLON_GL_VERSION 1
#define AMITHLON_GL_OFFSET 40               /* in Warp3D.library's base */

struct amithlon_gl_entry {
    unsigned long magic, version;
    void *control;      /* gln_control(op, address of longwords) */
    void *agl;          /* gln_agl(number of the entry, address of the 68k stub's frame) */
    void *es;           /* gln_es(place in ogles2/3's dispatch table, address of the arguments on the stack) */
    void *reserved[3];
};

/* gln_control's operations (amiga/gl/gl_client.c) */
#define GLN_NEW 1       /* api (R3D_GL_API_*), R3D_GL_* flags, share -> context id, 0 if none */
#define GLN_FREE 2      /* id */
#define GLN_CURRENT 3   /* id (0: none), width, height -> 1 */
#define GLN_SWAP 4      /* address, bytes per row, W3D_FMT_*, x, y, width, height, source x, source y -> 1; waits */
#define GLN_FINISH 5    /* waits until the renderer has done everything -> 1 */
#define GLN_SWAP_PENS 6 /* ARGB buffer (width * 4 bytes a row), chunky address, its bytes per row, 256 pens for
                         * RGB 3-3-2, width, height -> 1; waits: the picture for a colour-mapped screen */

#endif
