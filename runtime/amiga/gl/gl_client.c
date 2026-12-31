/* SPDX-License-Identifier: MIT */
/* The GL client in warp3d.elf: writing R3D_GL_CALLs, the state the client
 * keeps (contexts, client-side vertex arrays, pixel storage), and the GL
 * functions that are done by hand (see gl_client.h). */
#include "gl_client.h"
#include "../../include/amithlon_warp3d.h"

#define GL_BYTE 0x1400
#define GL_UNSIGNED_BYTE 0x1401
#define GL_SHORT 0x1402
#define GL_UNSIGNED_SHORT 0x1403
#define GL_INT 0x1404
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_2_BYTES 0x1407
#define GL_3_BYTES 0x1408
#define GL_4_BYTES 0x1409
#define GL_DOUBLE 0x140A
#define GL_VERTEX_ARRAY 0x8074
#define GL_NORMAL_ARRAY 0x8075
#define GL_COLOR_ARRAY 0x8076
#define GL_INDEX_ARRAY 0x8077
#define GL_TEXTURE_COORD_ARRAY 0x8078
#define GL_EDGE_FLAG_ARRAY 0x8079
#define GL_VERTEX_ARRAY_POINTER 0x808E
#define GL_NORMAL_ARRAY_POINTER 0x808F
#define GL_COLOR_ARRAY_POINTER 0x8090
#define GL_INDEX_ARRAY_POINTER 0x8091
#define GL_TEXTURE_COORD_ARRAY_POINTER 0x8092
#define GL_EDGE_FLAG_ARRAY_POINTER 0x8093
#define GL_UNPACK_SWAP_BYTES 0x0CF0
#define GL_UNPACK_LSB_FIRST 0x0CF1
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_UNPACK_SKIP_ROWS 0x0CF3
#define GL_UNPACK_SKIP_PIXELS 0x0CF4
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_SWAP_BYTES 0x0D00
#define GL_PACK_LSB_FIRST 0x0D01
#define GL_PACK_ROW_LENGTH 0x0D02
#define GL_PACK_SKIP_ROWS 0x0D03
#define GL_PACK_SKIP_PIXELS 0x0D04
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_PACK_SKIP_IMAGES 0x806B
#define GL_PACK_IMAGE_HEIGHT 0x806C
#define GL_UNPACK_SKIP_IMAGES 0x806D
#define GL_UNPACK_IMAGE_HEIGHT 0x806E
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE0_SGIS 0x835F
#define GL_TEXTURE0_EXT 0x83C6
#define GL_V2F 0x2A20
#define GL_V3F 0x2A21
#define GL_C4UB_V2F 0x2A22
#define GL_C4UB_V3F 0x2A23
#define GL_C3F_V3F 0x2A24
#define GL_N3F_V3F 0x2A25
#define GL_C4F_N3F_V3F 0x2A26
#define GL_T2F_V3F 0x2A27
#define GL_T4F_V4F 0x2A28
#define GL_T2F_C4UB_V3F 0x2A29
#define GL_T2F_C3F_V3F 0x2A2A
#define GL_T2F_N3F_V3F 0x2A2B
#define GL_T2F_C4F_N3F_V3F 0x2A2C
#define GL_T4F_C4F_N3F_V4F 0x2A2D

#define INLINE_BYTES 16384u     /* bigger arrays go by address */
#define REPLY_ARRAYS 16u        /* the reply area: the return value, then output arrays */
#define REPLY_BYTES (32u * 1024u)

#ifndef W3D_HOST
void *memcpy(void *to, const void *from, size_t n);
#else
#include <string.h>
#endif

/* ---- contexts ---------------------------------------------------------------------------- */

enum array_kind { A_VERTEX, A_NORMAL, A_COLOR, A_INDEX, A_EDGE, A_TEXCOORD, A_KINDS = A_TEXCOORD + 8 };

struct client_array {
    int enabled;
    int32_t size, stride;
    uint32_t type, pointer;
};

#define CONTEXTS 32

/* OpenGL ES: a vertex attribute as the program set it */
#define ES_ATTRIBS 16
#define ES_VAOS 128             /* vertex array objects of all contexts */

struct es_attrib {
    uint8_t enabled, size, normalized, integer;
    uint16_t type;
    int16_t stride;
    uint32_t pointer, buffer;   /* buffer 0: pointer is in the program's memory */
    uint32_t divisor;
};

/* a vertex array object: the attributes and the element buffer */
struct es_vao {
    uint32_t context, name;     /* context 0: free */
    uint32_t element_buffer;
    struct es_attrib attribs[ES_ATTRIBS];
};

struct gl_context {
    int used;
    uint32_t api;
    struct pixel_store unpack, pack;
    struct client_array arrays[A_KINDS];
    unsigned int client_unit;
    /* OpenGL ES */
    uint32_t array_buffer, pack_buffer, unpack_buffer;
    struct es_vao vao0;         /* the default one */
    struct es_vao *vao;         /* bound */
};

static struct gl_context contexts[CONTEXTS + 1];
static struct gl_context *current;
static uint32_t current_id;

static const struct pixel_store default_store = {0, 0, 0, 4, 0, 0, 0, 0};

const struct pixel_store *gl_unpack(void)
{
    return current ? &current->unpack : &default_store;
}

const struct pixel_store *gl_pack(void)
{
    return current ? &current->pack : &default_store;
}

/* ---- writing a call ------------------------------------------------------------------------ */

static struct {
    void *header;
    uint32_t function, reply, out_offset;
    int by_address;
} call;

uint8_t *glc_begin(uint32_t function, uint32_t bytes, int reply)
{
    uint8_t *header, *p;

    if (!current || !w3dn_ring_ok())
        return 0;
    header = w3dn_ring_reserve(R3D_GL_CALL, 8 + 8 + bytes);
    if (!header)
        return 0;
    call.header = header;
    call.function = function;
    call.reply = reply ? w3dn_ring_reply() : 0;
    call.out_offset = REPLY_ARRAYS;
    call.by_address = 0;
    p = header + 8;
    glc_put32(&p, function);
    glc_put32(&p, call.reply);
    return p;
}

/* OpenGL ES has no GL_UNPACK_SWAP_BYTES: there the client puts the values of
 * an image in little-endian order itself. gl_image_bytes sets the size of
 * the image's values; images are written with unit 0. */
static uint32_t image_unit;

static uint32_t unit_of_image(uint32_t unit)
{
    if (unit == 0 && current && current->api != R3D_GL_API_COMPAT && image_unit > 1)
        return image_unit;
    return unit;
}

int glc_end(int wait)
{
    image_unit = 0;
    w3dn_ring_commit(call.header);
    if (wait || call.by_address)
        return w3dn_ring_finish();
    return 0;
}

uint32_t glc_result(void)
{
    const uint8_t *p = AMIGA(w3dn_ring_reply());

    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int inline_array(uint32_t bytes)
{
    return bytes <= INLINE_BYTES;
}

/* OpenGL ES with a pixel buffer bound: the image pointer of the call
 * glc_begin started is an offset into the buffer */
static int pixel_buffer_call(int pack)
{
    if (!current || current->api == R3D_GL_API_COMPAT)
        return 0;
    if (pack)
        return current->pack_buffer && call.function == GLF_glReadPixels;
    if (!current->unpack_buffer)
        return 0;
    switch (call.function) {
    case GLF_glTexImage2D: case GLF_glTexSubImage2D: case GLF_glTexImage3D: case GLF_glTexSubImage3D:
    case GLF_glTexImage3DOES: case GLF_glTexSubImage3DOES: case GLF_glCompressedTexImage2D:
    case GLF_glCompressedTexSubImage2D: case GLF_glCompressedTexImage3D: case GLF_glCompressedTexSubImage3D:
    case GLF_glCompressedTexImage3DOES: case GLF_glCompressedTexSubImage3DOES:
        return 1;
    default:
        return 0;
    }
}

/* glc_in_size is used before glc_begin: the image functions know it then */
uint32_t glc_in_size(uint32_t address, uint32_t bytes)
{
    if (current && current->api != R3D_GL_API_COMPAT && (current->unpack_buffer || current->pack_buffer))
        return 12 + (inline_array(bytes) ? ((bytes + 3) & ~3u) : 0);  /* room for an offset either way */
    if (!address)
        return 8;
    return inline_array(bytes) ? 8 + ((bytes + 3) & ~3u) : 12;
}

/* "bytes" from Amiga memory to "to", in little-endian values of "unit" bytes */
static void convert(uint8_t *to, uint32_t from, uint32_t bytes, uint32_t unit)
{
    const uint8_t *f = AMIGA(from);
    uint32_t i;

    switch (unit) {
    case 2:
        for (i = 0; i + 1 < bytes; i += 2)
            to[i] = f[i + 1], to[i + 1] = f[i];
        break;
    case 4:
        for (i = 0; i + 3 < bytes; i += 4)
            to[i] = f[i + 3], to[i + 1] = f[i + 2], to[i + 2] = f[i + 1], to[i + 3] = f[i];
        break;
    case 8:
        for (i = 0; i + 7 < bytes; i += 8)
            for (unsigned int k = 0; k < 8; ++k)
                to[i + k] = f[i + 7 - k];
        break;
    default:
        i = 0;
        memcpy(to, f, bytes);
        i = bytes;
        break;
    }
    for (; i < bytes; ++i)      /* a part of a value at the end: as it is */
        to[i] = f[i];
}

void glc_in_array(uint8_t **p, uint32_t address, uint32_t bytes, uint32_t unit)
{
    unit = unit_of_image(unit);
    if (pixel_buffer_call(0)) {
        glc_put32(p, (bytes & R3D_GL_BYTES) | R3D_GL_OFFSET);
        glc_put32(p, unit);
        glc_put32(p, address);
        return;
    }
    if (!address) {
        glc_put32(p, R3D_GL_NULL);
        glc_put32(p, unit);
        return;
    }
    if (!inline_array(bytes)) {
        glc_put32(p, (bytes & R3D_GL_BYTES) | R3D_GL_BY_ADDRESS);
        glc_put32(p, unit);
        glc_put32(p, address);
        call.by_address = 1;
        return;
    }
    glc_put32(p, bytes);
    glc_put32(p, unit);
    convert(*p, address, bytes, unit);
    for (uint32_t i = bytes; i & 3; ++i)
        (*p)[i] = 0;
    *p += (bytes + 3) & ~3u;
}

uint32_t glc_out_size(void)
{
    return 12;
}

uint32_t glc_out_array(uint8_t **p, uint32_t address, uint32_t bytes, uint32_t unit)
{
    uint32_t offset, wire = unit_of_image(unit);

    if (pixel_buffer_call(1)) {
        glc_put32(p, (bytes & R3D_GL_BYTES) | R3D_GL_OFFSET);
        glc_put32(p, wire);
        glc_put32(p, address);
        return 0;
    }
    if (!address) {
        glc_put32(p, R3D_GL_NULL);
        glc_put32(p, unit);
        glc_put32(p, 0);
        return 0;
    }
    if (unit == 0 || call.out_offset + bytes > REPLY_BYTES) {
        /* images always: the renderer writes them in the program's byte order */
        glc_put32(p, (bytes & R3D_GL_BYTES) | R3D_GL_BY_ADDRESS);
        glc_put32(p, wire);
        glc_put32(p, address);
        return 0;
    }
    offset = call.out_offset;
    call.out_offset = (call.out_offset + bytes + 7) & ~7u;
    glc_put32(p, bytes);
    glc_put32(p, unit);
    glc_put32(p, offset);
    return offset;
}

void glc_copy_out(uint32_t address, uint32_t offset, uint32_t bytes, uint32_t unit)
{
    const uint8_t *from;
    uint8_t *to;
    uint32_t i;

    if (!address || !offset)
        return;             /* nothing, or the renderer wrote it at the address */
    from = (const uint8_t *)AMIGA(w3dn_ring_reply()) + offset;
    to = AMIGA(address);
    if (unit < 2) {
        memcpy(to, from, bytes);
        return;
    }
    for (i = 0; i + unit <= bytes; i += unit)
        for (uint32_t k = 0; k < unit; ++k)
            to[i + k] = from[i + unit - 1 - k];
}

/* A call whose answer is one integer, through the reply area (for the
 * sizes of things the client does not know). */
static int32_t query_int(uint32_t function, uint32_t first, uint32_t second, int arguments)
{
    uint8_t *p = glc_begin(function, 4 * (uint32_t)arguments + 12, 1);
    uint32_t offset;
    const uint8_t *r;

    if (!p)
        return 0;
    glc_put32(&p, first);
    if (arguments > 1)
        glc_put32(&p, second);
    offset = call.out_offset;
    call.out_offset += 8;
    glc_put32(&p, 4);
    glc_put32(&p, 4);
    glc_put32(&p, offset);
    if (glc_end(1))
        return 0;
    r = (const uint8_t *)AMIGA(w3dn_ring_reply()) + offset;
    return (int32_t)((uint32_t)r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24);
}

int32_t gl_get_integer(uint32_t pname)
{
    return query_int(GLF_glGetIntegerv, pname, 0, 1);
}

int32_t gl_query3(uint32_t function, uint32_t target, uint32_t level, uint32_t pname)
{
    uint8_t *p = glc_begin(function, 12 + 12, 1);
    uint32_t offset;
    const uint8_t *r;

    if (!p)
        return 0;
    glc_put32(&p, target);
    glc_put32(&p, level);
    glc_put32(&p, pname);
    offset = call.out_offset;
    call.out_offset += 8;
    glc_put32(&p, 4);
    glc_put32(&p, 4);
    glc_put32(&p, offset);
    if (glc_end(1))
        return 0;
    r = (const uint8_t *)AMIGA(w3dn_ring_reply()) + offset;
    return (int32_t)((uint32_t)r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24);
}

int32_t gl_get_tex_level(uint32_t target, uint32_t level, uint32_t pname)
{
    return gl_query3(GLF_glGetTexLevelParameteriv, target, level, pname);
}

int32_t gl_query2(uint32_t function, uint32_t first, uint32_t second)
{
    return query_int(function, first, second, 2);
}

/* ---- images --------------------------------------------------------------------------------- */

uint32_t gl_format_components(uint32_t format)
{
    switch (format) {
    case 0x1900:    /* GL_COLOR_INDEX */
    case 0x1901:    /* GL_STENCIL_INDEX */
    case 0x1902:    /* GL_DEPTH_COMPONENT */
    case 0x1903:    /* GL_RED */
    case 0x1904:    /* GL_GREEN */
    case 0x1905:    /* GL_BLUE */
    case 0x1906:    /* GL_ALPHA */
    case 0x1909:    /* GL_LUMINANCE */
    case 0x8049:    /* GL_INTENSITY */
    case 0x8D94:    /* GL_RED_INTEGER */
        return 1;
    case 0x190A:    /* GL_LUMINANCE_ALPHA */
    case 0x8227:    /* GL_RG */
    case 0x84F9:    /* GL_DEPTH_STENCIL */
        return 2;
    case 0x1907:    /* GL_RGB */
    case 0x80E0:    /* GL_BGR */
        return 3;
    case 0x1908:    /* GL_RGBA */
    case 0x80E1:    /* GL_BGRA */
    case 0x8000:    /* GL_ABGR_EXT */
        return 4;
    default:
        return 4;
    }
}

uint32_t gl_type_bytes(uint32_t type)
{
    switch (type) {
    case GL_BYTE:
    case GL_UNSIGNED_BYTE:
    case 0x8032:    /* GL_UNSIGNED_BYTE_3_3_2 */
    case 0x8362:    /* GL_UNSIGNED_BYTE_2_3_3_REV */
        return 1;
    case GL_SHORT:
    case GL_UNSIGNED_SHORT:
    case 0x140B:    /* GL_HALF_FLOAT */
    case 0x8D61:    /* GL_HALF_FLOAT_OES */
    case 0x8033: case 0x8034: case 0x8363: case 0x8364: case 0x8365: case 0x8366:
        return 2;   /* 4_4_4_4, 5_5_5_1, 5_6_5 and their _REV */
    case GL_DOUBLE:
        return 8;
    default:
        return 4;   /* int, float, 8_8_8_8, 10_10_10_2 and their _REV, 24_8 */
    }
}

static int packed_type(uint32_t type)
{
    switch (type) {
    case 0x8032: case 0x8362: case 0x8033: case 0x8034: case 0x8363: case 0x8364: case 0x8365: case 0x8366:
    case 0x8035: case 0x8036: case 0x8367: case 0x8368: case 0x84FA:
        return 1;
    default:
        return 0;
    }
}

uint32_t gl_image_bytes(const struct pixel_store *store, int32_t width, int32_t height, int32_t depth,
                        uint32_t format, uint32_t type)
{
    uint32_t row_bytes, image_bytes, group, rows, images;
    int32_t row_length = store->row_length > 0 ? store->row_length : width;
    uint32_t alignment = store->alignment > 0 ? (uint32_t)store->alignment : 4;

    if (width <= 0 || height <= 0 || depth <= 0)
        return 0;
    images = store->image_height > 0 ? (uint32_t)store->image_height : (uint32_t)height;
    if (type == 0x1A00) {       /* GL_BITMAP */
        row_bytes = ((uint32_t)row_length + 7) / 8;
        row_bytes = (row_bytes + alignment - 1) / alignment * alignment;
        image_bytes = row_bytes * images;
        return (uint32_t)store->skip_images * image_bytes + (uint32_t)store->skip_rows * row_bytes +
               (uint32_t)(depth - 1) * image_bytes + (uint32_t)(height - 1) * row_bytes +
               ((uint32_t)store->skip_pixels + (uint32_t)width + 7) / 8;
    }
    {
        uint32_t size = gl_type_bytes(type), n = packed_type(type) ? 1 : gl_format_components(format);

        image_unit = size;      /* for OpenGL ES (unit_of_image) */
        group = size * n;
        if (size >= alignment)
            row_bytes = group * (uint32_t)row_length;
        else
            row_bytes = (group * (uint32_t)row_length + alignment - 1) / alignment * alignment;
    }
    image_bytes = row_bytes * images;
    rows = (uint32_t)height;
    return (uint32_t)store->skip_images * image_bytes + (uint32_t)store->skip_rows * row_bytes +
           (uint32_t)store->skip_pixels * group + (uint32_t)(depth - 1) * image_bytes + (rows - 1) * row_bytes +
           (uint32_t)width * group;
}

/* ---- pixel storage ------------------------------------------------------------------------- */

static void store_set(uint32_t pname, int32_t value)
{
    struct pixel_store *u, *k;

    if (!current)
        return;
    u = &current->unpack;
    k = &current->pack;
    switch (pname) {
    case GL_UNPACK_SWAP_BYTES: u->swap_bytes = value; break;
    case GL_UNPACK_LSB_FIRST: u->lsb_first = value; break;
    case GL_UNPACK_ROW_LENGTH: u->row_length = value; break;
    case GL_UNPACK_SKIP_ROWS: u->skip_rows = value; break;
    case GL_UNPACK_SKIP_PIXELS: u->skip_pixels = value; break;
    case GL_UNPACK_ALIGNMENT: u->alignment = value; break;
    case GL_UNPACK_IMAGE_HEIGHT: u->image_height = value; break;
    case GL_UNPACK_SKIP_IMAGES: u->skip_images = value; break;
    case GL_PACK_SWAP_BYTES: k->swap_bytes = value; break;
    case GL_PACK_LSB_FIRST: k->lsb_first = value; break;
    case GL_PACK_ROW_LENGTH: k->row_length = value; break;
    case GL_PACK_SKIP_ROWS: k->skip_rows = value; break;
    case GL_PACK_SKIP_PIXELS: k->skip_pixels = value; break;
    case GL_PACK_ALIGNMENT: k->alignment = value; break;
    case GL_PACK_IMAGE_HEIGHT: k->image_height = value; break;
    case GL_PACK_SKIP_IMAGES: k->skip_images = value; break;
    default: break;
    }
}

uint32_t gle_glPixelStorei(const uint64_t *a)
{
    uint8_t *p;

    store_set((uint32_t)a[0], (int32_t)a[1]);
    p = glc_begin(GLF_glPixelStorei, 8, 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, (uint32_t)a[1]);
    return glc_end(0);
}

uint32_t gle_glPixelStoref(const uint64_t *a)
{
    uint8_t *p;
    float value = bits_f32(a[1]);

    store_set((uint32_t)a[0], (int32_t)(value + (value < 0 ? -0.5f : 0.5f)));
    p = glc_begin(GLF_glPixelStoref, 8, 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, (uint32_t)a[1]);
    return glc_end(0);
}

/* ---- glCallLists ------------------------------------------------------------------------------ */

uint32_t gle_glCallLists(const uint64_t *a)
{
    int32_t n = (int32_t)a[0];
    uint32_t type = (uint32_t)a[1], size, unit;
    uint8_t *p;

    switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: size = 1, unit = 1; break;
    case GL_SHORT: case GL_UNSIGNED_SHORT: size = 2, unit = 2; break;
    case GL_2_BYTES: size = 2, unit = 1; break;
    case GL_3_BYTES: size = 3, unit = 1; break;
    case GL_4_BYTES: size = 4, unit = 1; break;
    default: size = 4, unit = 4; break;
    }
    if (n < 0)
        n = 0;
    p = glc_begin(GLF_glCallLists, 8 + glc_in_size((uint32_t)a[2], (uint32_t)n * size), 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)n);
    glc_put32(&p, type);
    glc_in_array(&p, (uint32_t)a[2], (uint32_t)n * size, unit);
    return glc_end(0);
}

/* ---- client-side vertex arrays -------------------------------------------------------------- */

static struct client_array *array_of(uint32_t cap)
{
    if (!current)
        return 0;
    switch (cap) {
    case GL_VERTEX_ARRAY: return &current->arrays[A_VERTEX];
    case GL_NORMAL_ARRAY: return &current->arrays[A_NORMAL];
    case GL_COLOR_ARRAY: return &current->arrays[A_COLOR];
    case GL_INDEX_ARRAY: return &current->arrays[A_INDEX];
    case GL_EDGE_FLAG_ARRAY: return &current->arrays[A_EDGE];
    case GL_TEXTURE_COORD_ARRAY: return &current->arrays[A_TEXCOORD + current->client_unit];
    default: return 0;
    }
}

static uint32_t set_array(enum array_kind kind, int32_t size, uint32_t type, int32_t stride, uint32_t pointer)
{
    struct client_array *c;

    if (!current)
        return 0;
    if (kind == A_TEXCOORD)
        kind = (enum array_kind)(A_TEXCOORD + current->client_unit);
    c = &current->arrays[kind];
    c->size = size;
    c->type = type;
    c->stride = stride;
    c->pointer = pointer;
    return 0;
}

uint32_t gle_glVertexPointer(const uint64_t *a)
{
    return set_array(A_VERTEX, (int32_t)a[0], (uint32_t)a[1], (int32_t)a[2], (uint32_t)a[3]);
}

uint32_t gle_glNormalPointer(const uint64_t *a)
{
    return set_array(A_NORMAL, 3, (uint32_t)a[0], (int32_t)a[1], (uint32_t)a[2]);
}

uint32_t gle_glColorPointer(const uint64_t *a)
{
    return set_array(A_COLOR, (int32_t)a[0], (uint32_t)a[1], (int32_t)a[2], (uint32_t)a[3]);
}

uint32_t gle_glIndexPointer(const uint64_t *a)
{
    return set_array(A_INDEX, 1, (uint32_t)a[0], (int32_t)a[1], (uint32_t)a[2]);
}

uint32_t gle_glTexCoordPointer(const uint64_t *a)
{
    return set_array(A_TEXCOORD, (int32_t)a[0], (uint32_t)a[1], (int32_t)a[2], (uint32_t)a[3]);
}

uint32_t gle_glEdgeFlagPointer(const uint64_t *a)
{
    return set_array(A_EDGE, 1, GL_UNSIGNED_BYTE, (int32_t)a[0], (uint32_t)a[1]);
}

/* EXT_vertex_array: the same, with a count that GL 1.1 does without */
uint32_t gle_glVertexPointerEXT(const uint64_t *a)
{
    return set_array(A_VERTEX, (int32_t)a[0], (uint32_t)a[1], (int32_t)a[2], (uint32_t)a[4]);
}

uint32_t gle_glNormalPointerEXT(const uint64_t *a)
{
    return set_array(A_NORMAL, 3, (uint32_t)a[0], (int32_t)a[1], (uint32_t)a[3]);
}

uint32_t gle_glColorPointerEXT(const uint64_t *a)
{
    return set_array(A_COLOR, (int32_t)a[0], (uint32_t)a[1], (int32_t)a[2], (uint32_t)a[4]);
}

uint32_t gle_glIndexPointerEXT(const uint64_t *a)
{
    return set_array(A_INDEX, 1, (uint32_t)a[0], (int32_t)a[1], (uint32_t)a[3]);
}

uint32_t gle_glTexCoordPointerEXT(const uint64_t *a)
{
    return set_array(A_TEXCOORD, (int32_t)a[0], (uint32_t)a[1], (int32_t)a[2], (uint32_t)a[4]);
}

uint32_t gle_glEdgeFlagPointerEXT(const uint64_t *a)
{
    return set_array(A_EDGE, 1, GL_UNSIGNED_BYTE, (int32_t)a[0], (uint32_t)a[2]);
}

uint32_t gle_glEnableClientState(const uint64_t *a)
{
    struct client_array *c = array_of((uint32_t)a[0]);

    if (c)
        c->enabled = 1;
    return 0;
}

uint32_t gle_glDisableClientState(const uint64_t *a)
{
    struct client_array *c = array_of((uint32_t)a[0]);

    if (c)
        c->enabled = 0;
    return 0;
}

uint32_t gle_glClientActiveTexture(const uint64_t *a)
{
    uint32_t unit = (uint32_t)a[0] - GL_TEXTURE0;

    if (current && unit < 8)
        current->client_unit = unit;
    return 0;
}

uint32_t gle_glClientActiveTextureARB(const uint64_t *a)
{
    return gle_glClientActiveTexture(a);
}

uint32_t gle_glGetPointerv(const uint64_t *a)
{
    struct client_array *c = 0;
    uint8_t *to = AMIGA((uint32_t)a[1]);
    uint32_t v = 0;

    if (!current || !a[1])
        return 0;
    switch ((uint32_t)a[0]) {
    case GL_VERTEX_ARRAY_POINTER: c = &current->arrays[A_VERTEX]; break;
    case GL_NORMAL_ARRAY_POINTER: c = &current->arrays[A_NORMAL]; break;
    case GL_COLOR_ARRAY_POINTER: c = &current->arrays[A_COLOR]; break;
    case GL_INDEX_ARRAY_POINTER: c = &current->arrays[A_INDEX]; break;
    case GL_EDGE_FLAG_ARRAY_POINTER: c = &current->arrays[A_EDGE]; break;
    case GL_TEXTURE_COORD_ARRAY_POINTER: c = &current->arrays[A_TEXCOORD + current->client_unit]; break;
    default: break;
    }
    if (c)
        v = c->pointer;
    to[0] = (uint8_t)(v >> 24), to[1] = (uint8_t)(v >> 16), to[2] = (uint8_t)(v >> 8), to[3] = (uint8_t)v;
    return 0;
}

uint32_t gle_glGetPointervEXT(const uint64_t *a)
{
    return gle_glGetPointerv(a);
}

uint32_t gle_glInterleavedArrays(const uint64_t *a)
{
    uint32_t format = (uint32_t)a[0], pointer = (uint32_t)a[2];
    int32_t stride = (int32_t)a[1];
    /* per format: texture size, colour size and type, normal, vertex size; offsets follow */
    int32_t tc = 0, cc = 0, n = 0, vc = 0;
    uint32_t ctype = GL_FLOAT;
    int32_t pc, pn, pv, size;
    const int32_t f = 4;

    if (!current)
        return 0;
    switch (format) {
    case GL_V2F: vc = 2; break;
    case GL_V3F: vc = 3; break;
    case GL_C4UB_V2F: cc = 4, ctype = GL_UNSIGNED_BYTE, vc = 2; break;
    case GL_C4UB_V3F: cc = 4, ctype = GL_UNSIGNED_BYTE, vc = 3; break;
    case GL_C3F_V3F: cc = 3, vc = 3; break;
    case GL_N3F_V3F: n = 1, vc = 3; break;
    case GL_C4F_N3F_V3F: cc = 4, n = 1, vc = 3; break;
    case GL_T2F_V3F: tc = 2, vc = 3; break;
    case GL_T4F_V4F: tc = 4, vc = 4; break;
    case GL_T2F_C4UB_V3F: tc = 2, cc = 4, ctype = GL_UNSIGNED_BYTE, vc = 3; break;
    case GL_T2F_C3F_V3F: tc = 2, cc = 3, vc = 3; break;
    case GL_T2F_N3F_V3F: tc = 2, n = 1, vc = 3; break;
    case GL_T2F_C4F_N3F_V3F: tc = 2, cc = 4, n = 1, vc = 3; break;
    case GL_T4F_C4F_N3F_V4F: tc = 4, cc = 4, n = 1, vc = 4; break;
    default: return 0;
    }
    pc = tc * f;
    pn = pc + (ctype == GL_UNSIGNED_BYTE ? 4 : cc * f);
    if (!cc)
        pn = pc;
    pv = pn + n * 3 * f;
    size = pv + vc * f;
    if (!stride)
        stride = size;
    {
        struct client_array *t = &current->arrays[A_TEXCOORD + current->client_unit];

        t->enabled = tc != 0;
        if (tc)
            t->size = tc, t->type = GL_FLOAT, t->stride = stride, t->pointer = pointer;
    }
    current->arrays[A_COLOR].enabled = cc != 0;
    if (cc)
        set_array(A_COLOR, cc, ctype, stride, pointer + (uint32_t)pc);
    current->arrays[A_NORMAL].enabled = n != 0;
    if (n)
        set_array(A_NORMAL, 3, GL_FLOAT, stride, pointer + (uint32_t)pn);
    current->arrays[A_INDEX].enabled = 0;
    current->arrays[A_EDGE].enabled = 0;
    current->arrays[A_VERTEX].enabled = 1;
    set_array(A_VERTEX, vc, GL_FLOAT, stride, pointer + (uint32_t)pv);
    return 0;
}

static uint32_t element_bytes(const struct client_array *c)
{
    return (uint32_t)c->size * gl_type_bytes(c->type);
}

static uint32_t stride_of(const struct client_array *c)
{
    return c->stride ? (uint32_t)c->stride : element_bytes(c);
}

/* the arrays of a draw of the elements first .. last: kind, size, type,
 * stride, then the array from element first on */
static uint32_t arrays_size(uint32_t first, uint32_t last)
{
    uint32_t bytes = 4;

    for (int k = 0; k < A_KINDS; ++k) {
        const struct client_array *c = &current->arrays[k];

        if (c->enabled && c->pointer)
            bytes += 16 + glc_in_size(c->pointer, (last - first) * stride_of(c) + element_bytes(c));
    }
    return bytes;
}

static void arrays_put(uint8_t **p, uint32_t first, uint32_t last)
{
    uint32_t n = 0;

    for (int k = 0; k < A_KINDS; ++k)
        n += current->arrays[k].enabled && current->arrays[k].pointer;
    glc_put32(p, n);
    for (int k = 0; k < A_KINDS; ++k) {
        const struct client_array *c = &current->arrays[k];

        if (!c->enabled || !c->pointer)
            continue;
        glc_put32(p, (uint32_t)k);
        glc_put32(p, (uint32_t)c->size);
        glc_put32(p, c->type);
        glc_put32(p, stride_of(c));
        glc_in_array(p, c->pointer + first * stride_of(c), (last - first) * stride_of(c) + element_bytes(c),
                     gl_type_bytes(c->type));
    }
}

static uint32_t es_draw(uint32_t kind, uint32_t mode, int32_t first, int32_t count, uint32_t type, uint32_t indices,
                        int32_t basevertex, int32_t instances);

uint32_t gle_glDrawArrays(const uint64_t *a)
{
    int32_t first = (int32_t)a[1], count = (int32_t)a[2];
    uint8_t *p;

    if (current && current->api != R3D_GL_API_COMPAT)
        return es_draw(0, (uint32_t)a[0], first, count, 0, 0, 0, 1);
    if (!current || first < 0 || count <= 0)
        return 0;
    p = glc_begin(GLF_xDrawArrays, 12 + arrays_size((uint32_t)first, (uint32_t)(first + count - 1)), 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, (uint32_t)first);
    glc_put32(&p, (uint32_t)count);
    arrays_put(&p, (uint32_t)first, (uint32_t)(first + count - 1));
    return glc_end(0);
}

uint32_t gle_glDrawArraysEXT(const uint64_t *a)
{
    return gle_glDrawArrays(a);
}

static uint32_t index_at(uint32_t indices, uint32_t type, uint32_t i)
{
    switch (type) {
    case GL_UNSIGNED_BYTE: return *(const uint8_t *)AMIGA(indices + i);
    case GL_UNSIGNED_SHORT: return gl_be16(indices + 2 * i);
    default: return gl_be32(indices + 4 * i);
    }
}

static uint32_t draw_elements(uint32_t mode, int32_t count, uint32_t type, uint32_t indices)
{
    uint32_t low = 0xffffffffu, high = 0, size = gl_type_bytes(type);
    uint8_t *p;

    if (!current || count <= 0 || !indices)
        return 0;
    for (int32_t i = 0; i < count; ++i) {
        uint32_t v = index_at(indices, type, (uint32_t)i);

        if (v < low)
            low = v;
        if (v > high)
            high = v;
    }
    p = glc_begin(GLF_xDrawElements, 16 + glc_in_size(indices, (uint32_t)count * size) + arrays_size(low, high), 0);
    if (!p)
        return 0;
    glc_put32(&p, mode);
    glc_put32(&p, (uint32_t)count);
    glc_put32(&p, type);
    glc_put32(&p, low);
    glc_in_array(&p, indices, (uint32_t)count * size, size);
    arrays_put(&p, low, high);
    return glc_end(0);
}

uint32_t gle_glDrawElements(const uint64_t *a)
{
    if (current && current->api != R3D_GL_API_COMPAT)
        return es_draw(1, (uint32_t)a[0], 0, (int32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], 0, 1);
    return draw_elements((uint32_t)a[0], (int32_t)a[1], (uint32_t)a[2], (uint32_t)a[3]);
}

uint32_t gle_glDrawRangeElements(const uint64_t *a)
{
    if (current && current->api != R3D_GL_API_COMPAT)
        return es_draw(1, (uint32_t)a[0], 0, (int32_t)a[3], (uint32_t)a[4], (uint32_t)a[5], 0, 1);
    return draw_elements((uint32_t)a[0], (int32_t)a[3], (uint32_t)a[4], (uint32_t)a[5]);
}


/* one value of an array, as a float (normalised for colours and normals of integers) */
static float component(const struct client_array *c, uint32_t address, int normalise)
{
    switch (c->type) {
    case GL_BYTE: {
        int8_t v = *(const int8_t *)AMIGA(address);
        return normalise ? (2.0f * v + 1.0f) / 255.0f : v;
    }
    case GL_UNSIGNED_BYTE: {
        uint8_t v = *(const uint8_t *)AMIGA(address);
        return normalise ? v / 255.0f : v;
    }
    case GL_SHORT: {
        int16_t v = (int16_t)gl_be16(address);
        return normalise ? (2.0f * v + 1.0f) / 65535.0f : v;
    }
    case GL_UNSIGNED_SHORT: {
        uint16_t v = gl_be16(address);
        return normalise ? v / 65535.0f : v;
    }
    case GL_INT: {
        int32_t v = (int32_t)gl_be32(address);
        return normalise ? (2.0f * (float)v + 1.0f) / 4294967295.0f : (float)v;
    }
    case GL_UNSIGNED_INT: {
        uint32_t v = gl_be32(address);
        return normalise ? (float)v / 4294967295.0f : (float)v;
    }
    case GL_DOUBLE: {
        uint64_t v = (uint64_t)gl_be32(address) << 32 | gl_be32(address + 4);
        return (float)bits_f64(v);
    }
    default:
        return bits_f32(gl_be32(address));
    }
}

static void element(const struct client_array *c, uint32_t i, float *v, int normalise)
{
    uint32_t address = c->pointer + i * stride_of(c), size = gl_type_bytes(c->type);

    for (int32_t k = 0; k < c->size && k < 4; ++k)
        v[k] = component(c, address + (uint32_t)k * size, normalise);
}

/* glArrayElement: the element's values as glColor4f and the like */
uint32_t gle_glArrayElement(const uint64_t *a)
{
    uint32_t i = (uint32_t)a[0];
    uint64_t x[5];

    if (!current)
        return 0;
    if (current->arrays[A_EDGE].enabled) {
        x[0] = *(const uint8_t *)AMIGA(current->arrays[A_EDGE].pointer + i * stride_of(&current->arrays[A_EDGE]));
        gle_glEdgeFlag(x);
    }
    for (unsigned int u = 0; u < 8; ++u) {
        const struct client_array *c = &current->arrays[A_TEXCOORD + u];
        float v[4] = {0, 0, 0, 1};

        if (!c->enabled)
            continue;
        element(c, i, v, 0);
        x[0] = GL_TEXTURE0 + u;
        for (int k = 0; k < 4; ++k)
            x[k + 1] = f32_bits(v[k]);
        gle_glMultiTexCoord4fARB(x);
    }
    if (current->arrays[A_COLOR].enabled) {
        float v[4] = {0, 0, 0, 1};

        element(&current->arrays[A_COLOR], i, v, 1);
        for (int k = 0; k < 4; ++k)
            x[k] = f32_bits(v[k]);
        gle_glColor4f(x);
    }
    if (current->arrays[A_INDEX].enabled) {
        float v[4] = {0};

        element(&current->arrays[A_INDEX], i, v, 0);
        x[0] = f32_bits(v[0]);
        gle_glIndexf(x);
    }
    if (current->arrays[A_NORMAL].enabled) {
        float v[4] = {0};

        element(&current->arrays[A_NORMAL], i, v, 1);
        for (int k = 0; k < 3; ++k)
            x[k] = f32_bits(v[k]);
        gle_glNormal3f(x);
    }
    if (current->arrays[A_VERTEX].enabled) {
        float v[4] = {0, 0, 0, 1};

        element(&current->arrays[A_VERTEX], i, v, 0);
        for (int k = 0; k < 4; ++k)
            x[k] = f32_bits(v[k]);
        gle_glVertex4f(x);
    }
    return 0;
}

uint32_t gle_glArrayElementEXT(const uint64_t *a)
{
    return gle_glArrayElement(a);
}

/* ---- StormMESA's SGIS and EXT multitexture ------------------------------------------------- */

static uint32_t arb_texture(uint32_t target)
{
    if (target >= GL_TEXTURE0_SGIS && target < GL_TEXTURE0_SGIS + 4)
        return GL_TEXTURE0 + target - GL_TEXTURE0_SGIS;
    if (target >= GL_TEXTURE0_EXT && target < GL_TEXTURE0_EXT + 4)
        return GL_TEXTURE0 + target - GL_TEXTURE0_EXT;
    return target;
}

uint32_t old_texcoord(const uint64_t *a, int n, char type, int vector)
{
    float v[4] = {0, 0, 0, 1};
    uint64_t x[5];

    for (int k = 0; k < n; ++k) {
        if (vector) {
            uint32_t at = (uint32_t)a[1];

            switch (type) {
            case 'd': {
                uint64_t d = (uint64_t)gl_be32(at + 8 * (uint32_t)k) << 32 | gl_be32(at + 8 * (uint32_t)k + 4);
                v[k] = (float)bits_f64(d);
                break;
            }
            case 'f': v[k] = bits_f32(gl_be32(at + 4 * (uint32_t)k)); break;
            case 'i': v[k] = (float)(int32_t)gl_be32(at + 4 * (uint32_t)k); break;
            default: v[k] = (int16_t)gl_be16(at + 2 * (uint32_t)k); break;
            }
        } else {
            switch (type) {
            case 'd':
            case 'f': v[k] = (float)bits_f64(a[k + 1]); break;    /* from fp registers, as doubles */
            case 'i': v[k] = (float)(int32_t)a[k + 1]; break;
            default: v[k] = (int16_t)a[k + 1]; break;
            }
        }
    }
    x[0] = arb_texture((uint32_t)a[0]);
    for (int k = 0; k < 4; ++k)
        x[k + 1] = f32_bits(v[k]);
    return gle_glMultiTexCoord4fARB(x);
}

uint32_t old_texcoord_pointer(const uint64_t *a)
{
    uint32_t unit = arb_texture((uint32_t)a[0]) - GL_TEXTURE0;

    if (!current || unit >= 8)
        return 0;
    current->arrays[A_TEXCOORD + unit].size = (int32_t)a[1];
    current->arrays[A_TEXCOORD + unit].type = (uint32_t)a[2];
    current->arrays[A_TEXCOORD + unit].stride = (int32_t)a[3];
    current->arrays[A_TEXCOORD + unit].pointer = (uint32_t)a[4];
    return 0;
}

uint32_t old_select_texture(const uint64_t *a)
{
    uint64_t x[1] = {arb_texture((uint32_t)a[0])};

    return gle_glActiveTextureARB(x);
}

uint32_t old_select_coord_set(const uint64_t *a)
{
    uint64_t x[1] = {arb_texture((uint32_t)a[0])};

    return gle_glClientActiveTexture(x);
}

/* ---- contexts, for the libraries ----------------------------------------------------------- */


/* ---- OpenGL ES: vertex attributes, buffers, shader sources --------------------------------- */

#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_PIXEL_PACK_BUFFER 0x88EB
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#define GL_VERTEX_ATTRIB_ARRAY_POINTER 0x8645

static struct es_vao vaos[ES_VAOS];

static const struct es_attrib default_attrib = {0, 4, 0, 0, GL_FLOAT, 0, 0, 0, 0};

static void vao_reset(struct es_vao *v, uint32_t context, uint32_t name)
{
    v->context = context;
    v->name = name;
    v->element_buffer = 0;
    for (int i = 0; i < ES_ATTRIBS; ++i)
        v->attribs[i] = default_attrib;
}

/* The context's vertex array object of a name, made if need be; 0 if there is no room */
static struct es_vao *vao_of(uint32_t name, int make)
{
    struct es_vao *free_one = 0;

    if (!name)
        return &current->vao0;
    for (int i = 0; i < ES_VAOS; ++i) {
        if (vaos[i].context == current_id && vaos[i].name == name)
            return &vaos[i];
        if (!vaos[i].context && !free_one)
            free_one = &vaos[i];
    }
    if (!make || !free_one)
        return 0;
    vao_reset(free_one, current_id, name);
    return free_one;
}

static void vaos_free(uint32_t context)
{
    for (int i = 0; i < ES_VAOS; ++i)
        if (vaos[i].context == context)
            vaos[i].context = 0;
}

/* a call of plain longwords */
static uint32_t simple_call(uint32_t function, int n, const uint64_t *a)
{
    uint8_t *p = glc_begin(function, 4u * (uint32_t)n, 0);

    if (!p)
        return 0;
    for (int i = 0; i < n; ++i)
        glc_put32(&p, (uint32_t)a[i]);
    return glc_end(0);
}

uint32_t gle_glBindBuffer(const uint64_t *a)
{
    if (current) {
        switch ((uint32_t)a[0]) {
        case GL_ARRAY_BUFFER: current->array_buffer = (uint32_t)a[1]; break;
        case GL_ELEMENT_ARRAY_BUFFER: current->vao->element_buffer = (uint32_t)a[1]; break;
        case GL_PIXEL_PACK_BUFFER: current->pack_buffer = (uint32_t)a[1]; break;
        case GL_PIXEL_UNPACK_BUFFER: current->unpack_buffer = (uint32_t)a[1]; break;
        default: break;
        }
    }
    return simple_call(GLF_glBindBuffer, 2, a);
}

uint32_t gle_glBindVertexArray(const uint64_t *a)
{
    struct es_vao *v;

    if (!current)
        return 0;
    v = vao_of((uint32_t)a[0], 1);
    if (!v)
        return 0;
    current->vao = v;
    return simple_call(GLF_glBindVertexArray, 1, a);
}

uint32_t gle_glBindVertexArrayOES(const uint64_t *a)
{
    return gle_glBindVertexArray(a);
}

/* n, names */
uint32_t gle_glDeleteVertexArrays(const uint64_t *a)
{
    int32_t n = (int32_t)a[0];
    uint32_t names = (uint32_t)a[1];
    uint8_t *p;

    if (!current || n <= 0 || !names)
        return 0;
    for (int32_t i = 0; i < n; ++i) {
        struct es_vao *v = vao_of(gl_be32(names + 4u * (uint32_t)i), 0);

        if (v && v != &current->vao0) {
            if (current->vao == v)
                current->vao = &current->vao0;
            v->context = 0;
        }
    }
    p = glc_begin(GLF_glDeleteVertexArrays, 4 + glc_in_size(names, 4u * (uint32_t)n), 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)n);
    glc_in_array(&p, names, 4u * (uint32_t)n, 4);
    return glc_end(0);
}

uint32_t gle_glDeleteVertexArraysOES(const uint64_t *a)
{
    return gle_glDeleteVertexArrays(a);
}

/* index, size, type, normalized, stride, pointer (integer: no normalized):
 * one of a buffer goes to the renderer now; one in the program's memory is
 * copied at each draw */
static uint32_t attrib_pointer(const uint64_t *a, int integer)
{
    uint32_t index = (uint32_t)a[0];
    struct es_attrib *v;
    uint64_t f[6];

    if (!current || index >= ES_ATTRIBS)
        return 0;
    v = &current->vao->attribs[index];
    v->size = (uint8_t)a[1];
    v->type = (uint16_t)a[2];
    v->integer = (uint8_t)integer;
    v->normalized = integer ? 0 : (uint8_t)a[3];
    v->stride = (int16_t)(integer ? a[3] : a[4]);
    v->pointer = (uint32_t)(integer ? a[4] : a[5]);
    v->buffer = current->array_buffer;
    if (!v->buffer)
        return 0;
    if (integer)
        return simple_call(GLF_glVertexAttribIPointer, 5, a);
    for (int i = 0; i < 6; ++i)
        f[i] = a[i];
    f[3] &= 0xff;
    return simple_call(GLF_glVertexAttribPointer, 6, f);
}

uint32_t gle_glVertexAttribPointer(const uint64_t *a)
{
    return attrib_pointer(a, 0);
}

uint32_t gle_glVertexAttribIPointer(const uint64_t *a)
{
    return attrib_pointer(a, 1);
}

uint32_t gle_glVertexAttribDivisor(const uint64_t *a)
{
    if (current && (uint32_t)a[0] < ES_ATTRIBS)
        current->vao->attribs[(uint32_t)a[0]].divisor = (uint32_t)a[1];
    return simple_call(GLF_glVertexAttribDivisor, 2, a);
}

uint32_t gle_glVertexAttribDivisorEXT(const uint64_t *a)
{
    return gle_glVertexAttribDivisor(a);
}

uint32_t gle_glEnableVertexAttribArray(const uint64_t *a)
{
    if (current && (uint32_t)a[0] < ES_ATTRIBS)
        current->vao->attribs[(uint32_t)a[0]].enabled = 1;
    return simple_call(GLF_glEnableVertexAttribArray, 1, a);
}

uint32_t gle_glDisableVertexAttribArray(const uint64_t *a)
{
    if (current && (uint32_t)a[0] < ES_ATTRIBS)
        current->vao->attribs[(uint32_t)a[0]].enabled = 0;
    return simple_call(GLF_glDisableVertexAttribArray, 1, a);
}

static void put_be32(uint32_t address, uint32_t v)
{
    uint8_t *t = AMIGA(address);

    t[0] = (uint8_t)(v >> 24), t[1] = (uint8_t)(v >> 16), t[2] = (uint8_t)(v >> 8), t[3] = (uint8_t)v;
}

uint32_t gle_glGetVertexAttribPointerv(const uint64_t *a)
{
    uint32_t index = (uint32_t)a[0], to = (uint32_t)a[2];

    if (!current || index >= ES_ATTRIBS || (uint32_t)a[1] != GL_VERTEX_ATTRIB_ARRAY_POINTER || !to)
        return 0;
    put_be32(to, current->vao->attribs[index].pointer);
    return 0;
}

uint32_t gl_strlen(uint32_t address)
{
    const uint8_t *p = AMIGA(address);
    uint32_t n = 0;

    if (!address)
        return 0;
    while (p[n])
        n++;
    return n;
}

/* An array of strings, with or without their lengths: as one, the strings
 * one after the other (separate: each with its 0, for names) */
static uint32_t strings_size(int32_t count, uint32_t strings, uint32_t lengths, int separate)
{
    uint32_t total = 0;

    for (int32_t i = 0; i < count; ++i) {
        int32_t n = lengths ? (int32_t)gl_be32(lengths + 4u * (uint32_t)i) : -1;

        total += (n < 0 ? gl_strlen(gl_be32(strings + 4u * (uint32_t)i)) : (uint32_t)n) + (separate ? 1 : 0);
    }
    return total;
}

static void strings_put(uint8_t **p, int32_t count, uint32_t strings, uint32_t lengths, int separate)
{
    uint32_t total = 0;

    for (int32_t i = 0; i < count; ++i) {
        uint32_t s = gl_be32(strings + 4u * (uint32_t)i);
        int32_t n = lengths ? (int32_t)gl_be32(lengths + 4u * (uint32_t)i) : -1;
        uint32_t k = n < 0 ? gl_strlen(s) : (uint32_t)n;

        memcpy(*p, AMIGA(s), k);
        *p += k;
        total += k;
        if (separate) {
            *(*p)++ = 0;
            total++;
        }
    }
    for (; total & 3; ++total)
        *(*p)++ = 0;
}

#define STRINGS_MOST (128u * 1024u)     /* half the ring */

/* shader, count, strings, lengths: the strings, one after the other, as one */
uint32_t gle_glShaderSource(const uint64_t *a)
{
    int32_t count = (int32_t)a[1];
    uint32_t strings = (uint32_t)a[2], lengths = (uint32_t)a[3], total;
    uint8_t *p;

    if (count < 0 || !strings)
        return 0;
    total = strings_size(count, strings, lengths, 0);
    if (total > STRINGS_MOST)
        return 0;
    p = glc_begin(GLF_glShaderSource, 8 + ((total + 3) & ~3u), 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, total);
    strings_put(&p, count, strings, lengths, 0);
    return glc_end(0);
}

/* type, count, strings: as glShaderSource; the program's number back */
uint32_t gle_glCreateShaderProgramv(const uint64_t *a)
{
    int32_t count = (int32_t)a[1];
    uint32_t strings = (uint32_t)a[2], total;
    uint8_t *p;

    if (count < 0 || !strings)
        return 0;
    total = strings_size(count, strings, 0, 0);
    if (total > STRINGS_MOST)
        return 0;
    p = glc_begin(GLF_glCreateShaderProgramv, 8 + ((total + 3) & ~3u), 1);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, total);
    strings_put(&p, count, strings, 0, 0);
    if (glc_end(1))
        return 0;
    return glc_result();
}

/* program, count, names, buffer mode: the names, each with its 0 */
uint32_t gle_glTransformFeedbackVaryings(const uint64_t *a)
{
    int32_t count = (int32_t)a[1];
    uint32_t names = (uint32_t)a[2], total;
    uint8_t *p;

    if (count < 0 || (count && !names))
        return 0;
    total = strings_size(count, names, 0, 1);
    if (total > STRINGS_MOST)
        return 0;
    p = glc_begin(GLF_glTransformFeedbackVaryings, 16 + ((total + 3) & ~3u), 0);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, (uint32_t)count);
    glc_put32(&p, (uint32_t)a[3]);
    glc_put32(&p, total);
    strings_put(&p, count, names, 0, 1);
    return glc_end(0);
}

/* program, count, names, indices (out) */
uint32_t gle_glGetUniformIndices(const uint64_t *a)
{
    int32_t count = (int32_t)a[1];
    uint32_t names = (uint32_t)a[2], indices = (uint32_t)a[3], total, o;
    uint8_t *p;

    if (count <= 0 || !names || !indices)
        return 0;
    total = strings_size(count, names, 0, 1);
    if (total > STRINGS_MOST)
        return 0;
    p = glc_begin(GLF_glGetUniformIndices, 12 + ((total + 3) & ~3u) + glc_out_size(), 1);
    if (!p)
        return 0;
    glc_put32(&p, (uint32_t)a[0]);
    glc_put32(&p, (uint32_t)count);
    glc_put32(&p, total);
    strings_put(&p, count, names, 0, 1);
    o = glc_out_array(&p, indices, 4u * (uint32_t)count, 4);
    if (glc_end(1))
        return 0;
    glc_copy_out(indices, o, 4u * (uint32_t)count, 4);
    return 0;
}

static uint32_t attrib_element(const struct es_attrib *v)
{
    return (uint32_t)v->size * gl_type_bytes(v->type);
}

static uint32_t attrib_stride(const struct es_attrib *v)
{
    return v->stride ? (uint32_t)v->stride : attrib_element(v);
}

/* What xAttribDraw carries: kind (0 arrays, 1 elements), mode, first, count,
 * type, basevertex, instances, then for elements either 1 and the indices
 * (in the program's memory) or 0 and an offset into the element buffer;
 * then the attributes in the program's memory: their number, and for each
 * index, size, type, flags (ES_NORMALIZED, ES_INTEGER), stride, divisor,
 * then 0, the first element and the elements from it on (converted with
 * the type), or 1 and their address (as many as the element buffer's
 * indices reach: the renderer reads them itself). An attribute of a
 * divisor has elements 0 .. (instances - 1) / divisor. */
#define ES_DATA 0
#define ES_BY_INDICES 1
#define ES_NORMALIZED 1
#define ES_INTEGER 2

static uint32_t es_draw(uint32_t kind, uint32_t mode, int32_t first, int32_t count, uint32_t type, uint32_t indices,
                        int32_t basevertex, int32_t instances)
{
    struct es_vao *vao = current->vao;
    uint32_t low = (uint32_t)first, high = (uint32_t)(first + count - 1), bytes = 32 + 4, n = 0, isize = 0;
    int client_indices = kind == 1 && !vao->element_buffer, known = kind == 0 || client_indices;
    uint8_t *p;

    if (count <= 0 || first < 0 || instances <= 0)
        return 0;
    if (kind == 1) {
        isize = gl_type_bytes(type);
        if (client_indices) {
            if (!indices)
                return 0;
            low = 0xffffffffu, high = 0;
            for (int32_t i = 0; i < count; ++i) {
                uint32_t v = index_at(indices, type, (uint32_t)i);

                low = v < low ? v : low;
                high = v > high ? v : high;
            }
            low += (uint32_t)basevertex, high += (uint32_t)basevertex;
            bytes += glc_in_size(indices, (uint32_t)count * isize);
        } else {
            bytes += 4;
        }
    }
    for (int i = 0; i < ES_ATTRIBS; ++i) {
        const struct es_attrib *v = &vao->attribs[i];
        uint32_t from = low, to = high;

        if (!v->enabled || v->buffer || !v->pointer)
            continue;
        if (v->divisor)
            from = 0, to = (uint32_t)(instances - 1) / v->divisor;
        n++;
        bytes += 28;
        if (known || v->divisor)
            bytes += 4 + glc_in_size(v->pointer + from * attrib_stride(v), (to - from) * attrib_stride(v) +
                                     attrib_element(v));
        else
            bytes += 4;
    }
    p = glc_begin(GLF_xAttribDraw, bytes, 0);
    if (!p)
        return 0;
    glc_put32(&p, kind);
    glc_put32(&p, mode);
    glc_put32(&p, (uint32_t)first);
    glc_put32(&p, (uint32_t)count);
    glc_put32(&p, type);
    glc_put32(&p, (uint32_t)basevertex);
    glc_put32(&p, (uint32_t)instances);
    if (kind == 1) {
        glc_put32(&p, (uint32_t)client_indices);
        if (client_indices)
            glc_in_array(&p, indices, (uint32_t)count * isize, isize);
        else
            glc_put32(&p, indices);
    } else {
        glc_put32(&p, 0);
    }
    glc_put32(&p, n);
    for (int i = 0; i < ES_ATTRIBS; ++i) {
        const struct es_attrib *v = &vao->attribs[i];
        uint32_t from = low, to = high;

        if (!v->enabled || v->buffer || !v->pointer)
            continue;
        if (v->divisor)
            from = 0, to = (uint32_t)(instances - 1) / v->divisor;
        glc_put32(&p, (uint32_t)i);
        glc_put32(&p, v->size);
        glc_put32(&p, v->type);
        glc_put32(&p, (v->normalized ? ES_NORMALIZED : 0) | (v->integer ? ES_INTEGER : 0));
        glc_put32(&p, attrib_stride(v));
        glc_put32(&p, v->divisor);
        if (known || v->divisor) {
            glc_put32(&p, ES_DATA);
            glc_put32(&p, from);
            glc_in_array(&p, v->pointer + from * attrib_stride(v), (to - from) * attrib_stride(v) + attrib_element(v),
                         gl_type_bytes(v->type));
        } else {
            glc_put32(&p, ES_BY_INDICES);
            glc_put32(&p, v->pointer);
            call.by_address = 1;    /* read by the renderer: the program may change it after the call */
        }
    }
    return glc_end(0);
}

/* the ways to draw of OpenGL ES 3 and its extensions */
uint32_t gle_glDrawElementsBaseVertexOES(const uint64_t *a)
{
    return es_draw(1, (uint32_t)a[0], 0, (int32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (int32_t)a[4], 1);
}

uint32_t gle_glDrawElementsBaseVertexEXT(const uint64_t *a)
{
    return gle_glDrawElementsBaseVertexOES(a);
}

/* mode, start, end, count, type, indices, basevertex */
uint32_t gle_glDrawRangeElementsBaseVertexOES(const uint64_t *a)
{
    return es_draw(1, (uint32_t)a[0], 0, (int32_t)a[3], (uint32_t)a[4], (uint32_t)a[5], (int32_t)a[6], 1);
}

uint32_t gle_glDrawRangeElementsBaseVertexEXT(const uint64_t *a)
{
    return gle_glDrawRangeElementsBaseVertexOES(a);
}

/* mode, first, count, instances */
uint32_t gle_glDrawArraysInstanced(const uint64_t *a)
{
    return es_draw(0, (uint32_t)a[0], (int32_t)a[1], (int32_t)a[2], 0, 0, 0, (int32_t)a[3]);
}

uint32_t gle_glDrawArraysInstancedEXT(const uint64_t *a)
{
    return gle_glDrawArraysInstanced(a);
}

/* mode, count, type, indices, instances */
uint32_t gle_glDrawElementsInstanced(const uint64_t *a)
{
    return es_draw(1, (uint32_t)a[0], 0, (int32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], 0, (int32_t)a[4]);
}

uint32_t gle_glDrawElementsInstancedEXT(const uint64_t *a)
{
    return gle_glDrawElementsInstanced(a);
}

/* mode, count, type, indices, instances, basevertex */
uint32_t gle_glDrawElementsInstancedBaseVertexOES(const uint64_t *a)
{
    return es_draw(1, (uint32_t)a[0], 0, (int32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (int32_t)a[5], (int32_t)a[4]);
}

uint32_t gle_glDrawElementsInstancedBaseVertexEXT(const uint64_t *a)
{
    return gle_glDrawElementsInstancedBaseVertexOES(a);
}

/* mode, firsts, counts, draws */
uint32_t gle_glMultiDrawArraysEXT(const uint64_t *a)
{
    uint32_t firsts = (uint32_t)a[1], counts = (uint32_t)a[2];

    if (!current || !firsts || !counts)
        return 0;
    for (int32_t i = 0; i < (int32_t)a[3]; ++i)
        es_draw(0, (uint32_t)a[0], (int32_t)gl_be32(firsts + 4u * (uint32_t)i),
                (int32_t)gl_be32(counts + 4u * (uint32_t)i), 0, 0, 0, 1);
    return 0;
}

/* mode, counts, type, indices (an array of them), draws[, basevertices] */
static uint32_t multi_elements(const uint64_t *a, uint32_t basevertices)
{
    uint32_t counts = (uint32_t)a[1], indices = (uint32_t)a[3];

    if (!current || !counts || !indices)
        return 0;
    for (int32_t i = 0; i < (int32_t)a[4]; ++i)
        es_draw(1, (uint32_t)a[0], 0, (int32_t)gl_be32(counts + 4u * (uint32_t)i), (uint32_t)a[2],
                gl_be32(indices + 4u * (uint32_t)i),
                basevertices ? (int32_t)gl_be32(basevertices + 4u * (uint32_t)i) : 0, 1);
    return 0;
}

uint32_t gle_glMultiDrawElementsEXT(const uint64_t *a)
{
    return multi_elements(a, 0);
}

uint32_t gle_glMultiDrawElementsBaseVertexEXT(const uint64_t *a)
{
    return multi_elements(a, (uint32_t)a[5]);
}

/* Private entries of the libraries' 68k code, past the dispatch table's */
#define ES_PRIVATE_GET_BUFFER 0x8000    /* context, target, offset, size, address: what a buffer holds */

static uint32_t es_private(uint32_t number, uint32_t args)
{
    if (number == ES_PRIVATE_GET_BUFFER) {
        uint32_t size = gl_be32(args + 12), address = gl_be32(args + 16);
        uint8_t *p = glc_begin(GLF_xGetBufferData, 12 + glc_out_size(), 1);

        if (!p || !address)
            return 0;
        glc_put32(&p, gl_be32(args + 4));
        glc_put32(&p, gl_be32(args + 8));
        glc_put32(&p, size);
        /* by address: the renderer writes the bytes as the buffer has them */
        glc_put32(&p, (size & R3D_GL_BYTES) | R3D_GL_BY_ADDRESS);
        glc_put32(&p, 1);
        glc_put32(&p, address);
        return glc_end(1) ? 0 : glc_result();
    }
    return 0;
}

/* The context with this number, made current if another one is; 0 if there
 * is none */
static int use_context(uint32_t id)
{
    if (id < 1 || id > CONTEXTS || !contexts[id].used)
        return 0;
    if (id != current_id) {
        struct r3d_gl_current k = {id, 0, 0, 0};    /* the size it has */
        uint8_t *h = w3dn_ring_reserve(R3D_GL_CURRENT, 8 + sizeof(k));

        if (!h)
            return 0;
        memcpy(h + 8, &k, sizeof(k));
        w3dn_ring_commit(h);
        current_id = id;
        current = &contexts[id];
    }
    return 1;
}

/* The context of an ogles2/ogles3 call (its first longword is the number
 * gln_control gave it) */
int es_context(uint32_t context)
{
    return context ? use_context(gl_be32(context)) : 0;
}

/* gln_control's operations; args: the address of longwords (big-endian) */
#define GLN_NEW 1       /* api, R3D_GL_* flags, share -> id, 0 if none is left */
#define GLN_FREE 2      /* id */
#define GLN_CURRENT 3   /* id (0: none), width, height */
#define GLN_SWAP 4      /* address, bytes per row, W3D_FMT_*, x, y, width, height, source x, source y; waits */
#define GLN_FINISH 5    /* waits until the renderer has done everything */
#define GLN_SWAP_PENS 6 /* ARGB buffer (width * 4 bytes a row), chunky address, its bytes per row, 256 pens
                         * for RGB 3-3-2, width, height; waits: the picture as pens of a colour-mapped screen */

static uint32_t arg(uint32_t args, unsigned int i)
{
    return gl_be32(args + 4 * i);
}

/* id: for the swaps and the finish, the context they are for, made current
 * first (0: the current one). There is one current context for all programs,
 * and a library that has made its own current may have been put aside by
 * another program's before its swap comes. */
ELFFUN uint32_t gln_control(uint32_t op, uint32_t args, uint32_t id)
{
    if (id && (op == GLN_SWAP || op == GLN_SWAP_PENS || op == GLN_FINISH) && !use_context(id))
        return 0;
    switch (op) {
    case GLN_NEW: {
        struct r3d_gl_context k = {0};
        uint32_t id;

        for (id = 1; id <= CONTEXTS && contexts[id].used; ++id)
            ;
        if (id > CONTEXTS)
            return 0;
        k.id = id;
        k.api = arg(args, 0);
        k.flags = arg(args, 1);
        k.share = arg(args, 2);
        {
            uint8_t *h = w3dn_ring_reserve(R3D_GL_CONTEXT, 8 + sizeof(k));

            if (!h)
                return 0;
            memcpy(h + 8, &k, sizeof(k));
            w3dn_ring_commit(h);
        }
        contexts[id].used = 1;
        contexts[id].api = k.api;
        contexts[id].unpack = default_store;
        contexts[id].pack = default_store;
        for (int i = 0; i < A_KINDS; ++i)
            contexts[id].arrays[i] = (struct client_array){0, 4, 0, GL_FLOAT, 0};
        contexts[id].client_unit = 0;
        contexts[id].array_buffer = contexts[id].pack_buffer = contexts[id].unpack_buffer = 0;
        vaos_free(id);
        vao_reset(&contexts[id].vao0, id, 0);
        contexts[id].vao = &contexts[id].vao0;
        return id;
    }
    case GLN_FREE: {
        uint32_t id = arg(args, 0);
        struct r3d_gl_context k = {0};
        uint8_t *h;

        if (id < 1 || id > CONTEXTS || !contexts[id].used)
            return 0;
        k.id = id;
        k.destroy = 1;
        vaos_free(id);
        h = w3dn_ring_reserve(R3D_GL_CONTEXT, 8 + sizeof(k));
        if (h) {
            memcpy(h + 8, &k, sizeof(k));
            w3dn_ring_commit(h);
        }
        contexts[id].used = 0;
        if (current_id == id)
            current = 0, current_id = 0;
        return 0;
    }
    case GLN_CURRENT: {
        uint32_t id = arg(args, 0);
        struct r3d_gl_current k = {id, arg(args, 1), arg(args, 2), 0};
        uint8_t *h;

        if (id > CONTEXTS || (id && !contexts[id].used))
            return 0;
        h = w3dn_ring_reserve(R3D_GL_CURRENT, 8 + sizeof(k));
        if (!h)
            return 0;
        memcpy(h + 8, &k, sizeof(k));
        w3dn_ring_commit(h);
        current_id = id;
        current = id ? &contexts[id] : 0;
        return 1;
    }
    case GLN_SWAP: {
        struct r3d_gl_swap k;
        uint8_t *h;

        if (!current)
            return 0;
        k.address = arg(args, 0);
        k.bytes_per_row = arg(args, 1);
        k.format = arg(args, 2);
        k.x = (int32_t)arg(args, 3);
        k.y = (int32_t)arg(args, 4);
        k.width = arg(args, 5);
        k.height = arg(args, 6);
        k.source_x = (int32_t)arg(args, 7);
        k.source_y = (int32_t)arg(args, 8);
        k.reserved = 0;
        h = w3dn_ring_reserve(R3D_GL_SWAP, 8 + sizeof(k));
        if (!h)
            return 0;
        memcpy(h + 8, &k, sizeof(k));
        w3dn_ring_commit(h);
        return w3dn_ring_finish() == 0;
    }
    case GLN_FINISH:
        return w3dn_ring_finish() == 0;
    case GLN_SWAP_PENS: {
        struct r3d_gl_swap k = {0};
        uint32_t width = arg(args, 4), height = arg(args, 5), chunky = arg(args, 1), modulo = arg(args, 2);
        const uint8_t *pens = AMIGA(arg(args, 3));
        uint8_t *h;

        if (!current)
            return 0;
        k.address = arg(args, 0);
        k.bytes_per_row = width * 4;
        k.format = W3D_FMT_A8R8G8B8;
        k.width = width;
        k.height = height;
        h = w3dn_ring_reserve(R3D_GL_SWAP, 8 + sizeof(k));
        if (!h)
            return 0;
        memcpy(h + 8, &k, sizeof(k));
        w3dn_ring_commit(h);
        if (w3dn_ring_finish())
            return 0;
        for (uint32_t y = 0; y < height; ++y) {
            /* ordered dithering (4x4 Bayer) against the steps of 3-3-2 */
            static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
            const uint8_t *from = AMIGA(k.address + y * width * 4);
            uint8_t *to = AMIGA(chunky + y * modulo);

            for (uint32_t x = 0; x < width; ++x, from += 4) {   /* A, R, G, B */
                unsigned int t = bayer[y & 3][x & 3], r = from[1] + t * 2, g = from[2] + t * 2, b = from[3] + t * 4;

                r = r > 255 ? 255 : r;
                g = g > 255 ? 255 : g;
                b = b > 255 ? 255 : b;
                to[x] = pens[(r & 0xe0) | (g & 0xe0) >> 3 | b >> 6];
            }
        }
        return 1;
    }
    default:
        return 0;
    }
}

/* ogles2/ogles3.library's GL entries: (place in the dispatch table, address of
 * the arguments); minigl.library's: (MGL_NUMBER + GLF_*, the same) */
#define MGL_NUMBER 0x4000
ELFFUN uint32_t gln_es(uint32_t number, uint32_t args)
{
    if (number >= MGL_NUMBER && number < MGL_NUMBER + GLF_COUNT)
        return es_context(gl_be32(args)) ? mgl_call(number - MGL_NUMBER, args) : 0;
    if (number >= ES_PRIVATE_GET_BUFFER)
        return es_context(gl_be32(args)) ? es_private(number, args) : 0;
    return es_dispatch(number, args);
}

/* agl.library's GL entries: (number of the entry, address of the frame) */
/* id: the context that the calling task made current with
 * AmigaMesaMakeCurrent (0: it has none); agl calls name no context, and two
 * programs' calls used to go to whichever context was made current last. */
ELFFUN uint32_t gln_agl(uint32_t number, uint32_t frame, uint32_t id)
{
    if (id && !use_context(id))
        return 0;
    return agl_dispatch(number, frame);
}
