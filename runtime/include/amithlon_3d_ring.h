/* SPDX-License-Identifier: MIT */
/* The command ring between the Warp3D code in the emulator (warp3d.elf, the
 * client) and the 3D renderer (render3d.c in amithlon-gl, the server).
 *
 * The ring is a block of Amiga memory, whose address and size the client
 * gives the doorbell (/dev/amithlon_3d, AMITHLON_3D_SET_RING). Positions in
 * the ring are byte counts since SET_RING, wrapping at 2^32; the size is a
 * power of two, so a position's offset in the ring is position % size. The
 * client writes commands from offset 0 on and tells the doorbell how far it
 * wrote (SUBMIT); the server executes everything up to there and says so
 * (COMPLETE). The client must not overwrite what is not yet done.
 *
 * A command is a header and its body, 8-byte aligned; "bytes" counts both.
 * A command never runs past the end of the ring: when it would not fit, the
 * client fills the rest of the ring with one R3D_WRAP and goes on at
 * offset 0.
 *
 * Everything here is little-endian: both sides are x86 code. The client
 * converts what the 68k program gave it (big-endian). Addresses are Amiga
 * addresses, which are the client process's addresses: the server reads and
 * writes them through /proc/<pid>/mem (the doorbell reports the pid).
 * Constants of Warp3D (W3D_*) keep the numbers the Warp3D API gave them;
 * the values used here are listed in amithlon_warp3d.h.
 */
#ifndef AMITHLON_3D_RING_H
#define AMITHLON_3D_RING_H

#include <stdint.h>

#define R3D_VERSION 1

struct r3d_header {
    uint16_t op;
    uint16_t flags;             /* 0 */
    uint32_t bytes;             /* header and body, a multiple of 8 */
};

enum r3d_op {
    R3D_NOP = 0,
    R3D_WRAP = 1,               /* the rest of the ring is unused; go on at offset 0 */
    R3D_CONTEXT = 2,            /* struct r3d_context */
    R3D_TARGET = 3,             /* struct r3d_target */
    R3D_STATE = 4,              /* struct r3d_state */
    R3D_CLEAR = 5,              /* struct r3d_clear */
    R3D_DRAW = 6,               /* struct r3d_draw, then the vertices */
    R3D_TEXTURE = 7,            /* struct r3d_texture: an image (or part of one) for a texture */
    R3D_TEXTURE_PARAMS = 8,     /* struct r3d_texture_params */
    R3D_TEXTURE_FREE = 9,       /* struct r3d_id */
    R3D_FLUSH = 10,             /* no body: write what was drawn into the target's memory */
    R3D_BUFFERS = 11,           /* struct r3d_buffers: the depth and stencil buffers */
    R3D_READ = 12,              /* struct r3d_span: depth or stencil values into Amiga memory */
    R3D_WRITE = 13,             /* struct r3d_span, then the values, then a mask */
    R3D_OPS
};

/* Selects the context that the commands after it are for; made at its
 * first use. With destroy set, the context and its buffers go away. */
struct r3d_context {
    uint32_t id, destroy;
};

/* Where the current context draws: a bitmap in Amiga memory (video memory
 * or not). format is one W3D_FMT_* bit. The context's depth and stencil
 * buffers keep their contents, whatever the target's size and address. */
/* palette: for W3D_FMT_CLUT, the address of 256 colours 0x00RRGGBB
 * (big-endian) in Amiga memory, read again at each load and flush */
struct r3d_target {
    uint32_t address, bytes_per_row, width, height, format, palette;
};

/* The drawing state of the current context. Sent whole when it changed,
 * before the drawing it is for. Numbers are Warp3D's. */
struct r3d_state {
    uint32_t enable;            /* W3D_TEXMAPPING ... W3D_CHROMATEST bits */
    uint32_t blend_source, blend_destination;   /* W3D_ZERO ... */
    uint32_t alpha_function;    /* W3D_A_* */
    float alpha_reference;      /* 0..1 */
    uint32_t depth_function;    /* W3D_Z_* */
    uint32_t stencil_function, stencil_reference, stencil_mask;  /* W3D_ST_NEVER ... */
    uint32_t stencil_fail, stencil_depth_fail, stencil_pass;     /* W3D_ST_KEEP ... */
    uint32_t stencil_write_mask;
    uint32_t color_mask;        /* bit 0 red, 1 green, 2 blue, 3 alpha: written if set */
    uint32_t fog_mode;          /* W3D_FOG_*, used if W3D_FOGGING is enabled */
    float fog_start, fog_end, fog_density, fog_color[3];
    uint32_t texture_env;       /* W3D_REPLACE ... */
    float env_color[4];
    int32_t scissor_x, scissor_y, scissor_width, scissor_height;  /* used if W3D_SCISSOR */
    uint32_t chroma_mode;       /* W3D_CHROMATEST_*, used if W3D_CHROMATEST */
    uint32_t chroma_low, chroma_high;   /* 0xAARRGGBB */
    uint32_t logic_op;          /* W3D_LO_*; only W3D_LO_COPY is drawn */
    uint32_t cull;              /* R3D_CULL_*: backface culling (W3D_CULLFACE) */
};

/* r3d_state's cull: which triangles are the front ones, by their corners'
 * order on the target (y going down); the others are not drawn */
#define R3D_CULL_NONE 0
#define R3D_CULL_FRONT_CW 1
#define R3D_CULL_FRONT_CCW 2

/* Fills the whole target, or the scissor rectangle when W3D_SCISSOR is
 * enabled (then the state must have been sent). */
#define R3D_CLEAR_COLOR 1
#define R3D_CLEAR_DEPTH 2
#define R3D_CLEAR_STENCIL 4
struct r3d_clear {
    uint32_t buffers;           /* R3D_CLEAR_* */
    uint32_t color;             /* 0xAARRGGBB */
    float depth;                /* 0..1 */
    uint32_t stencil;
};

enum r3d_primitive {
    R3D_TRIANGLES, R3D_TRIANGLE_STRIP, R3D_TRIANGLE_FAN,
    R3D_LINES, R3D_LINE_STRIP, R3D_LINE_LOOP, R3D_POINTS,
    R3D_PRIMITIVES
};

/* A vertex as Warp3D has it, in window coordinates of the target: x and y
 * in pixels from the top left, z in 0..1, w = 1/z of the eye (perspective
 * correction, fog); u and v in texels; colours in 0..1. */
struct r3d_vertex {
    float x, y, z, w, u, v;
    float r, g, b, a;
    float specular[3];
    float reserved;
};

struct r3d_draw {
    uint32_t primitive;         /* enum r3d_primitive */
    uint32_t texture;           /* id, 0 for none; used if W3D_TEXMAPPING */
    float size;                 /* point size or line width */
    uint32_t count;             /* vertices that follow */
};

/* An image for a texture, read from Amiga memory in its Warp3D format
 * (W3D_CHUNKY ... W3D_R8G8B8A8, big-endian as the 68k program made it).
 * Makes the texture if the id is new. width and height are those of the
 * level; a part (x, y, part_width, part_height; part_width 0: all of it)
 * replaces that rectangle of an image the texture already has.
 * bytes_per_row 0 means width * bytes per texel. palette: 256 longwords
 * 0xAARRGGBB, for W3D_CHUNKY. */
struct r3d_texture {
    uint32_t id, format, width, height, level;
    uint32_t address, bytes_per_row, palette;
    uint32_t x, y, part_width, part_height;
    uint32_t mipmaps;           /* 1: make the smaller levels from this one */
    /* 1: the part's texels follow the structure, part_height rows of
     * part_width texels (the whole level without a part), after the 1024
     * bytes of the palette for W3D_CHUNKY: address, bytes_per_row and palette
     * are not used. The program may change or free its image as soon as the
     * call that sent this returns. */
    uint32_t inline_data;
};

struct r3d_texture_params {
    uint32_t id;
    uint32_t min_filter, mag_filter;    /* W3D_NEAREST ... */
    uint32_t wrap_s, wrap_t;            /* W3D_REPEAT, W3D_CLAMP */
    uint32_t reserved;
};

struct r3d_id {
    uint32_t id, reserved;
};

struct r3d_buffers {
    uint32_t depth, stencil;    /* 1: the current context has one */
};

/* R3D_READ: n values from (x, y) on, of the depth buffer (floats, 0..1) or
 * the stencil buffer (one byte each), written to "reply" in Amiga memory
 * when the command is done. R3D_WRITE: the values follow (floats; bytes
 * for the stencil, padded to 4), then, if has_mask, n bytes: 0 leaves a
 * value as it is. */
#define R3D_SPAN_DEPTH 1
#define R3D_SPAN_STENCIL 2
struct r3d_span {
    uint32_t buffer;            /* R3D_SPAN_* */
    int32_t x, y;
    uint32_t count;
    uint32_t reply;             /* R3D_READ */
    uint32_t has_mask;          /* R3D_WRITE */
    uint32_t stencil_write_mask;    /* R3D_WRITE of the stencil */
    uint32_t reserved;
};

#define R3D_ALIGN(n) (((n) + 7u) & ~7u)

#endif
