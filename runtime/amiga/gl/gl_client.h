/* SPDX-License-Identifier: MIT */
/* The GL client in warp3d.elf (i386, no C library): what agl.library,
 * minigl.library and ogles2/ogles3.library call turned into R3D_GL_*
 * commands (include/amithlon_gl_ring.h) on Warp3D's ring.
 *
 * Every GL function has an encoder gle_NAME(a), which takes the arguments
 * as 64-bit values in the order of the function's parameters: integers
 * and Amiga addresses as they are, floats as the bits of a float, doubles
 * as the bits of a double. Most encoders are generated (gl_encode.auto.c);
 * gl_client.c has the rest. Built a second time for the host test
 * (GL_HOST), as warp3d_native.c is with W3D_HOST.
 */
#ifndef GL_CLIENT_H
#define GL_CLIENT_H

#include <stddef.h>
#include <stdint.h>

#include "../../include/amithlon_gl_ring.h"
#include "gl_ids.auto.h"
#include "gl_encode.auto.h"

#ifdef W3D_HOST
extern uint8_t *host_amiga;
#define AMIGA(a) ((void *)(host_amiga + (uint32_t)(a)))
#define ELFFUN
#else
#define AMIGA(a) ((void *)(uintptr_t)(a))
#define ELFFUN __attribute__((regparm(3)))
#endif

void write_log(const char *format, ...);

/* warp3d_native.c's ring */
void *w3dn_ring_reserve(uint16_t op, uint32_t bytes);
void w3dn_ring_commit(void *header);
int w3dn_ring_finish(void);
uint32_t w3dn_ring_reply(void);
int w3dn_ring_ok(void);

/* ---- big-endian Amiga memory ---- */
static inline uint32_t gl_be32(uint32_t address)
{
    const uint8_t *p = AMIGA(address);

    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static inline uint16_t gl_be16(uint32_t address)
{
    const uint8_t *p = AMIGA(address);

    return (uint16_t)(p[0] << 8 | p[1]);
}

static inline uint32_t f32_bits(float f)
{
    union { float f; uint32_t u; } v = {.f = f};
    return v.u;
}

static inline uint64_t f64_bits(double d)
{
    union { double d; uint64_t u; } v = {.d = d};
    return v.u;
}

static inline float bits_f32(uint64_t u)
{
    union { float f; uint32_t u; } v = {.u = (uint32_t)u};
    return v.f;
}

static inline double bits_f64(uint64_t u)
{
    union { double d; uint64_t u; } v = {.u = u};
    return v.d;
}

/* The frame agl.library's 68k stubs save: fp0..fp5 as doubles, then
 * d0..d7 and a0..a6 (index 0..14) as longwords, all big-endian. */
static inline uint32_t frame_long(uint32_t frame, unsigned int index)
{
    return gl_be32(frame + 48 + 4 * index);
}

static inline double frame_double(uint32_t frame, unsigned int n)
{
    uint64_t v = (uint64_t)gl_be32(frame + 8 * n) << 32 | gl_be32(frame + 8 * n + 4);

    return bits_f64(v);
}

/* ---- writing a call (gl_client.c) ---- */

/* An R3D_GL_CALL of "bytes" of arguments; where they go, or 0 when there is
 * no ring or no current context. With "reply", the call answers. */
uint8_t *glc_begin(uint32_t function, uint32_t bytes, int reply);
/* Makes it part of the ring. With "wait" (or when an array went by
 * address) until the renderer did it; 0 then, -1 if that failed. */
int glc_end(int wait);
/* the return value of the call that waited */
uint32_t glc_result(void);

static inline void glc_put32(uint8_t **p, uint32_t v)
{
    (*p)[0] = (uint8_t)v, (*p)[1] = (uint8_t)(v >> 8), (*p)[2] = (uint8_t)(v >> 16), (*p)[3] = (uint8_t)(v >> 24);
    *p += 4;
}

static inline void glc_put64(uint8_t **p, uint64_t v)
{
    glc_put32(p, (uint32_t)v);
    glc_put32(p, (uint32_t)(v >> 32));
}

/* An input array of "bytes" at an Amiga address, of values of "unit" bytes
 * (0: raw): what it takes in the command, and writing it. Small arrays are
 * copied and converted; big ones go by address (the call then waits). */
uint32_t glc_in_size(uint32_t address, uint32_t bytes);
void glc_in_array(uint8_t **p, uint32_t address, uint32_t bytes, uint32_t unit);
/* An output array: its room in the command; writing it gives the offset in
 * the reply area (raw ones, unit 0, are written by the renderer at the
 * address itself); glc_copy_out() after the wait puts it at the address. */
uint32_t glc_out_size(void);
uint32_t glc_out_array(uint8_t **p, uint32_t address, uint32_t bytes, uint32_t unit);
void glc_copy_out(uint32_t address, uint32_t offset, uint32_t bytes, uint32_t unit);

/* ---- the state the client keeps (gl_client.c) ---- */
struct pixel_store {
    int32_t row_length, skip_rows, skip_pixels, alignment, image_height, skip_images;
    int32_t swap_bytes, lsb_first;
};
const struct pixel_store *gl_unpack(void);
const struct pixel_store *gl_pack(void);

/* answers the client needs for sizes (they wait for the renderer) */
int32_t gl_get_integer(uint32_t pname);
int32_t gl_query3(uint32_t function, uint32_t first, uint32_t second, uint32_t third);
uint32_t gl_strlen(uint32_t address);
int es_context(uint32_t context);
uint32_t mgl_call(uint32_t function, uint32_t args);     /* mgl_call.auto.c */
uint32_t es_dispatch(uint32_t number, uint32_t args);
int32_t gl_get_tex_level(uint32_t target, uint32_t level, uint32_t pname);
int32_t gl_query2(uint32_t function, uint32_t first, uint32_t second);

/* the bytes of an image of width x height x depth as the pixel store
 * settings lay it out in memory */
uint32_t gl_image_bytes(const struct pixel_store *store, int32_t width, int32_t height, int32_t depth,
                        uint32_t format, uint32_t type);
/* the number of components of a pixel format, and the bytes of a type */
uint32_t gl_format_components(uint32_t format);
uint32_t gl_type_bytes(uint32_t type);

/* agl's SGIS/EXT multitexture entries, as ARB multitexture: a[0] the
 * texture (GL_TEXTURE0_SGIS or _EXT on), then the coordinates, or the
 * address of them (vector) */
uint32_t old_texcoord(const uint64_t *a, int n, char type, int vector);
uint32_t old_texcoord_pointer(const uint64_t *a);
uint32_t old_select_texture(const uint64_t *a);
uint32_t old_select_coord_set(const uint64_t *a);
uint32_t agl_dispatch(uint32_t number, uint32_t frame);

#endif
