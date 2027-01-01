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
uint32_t gln_control(uint32_t op, uint32_t args, uint32_t id);
uint32_t gln_agl(uint32_t number, uint32_t frame, uint32_t id);
uint32_t gln_es(uint32_t number, uint32_t args);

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
/* the context of the task that calls agl, and the one a swap is for (0: none named) */
static uint32_t agl_id, control_id;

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
    return gln_agl((uint32_t)n, frame, agl_id);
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
    return gln_control(op, block, control_id);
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


/* ---- ogles2.library's entries, by name, from ogles2.order ---- */

static char es_names[400][48];
static int es_entries;

static void read_order(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[128];

    if (!f) {
        perror(path);
        exit(2);
    }
    while (fgets(line, sizeof(line), f) && es_entries < 400) {
        if (line[0] == '#' || line[0] == '\n')
            continue;
        line[strcspn(line, "\n")] = 0;
        strcpy(es_names[es_entries++], line);
    }
    fclose(f);
}

static uint32_t es_ctx;     /* Amiga memory: the context's first longword, its number */

/* an entry with its arguments as the 68k stack has them: the context, then
 * a longword each ('f' in the format: a float) */
static uint32_t es(const char *name, const char *format, ...)
{
    int n = -1;
    va_list list;
    uint32_t args = frame + 120;

    for (int i = 0; i < es_entries; ++i)
        if (!strcmp(es_names[i], name))
            n = i;
    if (n < 0) {
        fprintf(stderr, "gl_stream: %s is not in ogles.order\n", name);
        exit(2);
    }
    put32(args, es_ctx);
    va_start(list, format);
    for (int i = 0; format[i]; ++i)
        put32(args + 4 + 4 * (uint32_t)i, format[i] == 'f' ? f32_bits((float)va_arg(list, double)) : va_arg(list, uint32_t));
    va_end(list);
    return gln_es((uint32_t)n, args);
}

static uint32_t amiga_string(const char *text)
{
    uint32_t at = amiga_alloc((uint32_t)strlen(text) + 1);

    strcpy((char *)host_amiga + at, text);
    return at;
}

static uint32_t shader(uint32_t type, const char *text)
{
    uint32_t name = es("glCreateShader", "u", type), strings = amiga_alloc(8), status = amiga_alloc(4);

    /* two pieces, to see them put together */
    size_t half = strlen(text) / 2;
    char first[512];

    memcpy(first, text, half);
    first[half] = 0;
    put32(strings, amiga_string(first));
    put32(strings + 4, amiga_string(text + half));
    es("glShaderSource", "uuuu", name, 2u, strings, 0u);
    es("glCompileShader", "u", name);
    es("glGetShaderiv", "uuu", name, 0x8B81u, status);     /* GL_COMPILE_STATUS */
    if (!get32(status)) {
        uint32_t log = amiga_alloc(1024);

        es("glGetShaderInfoLog", "uuuu", name, 1024u, 0u, log);
        printf("gl_stream: shader: %s\n", (char *)host_amiga + log);
    }
    CHECK("an ES shader compiles", get32(status) == 1);
    return name;
}

static void es2_tests(void)
{
    uint32_t id, prog, status = amiga_alloc(4), loc, names = amiga_alloc(8), vbo, ebo;

    read_order("../../amiga/gl/ogles.order");
    id = control(1, 3, (uint32_t)R3D_GL_API_ES2, (uint32_t)(R3D_GL_DEPTH | R3D_GL_STENCIL), 0u);
    CHECK("an ES 2 context", id != 0);
    es_ctx = amiga_alloc(16);
    put32(es_ctx, id);
    CHECK("made current", control(3, 3, id, (uint32_t)W, (uint32_t)H) == 1);

    prog = es("glCreateProgram", "");
    es("glAttachShader", "uu", prog, shader(0x8B31, "attribute vec2 pos; attribute vec4 col; varying vec4 v;\n"
                                                     "void main() { v = col; gl_Position = vec4(pos, 0.0, 1.0); }\n"));
    es("glAttachShader", "uu", prog, shader(0x8B30, "precision mediump float; varying vec4 v; uniform vec4 tint;\n"
                                                     "void main() { gl_FragColor = v * tint; }\n"));
    es("glBindAttribLocation", "uuu", prog, 0u, amiga_string("pos"));
    es("glBindAttribLocation", "uuu", prog, 1u, amiga_string("col"));
    es("glLinkProgram", "u", prog);
    es("glGetProgramiv", "uuu", prog, 0x8B82u, status);    /* GL_LINK_STATUS */
    CHECK("the program links", get32(status) == 1);
    es("glUseProgram", "u", prog);
    loc = es("glGetUniformLocation", "uu", prog, amiga_string("tint"));
    CHECK("glGetUniformLocation by a string", loc != 0xffffffffu);
    es("glUniform4f", "uffff", loc, 1.0, 1.0, 1.0, 1.0);
    es("glClearColor", "ffff", 0.0, 0.0, 0.0, 1.0);
    es("glClear", "u", 0x4100u);

    /* a buffer of interleaved vertices, big-endian: x, y (floats), then r, g, b, a (bytes):
     * the bottom left quarter in green */
    {
        static const float q[4][2] = {{-1, -1}, {0, -1}, {-1, 0}, {0, 0}};
        uint32_t data = amiga_alloc(48);

        for (int i = 0; i < 4; ++i) {
            putf(data + 12 * (uint32_t)i, q[i][0]);
            putf(data + 12 * (uint32_t)i + 4, q[i][1]);
            host_amiga[data + 12 * i + 8] = 0, host_amiga[data + 12 * i + 9] = 255;
            host_amiga[data + 12 * i + 10] = 0, host_amiga[data + 12 * i + 11] = 255;
        }
        es("glGenBuffers", "uu", 2u, names);
        vbo = get32(names), ebo = get32(names + 4);
        CHECK("glGenBuffers", vbo && ebo && vbo != ebo);
        es("glBindBuffer", "uu", 0x8892u, vbo);
        es("glBufferData", "uuuu", 0x8892u, 48u, data, 0x88E4u);
        es("glVertexAttribPointer", "uuuuuu", 0u, 2u, 0x1406u, 0u, 12u, 0u);
        es("glVertexAttribPointer", "uuuuuu", 1u, 4u, 0x1401u, 1u, 12u, 8u);
        es("glEnableVertexAttribArray", "u", 0u);
        es("glEnableVertexAttribArray", "u", 1u);
        es("glDrawArrays", "uuu", 5u, 0u, 4u);     /* GL_TRIANGLE_STRIP */
    }
    /* the program's framebuffer 0 is the picture */
    es("glBindFramebuffer", "uu", 0x8D40u, 0u);
    /* arrays in the program's memory: the bottom right quarter in red, tinted to half */
    {
        static const float q[4][2] = {{0, -1}, {1, -1}, {0, 0}, {1, 0}};
        uint32_t pos = amiga_alloc(32), col = amiga_alloc(16);

        for (int i = 0; i < 4; ++i) {
            putf(pos + 8 * (uint32_t)i, q[i][0]);
            putf(pos + 8 * (uint32_t)i + 4, q[i][1]);
            put32(col + 4 * (uint32_t)i, 0xff0000ffu);
        }
        es("glBindBuffer", "uu", 0x8892u, 0u);
        es("glVertexAttribPointer", "uuuuuu", 0u, 2u, 0x1406u, 0u, 0u, pos);
        es("glVertexAttribPointer", "uuuuuu", 1u, 4u, 0x1401u, 1u, 0u, col);
        es("glUniform4f", "uffff", loc, 0.5, 1.0, 1.0, 1.0);
        es("glDrawArrays", "uuu", 5u, 0u, 4u);
        /* indices in the program's memory (16 bits, big-endian): the top left quarter in blue */
        {
            static const float t[4][2] = {{-1, 0}, {0, 0}, {-1, 1}, {0, 1}};
            uint32_t idx = amiga_alloc(12);
            static const uint16_t order[6] = {0, 1, 2, 2, 1, 3};

            for (int i = 0; i < 4; ++i) {
                putf(pos + 8 * (uint32_t)i, t[i][0]);
                putf(pos + 8 * (uint32_t)i + 4, t[i][1]);
                put32(col + 4 * (uint32_t)i, 0x0000ffffu);
            }
            for (int i = 0; i < 6; ++i)
                put16(idx + 2 * (uint32_t)i, order[i]);
            es("glUniform4f", "uffff", loc, 1.0, 1.0, 1.0, 1.0);
            es("glDrawElements", "uuuu", 4u, 6u, 0x1403u, idx);
            /* the same indices in an element buffer, the vertices still in the program's
             * memory: the top right quarter in yellow */
            for (int i = 0; i < 4; ++i) {
                putf(pos + 8 * (uint32_t)i, t[i][0] + 1.0f);
                put32(col + 4 * (uint32_t)i, 0xffff00ffu);
            }
            es("glBindBuffer", "uu", 0x8893u, ebo);
            es("glBufferData", "uuuu", 0x8893u, 12u, idx, 0x88E4u);
            es("glDrawElements", "uuuu", 4u, 6u, 0x1403u, 0u);
        }
    }
    CHECK("ES: glGetError is GL_NO_ERROR", es("glGetError", "") == 0);
    swap();
    printf("gl_stream: ES picture: %06x %06x %06x %06x\n", pixel(16, 48), pixel(48, 48), pixel(16, 16), pixel(48, 16));
    CHECK("ES: a buffer of big-endian floats and bytes (green)", near(pixel(16, 48), 0x00ff00));
    CHECK("ES: arrays in the program's memory, a uniform (dark red)", near(pixel(48, 48), 0x800000));
    CHECK("ES: indices in the program's memory (blue)", near(pixel(16, 16), 0x0000ff));
    CHECK("ES: an element buffer, vertices read by the renderer (yellow)", near(pixel(48, 16), 0xffff00));
    {
        uint32_t px = amiga_alloc(4);

        es("glReadPixels", "uuuuuuu", 16u, 16u, 1u, 1u, 0x1908u, 0x1401u, px);
        CHECK("ES: glReadPixels", host_amiga[px] == 0 && host_amiga[px + 1] == 255 && host_amiga[px + 2] == 0);
    }
    /* One buffer with the positions and then the colours (floats), and two
     * ranges of an element buffer: each value turned round once. The bottom
     * left quarter in magenta, a triangle from each range. */
    {
        static const float q[4][2] = {{-1, -1}, {0, -1}, {-1, 0}, {0, 0}};
        static const uint16_t order[6] = {0, 1, 2, 2, 1, 3};
        uint32_t data = amiga_alloc(96), idx = amiga_alloc(12), two = amiga_alloc(8);

        for (int i = 0; i < 4; ++i) {
            putf(data + 8 * (uint32_t)i, q[i][0]);
            putf(data + 8 * (uint32_t)i + 4, q[i][1]);
            putf(data + 32 + 16 * (uint32_t)i, 1), putf(data + 32 + 16 * (uint32_t)i + 4, 0);
            putf(data + 32 + 16 * (uint32_t)i + 8, 1), putf(data + 32 + 16 * (uint32_t)i + 12, 1);
        }
        for (int i = 0; i < 6; ++i)
            put16(idx + 2 * (uint32_t)i, order[i]);
        es("glGetError", "");   /* the swap above leaves GL_INVALID_ENUM in an ES context (BUG-R3D-3) */
        es("glGenBuffers", "uu", 2u, two);
        es("glBindBuffer", "uu", 0x8892u, get32(two));
        es("glBufferData", "uuuu", 0x8892u, 96u, data, 0x88E4u);
        es("glVertexAttribPointer", "uuuuuu", 0u, 2u, 0x1406u, 0u, 0u, 0u);
        es("glVertexAttribPointer", "uuuuuu", 1u, 4u, 0x1406u, 0u, 0u, 32u);
        es("glBindBuffer", "uu", 0x8893u, get32(two + 4));
        es("glBufferData", "uuuu", 0x8893u, 12u, idx, 0x88E4u);
        es("glClear", "u", 0x4100u);
        es("glDrawElements", "uuuu", 4u, 3u, 0x1403u, 0u);
        es("glDrawElements", "uuuu", 4u, 3u, 0x1403u, 6u);
        CHECK("ES: glGetError after the two ranges", es("glGetError", "") == 0);
        swap();
        printf("gl_stream: ES planar picture: %06x %06x %06x\n", pixel(8, 56), pixel(24, 40), pixel(48, 16));
        CHECK("ES: positions then colours in one buffer (magenta)", near(pixel(8, 56), 0xff00ff));
        CHECK("ES: a second range of an element buffer (magenta)", near(pixel(24, 40), 0xff00ff));
        CHECK("ES: nothing elsewhere", near(pixel(48, 16), 0x000000));
    }
    control(2, 1, id);
}


static uint32_t program_of(const char *vs, const char *fs)
{
    uint32_t prog = es("glCreateProgram", ""), status = amiga_alloc(4);

    es("glAttachShader", "uu", prog, shader(0x8B31, vs));
    es("glAttachShader", "uu", prog, shader(0x8B30, fs));
    es("glLinkProgram", "u", prog);
    es("glGetProgramiv", "uuu", prog, 0x8B82u, status);
    if (!get32(status)) {
        uint32_t log = amiga_alloc(1024);

        es("glGetProgramInfoLog", "uuuu", prog, 1024u, 0u, log);
        printf("gl_stream: link: %s\n", (char *)host_amiga + log);
    }
    CHECK("an ES 3 program links", get32(status) == 1);
    return prog;
}

/* what a buffer bound to target holds, through ogles3's private entry */
static void get_buffer(uint32_t target, uint32_t offset, uint32_t size, uint32_t to)
{
    uint32_t args = frame + 200;

    put32(args, es_ctx);
    put32(args + 4, target);
    put32(args + 8, offset);
    put32(args + 12, size);
    put32(args + 16, to);
    gln_es(0x8000, args);
}

static void es3_tests(void)
{
    uint32_t id, prog, names = amiga_alloc(16), vao, vbo, ubo, ssbo, loc;

    id = control(1, 3, (uint32_t)R3D_GL_API_ES3, (uint32_t)(R3D_GL_DEPTH | R3D_GL_STENCIL), 0u);
    CHECK("an ES 3 context", id != 0);
    put32(es_ctx, id);
    CHECK("made current", control(3, 3, id, (uint32_t)W, (uint32_t)H) == 1);

    /* framebuffer 0's names: GL_BACK, GL_COLOR */
    {
        uint32_t list = amiga_alloc(4);

        put32(list, 0x0405u);   /* GL_BACK */
        es("glDrawBuffers", "uu", 1u, list);
        put32(list, 0x1800u);   /* GL_COLOR */
        es("glInvalidateFramebuffer", "uuu", 0x8D40u, 1u, list);
        es("glReadBuffer", "u", 0x0405u);
        CHECK("ES 3: GL_BACK and GL_COLOR of framebuffer 0", es("glGetError", "") == 0);
    }

    /* a uniform block (big-endian floats in a buffer), a vertex array object,
     * per-instance offsets from the program's memory */
    prog = program_of("#version 300 es\n"
                      "layout(location = 0) in vec2 pos; layout(location = 1) in vec2 shift;\n"
                      "void main() { gl_Position = vec4(pos + shift, 0.0, 1.0); }\n",
                      "#version 300 es\nprecision mediump float;\n"
                      "layout(std140) uniform Colours { vec4 colour; };\n"
                      "out vec4 result; void main() { result = colour; }\n");
    es("glUseProgram", "u", prog);
    es("glClearColor", "ffff", 0.0, 0.0, 0.0, 1.0);
    es("glClear", "u", 0x4100u);
    es("glGenBuffers", "uu", 3u, names);
    vbo = get32(names), ubo = get32(names + 4), ssbo = get32(names + 8);
    es("glGenVertexArrays", "uu", 1u, names + 12);
    vao = get32(names + 12);
    {
        static const float q[4][2] = {{-1, -1}, {0, -1}, {-1, 0}, {0, 0}};
        uint32_t data = amiga_alloc(32), colour = amiga_alloc(16), shifts = amiga_alloc(16);

        for (int i = 0; i < 4; ++i) {
            putf(data + 8 * (uint32_t)i, q[i][0]);
            putf(data + 8 * (uint32_t)i + 4, q[i][1]);
        }
        putf(colour, 1.0f), putf(colour + 4, 0.0f), putf(colour + 8, 1.0f), putf(colour + 12, 1.0f);
        es("glBindVertexArray", "u", vao);
        es("glBindBuffer", "uu", 0x8892u, vbo);
        es("glBufferData", "uuuu", 0x8892u, 32u, data, 0x88E4u);
        es("glVertexAttribPointer", "uuuuuu", 0u, 2u, 0x1406u, 0u, 0u, 0u);
        es("glEnableVertexAttribArray", "u", 0u);
        es("glBindBuffer", "uu", 0x8892u, 0u);
        /* attribute 1: two instances, the second a quarter up (the program's memory) */
        putf(shifts, 0.0f), putf(shifts + 4, 0.0f), putf(shifts + 8, 0.0f), putf(shifts + 12, 1.0f);
        es("glVertexAttribPointer", "uuuuuu", 1u, 2u, 0x1406u, 0u, 0u, shifts);
        es("glVertexAttribDivisor", "uu", 1u, 1u);
        es("glEnableVertexAttribArray", "u", 1u);
        /* another vertex array object between: drawing goes by the bound one */
        es("glBindVertexArray", "u", 0u);
        es("glBindVertexArray", "u", vao);
        es("glBindBuffer", "uu", 0x8A11u, ubo);
        es("glBufferData", "uuuu", 0x8A11u, 16u, colour, 0x88E4u);
        loc = es("glGetUniformBlockIndex", "uu", prog, amiga_string("Colours"));
        CHECK("glGetUniformBlockIndex", loc != 0xffffffffu);
        es("glUniformBlockBinding", "uuu", prog, loc, 2u);
        es("glBindBufferBase", "uuu", 0x8A11u, 2u, ubo);
        es("glDrawArraysInstanced", "uuuu", 5u, 0u, 4u, 2u);
    }
    CHECK("ES 3: glGetError", es("glGetError", "") == 0);

    /* a compute shader writes a storage buffer; it is read back big-endian.
     * Not where there is OpenGL ES 3.0 only (MESA_GLES_VERSION_OVERRIDE=3.0) */
    es("glGetIntegerv", "uu", 0x821Cu, names);      /* GL_MINOR_VERSION, as ogles3.library asks */
    printf("gl_stream: OpenGL ES 3.%u\n", get32(names));
    if (get32(names) >= 1) {
        uint32_t cs = es("glCreateShader", "u", 0x91B9u), strings = amiga_alloc(4), back = amiga_alloc(16);
        uint32_t cprog = es("glCreateProgram", ""), status = amiga_alloc(4), init = amiga_alloc(16);

        put32(strings, amiga_string("#version 310 es\nlayout(local_size_x = 4) in;\n"
                                    "layout(std430, binding = 3) buffer Out { uint v[4]; };\n"
                                    "void main() { v[gl_LocalInvocationID.x] = v[gl_LocalInvocationID.x] * 2u + 1u; }\n"));
        es("glShaderSource", "uuuu", cs, 1u, strings, 0u);
        es("glCompileShader", "u", cs);
        es("glAttachShader", "uu", cprog, cs);
        es("glLinkProgram", "u", cprog);
        es("glGetProgramiv", "uuu", cprog, 0x8B82u, status);
        CHECK("ES 3.1: a compute program links", get32(status) == 1);
        for (int i = 0; i < 4; ++i)
            put32(init + 4 * (uint32_t)i, 0x01000000u + (uint32_t)i);     /* big-endian */
        es("glBindBuffer", "uu", 0x90D2u, ssbo);
        es("glBufferData", "uuuu", 0x90D2u, 16u, init, 0x88E8u);   /* GL_DYNAMIC_COPY */
        es("glBindBufferBase", "uuu", 0x90D2u, 3u, ssbo);
        es("glUseProgram", "u", cprog);
        es("glDispatchCompute", "uuu", 1u, 1u, 1u);
        es("glMemoryBarrier", "u", 0xffffffffu);
        get_buffer(0x90D2u, 0, 16, back);
        printf("gl_stream: storage buffer: %08x %08x %08x %08x\n", get32(back), get32(back + 4), get32(back + 8),
               get32(back + 12));
        CHECK("ES 3.1: what a compute shader wrote, read back big-endian",
              get32(back) == 0x02000001u && get32(back + 12) == 0x02000007u);
        es("glUseProgram", "u", prog);
    }

    /* sync objects: numbers for the PC's pointers, a 64-bit timeout */
    {
        uint32_t sync = es("glFenceSync", "uu", 0x9117u, 0u);      /* GL_SYNC_GPU_COMMANDS_COMPLETE */
        uint32_t r;

        CHECK("ES 3: glFenceSync gives a number", sync != 0);
        r = es("glClientWaitSync", "uuuu", sync, 1u, 0u, 1000000000u);  /* flush, 1 s: two longwords */
        CHECK("ES 3: glClientWaitSync with a 64-bit timeout", r == 0x911A || r == 0x911C);
        CHECK("ES 3: glIsSync", es("glIsSync", "u", sync) == 1);
        es("glDeleteSync", "u", sync);
    }

    /* pixel buffers: a texture from an unpack buffer, its pixels into a pack buffer */
    {
        uint32_t tex = amiga_alloc(4), fbo = amiga_alloc(4), pbos = amiga_alloc(8), texels = amiga_alloc(16);
        uint32_t back = amiga_alloc(16);

        for (int i = 0; i < 16; ++i)
            host_amiga[texels + i] = (uint8_t)(0x10 * i + 1);
        es("glGenBuffers", "uu", 2u, pbos);
        es("glBindBuffer", "uu", 0x88ECu, get32(pbos));
        es("glBufferData", "uuuu", 0x88ECu, 16u, texels, 0x88E4u);
        es("glGenTextures", "uu", 1u, tex);
        es("glBindTexture", "uu", 0x0DE1u, get32(tex));
        es("glTexImage2D", "uuuuuuuuu", 0x0DE1u, 0u, 0x8058u, 2u, 2u, 0u, 0x1908u, 0x1401u, 0u);  /* RGBA8, offset 0 */
        es("glBindBuffer", "uu", 0x88ECu, 0u);
        es("glGenFramebuffers", "uu", 1u, fbo);
        es("glBindFramebuffer", "uu", 0x8D40u, get32(fbo));
        es("glFramebufferTexture2D", "uuuuu", 0x8D40u, 0x8CE0u, 0x0DE1u, get32(tex), 0u);
        es("glBindBuffer", "uu", 0x88EBu, get32(pbos + 4));
        es("glBufferData", "uuuu", 0x88EBu, 16u, 0u, 0x88E9u);     /* GL_STREAM_READ */
        es("glReadPixels", "uuuuuuu", 0u, 0u, 2u, 2u, 0x1908u, 0x1401u, 0u);
        get_buffer(0x88EBu, 0, 16, back);
        CHECK("ES 3: pixel buffers, unpack and pack",
              !memcmp(host_amiga + back, host_amiga + texels, 16));
        es("glBindBuffer", "uu", 0x88EBu, 0u);
        es("glBindFramebuffer", "uu", 0x8D40u, 0u);
    }
    CHECK("ES 3: glGetError at the end", es("glGetError", "") == 0);
    swap();
    printf("gl_stream: ES 3 picture: %06x %06x %06x\n", pixel(16, 48), pixel(16, 16), pixel(48, 48));
    CHECK("ES 3: instance 1 from a vertex array object, the colour from a uniform buffer",
          near(pixel(16, 48), 0xff00ff));
    CHECK("ES 3: instance 2, shifted by a per-instance attribute from the program's memory",
          near(pixel(16, 16), 0xff00ff));
    CHECK("ES 3: nothing where no instance is", near(pixel(48, 48), 0x000000));
    control(2, 1, id);
}

/* ---- minigl.library: GL functions by number, the arguments as a 68k C
 * compiler passes them ---- */

static uint32_t mgl_ctx;

/* 'u' a longword, 'f' a float, 'd' a double (two longwords) */
static uint32_t mgl(uint32_t function, const char *format, ...)
{
    va_list list;
    uint32_t args = frame + 120, at = args + 4;

    put32(args, mgl_ctx);
    va_start(list, format);
    for (int i = 0; format[i]; ++i) {
        if (format[i] == 'd') {
            putd(at, va_arg(list, double));
            at += 8;
        } else {
            put32(at, format[i] == 'f' ? f32_bits((float)va_arg(list, double)) : va_arg(list, uint32_t));
            at += 4;
        }
    }
    va_end(list);
    return gln_es(0x4000 + function, args);
}

static void mgl_tests(void)
{
    uint32_t id, list, range = amiga_alloc(8);

    id = control(1, 3, (uint32_t)R3D_GL_API_COMPAT, (uint32_t)(R3D_GL_DEPTH | R3D_GL_STENCIL), 0u);
    CHECK("a MiniGL context", id != 0);
    mgl_ctx = amiga_alloc(16);
    put32(mgl_ctx, 0);
    CHECK("no context: nothing done", mgl(GLF_glGenLists, "u", 1u) == 0);
    {
        /* one that the renderer cannot make (there is no API 9): its calls
         * do not reach the context before, and what it asks is answered 0 */
        uint32_t bad = control(1, 3, 9u, 0u, 0u), answer = amiga_alloc(4), lost;

        control(3, 3, id, (uint32_t)W, (uint32_t)H);
        put32(mgl_ctx, id);
        mgl(GLF_glClearColor, "ffff", 0.5, 0.5, 0.5, 0.5);
        mgl(GLF_glGetIntegerv, "uu", 0x0D33u, answer);      /* GL_MAX_TEXTURE_SIZE: leftovers in the reply area */
        lost = get32(answer);
        control(3, 3, bad, (uint32_t)W, (uint32_t)H);
        put32(mgl_ctx, bad);
        mgl(GLF_glGetIntegerv, "uu", 0x0D33u, answer);
        CHECK("a context that could not be made answers 0", lost > 0 && get32(answer) == 0);
        control(2, 1, bad);
        put32(mgl_ctx, 0);
    }
    put32(mgl_ctx, id);
    CHECK("made current", control(3, 3, id, (uint32_t)W, (uint32_t)H) == 1);
    mgl(GLF_glClearColor, "ffff", 0.0, 1.0, 0.0, 1.0);
    mgl(GLF_glClear, "u", GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    swap();
    CHECK("MiniGL: cleared green", near(pixel(32, 32), 0x00ff00));

    /* doubles on the stack: glOrtho; bytes in longwords: glColor4ub */
    mgl(GLF_glMatrixMode, "u", GL_PROJECTION);
    mgl(GLF_glLoadIdentity, "");
    mgl(GLF_glOrtho, "dddddd", 0.0, (double)W, 0.0, (double)H, -1.0, 1.0);
    mgl(GLF_glMatrixMode, "u", GL_MODELVIEW);
    mgl(GLF_glLoadIdentity, "");
    mgl(GLF_glColor4ub, "uuuu", 255u, 0u, 255u, 255u);
    mgl(GLF_glBegin, "u", GL_TRIANGLES);
    mgl(GLF_glVertex4f, "ffff", 0.0, 32.0, 0.0, 1.0);
    mgl(GLF_glVertex4f, "ffff", 64.0, 32.0, 0.0, 1.0);
    mgl(GLF_glVertex4f, "ffff", 0.0, 64.0, 0.0, 1.0);
    mgl(GLF_glEnd, "");
    swap();
    CHECK("MiniGL: magenta triangle at the top left", near(pixel(4, 4), 0xff00ff));
    CHECK("MiniGL: green still at the bottom", near(pixel(4, 60), 0x00ff00));

    mgl(GLF_glDepthRange, "dd", 0.25, 0.75);
    mgl(GLF_glGetFloatv, "uu", 0x0B70u, range);     /* GL_DEPTH_RANGE */
    CHECK("MiniGL: glDepthRange's doubles", get32(range) == f32_bits(0.25f) && get32(range + 4) == f32_bits(0.75f));
    list = mgl(GLF_glGenLists, "u", 1u);
    CHECK("MiniGL: glGenLists gives a list", list != 0);
    mgl(GLF_glNewList, "uu", list, GL_COMPILE);
    mgl(GLF_glEndList, "");
    CHECK("MiniGL: glIsList", (mgl(GLF_glIsList, "u", list) & 0xff) == 1);
    control(2, 1, id);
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
    render3d_gl21 = getenv("R3D_GL21") != 0;    /* the renderer's OpenGL 2.1 side */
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

    /* a mesh too big to go in the command (by address): a grid of 40x40
     * cells over the picture, red on the left, green on the right */
    {
        enum { N = 40, V = (N + 1) * (N + 1) };
        uint32_t pos = amiga_alloc(V * 12), col = amiga_alloc(V * 4), idx = amiga_alloc(N * N * 12);
        uint32_t k = 0, bad = 0;
        char line[96];

        for (int y = 0; y <= N; ++y)
            for (int x = 0; x <= N; ++x) {
                uint32_t i = (uint32_t)(y * (N + 1) + x);

                putf(pos + 12 * i, 64.0f * (float)x / N), putf(pos + 12 * i + 4, 64.0f * (float)y / N);
                putf(pos + 12 * i + 8, 0.0f);
                host_amiga[col + 4 * i] = x < N / 2 ? 255 : 0, host_amiga[col + 4 * i + 1] = x < N / 2 ? 0 : 255;
                host_amiga[col + 4 * i + 2] = 0, host_amiga[col + 4 * i + 3] = 255;
            }
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                uint16_t a = (uint16_t)(y * (N + 1) + x), b = (uint16_t)(a + 1), c = (uint16_t)(a + N + 1),
                         d = (uint16_t)(c + 1);
                uint16_t t[6] = {a, b, c, c, b, d};

                for (int j = 0; j < 6; ++j)
                    put16(idx + 2 * k++, t[j]);
            }
        agl("glShadeModel", 0x1D00u);   /* GL_FLAT: each cell has its last vertex's colour */
        agl("glColorPointer", 4u, GL_UNSIGNED_BYTE, 0u, col);
        agl("glVertexPointer", 3u, GL_FLOAT, 0u, pos);
        agl("glEnableClientState", GL_COLOR_ARRAY);
        agl("glEnableClientState", GL_VERTEX_ARRAY);
        agl("glClearColor", 0.0, 0.0, 1.0, 1.0);
        agl("glClear", 0x4000u);
        agl("glDrawElements", GL_TRIANGLES, k, GL_UNSIGNED_SHORT, idx);
        swap();
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if ((x < 28 && !near(pixel(x, y), 0xff0000)) || (x > 36 && !near(pixel(x, y), 0x00ff00)))
                    bad++;
        sprintf(line, "a big mesh by glDrawElements: %u wrong pixels, (10,10) %06x", bad, pixel(10, 10));
        CHECK(line, bad == 0);
        agl("glClear", 0x4000u);
        agl("glDrawArrays", 5u, 0u, (uint32_t)V);
        swap();
        agl("glDisableClientState", GL_COLOR_ARRAY);
        agl("glDisableClientState", GL_VERTEX_ARRAY);
        agl("glShadeModel", 0x1D01u);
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

    /* Two programs: each agl call is for its task's own context, each swap
     * for its own, whichever was made current last. */
    {
        uint32_t other = control(1, 3, (uint32_t)R3D_GL_API_COMPAT, (uint32_t)R3D_GL_DEPTH, 0u);

        CHECK("a second context", other != 0 && other != id);
        control(3, 3, id, (uint32_t)W, (uint32_t)H);
        agl_id = id;
        agl("glClearColor", 1.0, 0.0, 0.0, 1.0);
        agl("glClear", GL_COLOR_BUFFER_BIT);
        control(3, 3, other, (uint32_t)W, (uint32_t)H);        /* the other program's MakeCurrent */
        agl_id = other;
        agl("glClearColor", 0.0, 0.0, 1.0, 1.0);
        agl("glClear", GL_COLOR_BUFFER_BIT);
        control_id = id;
        swap();
        CHECK("a swap is for its own context (red), not the one made current last", near(pixel(8, 8), 0xff0000));
        agl_id = id;                                           /* the first program goes on */
        agl("glClearColor", 0.0, 1.0, 0.0, 1.0);
        agl("glClear", GL_COLOR_BUFFER_BIT);
        control_id = other;
        swap();
        CHECK("an agl call is for the caller's context: the other one's picture stays (blue)",
              near(pixel(8, 8), 0x0000ff));
        control_id = id;
        swap();
        CHECK("and the caller's has it (green)", near(pixel(8, 8), 0x00ff00));
        agl_id = control_id = 0;
        control(2, 1, other);
    }
    control(2, 1, id);
    es2_tests();
    es3_tests();
    mgl_tests();
    printf("gl_stream: %d of %d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
