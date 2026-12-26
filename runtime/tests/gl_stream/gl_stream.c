/* SPDX-License-Identifier: GPL-2.0-only */
/* The GL chain without the emulator: the GL client (amiga/gl, built for
 * the host) writes R3D_GL_* commands into Warp3D's ring in a buffer that
 * stands for Amiga memory; render3d.c hands them to glstream.c, which draws
 * with Mesa (surfaceless EGL, a desktop OpenGL compatibility context). The
 * test calls agl.library's entries as its 68k stubs would, with the
 * registers in a frame, and checks the picture written into a big-endian
 * "bitmap" and the answers written into Amiga memory.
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
#include "../../amiga/gl/gl_client.h"
#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "../../userspace/gl/render3d.h"

#define MEMORY (32u << 20)
uint8_t *host_amiga;

uint32_t w3dn_init(uint32_t block, uint32_t size);
uint32_t gln_control(uint32_t op, uint32_t args);
uint32_t gln_agl(uint32_t number, uint32_t frame);

static int failures, checks;

#define CHECK(what, condition) check(what, (condition), __LINE__)
static void check(const char *what, int ok, int line)
{
    checks++;
    if (!ok)
        failures++;
    printf("gl_stream: %s %s (line %d)\n", ok ? "ok  " : "FAIL", what, line);
}

void host_log(const char *format, ...)
{
    va_list list;

    va_start(list, format);
    vprintf(format, list);
    va_end(list);
}

void write_log(const char *format, ...)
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

/* ---- Amiga memory and the doorbell ---- */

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
} server;

int host_set_ring(uint32_t address, uint32_t size)
{
    server.address = address;
    server.size = size;
    server.position = 0;
    render3d_reset(server.renderer);
    return 0;
}

int host_submit(uint32_t position)
{
    struct r3d_memory memory = {memory_read, memory_write, 0};

    while (server.position != position) {
        uint32_t offset = server.position & (server.size - 1), chunk = position - server.position;

        if (chunk > server.size - offset)
            chunk = server.size - offset;
        render3d_execute(server.renderer, &memory, host_amiga + server.address + offset, chunk);
        server.position += chunk;
    }
    return 0;
}

int host_wait(uint32_t position)
{
    return (int32_t)(position - server.position) > 0 ? host_submit(position) : 0;
}

/* ---- big-endian memory ---- */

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

static void put16(uint32_t at, uint16_t v)
{
    host_amiga[at] = (uint8_t)(v >> 8), host_amiga[at + 1] = (uint8_t)v;
}

static uint32_t get32(uint32_t at)
{
    const uint8_t *p = host_amiga + at;

    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void putf(uint32_t at, float f)
{
    put32(at, f32_bits(f));
}

static void putd(uint32_t at, double d)
{
    uint64_t v = f64_bits(d);

    put32(at, (uint32_t)(v >> 32));
    put32(at + 4, (uint32_t)v);
}

/* ---- agl.library's entries, by name, from agl.lvo ---- */

#define ENTRIES 600
static char names[ENTRIES][48];
static char regs[ENTRIES][64];
static int entries;

static void read_lvo(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[256];

    if (!f) {
        perror(path);
        exit(2);
    }
    while (fgets(line, sizeof(line), f)) {
        int lvo;

        if (line[0] < '0' || line[0] > '9')
            continue;
        if (sscanf(line, "%d %47s %63s", &lvo, names[entries], regs[entries]) == 3)
            entries++;
    }
    fclose(f);
}

static int number_of(const char *name)
{
    for (int i = 0; i < entries; ++i)
        if (!strcmp(names[i], name))
            return i;
    fprintf(stderr, "gl_stream: %s is not in agl.lvo\n", name);
    exit(2);
}

static uint32_t frame;

/* An entry with its arguments in the registers agl.lvo names: integers and
 * addresses for d/a registers, doubles for fp registers (in order). */
static uint32_t agl(const char *name, ...)
{
    int n = number_of(name);
    char list[64], *r, *save = 0;
    va_list args;

    memset(host_amiga + frame, 0, 48 + 60);
    strcpy(list, regs[n]);
    va_start(args, name);
    for (r = strtok_r(list, "/", &save); r && strcmp(r, "-"); r = strtok_r(0, "/", &save)) {
        if (r[0] == 'f')
            putd(frame + 8 * (uint32_t)(r[2] - '0'), va_arg(args, double));
        else
            put32(frame + 48 + 4 * (uint32_t)((r[0] == 'a' ? 8 : 0) + r[1] - '0'), va_arg(args, uint32_t));
    }
    va_end(args);
    return gln_agl((uint32_t)n, frame);
}

/* gln_control with longword arguments */
static uint32_t control(uint32_t op, int n, ...)
{
    uint32_t block = amiga_alloc(64);
    va_list args;

    va_start(args, n);
    for (int i = 0; i < n; ++i)
        put32(block + 4 * (uint32_t)i, va_arg(args, uint32_t));
    va_end(args);
    return gln_control(op, block);
}

/* ---- the picture ---- */

#define W 64
#define H 64
static uint32_t bitmap;

static uint32_t pixel(int x, int y)     /* 0xRRGGBB of the bitmap, top left first */
{
    return get32(bitmap + (uint32_t)y * W * 4 + (uint32_t)x * 4) & 0xffffff;
}

static int near(uint32_t got, uint32_t want)
{
    for (int s = 0; s < 24; s += 8) {
        int a = (int)(got >> s & 255), b = (int)(want >> s & 255);

        if (a - b > 3 || b - a > 3)
            return 0;
    }
    return 1;
}

static void swap(void)
{
    control(4, 9, bitmap, W * 4, (uint32_t)W3D_FMT_A8R8G8B8, 0, 0, W, H, 0, 0);
}

#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_TRIANGLES 0x0004
#define GL_QUADS 0x0007
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_VERTEX_ARRAY 0x8074
#define GL_COLOR_ARRAY 0x8076
#define GL_TEXTURE_2D 0x0DE1
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_NEAREST 0x2600
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_VIEWPORT 0x0BA2
#define GL_COMPILE 0x1300
#define GL_DEPTH_TEST 0x0B71
#define GL_LIGHTING 0x0B50
#define GL_LIGHT0 0x4000
#define GL_DIFFUSE 0x1201
#define GL_PROJECTION 0x1701
#define GL_MODELVIEW 0x1700

static void quad(double x0, double y0, double x1, double y1)
{
    agl("glBegin", GL_QUADS);
    agl("glTexCoord2f", 0.0, 0.0);
    agl("glVertex2f", x0, y0);
    agl("glTexCoord2f", 1.0, 0.0);
    agl("glVertex2f", x1, y0);
    agl("glTexCoord2f", 1.0, 1.0);
    agl("glVertex2f", x1, y1);
    agl("glTexCoord2f", 0.0, 1.0);
    agl("glVertex2f", x0, y1);
    agl("glEnd");
}

int main(int argc, char **argv)
{
    EGLDisplay display;
    EGLint major, minor;
    char why[256];
    uint32_t ring, id, a;

    read_lvo(argc > 1 ? argv[1] : "../../amiga/gl/agl.lvo");
    host_amiga = calloc(1, MEMORY);
    display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0);
    if (!display || !eglInitialize(display, &major, &minor)) {
        printf("gl_stream: no EGL display\n");
        return 2;
    }
    server.renderer = render3d_new(display, why, sizeof(why));
    if (!server.renderer) {
        printf("gl_stream: no renderer: %s\n", why);
        return 2;
    }
    ring = amiga_alloc(W3DN_RING_BYTES + W3DN_REPLY_BYTES);
    CHECK("the ring", w3dn_init(ring, W3DN_RING_BYTES) == 0);
    frame = amiga_alloc(256);
    bitmap = amiga_alloc(W * H * 4);

    id = control(1, 3, (uint32_t)R3D_GL_API_COMPAT, (uint32_t)(R3D_GL_DEPTH | R3D_GL_STENCIL), 0u);
    CHECK("a context", id != 0);
    CHECK("made current", control(3, 3, id, (uint32_t)W, (uint32_t)H) == 1);

    /* clear: fp registers */
    agl("glClearColor", 0.0, 0.0, 1.0, 1.0);
    agl("glClear", GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    swap();
    CHECK("cleared blue", near(pixel(10, 10), 0x0000ff));
    {
        /* the picture as pens, for a colour-mapped screen: pens[i] = 255 - i */
        uint32_t argb = amiga_alloc(W * H * 4), chunky = amiga_alloc(80 * H), pens = amiga_alloc(256);

        for (int i = 0; i < 256; ++i)
            host_amiga[pens + (uint32_t)i] = (uint8_t)(255 - i);
        CHECK("GLN_SWAP_PENS", control(6, 6, argb, chunky, 80u, pens, (uint32_t)W, (uint32_t)H) == 1);
        CHECK("blue as the pen of RGB 3-3-2 0x03", host_amiga[chunky + 80 * 5 + 7] == 255 - 0x03);
    }

    /* immediate mode, in the upper half: the bitmap's rows go top down */
    agl("glMatrixMode", GL_PROJECTION);
    agl("glLoadIdentity");
    agl("glOrtho", 0.0, (double)W, 0.0, (double)H, -1.0, 1.0);
    agl("glMatrixMode", GL_MODELVIEW);
    agl("glLoadIdentity");
    agl("glColor3ub", 255u, 0u, 0u);
    agl("glBegin", GL_TRIANGLES);
    agl("glVertex2i", 0u, 32u);
    agl("glVertex2i", 64u, 32u);
    agl("glVertex2i", 0u, 64u);
    agl("glEnd");
    swap();
    CHECK("red triangle at the top left", near(pixel(4, 4), 0xff0000));
    CHECK("blue still at the bottom", near(pixel(4, 60), 0x0000ff));

    /* a vector of floats in big-endian memory */
    a = amiga_alloc(16);
    putf(a, 0.0f), putf(a + 4, 1.0f), putf(a + 8, 1.0f), putf(a + 12, 1.0f);
    agl("glColor4fv", a);
    quad(32, 0, 64, 16);
    swap();
    CHECK("cyan quad from glColor4fv", near(pixel(60, 60), 0x00ffff));

    /* client arrays: green, interleaved colour and position */
    {
        uint32_t v = amiga_alloc(4 * 16);
        static const float pos[4][2] = {{0, 0}, {16, 0}, {16, 16}, {0, 16}};

        for (int i = 0; i < 4; ++i) {
            uint32_t e = v + 16 * (uint32_t)i;

            host_amiga[e] = 0, host_amiga[e + 1] = 255, host_amiga[e + 2] = 0, host_amiga[e + 3] = 255;
            putf(e + 4, pos[i][0]), putf(e + 8, pos[i][1]);
        }
        agl("glColorPointer", 4u, GL_UNSIGNED_BYTE, 16u, v);
        agl("glVertexPointer", 2u, GL_FLOAT, 16u, v + 4);
        agl("glEnableClientState", GL_COLOR_ARRAY);
        agl("glEnableClientState", GL_VERTEX_ARRAY);
        agl("glDrawArrays", GL_QUADS, 0u, 4u);
        swap();
        CHECK("green quad from glDrawArrays", near(pixel(4, 60), 0x00ff00));

        /* elements of 16-bit indices, big-endian: the same quad moved right */
        {
            uint32_t idx = amiga_alloc(8);

            for (int i = 0; i < 4; ++i)
                put16(idx + 2 * (uint32_t)i, (uint16_t)(3 - i));
            agl("glTranslatef", 16.0, 0.0, 0.0);
            agl("glDrawElements", GL_QUADS, 4u, GL_UNSIGNED_SHORT, idx);
            agl("glLoadIdentity");
            swap();
            CHECK("green quad from glDrawElements", near(pixel(20, 60), 0x00ff00));
        }
        agl("glDisableClientState", GL_COLOR_ARRAY);
        agl("glDisableClientState", GL_VERTEX_ARRAY);
    }

    /* a texture of 2x2 RGB texels, then a textured quad */
    {
        uint32_t tex = amiga_alloc(16), name = amiga_alloc(4);
        static const uint8_t texels[12] = {255, 255, 0, 255, 0, 255, 0, 0, 0, 255, 255, 255};

        memcpy(host_amiga + tex, texels, 12);
        agl("glGenTextures", 1u, name);
        CHECK("glGenTextures gives a name", get32(name) != 0);
        agl("glBindTexture", GL_TEXTURE_2D, get32(name));
        agl("glPixelStorei", 0x0CF5u, 1u);     /* GL_UNPACK_ALIGNMENT */
        agl("glTexParameteri", GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        agl("glTexParameteri", GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        agl("glTexImage2D", GL_TEXTURE_2D, 0u, GL_RGB, 2u, 2u, 0u, GL_RGB, GL_UNSIGNED_BYTE, tex);
        agl("glEnable", GL_TEXTURE_2D);
        agl("glColor3ub", 255u, 255u, 255u);
        quad(40, 24, 56, 40);
        agl("glDisable", GL_TEXTURE_2D);
        swap();
        /* texel (0,0) at the bottom left of the quad, GL's y up */
        CHECK("texel 0 (yellow) at the quad's bottom left", near(pixel(42, 38), 0xffff00));
        CHECK("texel 3 (white) at its top right", near(pixel(54, 26), 0xffffff));
    }

    /* answers: glGetIntegerv into big-endian memory, glGetError */
    {
        uint32_t vp = amiga_alloc(16);

        agl("glGetIntegerv", GL_VIEWPORT, vp);
        CHECK("glGetIntegerv(GL_VIEWPORT) big-endian",
              get32(vp) == 0 && get32(vp + 4) == 0 && get32(vp + 8) == W && get32(vp + 12) == H);
        CHECK("glGetError is GL_NO_ERROR", agl("glGetError") == 0);
        agl("glEnable", 0x1234u);
        CHECK("glGetError reports GL_INVALID_ENUM", agl("glGetError") == 0x0500);
        CHECK("glIsEnabled(GL_DEPTH_TEST) false", agl("glIsEnabled", GL_DEPTH_TEST) == 0);
    }

    /* glReadPixels: RGBA bytes into Amiga memory, top row last */
    {
        uint32_t px = amiga_alloc(4 * 4);

        agl("glReadPixels", 4u, 60u, 2u, 2u, GL_RGBA, GL_UNSIGNED_BYTE, px);
        CHECK("glReadPixels sees the red triangle",
              host_amiga[px] == 255 && host_amiga[px + 1] == 0 && host_amiga[px + 2] == 0);
    }

    /* display lists, called with 16-bit numbers */
    {
        uint32_t base = agl("glGenLists", 2u), lists = amiga_alloc(4);

        CHECK("glGenLists", base != 0);
        agl("glNewList", base + 1, GL_COMPILE);
        agl("glColor3ub", 255u, 0u, 255u);
        quad(48, 48, 64, 64);
        agl("glEndList");
        put16(lists, 1);
        agl("glListBase", base);
        agl("glCallLists", 1u, GL_UNSIGNED_SHORT, lists);
        swap();
        CHECK("magenta quad from a list", near(pixel(60, 4), 0xff00ff));
    }

    /* lighting through a pointer of floats in a0 */
    {
        uint32_t diffuse = amiga_alloc(16);

        putf(diffuse, 1.0f), putf(diffuse + 4, 0.5f), putf(diffuse + 8, 0.0f), putf(diffuse + 12, 1.0f);
        agl("glLightfv", GL_LIGHT0, GL_DIFFUSE, diffuse);
        {
            uint32_t back = amiga_alloc(16);

            agl("glGetLightfv", GL_LIGHT0, GL_DIFFUSE, back);
            CHECK("glLightfv then glGetLightfv", get32(back + 4) == f32_bits(0.5f));
        }
    }

    /* the old SGIS multitexture entries */
    agl("glSelectTextureSGIS", 0x8360u);   /* GL_TEXTURE1_SGIS */
    {
        uint32_t v = amiga_alloc(4);

        agl("glGetIntegerv", 0x84E0u, v);   /* GL_ACTIVE_TEXTURE */
        CHECK("glSelectTextureSGIS(TEXTURE1) as glActiveTexture", get32(v) == 0x84C1);
    }

    control(2, 1, id);
    printf("gl_stream: %d of %d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
