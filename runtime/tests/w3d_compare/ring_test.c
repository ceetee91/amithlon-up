/* SPDX-License-Identifier: GPL-2.0-only */
/* What warp3d_native.c writes into the ring, and what is drawn from it.
 *
 * A fixed sequence of calls (first a few written out, then many made from a
 * seed: states set again and in turn, contexts and draw regions in turn,
 * flushes with and without drawing, the program's own writes into the bitmap,
 * every draw call with odd counts and odd addresses, vertex arrays, texture
 * images and parts, spans) goes into the native code, and into OUT:
 *
 *   results    every return value
 *   pictures   after each flush that waits, the bitmaps' checksums; and what
 *              was read of the Z and stencil buffers
 *   effective  the commands that do something, each drawing with the state,
 *              target and buffers it is done with. A state sent again and a
 *              flush of nothing are not in it: this must stay the same
 *              whatever the client leaves out.
 *   ring.bin   the ring's commands, byte for byte (zeros where
 *              the client leaves what was there)
 *
 * and the number of commands and round trips to stdout.
 *
 *     ring_test OUT SEED STEPS [late]     late: the renderer does nothing
 *                                         until it is waited for
 *
 * Without RENDER nothing is drawn (for a build without Mesa, such as i386
 * under qemu): the bitmaps then hold only what the program wrote.
 */
#ifdef RENDER
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdarg.h>
#include "../../userspace/gl/render3d.h"
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../amiga/warp3d/warp3d_native.h"
#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_warp3d.h"

#define MEMORY (16u << 20)
uint8_t *host_amiga;

#define DECLARE(name) uint32_t name();
W3DN_FUNCTIONS(DECLARE)

/* the ring as the GL client uses it (amiga/gl/gl_client.c) */
void *w3dn_ring_reserve(uint16_t op, uint32_t bytes);
void w3dn_ring_commit(void *header);

static FILE *results, *pictures, *effective, *ring_bytes;

void host_log(const char *format, ...)
{
    (void)format;
}

static uint32_t checksum(const void *data, size_t bytes)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u;

    while (bytes--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

/* ---- the doorbell and the ring's reader ---------------------------------------------- */

static struct {
    uint32_t address, size, submitted, position;
    unsigned long submits, waits, bytes, count[R3D_OPS];
    int late;
} server;

/* what the renderer knows: the context, and of each its state and so on */
static struct known {
    uint32_t id, state, target, buffers;
    int drawn;
} known[4096], *now;

/* A copy of a command with zeros where the client writes nothing: what fills it
 * up to 8 bytes, and stencil values up to 4. There is whatever was in the ring
 * before. */
static const struct r3d_header *tidy(const struct r3d_header *h)
{
    static uint8_t copy[W3DN_RING_BYTES] __attribute__((aligned(8)));
    const struct r3d_span *s = (const void *)(h + 1);
    uint32_t used = h->bytes, values;

    if (h->op == R3D_WRAP)
        used = sizeof(*h);
    memset(copy, 0, h->bytes);
    if (h->op == R3D_STATE)
        used = sizeof(*h) + sizeof(struct r3d_state);
    if (h->op == R3D_WRITE) {
        values = s->buffer == R3D_SPAN_DEPTH ? 4 * s->count : (s->count + 3) & ~3u;
        used = (uint32_t)(sizeof(*h) + sizeof(*s)) + values + (s->has_mask ? s->count : 0);
        memcpy(copy, h, used);
        if (s->buffer == R3D_SPAN_STENCIL)
            memset(copy + sizeof(*h) + sizeof(*s) + s->count, 0, values - s->count);
    } else {
        memcpy(copy, h, used);
    }
    return (const void *)copy;
}

static void read_command(const struct r3d_header *h)
{
    static const char *const names[R3D_OPS] = {"nop", "wrap", "context", "target", "state", "clear", "draw", "texture",
                                               "params", "free", "flush", "buffers", "read", "write"};
    uint32_t sum = checksum(h, h->bytes);

    if (h->op >= R3D_OPS) {
        fprintf(stderr, "ring_test: command %u\n", h->op);
        exit(2);
    }
    server.count[h->op]++;
    switch (h->op) {
    case R3D_CONTEXT: {
        const struct r3d_context *k = (const void *)(h + 1);

        if (k->destroy) {
            memset(&known[k->id], 0, sizeof(known[0]));
            if (now == &known[k->id])
                now = 0;
        } else {
            now = &known[k->id];
            now->id = k->id;
        }
        break;
    }
    case R3D_STATE:
        now->state = sum;
        return;
    case R3D_TARGET:
        now->target = sum;
        break;
    case R3D_BUFFERS:
        now->buffers = sum;
        break;
    case R3D_CLEAR: case R3D_DRAW:
        now->drawn = 1;
        fprintf(effective, "%s %u %08x context %u state %08x target %08x buffers %08x\n", names[h->op], h->bytes, sum,
                now->id, now->state, now->target, now->buffers);
        return;
    case R3D_FLUSH:
        if (!now->drawn)
            return;
        now->drawn = 0;
        break;
    case R3D_NOP: case R3D_WRAP:
        return;
    default:
        break;
    }
    fprintf(effective, "%s %u %08x context %u\n", names[h->op], h->bytes, sum, now ? now->id : 0);
}

#ifdef RENDER
static struct render3d *renderer;

void render3d_log(const char *format, ...)
{
    va_list list;

    va_start(list, format);
    vfprintf(pictures, format, list);
    va_end(list);
}

static int memory_read(void *self, uint32_t address, void *to, size_t bytes)
{
    (void)self;
    if (address >= MEMORY || bytes > MEMORY - address)
        return -1;
    memcpy(to, host_amiga + address, bytes);
    return 0;
}

static int memory_write(void *self, uint32_t address, const void *from, size_t bytes)
{
    (void)self;
    if (address >= MEMORY || bytes > MEMORY - address)
        return -1;
    memcpy(host_amiga + address, from, bytes);
    return 0;
}
#endif

static void execute(void)
{
    while (server.position != server.submitted) {
        uint32_t offset = server.position & (server.size - 1), chunk = server.submitted - server.position;
        const uint8_t *commands = host_amiga + server.address + offset;

        if (chunk > server.size - offset)
            chunk = server.size - offset;
        for (uint32_t at = 0; at < chunk;) {
            const struct r3d_header *h = (const void *)(commands + at);

            h = tidy(h);
            read_command(h);
            fwrite(h, 1, h->op == R3D_WRAP ? sizeof(*h) : h->bytes, ring_bytes);
            at += h->bytes;
        }
#ifdef RENDER
        struct r3d_memory memory = {memory_read, memory_write, 0};

        render3d_execute(renderer, &memory, commands, chunk);
#endif
        server.position += chunk;
    }
}

int host_set_ring(uint32_t address, uint32_t size)
{
    server.address = address;
    server.size = size;
    return 0;
}

int host_submit(uint32_t position)
{
    server.submits++;
    server.bytes += position - server.submitted;
    server.submitted = position;
    if (!server.late)
        execute();
    return 0;
}

int host_wait(uint32_t position)
{
    server.waits++;
    execute();
    return (int32_t)(server.position - position) >= 0 ? 0 : -11;
}

/* ---- Amiga memory --------------------------------------------------------------------- */

static uint32_t heap = 0x100000;

static uint32_t amiga_alloc(uint32_t bytes)
{
    uint32_t at = heap;

    heap += (bytes + 15) & ~15u;
    if (heap > MEMORY) {
        fprintf(stderr, "ring_test: out of memory\n");
        exit(2);
    }
    return at;
}

static void put32(uint32_t at, uint32_t v)
{
    uint8_t *p = host_amiga + at;

    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
}

static void putf(uint32_t at, float f)
{
    uint32_t v;

    memcpy(&v, &f, 4);
    put32(at, v);
}

static void putd(uint32_t at, double d)
{
    uint64_t v;

    memcpy(&v, &d, 8);
    put32(at, (uint32_t)(v >> 32));
    put32(at + 4, (uint32_t)v);
}

static uint32_t block;          /* arguments, read before the call returns */

/* The numbers come from any(), so the order they are taken in counts: a list in
 * braces is taken from left to right, a function's arguments are not. */
#define args(n, ...) longwords(n, (uint32_t[]){__VA_ARGS__})
static uint32_t longwords(uint32_t n, const uint32_t *v)
{
    for (uint32_t i = 0; i < n; ++i)
        put32(block + 4 * i, v[i]);
    return block;
}

/* ---- the program ------------------------------------------------------------------------- */

static uint64_t seed;

static uint32_t any(uint32_t n)     /* 0 .. n-1 */
{
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return (uint32_t)(seed >> 33) % n;
}

static float some(float from, float to)
{
    return from + (to - from) * (float)any(4097) / 4096.0f;
}

#define CONTEXTS 3
#define BITMAPS 5
#define TEXTURES 12
static const struct { uint32_t format, bytes, width, height; } shapes[BITMAPS] = {
    {W3D_FMT_R5G6B5PC, 2, 64, 64}, {W3D_FMT_R5G6B5PC, 2, 64, 64}, {W3D_FMT_A8R8G8B8, 4, 37, 48},
    {W3D_FMT_CLUT, 1, 64, 40}, {W3D_FMT_R5G5B5, 2, 80, 33},
};
static const uint32_t texel_bytes[W3D_TEXFORMATS] = {0, 1, 2, 2, 3, 2, 4, 1, 1, 2, 1, 4};

static uint32_t bitmaps[BITMAPS], palette, image, scratch, context[CONTEXTS];
static struct { uint32_t structure, native, format, width, height; } textures[TEXTURES];
static unsigned int now_target[CONTEXTS];

/* a native function, with up to three arguments */
#define CALL(function, ...) called(#function, (native *)function, (uint32_t[3]){__VA_ARGS__})
typedef uint32_t native(uint32_t, uint32_t, uint32_t);
static uint32_t called(const char *name, native *function, const uint32_t *a)
{
    static unsigned long n;
    uint32_t result = function(a[0], a[1], a[2]);

    fprintf(results, "%lu %s = %d\n", ++n, name, (int32_t)result);
    return result;
}

static void look(void)
{
    for (int i = 0; i < BITMAPS; ++i)
        fprintf(pictures, " %08x", checksum(host_amiga + bitmaps[i], shapes[i].bytes * shapes[i].width * shapes[i].height));
    fprintf(pictures, "\n");
}

static void flush(unsigned int c, uint32_t wait)
{
    CALL(w3dn_flush, context[c], wait);
    if (wait)       /* otherwise the renderer may not be there yet */
        look();
}

static void target(unsigned int c, unsigned int b, uint32_t rows_down)
{
    uint32_t row = shapes[b].bytes * shapes[b].width;

    now_target[c] = b;
    CALL(w3dn_set_target, context[c], args(6, bitmaps[b] + rows_down * row, row, shapes[b].width,
                                         shapes[b].height - rows_down, shapes[b].format,
                                         shapes[b].format == W3D_FMT_CLUT ? palette : 0u));
}

static void vertex(uint32_t at)
{
    for (uint32_t i = 0; i < W3D_VERTEX_SIZE; i += 4)
        putf(at + i, some(0, 1));
    putf(at + W3D_VERTEX_X, some(-10, 74));
    putf(at + W3D_VERTEX_Y, some(-10, 74));
    putd(at + W3D_VERTEX_Z, any(4) ? any(1001) / 1000.0 : 1.0 / 3);
    putf(at + W3D_VERTEX_W, some(0.1f, 1));
    putf(at + W3D_VERTEX_U, some(-8, 40));
    putf(at + W3D_VERTEX_V, some(-8, 40));
#ifdef __i386__
    /* no numbers, as pointers left in a colour can be: the i386 code of before put
     * them through the FPU, which changes a bit of some (elsewhere it did not) */
    if (!any(16))
        put32(at + W3D_VERTEX_COLOR + 4 * any(7), (any(2) ? 0x7f800000 : 0xff800000) + any(0x800000));
#endif
}

static uint32_t texture(void)
{
    uint32_t t = any(TEXTURES + 1);

    return t < TEXTURES ? textures[t].structure : 0;
}

static uint32_t count_for(void)
{
    return any(40) ? 3 + any(12) : 1000 + any(1600);        /* also more than one command holds */
}

/* one of the W3D_Draw... calls, at any address */
static void draw(unsigned int c, uint32_t kind)
{
    uint32_t p = scratch + any(16), v = p + 256 + any(16), pointers = v + 2700 * W3D_VERTEX_SIZE + any(4), n = 3, i;

    switch (kind) {
    case W3DN_TRIANGLE: case W3DN_LINE: case W3DN_POINT:
        for (i = 0; i < 3; ++i)
            vertex(p + i * W3D_VERTEX_SIZE);
        if (kind == W3DN_TRIANGLE) {
            put32(p + W3D_TRIANGLE_TEX, texture());
        } else if (kind == W3DN_LINE) {
            put32(p + W3D_LINE_TEX, texture());
            putf(p + W3D_LINE_WIDTH, (float)any(4));
        } else {
            put32(p + W3D_POINT_TEX, texture());
            putf(p + W3D_POINT_SIZE, (float)any(6));
        }
        break;
    case W3DN_TRIANGLEV:
        for (i = 0; i < 3; ++i) {
            vertex(v + i * (W3D_VERTEX_SIZE + 1));
            put32(p + 4 * i, v + i * (W3D_VERTEX_SIZE + 1));
        }
        put32(p + W3D_TRIANGLEV_TEX, texture());
        break;
    default:
        n = count_for();
        if (!any(30))
            n = any(4);
        for (i = 0; i < n; ++i) {
            vertex(v + i * W3D_VERTEX_SIZE);
            put32(pointers + 4 * i, v + i * W3D_VERTEX_SIZE);
        }
        put32(p + W3D_LINES_COUNT, n);
        put32(p + W3D_LINES_V, kind == W3DN_TRIFANV || kind == W3DN_TRISTRIPV ? pointers : v);
        put32(p + W3D_LINES_TEX, texture());
        putf(p + W3D_LINES_WIDTH, some(0.5f, 3));
        break;
    }
    CALL(w3dn_draw, context[c], kind, p);
}

static void draw_array(unsigned int c)
{
    static const uint32_t color_modes[5] = {W3D_CMODE_RGB, W3D_CMODE_BGR, W3D_CMODE_RGBA, W3D_CMODE_ARGB,
                                            W3D_CMODE_BGRA};
    uint32_t n = any(12) ? count_for() : any(3), mode = any(3), stride = W3D_VERTEX_SIZE + any(5);
    uint32_t v = scratch + any(4), color = v + 2700 * 72 + any(4), indices = color + 2700 * 16 + any(4);
    uint32_t type = any(4), texcoord = v + 24;

    for (uint32_t i = 0; i < n + 2; ++i) {
        uint32_t at = v + i * stride;

        for (uint32_t k = 0; k < 3; ++k) {
            float x = k < 2 ? some(-10, 74) : some(0, 1);

            if (mode == W3D_VERTEX_D_D_D || (mode == W3D_VERTEX_F_F_D && k == 2))
                putd(at + (mode == W3D_VERTEX_D_D_D ? 8 * k : 8), x);
            else
                putf(at + 4 * k, x);
        }
        putf(at + 24, some(-1, 3)), putf(at + 28, some(-1, 3)), putf(at + 32, some(0.1f, 1));
        for (uint32_t k = 0; k < 4; ++k)
            putf(color + 16 * i + 4 * k, some(0, 1));
        if (type == W3D_INDEX_UBYTE)
            host_amiga[indices + i] = (uint8_t)any(n < 256 ? n + 1 : 256);
        else if (type == W3D_INDEX_UWORD)
            host_amiga[indices + 2 * i] = (uint8_t)(any(n + 1) >> 8), host_amiga[indices + 2 * i + 1] = (uint8_t)any(n % 256 + 1);
        else
            put32(indices + 4 * i, any(n + 1));
    }
    if (type == W3D_INDEX_UWORD)        /* two parts of an index made apart: not past the array */
        for (uint32_t i = 0; i < n + 2; ++i)
            if ((uint32_t)(host_amiga[indices + 2 * i] << 8 | host_amiga[indices + 2 * i + 1]) > n)
                host_amiga[indices + 2 * i] = 0;
    put32(block + W3DN_ARRAY_PRIMITIVE, any(20) ? any(7) : 9);
    put32(block + W3DN_ARRAY_BASE, any(3));
    put32(block + W3DN_ARRAY_COUNT, n);
    put32(block + W3DN_ARRAY_INDEX_TYPE, type == 3 ? 0xffffffffu : type);
    put32(block + W3DN_ARRAY_INDICES, indices);
    put32(block + W3DN_ARRAY_VERTICES, v);
    put32(block + W3DN_ARRAY_VSTRIDE, stride);
    put32(block + W3DN_ARRAY_VMODE, mode);
    put32(block + W3DN_ARRAY_TEXCOORDS, any(4) ? texcoord : 0);
    put32(block + W3DN_ARRAY_TSTRIDE, stride);
    put32(block + W3DN_ARRAY_TOFF_V, 4);
    put32(block + W3DN_ARRAY_TOFF_W, 8);
    put32(block + W3DN_ARRAY_TFLAGS, any(2));
    put32(block + W3DN_ARRAY_COLORS, any(4) ? color : 0);
    put32(block + W3DN_ARRAY_CSTRIDE, any(2) ? 16 : 5);
    put32(block + W3DN_ARRAY_CFORMAT, any(2) && host_amiga[color] ? W3D_COLOR_UBYTE : W3D_COLOR_FLOAT);
    if (host_amiga[block + W3DN_ARRAY_CFORMAT] == 0x40)
        put32(block + W3DN_ARRAY_CSTRIDE, 16);
    put32(block + W3DN_ARRAY_CMODE, color_modes[any(5)]);
    put32(block + W3DN_ARRAY_TEXTURE, texture());
    for (uint32_t i = 0; i < 4; ++i)
        putf(block + W3DN_ARRAY_COLOR + 4 * i, some(0, 1));
    CALL(w3dn_draw_array, context[c], block);
}

static void clear(unsigned int c, uint32_t buffers)
{
    putd(scratch, any(2) ? 1.0 : some(0, 1));
    CALL(w3dn_clear, context[c], buffers, args(3, any(0x7fffffff) << 1, any(4) ? scratch : 0, any(256)));
}

static void state(unsigned int c)
{
    static const uint32_t bits[] = {W3D_TEXMAPPING, W3D_TEXMAPPING, W3D_TEXMAPPING, W3D_PERSPECTIVE, W3D_GOURAUD,
                                    W3D_ZBUFFER, W3D_ZBUFFERUPDATE, W3D_BLENDING, W3D_FOGGING, W3D_STENCILBUFFER,
                                    W3D_ALPHATEST, W3D_SPECULAR, W3D_SCISSOR, W3D_CHROMATEST, W3D_CULLFACE,
                                    W3D_GLOBALTEXENV, W3D_DITHERING, W3D_LOGICOP, W3D_TEXMAPPING3D};
    static const uint32_t blends[] = {W3D_ZERO, W3D_ONE, W3D_SRC_ALPHA, W3D_ONE_MINUS_SRC_ALPHA};
    uint32_t t = any(TEXTURES), bit;

    switch (any(20)) {
    case 0: case 1: case 2: case 3:
        CALL(w3dn_set_state, context[c], bits[any(sizeof(bits) / sizeof(bits[0]))], 1 + any(2));
        break;
    case 4:     /* on and off again: nothing changed */
        bit = bits[any(sizeof(bits) / sizeof(bits[0]))];
        t = CALL(w3dn_get_state, context[c], bit);
        CALL(w3dn_set_state, context[c], bit, W3D_ENABLE + W3D_DISABLE - t);
        CALL(w3dn_set_state, context[c], bit, t);
        break;
    case 5:
        putf(scratch, some(0, 0.5f));
        CALL(w3dn_alpha_mode, context[c], any(10), any(2) ? scratch : 0);
        break;
    case 6: case 7:
        CALL(w3dn_blend_mode, context[c], blends[any(4)], blends[any(4)]);
        break;
    case 8: case 9:
        CALL(w3dn_zcompare, context[c], any(6) ? W3D_Z_LESS + 2 * any(2) : any(10));
        break;
    case 10:
        for (uint32_t i = 0; i < 6; ++i)
            putf(scratch + 4 * i, some(0, 1));
        CALL(w3dn_fog, context[c], any(2) ? scratch : 0, any(6));
        break;
    case 11:
        CALL(w3dn_color_mask, context[c], any(2) ? 15 : any(16));
        break;
    case 12:
        CALL(w3dn_stencil_func, context[c], args(3, any(10), any(4), 255u));
        CALL(w3dn_stencil_op, context[c], args(3, 1 + any(6), 1 + any(6), 1 + any(6)));
        break;
    case 13:
        CALL(w3dn_scissor, context[c], any(2) ? args(4, any(20), any(20), any(60), any(60)) : 0);
        break;
    case 14:
        for (uint32_t i = 0; i < 4; ++i)
            putf(scratch + 4 * i, (float)any(2));
        CALL(w3dn_tex_env, context[c], any(4) ? textures[t].native : 0, args(2, any(6), any(2) ? scratch : 0));
        break;
    case 15:
        CALL(w3dn_chroma, textures[t].native, args(3, 0u, any(2) ? 0u : 0x808080u, any(5)));
        break;
    case 16:
        CALL(w3dn_texture_filter, textures[t].native, any(8), any(4));
        break;
    case 17:
        CALL(w3dn_texture_wrap, textures[t].native, any(4), any(4));
        break;
    case 18:
        for (uint32_t i = 0; i < 4; ++i)
            putf(scratch + 4 * i, some(0, 1));
        CALL(w3dn_current_color, context[c], scratch);
        CALL(w3dn_front_face, context[c], any(3));
        break;
    default:
        CALL(w3dn_write_mask, context[c], any(2) ? 255 : any(256));
        break;
    }
}

/* the images: written once, so that it does not matter when they are read */
static void texture_make(unsigned int t)
{
    static const uint8_t sizes[] = {1, 2, 7, 16, 32, 33, 64, 5};

    textures[t].format = W3D_CHUNKY + any(W3D_TEXFORMATS - 1);
    textures[t].width = sizes[any(8)];
    textures[t].height = sizes[any(8)];
    CALL(w3dn_texture_new, textures[t].native, args(7, textures[t].format, textures[t].width, textures[t].height,
                                                  image + any(4096), palette, 0u, 0u));
}

static void texture_update(void)
{
    uint32_t t = any(TEXTURES), w = textures[t].width, h = textures[t].height, x, y;

    if (any(2)) {
        CALL(w3dn_texture_image, textures[t].native, args(5, image + any(4096), 0u, any(2) ? palette : 0u, 0u, 0u));
        return;
    }
    x = any(w), y = any(h);
    put32(scratch, x), put32(scratch + 4, y), put32(scratch + 8, 1 + any(w - x)), put32(scratch + 12, any(h - y + 1));
    CALL(w3dn_texture_image, textures[t].native, args(5, image + 65536 + any(4096), 0u, 0u, scratch,
                                                    any(2) ? 0u : w * texel_bytes[textures[t].format] + any(4)));
}

static void spans(unsigned int c)
{
    uint32_t buffer = 1 + any(2), n = 1 + any(30), values = scratch + any(4), mask = values + 4096;

    for (uint32_t i = 0; i < n; ++i) {
        if (buffer == R3D_SPAN_DEPTH)
            putd(values + 8 * i, some(0, 1));
        else
            put32(values + 4 * i, any(256));
        host_amiga[mask + i] = (uint8_t)any(2);
    }
    if (any(2))
        CALL(w3dn_span_write, context[c], args(7, buffer, any(8), any(33), n, values, any(2) ? mask : 0, 0u));
    if (CALL(w3dn_span_read, context[c], args(5, buffer, any(8), any(33), n, values)) == 0)
        fprintf(pictures, " %08x\n", checksum(host_amiga + values, buffer == R3D_SPAN_DEPTH ? 8 * n : 4 * n));
}

/* The program draws into a bitmap itself. It has waited for the renderer: what
 * was drawn there must not come back over it, and the next drawing must see it. */
static void own_drawing(unsigned int c)
{
    unsigned int b = now_target[c];
    uint32_t bytes = shapes[b].bytes * shapes[b].width * shapes[b].height, at = any(bytes), n = any(bytes - at) / 4 + 1;

    flush(c, 1);
    if (!any(3))
        flush(c, 1);
    for (uint32_t i = 0; i < n; ++i)
        host_amiga[bitmaps[b] + at + i] = (uint8_t)any(256);
    if (!any(2))
        flush(c, any(2));
}

static void step(unsigned int c)
{
    void *other;

    switch (any(24)) {
    case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7:
        state(c);
        break;
    case 8: case 9: case 10: case 11: case 12: case 13:
        draw(c, any(2) ? (uint32_t)W3DN_TRIANGLE : any(10));
        break;
    case 14: case 15:
        draw_array(c);
        break;
    case 16:
        clear(c, 1 + any(7));
        break;
    case 17:
        flush(c, any(2));
        break;
    case 18: case 19:
        own_drawing(c);
        break;
    case 20:
        texture_update();
        break;
    case 21:
        if (!any(4)) {
            uint32_t t = any(TEXTURES);

            CALL(w3dn_texture_free, textures[t].native);
            texture_make(t);
        } else if (any(2)) {
            spans(c);
        } else if ((other = w3dn_ring_reserve(R3D_NOP, 8 + 8 * any(3)))) {
            w3dn_ring_commit(other);
        }
        break;
    case 22:
        if (any(2))
            target(c, now_target[c], any(3) * 8);
        else
            target(c, any(BITMAPS), 0);
        break;
    default:
        if (!any(4))
            CALL(w3dn_buffers, context[c], any(4) != 0, any(4) != 0);
        else if (!any(20)) {
            flush(c, 1);
            CALL(w3dn_context_free, context[c]);
            CALL(w3dn_context_new, context[c], 0);
            target(c, any(BITMAPS), 0);
        } else if (!any(8)) {
            CALL(w3dn_set_state, context[c], W3D_SYNCHRON, 1 + (any(4) != 0));
        }
        break;
    }
}

/* A triangle of one colour in a corner of the bitmap. */
static void small_triangle(unsigned int c, float x, float y)
{
    uint32_t p = scratch + 1;

    memset(host_amiga + p, 0, W3D_TRIANGLE_TEX + 8);
    for (uint32_t i = 0; i < 3; ++i) {
        uint32_t at = p + i * W3D_VERTEX_SIZE;

        putf(at + W3D_VERTEX_X, x + (i == 1 ? 8 : 0));
        putf(at + W3D_VERTEX_Y, y + (i == 2 ? 8 : 0));
        putd(at + W3D_VERTEX_Z, 0.5);
        putf(at + W3D_VERTEX_W, 1);
        for (uint32_t k = 0; k < 4; ++k)
            putf(at + W3D_VERTEX_COLOR + 4 * k, 1);
    }
    CALL(w3dn_draw, context[c], W3DN_TRIANGLE, p);
}

/* What programs do each frame, for the counts: 100 triangles with the modes set
 * before each, then W3D_UnLockHardware and W3D_WaitIdle (as our MiniGL's swap). */
static void frames(void)
{
    for (int frame = 0; frame < 20; ++frame) {
        clear(0, R3D_CLEAR_COLOR);
        for (int i = 0; i < 100; ++i) {
            CALL(w3dn_set_state, context[0], W3D_BLENDING, W3D_ENABLE);
            CALL(w3dn_blend_mode, context[0], W3D_SRC_ALPHA, W3D_ONE_MINUS_SRC_ALPHA);
            CALL(w3dn_zcompare, context[0], i % 10 ? W3D_Z_LESS : W3D_Z_LEQUAL);
            small_triangle(0, (float)(i % 10 * 5), (float)(i / 10 * 5));
        }
        flush(0, 1);
        flush(0, 1);
    }
}

/* Two contexts in turn, on two bitmaps; and the same one bitmap. */
static void in_turn(void)
{
    for (int i = 0; i < 40; ++i) {
        unsigned int c = i & 1;

        if (i == 20)
            target(1, now_target[0], 0);
        CALL(w3dn_blend_mode, context[c], c ? W3D_ONE : W3D_SRC_ALPHA, W3D_ONE);
        small_triangle(c, (float)i, (float)i);
        if (i % 3 == 0)
            flush(c, 1);
        if (i % 7 == 0)
            flush(!c, 1);       /* the other one drew since: BUG-A3D-5 */
        if (i % 5 == 0)
            own_drawing(c);
    }
    target(1, 1, 0);
}

int main(int argc, char **argv)
{
    char path[512];
    FILE **files[4] = {&results, &pictures, &effective, &ring_bytes};
    static const char *const names[4] = {"results", "pictures", "effective", "ring.bin"};
    unsigned long steps;

    if (argc < 4) {
        fprintf(stderr, "ring_test OUT SEED STEPS [late]\n");
        return 2;
    }
    seed = strtoul(argv[2], 0, 0);
    steps = strtoul(argv[3], 0, 0);
    server.late = argc > 4;
    for (int i = 0; i < 4; ++i) {
        snprintf(path, sizeof(path), "%s/%s", argv[1], names[i]);
        if (!(*files[i] = fopen(path, "wb"))) {
            perror(path);
            return 2;
        }
    }
    host_amiga = calloc(1, MEMORY);
#ifdef RENDER
    {
        EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0);
        char why[256] = "no surfaceless display";

        if (display != EGL_NO_DISPLAY && eglInitialize(display, 0, 0))
            renderer = render3d_new(display, why, sizeof(why));
        if (!renderer) {
            fprintf(stderr, "ring_test: no renderer: %s\n", why);
            return 2;
        }
    }
#endif
    block = amiga_alloc(256);
    palette = amiga_alloc(1024);
    image = amiga_alloc(65536 * 2 + 8192);
    scratch = amiga_alloc(1 << 20);
    for (uint32_t i = 0; i < 1024; ++i)
        host_amiga[palette + i] = (uint8_t)any(256);
    for (uint32_t i = 0; i < 65536 * 2 + 8192; ++i)
        host_amiga[image + i] = (uint8_t)any(256);
    for (int b = 0; b < BITMAPS; ++b)
        bitmaps[b] = amiga_alloc(shapes[b].bytes * shapes[b].width * shapes[b].height);
    CALL(w3dn_init, amiga_alloc(W3DN_RING_BYTES + W3DN_REPLY_BYTES), W3DN_RING_BYTES);
    CALL(w3dn_available, 0);
    for (unsigned int c = 0; c < CONTEXTS; ++c) {
        context[c] = amiga_alloc(W3DN_CONTEXT_BYTES);
        CALL(w3dn_context_new, context[c], 0);
        target(c, c, 0);
    }
    for (unsigned int t = 0; t < TEXTURES; ++t) {
        textures[t].structure = amiga_alloc(W3D_TEXTURE_SIZE + 8 + W3DN_TEXTURE_BYTES);
        textures[t].native = textures[t].structure + ((W3D_TEXTURE_SIZE + 7) & ~7u);
        put32(textures[t].structure + W3D_TEXTURE_DRIVER, textures[t].native);
        texture_make(t);
    }
    flush(0, 1);        /* before anything was drawn */
    frames();
    in_turn();
    for (unsigned long i = 0; i < steps;) {
        unsigned int c = any(CONTEXTS);

        for (uint32_t run = 1 + any(30); run && i < steps; --run, ++i)
            step(c);
    }
    for (unsigned int c = 0; c < CONTEXTS; ++c)
        flush(c, 1);
    printf("%lu bytes; ", server.bytes);
    for (int op = R3D_CONTEXT; op < R3D_OPS; ++op) {
        static const char *const short_names[R3D_OPS] = {"", "", "context", "target", "state", "clear", "draw",
                                                         "texture", "params", "free", "flush", "buffers", "read", "write"};

        printf("%s %lu, ", short_names[op], server.count[op]);
    }
    printf("submits %lu, waits %lu\n", server.submits, server.waits);
    for (int i = 0; i < 4; ++i)
        fclose(*files[i]);
    return 0;
}
