/* SPDX-License-Identifier: MIT */
/* The calls between Warp3D.library (68k) and warp3d.elf (i386, loaded by
 * the library with the emulator's open_elf). Every native function takes
 * up to three longwords (d0, d1, d2) and returns one (d0); a function that
 * needs more takes the address of a block of longwords (big-endian, as the
 * 68k code laid them out).
 *
 * Contexts and textures: the library allocates the public structure
 * (W3D_Context, W3D_Texture) and behind it W3DN_CONTEXT_BYTES or
 * W3DN_TEXTURE_BYTES for warp3d.elf, whose address it passes; the native
 * part of a texture is also found from W3D_Texture's "driver" field.
 */
#ifndef WARP3D_NATIVE_H
#define WARP3D_NATIVE_H

#define W3DN_VERSION 3      /* 2: V4 vertex arrays, culling; 3: w3dn_current_color */

#define W3DN_CONTEXT_BYTES 512
#define W3DN_TEXTURE_BYTES 128

/* the ring and, after it, room for answers */
#define W3DN_RING_BYTES (256u * 1024u)
#define W3DN_REPLY_BYTES (32u * 1024u)

/* W3D_Texture's "driver" field: the address of the native part */
#define W3D_TEXTURE_DRIVER 142
#define W3D_TEXTURE_SIZE 146

/* w3dn_draw kinds */
enum w3dn_draw_kind {
    W3DN_TRIANGLE, W3DN_TRIANGLEV, W3DN_TRIFAN, W3DN_TRIFANV, W3DN_TRISTRIP, W3DN_TRISTRIPV,
    W3DN_LINE, W3DN_LINESTRIP, W3DN_LINELOOP, W3DN_POINT
};

/* The native functions, by name (find_symbol). Arguments: "args" is the
 * address of a block of longwords as listed. */
#define W3DN_FUNCTIONS(X) \
    X(w3dn_version)          /* () -> W3DN_VERSION */ \
    X(w3dn_init)             /* (block, ring bytes) -> 0, or -errno: the doorbell */ \
    X(w3dn_available)        /* () -> 1 if a renderer serves the doorbell */ \
    X(w3dn_context_new)      /* (native, flags) -> 0 */ \
    X(w3dn_context_free)     /* (native) */ \
    X(w3dn_set_target)       /* (native, args: address, bytes per row, width, height, W3D_FMT_*) */ \
    X(w3dn_set_state)        /* (native, state bit, W3D_ENABLE/DISABLE) -> W3D result */ \
    X(w3dn_get_state)        /* (native, state bit) -> W3D_ENABLED/DISABLED */ \
    X(w3dn_alpha_mode)       /* (native, mode, address of float) -> W3D result */ \
    X(w3dn_blend_mode)       /* (native, source, destination) -> W3D result */ \
    X(w3dn_zcompare)         /* (native, mode) -> W3D result */ \
    X(w3dn_fog)              /* (native, address of W3D_Fog or 0, mode) -> W3D result */ \
    X(w3dn_current_color)    /* (native, address of W3D_Color) */ \
    X(w3dn_color_mask)       /* (native, mask: 1 red, 2 green, 4 blue, 8 alpha) */ \
    X(w3dn_stencil_func)     /* (native, args: function, reference, mask) -> W3D result */ \
    X(w3dn_stencil_op)       /* (native, args: sfail, dpfail, dppass) -> W3D result */ \
    X(w3dn_write_mask)       /* (native, mask) */ \
    X(w3dn_scissor)          /* (native, address of W3D_Scissor or 0 for all) */ \
    X(w3dn_logic_op)         /* (native, operation) -> W3D result */ \
    X(w3dn_tex_env)          /* (native, texture native or 0, args: mode, address of W3D_Color or 0) */ \
    X(w3dn_texture_new)      /* (texture native, args: format, width, height, image, palette, mipmap mask, mipmap pointers) -> W3D result */ \
    X(w3dn_texture_free)     /* (texture native) */ \
    X(w3dn_texture_image)    /* (texture native, args: image, level, palette, address of W3D_Scissor or 0, source bytes per row) -> W3D result */ \
    X(w3dn_texture_filter)   /* (texture native, min, mag) -> W3D result */ \
    X(w3dn_texture_wrap)     /* (texture native, s, t) -> W3D result */ \
    X(w3dn_chroma)           /* (texture native, args: low, high, mode) -> W3D result */ \
    X(w3dn_draw)             /* (native, kind, address of the Warp3D structure) -> W3D result */ \
    X(w3dn_clear)            /* (native, R3D_CLEAR_* buffers, args: colour 0xAARRGGBB, address of double, stencil) */ \
    X(w3dn_buffers)          /* (native, depth, stencil) */ \
    X(w3dn_span_read)        /* (native, args: R3D_SPAN_*, x, y, n, destination) -> W3D result */ \
    X(w3dn_span_write)       /* (native, args: R3D_SPAN_*, x, y, n, values, mask, single value) -> W3D result */ \
    X(w3dn_flush)            /* (native, wait) -> W3D result */ \
    X(w3dn_idle)             /* () -> 1 when the renderer has done everything submitted */ \
    X(w3dn_draw_array)       /* (native, args: W3DN_ARRAY_*) -> W3D result */ \
    X(w3dn_front_face)       /* (native, W3D_CW or W3D_CCW) -> W3D result */ \
    X(gln_control)           /* the GL client (amiga/gl): include/amithlon_gl_lib.h */ \
    X(gln_agl) \
    X(gln_es)

#endif
