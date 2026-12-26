/* SPDX-License-Identifier: MIT */
/* OpenGL through the 3D ring: the commands that agl.library, minigl.library
 * and ogles2/ogles3.library send, through warp3d.elf's client
 * (amiga/gl/gl_client.c), to amithlon-gl (userspace/gl/glstream.c). They
 * share the ring of include/amithlon_3d_ring.h, its header and its rules,
 * with the Warp3D commands.
 *
 * Everything is little-endian: the client converts what the 68k program
 * passed. The function numbers are those of amiga/gl/gl_functions.list,
 * as amiga/gl/glgen.py numbers them (gl_ids.auto.h).
 */
#ifndef AMITHLON_GL_RING_H
#define AMITHLON_GL_RING_H

#include <stdint.h>

#define R3D_GL_FIRST 32
enum r3d_gl_op {
    R3D_GL_CONTEXT = 32,        /* struct r3d_gl_context */
    R3D_GL_CURRENT = 33,        /* struct r3d_gl_current */
    R3D_GL_CALL = 34,           /* struct r3d_gl_call, then the arguments */
    R3D_GL_SWAP = 35,           /* struct r3d_gl_swap */
    R3D_GL_OPS
};

/* The APIs of a context */
#define R3D_GL_API_COMPAT 1     /* OpenGL 1.x as agl and MiniGL have it: a compatibility profile */
#define R3D_GL_API_ES2 2
#define R3D_GL_API_ES3 3

/* What a context's framebuffer has */
#define R3D_GL_DEPTH 1
#define R3D_GL_STENCIL 2
#define R3D_GL_ALPHA 4
#define R3D_GL_ACCUM 8

/* Makes a context (when the id is new), or with destroy set, ends it.
 * share: a context whose objects it shares, 0 for none. */
struct r3d_gl_context {
    uint32_t id, api, share, flags, destroy, reserved;
};

/* The context that the R3D_GL_CALLs after it are for, and the size of its
 * framebuffer; the framebuffer's contents are lost when the size changes.
 * id 0: none. */
struct r3d_gl_current {
    uint32_t id, width, height, reserved;
};

/* A call of a GL function. reply: Amiga address where the renderer writes
 * what the call gives back, 0 when it gives nothing (the return value at
 * reply + 0, eight bytes; output arrays where their arguments say).
 *
 * The arguments follow in the order of the function's parameters:
 * - integers of up to 32 bits, floats: 4 bytes each (sign or zero
 *   extended); doubles and 64-bit integers: 8 bytes;
 * - an input array: struct r3d_gl_array, then its bytes padded to 4, or,
 *   with R3D_GL_BY_ADDRESS, the Amiga address of the bytes (4 bytes),
 *   which the renderer reads and converts itself;
 * - an output array: struct r3d_gl_array; with R3D_GL_BY_ADDRESS the
 *   renderer writes the bytes at an Amiga address (4 bytes follow), as
 *   they are in Amiga memory (big-endian); otherwise little-endian at
 *   reply + offset (4 bytes follow: the offset).
 */
struct r3d_gl_call {
    uint32_t function, reply;
};

#define R3D_GL_BY_ADDRESS 0x80000000u   /* in r3d_gl_array.bytes */
#define R3D_GL_NULL 0x40000000u         /* in r3d_gl_array.bytes: a null pointer, nothing follows */
/* both: OpenGL ES with a pixel buffer bound, the pointer of an image call is
 * an offset into it (4 bytes follow: the offset) */
#define R3D_GL_OFFSET (R3D_GL_BY_ADDRESS | R3D_GL_NULL)
#define R3D_GL_BYTES 0x3fffffffu

/* unit: the size of the values, for the byte order (1, 2, 4, 8). 0: raw
 * bytes in the program's order (images: the renderer has GL swap them as
 * GL_UNPACK_SWAP_BYTES / GL_PACK_SWAP_BYTES would). */
struct r3d_gl_array {
    uint32_t bytes, unit;
};

/* The current context's picture into a bitmap in Amiga memory, at (x, y)
 * from its top left; rows go top down there, bottom up in GL. format is
 * one W3D_FMT_* bit (amithlon_warp3d.h). The part of the picture from
 * (source_x, source_y), GL's coordinates, width by height. */
struct r3d_gl_swap {
    uint32_t address, bytes_per_row, format;
    int32_t x, y;
    uint32_t width, height;
    int32_t source_x, source_y;
    uint32_t reserved;
};

#endif
