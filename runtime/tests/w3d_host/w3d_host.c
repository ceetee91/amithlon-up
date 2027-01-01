/* SPDX-License-Identifier: GPL-2.0-only */
/* The Warp3D chain without the emulator: warp3d_native.c (built for the
 * host) writes commands into a ring in a buffer that stands for Amiga
 * memory, the doorbell is a direct call, and render3d.c draws them with
 * Mesa (surfaceless EGL, llvmpipe or whatever GPU there is). The test
 * calls the native functions as Warp3D.library would, with big-endian
 * structures, and checks the pixels written back into the "bitmaps".
 *
 *   cc -DW3D_HOST -o w3d_host w3d_host.c ../../amiga/warp3d/warp3d_native.c \
 *      ../../userspace/gl/render3d.c -lEGL -lGLESv2 -lm
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../amiga/warp3d/warp3d_native.h"
#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "../../userspace/gl/render3d.h"

#define MEMORY (16u << 20)
uint8_t *host_amiga;

/* the native functions, as the host build has them */
#define DECLARE(name) uint32_t name();
W3DN_FUNCTIONS(DECLARE)

static int failures, checks;

#define CHECK(what, condition) check(what, (condition), __LINE__)
static void check(const char *what, int ok, int line)
{
    checks++;
    if (!ok)
        failures++;
    printf("w3d_host: %s %s (line %d)\n", ok ? "ok  " : "FAIL", what, line);
}

void host_log(const char *format, ...)
{
    va_list list;

    va_start(list, format);
    vprintf(format, list);
    va_end(list);
}

void render3d_log(const char *format, ...)
{
    va_list list;

    va_start(list, format);
    vprintf(format, list);
    va_end(list);
}

/* ---- Amiga memory and the doorbell ------------------------------------------------- */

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

static struct {
    struct render3d *renderer;
    uint32_t address, size, position;
    int serving;
    uint64_t submits;
} server;

int host_set_ring(uint32_t address, uint32_t size)
{
    server.address = address;
    server.size = size;
    server.position = 0;
    render3d_reset(server.renderer);
    return 0;
}

/* The renderer runs at once, as far as submitted. */
int host_submit(uint32_t position)
{
    struct r3d_memory memory = {memory_read, memory_write, 0};

    if (!server.serving)
        return -107;
    server.submits++;
    while (server.position != position) {
        uint32_t offset = server.position & (server.size - 1), chunk = position - server.position;

        if (chunk > server.size - offset)
            chunk = server.size - offset;
        render3d_execute(server.renderer, &memory, host_amiga + server.address + offset, chunk);
        server.position += chunk;
    }
    return 0;
}

/* Everything submitted is done already; a wait for an earlier position
 * must not move the server back. */
int host_wait(uint32_t position)
{
    if (!server.serving)
        return -107;
    return (int32_t)(position - server.position) > 0 ? host_submit(position) : 0;
}

/* ---- building big-endian structures --------------------------------------------- */

static uint32_t heap = 0x100000;

static uint32_t amiga_alloc(uint32_t bytes)
{
    uint32_t at = heap;

    heap += (bytes + 15) & ~15u;
    memset(host_amiga + at, 0, bytes);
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

static double getd(uint32_t at)
{
    const uint8_t *p = host_amiga + at;
    uint64_t v = 0;
    double d;

    for (int i = 0; i < 8; ++i)
        v = v << 8 | p[i];
    memcpy(&d, &v, 8);
    return d;
}

static uint32_t args(int n, ...)
{
    uint32_t block = amiga_alloc(4u * (uint32_t)n);
    va_list list;

    va_start(list, n);
    for (int i = 0; i < n; ++i)
        put32(block + 4u * (uint32_t)i, va_arg(list, uint32_t));
    va_end(list);
    return block;
}

struct v {
    float x, y;
    double z;
    float w, u, v, r, g, b, a;
};

static void put_vertex(uint32_t at, const struct v *v)
{
    putf(at + W3D_VERTEX_X, v->x);
    putf(at + W3D_VERTEX_Y, v->y);
    putd(at + W3D_VERTEX_Z, v->z);
    putf(at + W3D_VERTEX_W, v->w);
    putf(at + W3D_VERTEX_U, v->u);
    putf(at + W3D_VERTEX_V, v->v);
    putf(at + W3D_VERTEX_COLOR, v->r);
    putf(at + W3D_VERTEX_COLOR + 4, v->g);
    putf(at + W3D_VERTEX_COLOR + 8, v->b);
    putf(at + W3D_VERTEX_COLOR + 12, v->a);
}

/* A W3D_Triangle. */
static uint32_t triangle(const struct v *a, const struct v *b, const struct v *c, uint32_t texture)
{
    uint32_t t = amiga_alloc(200);

    put_vertex(t, a);
    put_vertex(t + 64, b);
    put_vertex(t + 128, c);
    put32(t + W3D_TRIANGLE_TEX, texture);
    return t;
}

/* A W3D_Texture, its native part behind it. */
static uint32_t texture_new(uint32_t format, uint32_t width, uint32_t height, uint32_t image, uint32_t palette)
{
    uint32_t t = amiga_alloc(W3D_TEXTURE_SIZE + 2 + W3DN_TEXTURE_BYTES);
    uint32_t native = t + ((W3D_TEXTURE_SIZE + 7) & ~7u);
    uint32_t result;

    put32(t + W3D_TEXTURE_DRIVER, native);
    result = w3dn_texture_new(native, args(7, format, width, height, image, palette, 0u, 0u));
    CHECK("texture made", result == W3D_SUCCESS);
    return t;
}

/* ---- the bitmaps ---------------------------------------------------------------- */

static uint16_t pixel16(uint32_t bitmap, uint32_t bpr, int x, int y)
{
    const uint8_t *p = host_amiga + bitmap + (uint32_t)y * bpr + (uint32_t)x * 2;

    return (uint16_t)(p[0] | p[1] << 8);       /* R5G6B5PC: little-endian */
}

static uint32_t pixel32(uint32_t bitmap, uint32_t bpr, int x, int y)
{
    const uint8_t *p = host_amiga + bitmap + (uint32_t)y * bpr + (uint32_t)x * 4;

    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];   /* bytes in order */
}

static int near565(uint16_t v, int r, int g, int b)
{
    int vr = (v >> 11) << 3, vg = (v >> 5 & 63) << 2, vb = (v & 31) << 3;

    return abs(vr - r) <= 12 && abs(vg - g) <= 12 && abs(vb - b) <= 12;
}

static struct v at(float x, float y, double z, float r, float g, float b, float a)
{
    struct v v = {x, y, z, 1.0f, 0, 0, r, g, b, a};

    return v;
}

static uint32_t amiga_color(float r, float g, float b, float a)
{
    uint32_t p = amiga_alloc(16);

    putf(p, r), putf(p + 4, g), putf(p + 8, b), putf(p + 12, a);
    return p;
}

int main(void)
{
    EGLDisplay display;
    EGLint major, minor;
    char why[256];
    uint32_t ring, context, native, bitmap, bitmap32, bpr = 64 * 2, bpr32 = 32 * 4, result;

    setvbuf(stdout, 0, _IONBF, 0);
    host_amiga = calloc(1, MEMORY);
    display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
        printf("w3d_host: no surfaceless EGL display\n");
        return 2;
    }
    render3d_gl21 = getenv("R3D_GL21") != 0;    /* the renderer's OpenGL 2.1 side */
    CHECK("the renderer's self-test", render3d_check(display, why, sizeof(why)) == 0);
    server.renderer = render3d_new(display, why, sizeof(why));
    if (!server.renderer) {
        printf("w3d_host: no renderer: %s\n", why);
        return 2;
    }

    /* the doorbell, first without a renderer */
    ring = amiga_alloc(W3DN_RING_BYTES + W3DN_REPLY_BYTES);
    CHECK("version", w3dn_version() == W3DN_VERSION);
    CHECK("ring set", w3dn_init(ring, W3DN_RING_BYTES) == 0);
    CHECK("no renderer: not available", w3dn_available() == 0);
    server.serving = 1;
    CHECK("renderer: available", w3dn_available() == 1);

    /* a context on a 64x64 R5G6B5PC bitmap */
    bitmap = amiga_alloc(bpr * 64);
    context = amiga_alloc(64 + W3DN_CONTEXT_BYTES);
    native = context + 64;
    CHECK("context made", w3dn_context_new(native, 0) == 0);
    CHECK("target set", w3dn_set_target(native, args(5, bitmap, bpr, 64u, 64u, W3D_FMT_R5G6B5PC)) == W3D_SUCCESS);
    CHECK("CLUT without colours refused",
          w3dn_set_target(native, args(6, bitmap, bpr, 64u, 64u, W3D_FMT_CLUT, 0u)) == (uint32_t)W3D_UNSUPPORTEDFMT);
    CHECK("target set again", w3dn_set_target(native, args(5, bitmap, bpr, 64u, 64u, W3D_FMT_R5G6B5PC)) == W3D_SUCCESS);

    /* clear to blue */
    w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xff0000ffu, 0u, 0u));
    w3dn_flush(native, 1);
    CHECK("cleared to blue", pixel16(bitmap, bpr, 0, 0) == 0x001f && pixel16(bitmap, bpr, 63, 63) == 0x001f);

    /* a red triangle on the top left half; the rest stays blue */
    {
        struct v a = at(0, 0, 0.5, 1, 0, 0, 1), b = at(64, 0, 0.5, 1, 0, 0, 1), c = at(0, 64, 0.5, 1, 0, 0, 1);

        result = w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        CHECK("triangle drawn", result == W3D_SUCCESS);
        w3dn_flush(native, 1);
        CHECK("triangle is red at the top left", pixel16(bitmap, bpr, 4, 4) == 0xf800);
        CHECK("and blue at the bottom right", pixel16(bitmap, bpr, 60, 60) == 0x001f);
    }

    /* what the program drew into the bitmap itself stays: a magenta pixel,
     * then a small triangle far from it */
    {
        uint8_t *p = host_amiga + bitmap + 2 * bpr + 60 * 2;
        struct v a = at(4, 50, 0.5, 0, 1, 0, 1), b = at(12, 50, 0.5, 0, 1, 0, 1), c = at(4, 58, 0.5, 0, 1, 0, 1);

        p[0] = 0x1f, p[1] = 0xf8;      /* 0xf81f */
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        CHECK("the program's own pixel stays", pixel16(bitmap, bpr, 60, 2) == 0xf81f);
        CHECK("the small triangle is green", pixel16(bitmap, bpr, 5, 51) == 0x07e0);
    }

    /* Gouraud shading from red to blue */
    {
        struct v a = at(0, 0, 0.5, 1, 0, 0, 1), b = at(64, 0, 0.5, 0, 0, 1, 1), c = at(0, 64, 0.5, 1, 0, 0, 1);
        uint16_t middle;

        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        middle = pixel16(bitmap, bpr, 30, 1);
        CHECK("shaded: red and blue mix in the middle", near565(middle, 132, 0, 123));
        w3dn_set_state(native, W3D_GOURAUD, W3D_DISABLE);
        CHECK("Gouraud off", w3dn_get_state(native, W3D_GOURAUD) == W3D_DISABLED);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        middle = pixel16(bitmap, bpr, 30, 1);
        CHECK("flat: one colour", middle == 0xf800 || middle == 0x001f);
        w3dn_current_color(native, amiga_color(0, 1, 0, 1));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        CHECK("flat: W3D_SetCurrentColor's colour, not the vertices'", pixel16(bitmap, bpr, 30, 1) == 0x07e0);
        w3dn_set_state(native, W3D_GOURAUD, W3D_ENABLE);
    }

    /* without the Z test, any Z: StormMESA's clipper leaves garbage in it */
    {
        struct v a = at(0, 0, 3.5e18, 0, 0, 1, 1), b = at(64, 0, 0.0, 0, 0, 1, 1), c = at(0, 64, -5.5e17, 0, 0, 1, 1);
        uint32_t z = w3dn_get_state(native, W3D_ZBUFFER);

        w3dn_set_state(native, W3D_ZBUFFER, W3D_DISABLE);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        CHECK("Z test off: a triangle with garbage in Z is drawn", pixel16(bitmap, bpr, 20, 20) == 0x001f);
        if (z == W3D_ENABLED)
            w3dn_set_state(native, W3D_ZBUFFER, W3D_ENABLE);
    }

    /* linear fog: start and end are W values (1/z), as Warp3D's drivers
     * take them: W 1 to 0.25 is the distance 1 to 4; a white triangle at
     * W 0.5 (distance 2) in black fog keeps two thirds of its colour */
    {
        struct v a = {0, 0, 0.5, 0.5f, 0, 0, 1, 1, 1, 1}, b = {64, 0, 0.5, 0.5f, 0, 0, 1, 1, 1, 1},
                 c = {0, 64, 0.5, 0.5f, 0, 0, 1, 1, 1, 1};
        uint32_t fog = amiga_alloc(W3D_FOG_SIZE);

        putf(fog, 1.0f), putf(fog + 4, 0.25f), putf(fog + 8, 0.0f);
        putf(fog + 12, 0.0f), putf(fog + 16, 0.0f), putf(fog + 20, 0.0f);
        CHECK("fog params", w3dn_fog(native, fog, W3D_FOG_LINEAR) == W3D_SUCCESS);
        w3dn_set_state(native, W3D_FOGGING, W3D_ENABLE);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        CHECK("fog in W: two thirds of white", near565(pixel16(bitmap, bpr, 4, 4), 170, 170, 170));
        /* a negative start is a distance behind the eye (New Age: -0.4): from
         * -2 to 2, the distance 1 keeps a quarter */
        a.w = b.w = c.w = 1.0f;
        putf(fog, -0.5f), putf(fog + 4, 0.5f);
        w3dn_fog(native, fog, W3D_FOG_LINEAR);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native, 1);
        CHECK("fog from a negative start: a quarter of white", near565(pixel16(bitmap, bpr, 4, 4), 64, 64, 64));
        w3dn_set_state(native, W3D_FOGGING, W3D_DISABLE);
    }

    /* the Z buffer: green at 0.3 in front of red at 0.6 drawn after it */
    {
        struct v g1 = at(0, 0, 0.3, 0, 1, 0, 1), g2 = at(128, 0, 0.3, 0, 1, 0, 1), g3 = at(0, 128, 0.3, 0, 1, 0, 1);
        struct v r1 = at(0, 0, 0.6, 1, 0, 0, 1), r2 = at(128, 0, 0.6, 1, 0, 0, 1), r3 = at(0, 128, 0.6, 1, 0, 0, 1);
        uint32_t depths = amiga_alloc(8 * 4), one = amiga_alloc(8);

        putd(one, 1.0);
        w3dn_buffers(native, 1, 1);
        w3dn_clear(native, R3D_CLEAR_DEPTH, args(3, 0u, one, 0u));
        w3dn_set_state(native, W3D_ZBUFFER, W3D_ENABLE);
        w3dn_set_state(native, W3D_ZBUFFERUPDATE, W3D_ENABLE);
        CHECK("Z compare LESS", w3dn_zcompare(native, W3D_Z_LESS) == W3D_SUCCESS);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&g1, &g2, &g3, 0));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&r1, &r2, &r3, 0));
        w3dn_flush(native, 1);
        CHECK("the nearer triangle wins", pixel16(bitmap, bpr, 10, 10) == 0x07e0);
        result = w3dn_span_read(native, args(5, (uint32_t)R3D_SPAN_DEPTH, 10u, 10u, 4u, depths));
        printf("w3d_host: Z at (10, 10): %d %f %f\n", (int)result, getd(depths), getd(depths + 24));
        CHECK("Z values read", result == W3D_SUCCESS && fabs(getd(depths) - 0.3) < 0.001 &&
                                   fabs(getd(depths + 24) - 0.3) < 0.001);
        /* write Z 0.1 at (20, 20) and read it back */
        {
            uint32_t value = amiga_alloc(8);

            putd(value, 0.1);
            result = w3dn_span_write(native, args(7, (uint32_t)R3D_SPAN_DEPTH, 20u, 20u, 1u, 0u, 0u, value));
            w3dn_span_read(native, args(5, (uint32_t)R3D_SPAN_DEPTH, 20u, 20u, 1u, depths));
            CHECK("a Z value written", result == W3D_SUCCESS && fabs(getd(depths) - 0.1) < 0.001);
        }
        /* stencil values */
        {
            uint32_t values = args(3, 5u, 7u, 9u), back = amiga_alloc(12);

            result = w3dn_span_write(native, args(7, (uint32_t)R3D_SPAN_STENCIL, 30u, 30u, 3u, values, 0u, 0u));
            w3dn_span_read(native, args(5, (uint32_t)R3D_SPAN_STENCIL, 30u, 30u, 3u, back));
            CHECK("stencil values written and read", result == W3D_SUCCESS && host_amiga[back + 3] == 5 &&
                                                         host_amiga[back + 7] == 7 && host_amiga[back + 11] == 9);
        }
        w3dn_set_state(native, W3D_ZBUFFER, W3D_DISABLE);
    }

    /* a 2x2 texture, A8R8G8B8, nearest, REPLACE: four quadrants */
    {
        uint32_t image = amiga_alloc(16), texture, tnative;
        static const uint8_t texels[16] = {255, 255, 0, 0,   255, 0, 255, 0,    /* red, green */
                                           255, 0, 0, 255,   255, 255, 255, 0}; /* blue, yellow */
        struct v a = {0, 0, 0.5, 1, 0, 0, 1, 1, 1, 1}, b = {64, 0, 0.5, 1, 2, 0, 1, 1, 1, 1};
        struct v c = {0, 64, 0.5, 1, 0, 2, 1, 1, 1, 1}, d = {64, 64, 0.5, 1, 2, 2, 1, 1, 1, 1};

        /* the image is taken at the first drawing, not at W3D_AllocTexObj:
         * made from zeros, filled afterwards */
        memset(host_amiga + image, 0, 16);
        texture = texture_new(W3D_A8R8G8B8, 2, 2, image, 0);
        memcpy(host_amiga + image, texels, 16);
        tnative = (texture + W3D_TEXTURE_SIZE + 7) & ~7u;
        CHECK("filter", w3dn_texture_filter(tnative, W3D_NEAREST, W3D_NEAREST) == W3D_SUCCESS);
        CHECK("env", w3dn_tex_env(native, tnative, args(2, (uint32_t)W3D_REPLACE, 0u)) == W3D_SUCCESS);
        w3dn_set_state(native, W3D_TEXMAPPING, W3D_ENABLE);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&b, &d, &c, texture));
        w3dn_flush(native, 1);
        CHECK("texel red", pixel16(bitmap, bpr, 10, 10) == 0xf800);
        CHECK("texel green", pixel16(bitmap, bpr, 50, 10) == 0x07e0);
        CHECK("texel blue", pixel16(bitmap, bpr, 10, 50) == 0x001f);
        CHECK("texel yellow", pixel16(bitmap, bpr, 50, 50) == 0xffe0);

        /* MODULATE with a grey vertex colour halves it */
        a.r = a.g = a.b = b.r = b.g = b.b = c.r = c.g = c.b = d.r = d.g = d.b = 0.5f;
        w3dn_tex_env(native, tnative, args(2, (uint32_t)W3D_MODULATE, 0u));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&b, &d, &c, texture));
        w3dn_flush(native, 1);
        CHECK("modulated red", near565(pixel16(bitmap, bpr, 10, 10), 128, 0, 0));

        /* A texture's colour key, with W3D_CHROMATEST never enabled: the mode
         * of W3D_SetChromaTestBounds switches the test on (Wipeout 2097
         * relies on that). The red texel is rejected; what was drawn before
         * (the modulated, darker red) stays. */
        a.r = a.g = a.b = b.r = b.g = b.b = c.r = c.g = c.b = d.r = d.g = d.b = 1.0f;
        w3dn_tex_env(native, tnative, args(2, (uint32_t)W3D_REPLACE, 0u));
        CHECK("chroma bounds",
              w3dn_chroma(tnative, args(3, 0xffff0000u, 0xffff0000u, (uint32_t)W3D_CHROMATEST_EXCLUSIVE)) ==
                  W3D_SUCCESS);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&b, &d, &c, texture));
        w3dn_flush(native, 1);
        CHECK("keyed red not drawn", near565(pixel16(bitmap, bpr, 10, 10), 128, 0, 0));
        CHECK("unkeyed green drawn", pixel16(bitmap, bpr, 50, 10) == 0x07e0);
        /* disabled by the program: every texel is drawn */
        w3dn_set_state(native, W3D_CHROMATEST, W3D_DISABLE);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_flush(native, 1);
        CHECK("chroma test disabled: red drawn", pixel16(bitmap, bpr, 10, 10) == 0xf800);
        w3dn_chroma(tnative, args(3, 0u, 0u, (uint32_t)W3D_CHROMATEST_NONE));

        /* a chunky (palette) texture of 1x1 */
        {
            uint32_t chunky = amiga_alloc(4), palette = amiga_alloc(1024), t2, n2;

            host_amiga[chunky] = 3;
            put32(palette + 12, 0xff00ffffu);       /* index 3: cyan */
            t2 = texture_new(W3D_CHUNKY, 1, 1, chunky, palette);
            n2 = (t2 + W3D_TEXTURE_SIZE + 7) & ~7u;
            w3dn_tex_env(native, n2, args(2, (uint32_t)W3D_REPLACE, 0u));
            w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, t2));
            w3dn_flush(native, 1);
            CHECK("palette texture: cyan", pixel16(bitmap, bpr, 10, 10) == 0x07ff);
            w3dn_texture_free(n2);
        }
        w3dn_set_state(native, W3D_TEXMAPPING, W3D_DISABLE);
        w3dn_texture_free(tnative);
    }

    /* When a texture's image is read. A whole image: at the drawing that
     * uses it, so the program may change it (or free it) straight after.
     * W3D_UpdateTexSubImage: before it returns, its pointer "is only
     * temporary". W3D_UpdateTexImage: at the next drawing. */
    {
        uint32_t image = amiga_alloc(16), scratch = amiga_alloc(4), image2 = amiga_alloc(16), texture, tnative;
        struct v a = {0, 0, 0.5, 1, 0, 0, 1, 1, 1, 1}, b = {64, 0, 0.5, 1, 2, 0, 1, 1, 1, 1};
        struct v c = {0, 64, 0.5, 1, 0, 2, 1, 1, 1, 1}, d = {64, 64, 0.5, 1, 2, 2, 1, 1, 1, 1};

        for (int i = 0; i < 4; ++i)
            put32(image + 4 * (uint32_t)i, 0xffff0000u);            /* red */
        texture = texture_new(W3D_A8R8G8B8, 2, 2, image, 0);
        tnative = (texture + W3D_TEXTURE_SIZE + 7) & ~7u;
        w3dn_texture_filter(tnative, W3D_NEAREST, W3D_NEAREST);
        w3dn_tex_env(native, tnative, args(2, (uint32_t)W3D_REPLACE, 0u));
        w3dn_set_state(native, W3D_TEXMAPPING, W3D_ENABLE);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&b, &d, &c, texture));
        for (int i = 0; i < 4; ++i)
            put32(image + 4 * (uint32_t)i, 0xff00ff00u);            /* green, after the drawing */
        w3dn_flush(native, 1);
        CHECK("an image changed after the drawing: drawn as it was (red)", pixel16(bitmap, bpr, 10, 10) == 0xf800);

        /* two parts through one buffer, which then holds something else */
        put32(scratch, 0xff0000ffu);                                /* blue */
        CHECK("part 1", w3dn_texture_image(tnative, args(5, scratch, 0u, 0u, args(4, 0u, 0u, 1u, 1u), 0u)) == W3D_SUCCESS);
        put32(scratch, 0xffffff00u);                                /* yellow */
        CHECK("part 2", w3dn_texture_image(tnative, args(5, scratch, 0u, 0u, args(4, 1u, 0u, 1u, 1u), 0u)) == W3D_SUCCESS);
        put32(scratch, 0);
        /* and a part of the texture's own image, changed in place */
        put32(image + 8, 0xffffffffu);
        CHECK("part 3", w3dn_texture_image(tnative, args(5, 0u, 0u, 0u, args(4, 0u, 1u, 1u, 1u), 0u)) == W3D_SUCCESS);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&b, &d, &c, texture));
        w3dn_flush(native, 1);
        CHECK("a part from a buffer used again: blue", pixel16(bitmap, bpr, 10, 10) == 0x001f);
        CHECK("the second part from the same buffer: yellow", pixel16(bitmap, bpr, 50, 10) == 0xffe0);
        CHECK("a part without an image: the texture's own, white", pixel16(bitmap, bpr, 10, 50) == 0xffff);
        CHECK("the rest as it was: red", pixel16(bitmap, bpr, 50, 50) == 0xf800);

        /* a new image, filled after W3D_UpdateTexImage and before the drawing */
        memset(host_amiga + image2, 0, 16);
        CHECK("new image", w3dn_texture_image(tnative, args(5, image2, 0u, 0u, 0u, 0u)) == W3D_SUCCESS);
        for (int i = 0; i < 4; ++i)
            put32(image2 + 4 * (uint32_t)i, 0xff00ffffu);           /* cyan */
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        memset(host_amiga + image2, 0, 16);
        w3dn_flush(native, 1);
        CHECK("W3D_UpdateTexImage: the image as it is at the next drawing (cyan)", pixel16(bitmap, bpr, 10, 10) == 0x07ff);
        w3dn_texture_free(tnative);
    }

    /* W3D_ATO_MIPMAP names the levels to make, W3D_ATO_MIPMAPPTRS lists the
     * others: a 4x4 red texture, level 1 made (red), level 2 given (green) */
    {
        uint32_t image = amiga_alloc(64), level2 = amiga_alloc(4), list = amiga_alloc(8);
        uint32_t texture = amiga_alloc(W3D_TEXTURE_SIZE + 2 + W3DN_TEXTURE_BYTES);
        uint32_t tnative = texture + ((W3D_TEXTURE_SIZE + 7) & ~7u);
        struct v a = {0, 0, 0.5, 1, 0, 0, 1, 1, 1, 1}, b = {64, 0, 0.5, 1, 128, 0, 1, 1, 1, 1};
        struct v c = {0, 64, 0.5, 1, 0, 128, 1, 1, 1, 1};

        for (int i = 0; i < 16; ++i)
            put32(image + 4 * (uint32_t)i, 0xffff0000u);
        put32(level2, 0xff00ff00u);
        put32(list, level2), put32(list + 4, 0);
        put32(texture + W3D_TEXTURE_DRIVER, tnative);
        CHECK("texture with a mipmap mask",
              w3dn_texture_new(tnative, args(7, (uint32_t)W3D_A8R8G8B8, 4u, 4u, image, 0u, 1u, list)) == W3D_SUCCESS);
        w3dn_texture_filter(tnative, W3D_NEAREST_MIP_NEAREST, W3D_NEAREST);
        w3dn_tex_env(native, tnative, args(2, (uint32_t)W3D_REPLACE, 0u));
        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xff000000u, 0u, 0u));
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));    /* 2 texels a pixel: level 1 */
        w3dn_flush(native, 1);
        CHECK("mipmap mask: level 1 made from the image (red)", pixel16(bitmap, bpr, 10, 10) == 0xf800);
        b.u = c.v = 1024;                                                   /* 16 texels a pixel: level 2 */
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_flush(native, 1);
        CHECK("mipmap mask: level 2 is the list's first image (green)", pixel16(bitmap, bpr, 10, 10) == 0x07e0);
        w3dn_set_state(native, W3D_TEXMAPPING, W3D_DISABLE);
        w3dn_texture_free(tnative);
    }

    /* blending: half-transparent red over blue */
    {
        struct v a = at(0, 0, 0.5, 0, 0, 1, 1), b = at(128, 0, 0.5, 0, 0, 1, 1), c = at(0, 128, 0.5, 0, 0, 1, 1);
        struct v ra = at(0, 0, 0.5, 1, 0, 0, 0.5f), rb = at(128, 0, 0.5, 1, 0, 0, 0.5f), rc = at(0, 128, 0.5, 1, 0, 0, 0.5f);

        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_set_state(native, W3D_BLENDING, W3D_ENABLE);
        CHECK("blend mode", w3dn_blend_mode(native, W3D_SRC_ALPHA, W3D_ONE_MINUS_SRC_ALPHA) == W3D_SUCCESS);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&ra, &rb, &rc, 0));
        w3dn_flush(native, 1);
        CHECK("blended: purple", near565(pixel16(bitmap, bpr, 10, 10), 128, 0, 128));
        w3dn_set_state(native, W3D_BLENDING, W3D_DISABLE);
    }

    /* ReBirth's sprites: an R8G8B8 texture added (ONE, ONE) onto black,
     * perspective with w = z = 0.0449, vertex colour white with alpha 0,
     * W3D_CHROMATEST on with the texture's mode NONE */
    {
        uint32_t image = amiga_alloc(4 * 4 * 3), texture;
        struct v a = {0, 0, 0.0449, 0.0449f, 0, 0, 1, 1, 1, 0}, b = {64, 0, 0.0449, 0.0449f, 4, 0, 1, 1, 1, 0};
        struct v c = {0, 64, 0.0449, 0.0449f, 0, 4, 1, 1, 1, 0};

        for (int i = 0; i < 16; ++i)
            host_amiga[image + 3 * i] = 99, host_amiga[image + 3 * i + 1] = 20, host_amiga[image + 3 * i + 2] = 10;
        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xff000000u, 0u, 0u));
        texture = texture_new(W3D_R8G8B8, 4, 4, image, 0);
        w3dn_texture_filter((texture + W3D_TEXTURE_SIZE + 7) & ~7u, W3D_LINEAR_MIP_LINEAR, W3D_LINEAR);
        w3dn_set_state(native, W3D_TEXMAPPING, W3D_ENABLE);
        w3dn_set_state(native, W3D_CHROMATEST, W3D_ENABLE);
        w3dn_set_state(native, W3D_BLENDING, W3D_ENABLE);
        w3dn_blend_mode(native, W3D_ONE, W3D_ONE);
        w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, texture));
        w3dn_flush(native, 1);
        CHECK("ReBirth's sprite: the texture added onto black", near565(pixel16(bitmap, bpr, 8, 8), 99, 20, 10));
        w3dn_set_state(native, W3D_BLENDING, W3D_DISABLE);
        w3dn_set_state(native, W3D_CHROMATEST, W3D_DISABLE);
        w3dn_set_state(native, W3D_TEXMAPPING, W3D_DISABLE);
    }

    /* a fan of 3001 vertices (more than one command): a disc around (32, 32) */
    {
        uint32_t n = 3001, vertices = amiga_alloc(W3D_VERTEX_SIZE * n), fan = amiga_alloc(16);

        for (uint32_t i = 0; i < n; ++i) {
            float angle = (float)(i - 1) / (float)(n - 2) * 6.2831853f;
            struct v v = at(i ? 32 + 30 * cosf(angle) : 32, i ? 32 + 30 * sinf(angle) : 32, 0.5, 1, 1, 0, 1);

            put_vertex(vertices + W3D_VERTEX_SIZE * i, &v);
        }
        put32(fan + W3D_TRIANGLES_COUNT, n);
        put32(fan + W3D_TRIANGLES_V, vertices);
        CHECK("a long fan drawn", w3dn_draw(native, W3DN_TRIFAN, fan) == W3D_SUCCESS);
        w3dn_flush(native, 1);
        CHECK("the disc is yellow all round", pixel16(bitmap, bpr, 32, 32) == 0xffe0 &&
                                                  pixel16(bitmap, bpr, 32 + 25, 32) == 0xffe0 &&
                                                  pixel16(bitmap, bpr, 32 - 25, 32) == 0xffe0 &&
                                                  pixel16(bitmap, bpr, 32, 32 + 25) == 0xffe0 &&
                                                  pixel16(bitmap, bpr, 32, 32 - 25) == 0xffe0);
    }

    /* V4: vertex arrays, elements, culling */
    {
        uint32_t pos = amiga_alloc(4 * 12), dpos = amiga_alloc(3 * 24), col = amiga_alloc(16), fcol = amiga_alloc(36);
        uint32_t block = amiga_alloc(W3DN_ARRAY_BYTES), words = amiga_alloc(8), longs = amiga_alloc(12);
        static const float quad[4][2] = {{0, 0}, {64, 0}, {0, 64}, {64, 64}};

        for (uint32_t i = 0; i < 4; ++i) {
            putf(pos + 12 * i, quad[i][0]);
            putf(pos + 12 * i + 4, quad[i][1]);
            putf(pos + 12 * i + 8, 0.5f);
            host_amiga[col + 4 * i] = 0, host_amiga[col + 4 * i + 1] = 255;     /* RGBA bytes: green */
            host_amiga[col + 4 * i + 2] = 0, host_amiga[col + 4 * i + 3] = 255;
        }
        memset(host_amiga + block, 0, W3DN_ARRAY_BYTES);
        put32(block + W3DN_ARRAY_PRIMITIVE, W3D_PRIMITIVE_TRISTRIP);
        put32(block + W3DN_ARRAY_COUNT, 4);
        put32(block + W3DN_ARRAY_INDEX_TYPE, 0xffffffffu);
        put32(block + W3DN_ARRAY_VERTICES, pos);
        put32(block + W3DN_ARRAY_VSTRIDE, 12);
        put32(block + W3DN_ARRAY_VMODE, W3D_VERTEX_F_F_F);
        put32(block + W3DN_ARRAY_COLORS, col);
        put32(block + W3DN_ARRAY_CSTRIDE, 4);
        put32(block + W3DN_ARRAY_CFORMAT, W3D_COLOR_UBYTE);
        put32(block + W3DN_ARRAY_CMODE, W3D_CMODE_RGBA);
        CHECK("V4: an array drawn", w3dn_draw_array(native, block) == W3D_SUCCESS);
        w3dn_flush(native, 1);
        CHECK("V4: a strip of byte colours, all green", pixel16(bitmap, bpr, 10, 10) == 0x07e0 &&
                                                            pixel16(bitmap, bpr, 54, 54) == 0x07e0);

        /* elements (words) of doubles, float BGR colours: the top left half red */
        for (uint32_t i = 0; i < 3; ++i) {
            putd(dpos + 24 * i, quad[i][0]);
            putd(dpos + 24 * i + 8, quad[i][1]);
            putd(dpos + 24 * i + 16, 0.5);
            putf(fcol + 12 * i, 0.0f), putf(fcol + 12 * i + 4, 0.0f), putf(fcol + 12 * i + 8, 1.0f);
        }
        host_amiga[words] = 0, host_amiga[words + 1] = 2;       /* 2, 1, 0 */
        host_amiga[words + 2] = 0, host_amiga[words + 3] = 1;
        host_amiga[words + 4] = 0, host_amiga[words + 5] = 0;
        put32(block + W3DN_ARRAY_PRIMITIVE, W3D_PRIMITIVE_TRIANGLES);
        put32(block + W3DN_ARRAY_COUNT, 3);
        put32(block + W3DN_ARRAY_INDEX_TYPE, W3D_INDEX_UWORD);
        put32(block + W3DN_ARRAY_INDICES, words);
        put32(block + W3DN_ARRAY_VERTICES, dpos);
        put32(block + W3DN_ARRAY_VSTRIDE, 24);
        put32(block + W3DN_ARRAY_VMODE, W3D_VERTEX_D_D_D);
        put32(block + W3DN_ARRAY_COLORS, fcol);
        put32(block + W3DN_ARRAY_CSTRIDE, 12);
        put32(block + W3DN_ARRAY_CFORMAT, W3D_COLOR_FLOAT);
        put32(block + W3DN_ARRAY_CMODE, W3D_CMODE_BGR);
        CHECK("V4: elements drawn", w3dn_draw_array(native, block) == W3D_SUCCESS);
        w3dn_flush(native, 1);
        CHECK("V4: elements of doubles, BGR floats: red", pixel16(bitmap, bpr, 10, 10) == 0xf800);
        CHECK("V4: the other half still green", pixel16(bitmap, bpr, 54, 54) == 0x07e0);

        /* no colours: the current one; longword elements 0, 1, 2 are clockwise on
         * the screen, culled while the front faces are counter-clockwise */
        put32(longs, 0), put32(longs + 4, 1), put32(longs + 8, 2);
        put32(block + W3DN_ARRAY_INDEX_TYPE, W3D_INDEX_ULONG);
        put32(block + W3DN_ARRAY_INDICES, longs);
        put32(block + W3DN_ARRAY_COLORS, 0);
        putf(block + W3DN_ARRAY_COLOR, 1.0f), putf(block + W3DN_ARRAY_COLOR + 4, 1.0f);
        putf(block + W3DN_ARRAY_COLOR + 8, 0.0f), putf(block + W3DN_ARRAY_COLOR + 12, 1.0f);
        CHECK("V4: culling on", w3dn_set_state(native, W3D_CULLFACE, W3D_ENABLE) == W3D_SUCCESS);
        /* Warp3D's default front face is clockwise: the triangle is drawn */
        w3dn_draw_array(native, block);
        w3dn_flush(native, 1);
        CHECK("V4: front faces clockwise by default", pixel16(bitmap, bpr, 10, 10) == 0xffe0);
        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xffff0000u, 0u, 0u));
        CHECK("V4: front faces counter-clockwise", w3dn_front_face(native, W3D_CCW) == W3D_SUCCESS);
        w3dn_draw_array(native, block);
        w3dn_flush(native, 1);
        CHECK("V4: a clockwise triangle culled (front: counter-clockwise)", pixel16(bitmap, bpr, 10, 10) == 0xf800);
        CHECK("V4: front faces clockwise", w3dn_front_face(native, W3D_CW) == W3D_SUCCESS);
        w3dn_draw_array(native, block);
        w3dn_flush(native, 1);
        CHECK("V4: now drawn, in the current colour (yellow)", pixel16(bitmap, bpr, 10, 10) == 0xffe0);
        w3dn_set_state(native, W3D_CULLFACE, W3D_DISABLE);
        /* flat shading: the current colour (now green), not the colour array (red) */
        put32(block + W3DN_ARRAY_COLORS, fcol);
        putf(block + W3DN_ARRAY_COLOR, 0.0f);
        w3dn_set_state(native, W3D_GOURAUD, W3D_DISABLE);
        w3dn_draw_array(native, block);
        w3dn_flush(native, 1);
        CHECK("V4: flat shading takes the current colour, not the array", pixel16(bitmap, bpr, 10, 10) == 0x07e0);
        w3dn_set_state(native, W3D_GOURAUD, W3D_ENABLE);
        CHECK("V4: a bad primitive refused", (put32(block + W3DN_ARRAY_PRIMITIVE, 7),
                                              w3dn_draw_array(native, block)) == (uint32_t)W3D_ILLEGALINPUT);
    }

    {
        uint32_t scissor = args(4, 8u, 8u, 8u, 8u);

        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xff000000u, 0u, 0u));
        w3dn_scissor(native, scissor);     /* W3D_SCISSOR is not enabled: it clips all the same */
        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xffffffffu, 0u, 0u));
        w3dn_flush(native, 1);
        CHECK("scissored clear: inside white", pixel16(bitmap, bpr, 10, 10) == 0xffff);
        CHECK("scissored clear: outside black", pixel16(bitmap, bpr, 20, 20) == 0 && pixel16(bitmap, bpr, 7, 7) == 0);
        {
            struct v a = at(0, 0, 0.5, 1, 0, 0, 1), b = at(64, 0, 0.5, 1, 0, 0, 1), c = at(0, 64, 0.5, 1, 0, 0, 1);

            w3dn_set_state(native, W3D_SCISSOR, W3D_DISABLE);
            w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
            w3dn_flush(native, 1);
            CHECK("clipped triangle: inside red", pixel16(bitmap, bpr, 10, 10) == 0xf800);
            CHECK("clipped triangle: outside black", pixel16(bitmap, bpr, 20, 20) == 0 && pixel16(bitmap, bpr, 7, 7) == 0);
            w3dn_scissor(native, 0);
            w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
            w3dn_flush(native, 1);
            CHECK("no scissor: red outside too", pixel16(bitmap, bpr, 20, 20) == 0xf800);
            /* texturing without a texture: refused, nothing drawn */
            w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xff000000u, 0u, 0u));
            w3dn_set_state(native, W3D_TEXMAPPING, W3D_ENABLE);
            CHECK("no texture: W3D_NOTEXTURE", w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0)) ==
                                                   (uint32_t)W3D_NOTEXTURE);
            w3dn_set_state(native, W3D_TEXMAPPING, W3D_DISABLE);
            w3dn_flush(native, 1);
            CHECK("no texture: nothing drawn", pixel16(bitmap, bpr, 10, 10) == 0);
        }
    }

    /* a new context writes Z once W3D_ZBUFFER is enabled; clearing Z
     * without a value is 0 */
    {
        uint32_t context2 = amiga_alloc(64 + W3DN_CONTEXT_BYTES), native2 = context2 + 64, z = amiga_alloc(8);
        struct v a = at(0, 0, 0.5, 1, 0, 0, 1), b = at(64, 0, 0.5, 1, 0, 0, 1), c = at(0, 64, 0.5, 1, 0, 0, 1);
        uint32_t one = amiga_alloc(8);

        putd(one, 1.0);
        w3dn_context_new(native2, 0);
        w3dn_set_target(native2, args(5, amiga_alloc(64 * 4 * 64), 64u * 4, 64u, 64u, W3D_FMT_A8R8G8B8));
        w3dn_buffers(native2, 1, 0);
        w3dn_clear(native2, R3D_CLEAR_DEPTH, args(3, 0u, one, 0u));
        w3dn_set_state(native2, W3D_ZBUFFER, W3D_ENABLE);
        w3dn_draw(native2, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_span_read(native2, args(5, (uint32_t)R3D_SPAN_DEPTH, 10u, 10u, 1u, z));
        CHECK("Z written by default", fabs(getd(z) - 0.5) < 0.001);
        w3dn_clear(native2, R3D_CLEAR_DEPTH, args(3, 0u, 0u, 0u));
        w3dn_span_read(native2, args(5, (uint32_t)R3D_SPAN_DEPTH, 10u, 10u, 1u, z));
        CHECK("Z cleared to 0 without a value", getd(z) == 0.0);
        w3dn_context_free(native2);
    }

    /* a second context on a 32-bit (B8G8R8A8) bitmap: the byte order */
    {
        uint32_t context2 = amiga_alloc(64 + W3DN_CONTEXT_BYTES), native2 = context2 + 64;

        bitmap32 = amiga_alloc(bpr32 * 32);
        w3dn_context_new(native2, 0);
        w3dn_set_target(native2, args(5, bitmap32, bpr32, 32u, 32u, W3D_FMT_B8G8R8A8));
        w3dn_clear(native2, R3D_CLEAR_COLOR, args(3, 0xff102030u, 0u, 0u));
        w3dn_flush(native2, 1);
        CHECK("32-bit clear: bytes B G R A", pixel32(bitmap32, bpr32, 5, 5) == 0x302010ffu);
        /* and back to the first, which kept its picture */
        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xff00ff00u, 0u, 0u));
        w3dn_flush(native, 1);
        CHECK("first context again: green", pixel16(bitmap, bpr, 5, 5) == 0x07e0);
        CHECK("second untouched", pixel32(bitmap32, bpr32, 5, 5) == 0x302010ffu);
        /* the first draws, the second draws, then the first is flushed: its
         * picture is written though it is not the context of the last command */
        w3dn_clear(native, R3D_CLEAR_COLOR, args(3, 0xffff0000u, 0u, 0u));
        w3dn_clear(native2, R3D_CLEAR_COLOR, args(3, 0xff405060u, 0u, 0u));
        w3dn_flush(native, 1);
        CHECK("flush of a context that another drew after: red", pixel16(bitmap, bpr, 5, 5) == 0xf800);
        w3dn_flush(native2, 1);
        CHECK("and the other's flush", pixel32(bitmap32, bpr32, 5, 5) == 0x605040ffu);
        w3dn_context_free(native2);
    }

    /* many single triangles are drawn together */
    {
        struct render3d_stats stats;

        render3d_take_stats(server.renderer, &stats);
        for (int i = 0; i < 500; ++i) {
            struct v a = at((float)(i % 60), 0, 0.5, 1, 1, 1, 1), b = at((float)(i % 60) + 4, 0, 0.5, 1, 1, 1, 1);
            struct v c = at((float)(i % 60), 4, 0.5, 1, 1, 1, 1);

            w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        }
        w3dn_flush(native, 1);
        render3d_take_stats(server.renderer, &stats);
        CHECK("500 triangles in few draws", stats.vertices == 1500 && stats.draws < 10);
        printf("w3d_host: 500 triangles: %lu draws, %lu submits so far\n", (unsigned long)stats.draws,
               (unsigned long)server.submits);
    }

    /* the ring wraps: much more than its size goes through */
    {
        uint32_t before = heap;

        for (int round = 0; round < 40; ++round) {
            for (int i = 0; i < 400; ++i) {
                struct v a = at(0, 0, 0.5, 0, 0, 1, 1), b = at(8, 0, 0.5, 0, 0, 1, 1), c = at(0, 8, 0.5, 0, 0, 1, 1);

                w3dn_draw(native, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
            }
            heap = before;      /* reuse the scratch structures */
        }
        w3dn_flush(native, 1);
        CHECK("after wrapping the ring still drawing", pixel16(bitmap, bpr, 1, 1) == 0x001f);
    }

    /* two buffers in one bitmap, as W3D_SetDrawRegion with a Y offset makes
     * them (targets of different heights): the Z values stay when the
     * target changes, to a smaller one and to a larger one */
    {
        uint32_t context2 = amiga_alloc(64 + W3DN_CONTEXT_BYTES), native2 = context2 + 64;
        uint32_t both = amiga_alloc(64 * 2 * 100);
        struct v a = at(0, 0, 0.5, 1, 0, 0, 1), b = at(64, 0, 0.5, 1, 0, 0, 1), c = at(0, 40, 0.5, 1, 0, 0, 1);
        struct v d = at(0, 0, 0.3f, 0, 1, 0, 1), e = at(64, 0, 0.3f, 0, 1, 0, 1), f = at(0, 40, 0.3f, 0, 1, 0, 1);

        CHECK("two buffers: context", w3dn_context_new(native2, 0) == 0);
        /* the second, smaller one first */
        w3dn_set_target(native2, args(6, both + 60 * 128, 128u, 64u, 40u, W3D_FMT_R5G6B5PC, 0u));
        CHECK("two buffers: Z buffer", w3dn_buffers(native2, 1, 0) == W3D_SUCCESS);
        w3dn_set_state(native2, W3D_ZBUFFER, W3D_ENABLE);
        w3dn_set_state(native2, W3D_ZBUFFERUPDATE, W3D_ENABLE);
        w3dn_zcompare(native2, W3D_Z_GEQUAL);
        w3dn_clear(native2, R3D_CLEAR_COLOR | R3D_CLEAR_DEPTH, args(3, 0xff0000ffu, 0u, 0u));
        w3dn_draw(native2, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_set_target(native2, args(6, both, 128u, 64u, 100u, W3D_FMT_R5G6B5PC, 0u));
        w3dn_draw(native2, W3DN_TRIANGLE, triangle(&d, &e, &f, 0));     /* behind: hidden by the kept Z */
        w3dn_flush(native2, 1);
        CHECK("two buffers: drawn in the second", pixel16(both + 60 * 128, 128, 4, 4) == 0xf800);
        CHECK("two buffers: Z kept in a larger target", pixel16(both, 128, 4, 4) == 0);
        a.z = b.z = c.z = 0.7f;
        w3dn_draw(native2, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native2, 1);
        CHECK("two buffers: nearer is drawn", pixel16(both, 128, 4, 4) == 0xf800);
        w3dn_set_target(native2, args(6, both + 60 * 128, 128u, 64u, 40u, W3D_FMT_R5G6B5PC, 0u));
        d.z = e.z = f.z = 0.6f;
        w3dn_draw(native2, W3DN_TRIANGLE, triangle(&d, &e, &f, 0));
        w3dn_flush(native2, 1);
        CHECK("two buffers: Z kept in a smaller target", pixel16(both + 60 * 128, 128, 4, 4) == 0xf800);
        d.z = e.z = f.z = 0.8f;
        w3dn_draw(native2, W3DN_TRIANGLE, triangle(&d, &e, &f, 0));
        w3dn_flush(native2, 1);
        CHECK("two buffers: and nearer drawn there", pixel16(both + 60 * 128, 128, 4, 4) == 0x07e0);
        CHECK("two buffers: the first untouched", pixel16(both, 128, 4, 4) == 0xf800);
        w3dn_context_free(native2);
    }

    /* an 8-bit (CLUT) bitmap of its own context: the nearest of the
     * screen's colours, and what the program drew stays */
    {
        uint32_t context8 = amiga_alloc(64 + W3DN_CONTEXT_BYTES), native8 = context8 + 64;
        uint32_t bitmap8 = amiga_alloc(64 * 64), palette = amiga_alloc(1024);
        struct v a = at(0, 0, 0.5, 1, 0, 0, 1), b = at(64, 0, 0.5, 1, 0, 0, 1), c = at(0, 64, 0.5, 1, 0, 0, 1);

        for (uint32_t i = 0; i < 256; ++i)
            put32(palette + 4 * i, 0x808080);           /* grey, but for: */
        put32(palette + 4 * 3, 0x0000f0);               /* 3: blue */
        put32(palette + 4 * 7, 0xe01010);               /* 7: red */
        put32(palette + 4 * 9, 0x10e010);               /* 9: green */
        CHECK("CLUT context made", w3dn_context_new(native8, 0) == 0);
        CHECK("CLUT target set",
              w3dn_set_target(native8, args(6, bitmap8, 64u, 64u, 64u, W3D_FMT_CLUT, palette)) == W3D_SUCCESS);
        w3dn_clear(native8, R3D_CLEAR_COLOR, args(3, 0xff0000ffu, 0u, 0u));
        w3dn_flush(native8, 1);
        CHECK("CLUT: cleared to the blue pen", host_amiga[bitmap8] == 3 && host_amiga[bitmap8 + 64 * 64 - 1] == 3);
        host_amiga[bitmap8 + 62 * 64 + 50] = 9;          /* the program's own green pixel */
        w3dn_draw(native8, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native8, 1);
        CHECK("CLUT: the red triangle has the red pen", host_amiga[bitmap8 + 4 * 64 + 4] == 7);
        CHECK("CLUT: blue stays at the bottom right", host_amiga[bitmap8 + 60 * 64 + 60] == 3);
        CHECK("CLUT: the program's pixel stays green", host_amiga[bitmap8 + 62 * 64 + 50] == 9);
        put32(palette + 4 * 7, 0x808080);               /* the program changes its colours: */
        put32(palette + 4 * 8, 0xff0000);
        w3dn_draw(native8, W3DN_TRIANGLE, triangle(&a, &b, &c, 0));
        w3dn_flush(native8, 1);
        CHECK("CLUT: new colours are seen", host_amiga[bitmap8 + 4 * 64 + 4] == 8);
        w3dn_context_free(native8);
    }

    w3dn_context_free(native);
    server.serving = 0;
    CHECK("renderer gone: drawing refused", w3dn_available() == 0);
    printf("w3d_host: %d of %d checks failed\n", failures, checks);
    return failures != 0;
}
