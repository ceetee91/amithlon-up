/* SPDX-License-Identifier: GPL-2.0-only */
/* The renderer's pictures, byte for byte: ring commands (without the
 * client) drawn into bitmaps, and a checksum of each bitmap with the bytes
 * between its rows. pictures.sh compares them with pictures.txt, which a
 * renderer that is known to be good wrote. A change that only makes the
 * renderer faster must not change one of them.
 *
 *   pictures            the scenes, given to render3d.c directly
 *   pictures --serve    the same through render3d_serve.c: a doorbell made
 *                       here, and /proc/<pid>/mem of this process
 *   ... --counts N      also N frames of three fixed scenes, with the renderer's
 *                       counters (render3d_counts) and the time they took
 *
 * PICTURES_DIR=<directory>: the bitmaps go there as they are, to look at.
 * -DWITHOUT_COUNTS builds it with a renderer older than the counters.
 */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "../../amiga/gl/gl_ids.auto.h"
#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_fb_abi.h"
#include "../../include/amithlon_gl_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "../../userspace/gl/render3d.h"

#define AMIGA 0x10000000u       /* the addresses are this process's, below 4 GiB as the emulator's */
#define AMIGA_BYTES (64u << 20)
#define RING_BYTES (1u << 20)

void render3d_log(const char *format, ...)
{
    va_list list;

    fputs("# ", stdout);
    va_start(list, format);
    vprintf(format, list);
    va_end(list);
}

static void die(const char *why)
{
    printf("pictures: %s\n", why);
    exit(2);
}

/* ---- Amiga memory --------------------------------------------------------------- */

static uint8_t *at(uint32_t address)
{
    return (uint8_t *)(uintptr_t)address;
}

static int outside(uint32_t address, size_t bytes)
{
    return address < AMIGA || address - AMIGA > AMIGA_BYTES || bytes > AMIGA_BYTES - (address - AMIGA);
}

static int memory_read(void *self, uint32_t address, void *to, size_t bytes)
{
    (void)self;
    if (outside(address, bytes))
        return -1;
    memcpy(to, at(address), bytes);
    return 0;
}

static int memory_write(void *self, uint32_t address, const void *from, size_t bytes)
{
    (void)self;
    if (outside(address, bytes))
        return -1;
    memcpy(at(address), from, bytes);
    return 0;
}

static uint32_t heap = AMIGA + RING_BYTES;

static uint32_t take(uint32_t bytes)
{
    uint32_t address = heap;

    heap += (bytes + 15) & ~15u;
    if (outside(address, bytes))
        die("out of memory");
    return address;
}

/* the same numbers each time */
static uint32_t noise_state;

static uint32_t noise(void)
{
    noise_state = noise_state * 1664525u + 1013904223u;
    return noise_state >> 8;
}

static uint32_t take_noise(uint32_t bytes, uint32_t seed)
{
    uint32_t address = take(bytes);

    noise_state = seed;
    for (uint32_t i = 0; i < bytes; ++i)
        at(address)[i] = (uint8_t)noise();
    return address;
}

/* ---- the doorbell, for render3d_serve.c (linked with --wrap) --------------------- */

#define DOORBELL 1000000        /* no real file descriptor */
static struct {
    pthread_mutex_t lock;
    pthread_cond_t wait;
    struct amithlon_3d_work work;
    int served;
} doorbell = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, {0}, 0};

int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...);
int __real_ioctl(int fd, unsigned long request, ...);
int __wrap_ioctl(int fd, unsigned long request, ...);
int __real_poll(struct pollfd *fds, nfds_t n, int timeout);
int __wrap_poll(struct pollfd *fds, nfds_t n, int timeout);

int __wrap_open(const char *path, int flags, ...)
{
    return strcmp(path, "/dev/amithlon_3d") ? __real_open(path, flags, 0) : DOORBELL;
}

int __wrap_ioctl(int fd, unsigned long request, ...)
{
    va_list list;
    void *argument;

    va_start(list, request);
    argument = va_arg(list, void *);
    va_end(list);
    if (fd != DOORBELL)
        return __real_ioctl(fd, request, argument);
    pthread_mutex_lock(&doorbell.lock);
    if (request == AMITHLON_3D_SERVE)
        doorbell.served = 1;
    else if (request == AMITHLON_3D_GET_WORK)
        memcpy(argument, &doorbell.work, sizeof(doorbell.work));
    else if (request == AMITHLON_3D_COMPLETE)
        memcpy(&doorbell.work.done, argument, 4);
    pthread_cond_broadcast(&doorbell.wait);
    pthread_mutex_unlock(&doorbell.lock);
    return 0;
}

int __wrap_poll(struct pollfd *fds, nfds_t n, int timeout)
{
    if (n != 1 || fds->fd != DOORBELL)
        return __real_poll(fds, n, timeout);
    pthread_mutex_lock(&doorbell.lock);
    while (doorbell.work.submitted == doorbell.work.done)
        pthread_cond_wait(&doorbell.wait, &doorbell.lock);
    pthread_mutex_unlock(&doorbell.lock);
    return 1;
}

/* ---- commands --------------------------------------------------------------------- */

static struct render3d *renderer;       /* 0: render3d_serve.c has one */
static uint32_t position;
static _Alignas(8) uint8_t queue[RING_BYTES / 2];
static uint32_t queued;

/* What is queued, as one batch of the doorbell, and wait for it. */
static void submit(void)
{
    struct r3d_memory memory = {memory_read, memory_write, 0};

    if (!queued)
        return;
    if (renderer) {
        render3d_execute(renderer, &memory, queue, queued);
#ifdef WITHOUT_COUNTS
        glFinish();
#else
        render3d_batch_done(renderer);
#endif
    } else {
        uint32_t offset = position % RING_BYTES;

        if (offset + queued > RING_BYTES) {
            struct r3d_header wrap = {R3D_WRAP, 0, RING_BYTES - offset};

            memcpy(at(AMIGA + offset), &wrap, sizeof(wrap));
            position += wrap.bytes;
            offset = 0;
        }
        memcpy(at(AMIGA + offset), queue, queued);
        position += queued;
        pthread_mutex_lock(&doorbell.lock);
        doorbell.work.submitted = position;
        pthread_cond_broadcast(&doorbell.wait);
        while (doorbell.work.done != position)
            pthread_cond_wait(&doorbell.wait, &doorbell.lock);
        pthread_mutex_unlock(&doorbell.lock);
        /* the client may use the ring again at once */
        memset(at(AMIGA + offset), 0xee, queued);
    }
    memset(queue, 0xee, queued);
    queued = 0;
}

static void *command(uint32_t op, uint32_t bytes)
{
    struct r3d_header *h;

    if (queued >= 32768)        /* as the client does */
        submit();
    h = (void *)(queue + queued);
    h->op = (uint16_t)op;
    h->flags = 0;
    h->bytes = R3D_ALIGN((uint32_t)sizeof(*h) + bytes);
    memset(h + 1, 0, h->bytes - sizeof(*h));
    queued += h->bytes;
    return h + 1;
}

static void context(uint32_t id, uint32_t destroy)
{
    struct r3d_context *k = command(R3D_CONTEXT, sizeof(*k));

    k->id = id, k->destroy = destroy;
}

struct bitmap {
    uint32_t address, bytes_per_row, width, height, format, palette;
};

static void target(const struct bitmap *b)
{
    struct r3d_target *k = command(R3D_TARGET, sizeof(*k));

    k->address = b->address, k->bytes_per_row = b->bytes_per_row;
    k->width = b->width, k->height = b->height, k->format = b->format, k->palette = b->palette;
}

static void buffers(uint32_t depth, uint32_t stencil)
{
    struct r3d_buffers *k = command(R3D_BUFFERS, sizeof(*k));

    k->depth = depth, k->stencil = stencil;
}

static void clear(uint32_t which, uint32_t color, float depth, uint32_t stencil)
{
    struct r3d_clear *k = command(R3D_CLEAR, sizeof(*k));

    k->buffers = which, k->color = color, k->depth = depth, k->stencil = stencil;
}

static void flush(void)
{
    command(R3D_FLUSH, 0);
}

static struct r3d_state plain_state(uint32_t enable)
{
    struct r3d_state s = {0};

    s.enable = enable;
    s.blend_source = W3D_SRC_ALPHA, s.blend_destination = W3D_ONE_MINUS_SRC_ALPHA;
    s.alpha_function = W3D_A_ALWAYS;
    s.depth_function = W3D_Z_LESS;
    s.stencil_function = W3D_ST_ALWAYS, s.stencil_mask = 0xff;
    s.stencil_fail = s.stencil_depth_fail = s.stencil_pass = W3D_ST_KEEP;
    s.stencil_write_mask = 0xff;
    s.color_mask = 15;
    s.fog_mode = W3D_FOG_LINEAR, s.fog_end = 1.0f;
    s.texture_env = W3D_MODULATE;
    s.logic_op = W3D_LO_COPY;
    return s;
}

static void state(const struct r3d_state *s)
{
    memcpy(command(R3D_STATE, sizeof(*s)), s, sizeof(*s));
}

static struct r3d_vertex vertex(float x, float y, float z, uint32_t argb)
{
    struct r3d_vertex v = {0};

    v.x = x, v.y = y, v.z = z, v.w = 1.0f, v.u = x, v.v = y;
    v.r = (float)(argb >> 16 & 255) / 255.0f, v.g = (float)(argb >> 8 & 255) / 255.0f;
    v.b = (float)(argb & 255) / 255.0f, v.a = (float)(argb >> 24) / 255.0f;
    return v;
}

static void draw(uint32_t primitive, uint32_t texture, uint32_t count, const struct r3d_vertex *v)
{
    struct r3d_draw *d = command(R3D_DRAW, (uint32_t)(sizeof(*d) + count * sizeof(*v)));

    d->primitive = primitive, d->texture = texture, d->size = 1.0f, d->count = count;
    memcpy(d + 1, v, count * sizeof(*v));
}

/* a triangle over most of [x, x + w) x [y, y + h), its corners of three shades */
static void triangle(float x, float y, float w, float h, float z, uint32_t argb, uint32_t texture)
{
    struct r3d_vertex v[3] = {vertex(x, y, z, argb), vertex(x + w, y + h / 5, z, argb ^ 0x00404040),
                              vertex(x + w / 3, y + h, z, argb ^ 0x00102030)};

    draw(R3D_TRIANGLES, texture, 3, v);
}

static void texture(uint32_t id, uint32_t format, uint32_t width, uint32_t height, uint32_t address, uint32_t row,
                    uint32_t palette, const uint32_t *part, uint32_t mipmaps)
{
    struct r3d_texture *t = command(R3D_TEXTURE, sizeof(*t));

    t->id = id, t->format = format, t->width = width, t->height = height;
    t->address = address, t->bytes_per_row = row, t->palette = palette, t->mipmaps = mipmaps;
    if (part)
        t->x = part[0], t->y = part[1], t->part_width = part[2], t->part_height = part[3];
}

static void texture_params(uint32_t id, uint32_t min, uint32_t mag)
{
    struct r3d_texture_params *p = command(R3D_TEXTURE_PARAMS, sizeof(*p));

    p->id = id, p->min_filter = min, p->mag_filter = mag;
    p->wrap_s = p->wrap_t = W3D_REPEAT;
}

static void texture_free(uint32_t id)
{
    ((struct r3d_id *)command(R3D_TEXTURE_FREE, sizeof(struct r3d_id)))->id = id;
}

/* ---- results ------------------------------------------------------------------------ */

static void dump(const char *name, uint32_t address, uint32_t bytes)
{
    uint64_t sum = 0xcbf29ce484222325u;
    const char *directory = getenv("PICTURES_DIR");

    submit();
    for (uint32_t i = 0; i < bytes; ++i)
        sum = (sum ^ at(address)[i]) * 0x100000001b3u;
    printf("%-44s %016llx\n", name, (unsigned long long)sum);
    if (directory) {
        char path[512];
        FILE *f;

        snprintf(path, sizeof(path), "%s/%s.raw", directory, name);
        for (char *p = path + strlen(directory) + 1; *p; ++p)
            if (*p == ' ' || *p == '/')
                *p = '_';
        f = fopen(path, "wb");
        if (f) {
            fwrite(at(address), 1, bytes, f);
            fclose(f);
        }
    }
}

static void dump_bitmap(const char *name, const struct bitmap *b)
{
    dump(name, b->address, b->bytes_per_row * b->height);
}

/* the current context's Z or stencil values of the target */
static void dump_values(const char *name, uint32_t buffer, uint32_t width, uint32_t height)
{
    uint32_t each = buffer == R3D_SPAN_DEPTH ? 4 : 1, address = take(width * height * each);

    for (uint32_t y = 0; y < height; ++y) {
        struct r3d_span *s = command(R3D_READ, sizeof(*s));

        s->buffer = buffer, s->y = (int32_t)y, s->count = width, s->reply = address + y * width * each;
    }
    dump(name, address, width * height * each);
}

static const struct {
    uint32_t format, bytes;
    const char *name;
} formats[] = {
    {W3D_FMT_CLUT, 1, "CLUT"}, {W3D_FMT_R5G5B5, 2, "R5G5B5"}, {W3D_FMT_B5G5R5, 2, "B5G5R5"},
    {W3D_FMT_R5G5B5PC, 2, "R5G5B5PC"}, {W3D_FMT_B5G5R5PC, 2, "B5G5R5PC"}, {W3D_FMT_R5G6B5, 2, "R5G6B5"},
    {W3D_FMT_B5G6R5, 2, "B5G6R5"}, {W3D_FMT_R5G6B5PC, 2, "R5G6B5PC"}, {W3D_FMT_B5G6R5PC, 2, "B5G6R5PC"},
    {W3D_FMT_R8G8B8, 3, "R8G8B8"}, {W3D_FMT_B8G8R8, 3, "B8G8R8"}, {W3D_FMT_A8R8G8B8, 4, "A8R8G8B8"},
    {W3D_FMT_A8B8G8R8, 4, "A8B8G8R8"}, {W3D_FMT_R8G8B8A8, 4, "R8G8B8A8"}, {W3D_FMT_B8G8R8A8, 4, "B8G8R8A8"},
};
#define FORMATS (sizeof(formats) / sizeof(formats[0]))

static uint32_t palette;

static struct bitmap bitmap(uint32_t width, uint32_t height, unsigned int f, uint32_t gap)
{
    struct bitmap b = {0, width * formats[f].bytes + gap, width, height, formats[f].format, 0};

    b.address = take_noise(b.bytes_per_row * height, width * height + f + gap);
    if (formats[f].format == W3D_FMT_CLUT)
        b.palette = palette;
    return b;
}

#define RGB16 7         /* formats[]: R5G6B5PC, the usual screen */
#define SMOOTH (W3D_GOURAUD | W3D_PERSPECTIVE | W3D_ZBUFFERUPDATE)

/* ---- the scenes ----------------------------------------------------------------------- */

static void scene_formats(void)
{
    static const uint32_t gaps[] = {0, 24};
    char name[64];

    for (unsigned int f = 0; f < FORMATS; ++f)
        for (unsigned int g = 0; g < 2; ++g) {
            struct bitmap b = bitmap(100, 60, f, gaps[g]);
            struct r3d_state s = plain_state(SMOOTH | W3D_BLENDING);

            context(1, 0);
            target(&b);
            state(&s);
            triangle(5, 3, 70, 50, 0.5f, 0x80ff8020, 0);        /* a part, over what is there */
            flush();
            snprintf(name, sizeof(name), "%s +%u part", formats[f].name, gaps[g]);
            dump_bitmap(name, &b);
            triangle(-20, -20, 200, 150, 0.5f, 0xc02080ff, 0);  /* to all edges */
            flush();
            snprintf(name, sizeof(name), "%s +%u whole", formats[f].name, gaps[g]);
            dump_bitmap(name, &b);
            clear(R3D_CLEAR_COLOR, 0xff336699, 0, 0);
            triangle(50, 20, 50, 40, 0.5f, 0xff00ff00, 0);
            flush();
            snprintf(name, sizeof(name), "%s +%u cleared", formats[f].name, gaps[g]);
            dump_bitmap(name, &b);
            context(1, 1);
        }
}

static void scene_clears(void)
{
    struct bitmap b = bitmap(96, 64, RGB16, 0);
    struct r3d_state s = plain_state(SMOOTH | W3D_ZBUFFER);

    context(1, 0), target(&b), buffers(1, 0), state(&s);
    clear(R3D_CLEAR_COLOR, 0xff000080, 0, 0), clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);
    triangle(0, 0, 80, 60, 0.5f, 0xffff0000, 0), triangle(20, 0, 70, 60, 0.7f, 0xff00ff00, 0);
    flush();
    dump_bitmap("clears: colour, Z", &b);
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0), clear(R3D_CLEAR_COLOR, 0xff800000, 0, 0);
    triangle(0, 0, 80, 60, 0.5f, 0xff00ffff, 0), triangle(20, 0, 70, 60, 0.4f, 0xff00ff00, 0);
    flush();
    dump_bitmap("clears: Z, colour", &b);
    clear(R3D_CLEAR_COLOR | R3D_CLEAR_DEPTH, 0xff204060, 0.45f, 0);
    triangle(0, 0, 80, 60, 0.5f, 0xff00ffff, 0), triangle(20, 0, 70, 60, 0.4f, 0xff00ff00, 0);
    flush();
    dump_bitmap("clears: both at once", &b);
    /* Z only, between drawing of one frame */
    triangle(10, 10, 60, 50, 0.2f, 0xffffff00, 0);
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);
    triangle(30, 5, 60, 50, 0.9f, 0xffff00ff, 0);
    flush();
    dump_bitmap("clears: Z only after drawing", &b);
    /* Z only at the start of a frame, onto what the bitmap shows */
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);
    triangle(0, 30, 90, 30, 0.95f, 0xff808080, 0);
    flush();
    dump_bitmap("clears: Z only first", &b);
    dump_values("clears: Z values", R3D_SPAN_DEPTH, b.width, b.height);
    /* Z only and nothing else: the bitmap stays, also what a program puts there */
    clear(R3D_CLEAR_DEPTH, 0, 0.25f, 0);
    flush();
    submit();
    memset(at(b.address + 20 * b.bytes_per_row), 0x5a, 3 * b.bytes_per_row);
    dump_bitmap("clears: Z only, no drawing", &b);
    dump_values("clears: Z values then", R3D_SPAN_DEPTH, b.width, b.height);
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0), flush();
    triangle(0, 0, 96, 64, 0.95f, 0xffc0c0c0, 0);
    flush();
    dump_bitmap("clears: then drawing", &b);
    /* within the scissor */
    s.enable |= W3D_SCISSOR;
    s.scissor_x = 10, s.scissor_y = 8, s.scissor_width = 40, s.scissor_height = 30;
    state(&s);
    clear(R3D_CLEAR_DEPTH, 0, 0.5f, 0), clear(R3D_CLEAR_COLOR, 0xff00ff80, 0, 0);
    triangle(0, 0, 96, 64, 0.6f, 0xff0000ff, 0);
    flush();
    dump_bitmap("clears: scissor", &b);
    s.scissor_x = s.scissor_y = 0, s.scissor_width = 96, s.scissor_height = 64;
    state(&s);
    clear(R3D_CLEAR_COLOR, 0xff102030, 0, 0), triangle(5, 5, 60, 40, 0.1f, 0xffffffff, 0);
    flush();
    dump_bitmap("clears: scissor as large as the target", &b);
    dump_values("clears: Z values of the scissor", R3D_SPAN_DEPTH, b.width, b.height);
    context(1, 1);
}

static void scene_stencil(void)
{
    struct bitmap b = bitmap(64, 48, RGB16, 32);
    struct r3d_state s = plain_state(SMOOTH | W3D_ZBUFFER | W3D_STENCILBUFFER);
    struct r3d_span *w;

    context(1, 0), target(&b), buffers(1, 1);
    s.stencil_pass = W3D_ST_INCR;
    state(&s);
    clear(R3D_CLEAR_STENCIL, 0, 0, 3), clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);
    triangle(0, 0, 60, 40, 0.5f, 0xffff0000, 0), triangle(10, 5, 50, 40, 0.4f, 0x80ffff00, 0);
    dump_values("stencil: values", R3D_SPAN_STENCIL, b.width, b.height);
    s.stencil_function = W3D_ST_EQUAL, s.stencil_reference = 5, s.stencil_pass = W3D_ST_KEEP;
    s.depth_function = W3D_Z_ALWAYS;
    state(&s);
    triangle(0, 0, 64, 48, 0.5f, 0xffffffff, 0);
    flush();
    dump_bitmap("stencil: drawn where it is 5", &b);
    clear(R3D_CLEAR_STENCIL, 0, 0, 5);
    triangle(0, 20, 64, 28, 0.5f, 0xff00ff00, 0);
    /* values written between two triangles, then more drawing */
    w = command(R3D_WRITE, sizeof(*w) + 16 * 4);
    w->buffer = R3D_SPAN_DEPTH, w->x = 4, w->y = 6, w->count = 16;
    for (int i = 0; i < 16; ++i)
        ((float *)(void *)(w + 1))[i] = (float)i / 16.0f;
    w = command(R3D_WRITE, sizeof(*w) + 16);
    w->buffer = R3D_SPAN_STENCIL, w->x = 20, w->y = 7, w->count = 16, w->stencil_write_mask = 0xff;
    memset(w + 1, 9, 16);
    s.depth_function = W3D_Z_LESS;
    state(&s);
    triangle(0, 0, 64, 30, 0.45f, 0xff0080ff, 0);
    flush();
    dump_bitmap("stencil: spans between drawing", &b);
    dump_values("stencil: Z values", R3D_SPAN_DEPTH, b.width, b.height);
    dump_values("stencil: values then", R3D_SPAN_STENCIL, b.width, b.height);
    /* without the buffers, and with new ones */
    buffers(0, 0), state(&s);
    triangle(30, 0, 30, 30, 0.9f, 0xffff8000, 0);
    buffers(0, 1), state(&s);
    clear(R3D_CLEAR_STENCIL, 0, 0, 5);
    triangle(0, 30, 30, 18, 0.9f, 0xff8000ff, 0);
    buffers(1, 0), state(&s);
    triangle(20, 20, 40, 28, 0.9f, 0xffff00ff, 0);
    flush();
    dump_bitmap("stencil: buffers changed", &b);
    dump_values("stencil: Z values of the new", R3D_SPAN_DEPTH, b.width, b.height);
    context(1, 1);
}

static void scene_regions(void)
{
    struct bitmap b = bitmap(200, 120, RGB16, 0), part = b;
    struct r3d_state s = plain_state(SMOOTH | W3D_SCISSOR);

    /* a window's part of a screen */
    part.address += 20 * b.bytes_per_row + 30 * 2;
    part.width = 100, part.height = 70;
    context(1, 0), target(&part);
    s.scissor_width = 100, s.scissor_height = 70;
    state(&s);
    triangle(-10, -10, 150, 100, 0.5f, 0xff4080c0, 0);
    flush();
    dump_bitmap("regions: a part of a bitmap", &b);
    s.scissor_x = 13, s.scissor_y = 21, s.scissor_width = 31, s.scissor_height = 17;
    state(&s);
    triangle(-10, -10, 150, 100, 0.5f, 0xffc08040, 0);
    s.scissor_x = 60, s.scissor_y = 2, s.scissor_width = 7, s.scissor_height = 60;
    state(&s);
    triangle(-10, -10, 150, 100, 0.5f, 0xff10f040, 0);
    flush();
    dump_bitmap("regions: two scissors", &b);
    clear(R3D_CLEAR_COLOR, 0xffffffff, 0, 0);
    flush();
    dump_bitmap("regions: a scissored clear", &b);
    context(1, 1);
}

/* many batches of one frame: all primitives, textures, states */
static void scene_batches(void)
{
    struct bitmap b = bitmap(256, 192, RGB16, 0);
    struct r3d_state s = plain_state(SMOOTH | W3D_ZBUFFER | W3D_BLENDING);
    uint32_t image = take_noise(32 * 32 * 4, 77), rounds = 0;

    context(1, 0), target(&b), buffers(1, 0), state(&s);
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);
    clear(R3D_CLEAR_COLOR, 0xff000000, 0, 0);
    texture(5, W3D_A8R8G8B8, 32, 32, image, 0, 0, 0, 1);
    texture_params(5, W3D_LINEAR_MIP_LINEAR, W3D_LINEAR);
    texture(6, W3D_R5G6B5, 32, 32, image + 100, 0, 0, 0, 0);
    texture_params(6, W3D_NEAREST, W3D_NEAREST);
    noise_state = 4711;
    for (; rounds < 400; ++rounds) {
        float x = (float)(noise() % 240), y = (float)(noise() % 180), z = (float)(noise() % 1000) / 1000.0f;
        uint32_t color = noise() << 8 ^ noise();
        struct r3d_vertex v[6];

        if (rounds % 5 == 0) {
            s.enable = SMOOTH | W3D_ZBUFFER | (rounds % 2 ? W3D_BLENDING : 0) | (rounds % 3 ? W3D_TEXMAPPING : 0) |
                       (rounds % 7 ? 0 : W3D_FOGGING) | (rounds % 11 ? 0 : W3D_ALPHATEST);
            s.alpha_function = W3D_A_GREATER, s.alpha_reference = 0.4f;
            s.fog_start = 1.0f, s.fog_end = 0.3f, s.fog_color[1] = 0.7f;
            s.texture_env = 1 + rounds / 5 % 4;
            state(&s);
        }
        for (int i = 0; i < 6; ++i)
            v[i] = vertex(x + (float)(noise() % 50), y + (float)(noise() % 50), z, color ^ (uint32_t)i << 21);
        draw(rounds % 9 < 6 ? R3D_TRIANGLES : rounds % 9 - 5, rounds % 13 < 7 ? 5 : 6, 6, v);
    }
    flush();
    dump_bitmap("batches: a frame", &b);
    dump_values("batches: Z values", R3D_SPAN_DEPTH, b.width, b.height);
    texture_free(5), texture_free(6);
    context(1, 1);
}

static void scene_targets(void)
{
    struct bitmap a = bitmap(128, 64, RGB16, 0), b = bitmap(128, 100, RGB16, 0), c = bitmap(80, 40, 14, 12);
    struct r3d_state s = plain_state(SMOOTH | W3D_ZBUFFER);

    context(1, 0), target(&a), buffers(1, 0), state(&s);
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0), clear(R3D_CLEAR_COLOR, 0xff0000ff, 0, 0);
    triangle(0, 0, 100, 60, 0.5f, 0xffff0000, 0);
    target(&b);         /* without a flush: larger, the Z values stay */
    triangle(10, 10, 100, 80, 0.6f, 0xff00ff00, 0);
    target(&a);
    triangle(20, 0, 100, 60, 0.4f, 0xffffff00, 0);
    flush();
    target(&c);
    triangle(0, 0, 100, 60, 0.45f, 0xffff00ff, 0);
    flush();
    target(&b);
    clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);         /* Z only, then the other bitmap */
    target(&a);
    triangle(40, 20, 80, 40, 0.8f, 0xff00ffff, 0);
    flush();
    target(&b);
    triangle(60, 20, 60, 70, 0.8f, 0xffffffff, 0);
    flush();
    dump_bitmap("targets: first", &a);
    dump_bitmap("targets: second", &b);
    dump_bitmap("targets: third", &c);
    dump_values("targets: Z values", R3D_SPAN_DEPTH, b.width, b.height);
    context(1, 1);
}

static void scene_contexts(void)
{
    struct bitmap a = bitmap(128, 64, RGB16, 0), b = bitmap(60, 100, 13, 0);
    struct r3d_state s = plain_state(SMOOTH | W3D_ZBUFFER), t = plain_state(SMOOTH);
    struct r3d_span *w;
    uint32_t reply = take(64);

    context(1, 0), target(&a), buffers(1, 0), state(&s);
    clear(R3D_CLEAR_COLOR | R3D_CLEAR_DEPTH, 0xff202020, 1.0f, 0);
    context(2, 0), target(&b), buffers(0, 0), state(&t);
    /* in turn, without selecting the target again, as another client may */
    for (int i = 0; i < 12; ++i) {
        context(1, 0);
        triangle((float)(8 * i), (float)(2 * i), 40, 40, 0.9f - (float)(i % 5) / 10, 0xff000000 | 0x3569u << i % 9, 0);
        context(2, 0);
        triangle((float)(3 * i), (float)(6 * i), 30, 40, 0.5f, 0xff00ff00 | (uint32_t)i << 20, 0);
        if (i % 4 == 1) {
            context(1, 0);
            w = command(R3D_READ, sizeof(*w));
            w->buffer = R3D_SPAN_DEPTH, w->x = 5, w->y = 9, w->count = 16, w->reply = reply;
            triangle(60, 10, 30, 30, 0.1f, 0xffffffff, 0);
        }
        if (i == 6)
            buffers(0, 0);      /* of context 2, which has none */
        if (i == 8)
            flush();
    }
    context(1, 0), flush();
    dump_bitmap("contexts: first", &a);
    dump("contexts: Z values of a span", reply, 64);
    context(2, 0), flush();
    dump_bitmap("contexts: second", &b);
    /* one goes, another takes its place */
    context(1, 1);
    context(3, 0), target(&a), buffers(1, 0), state(&s);
    triangle(0, 0, 128, 64, 0.5f, 0xffa0b0c0, 0);
    context(2, 0);
    triangle(0, 0, 50, 90, 0.5f, 0xff112233, 0);
    flush();
    context(3, 0), flush();
    dump_bitmap("contexts: third in the first's place", &a);
    dump_bitmap("contexts: second then", &b);
    context(2, 1), context(3, 1);
}

static void scene_textures(void)
{
    static const uint32_t part[4] = {8, 5, 13, 17};
    static const uint32_t texel[W3D_TEXFORMATS] = {0, 1, 2, 2, 3, 2, 4, 1, 1, 2, 1, 4};
    struct bitmap b = bitmap(160, 100, RGB16, 0);
    struct r3d_state s = plain_state(SMOOTH | W3D_TEXMAPPING | W3D_BLENDING);
    char name[64];

    context(1, 0), target(&b);
    s.texture_env = W3D_REPLACE;
    state(&s);
    for (uint32_t f = 1; f < W3D_TEXFORMATS; ++f) {
        uint32_t row = 32 * texel[f], image = take_noise((row + 10) * 32, f);

        texture(f, f, 32, 32, image, f % 2 ? 0 : row + 10, palette, 0, 0);
        triangle(0, 0, 150, 90, 0.5f, 0xffffffff, f);
        /* its memory is the program's again when the batch is done */
        submit();
        for (uint32_t i = 0; i < (row + 10) * 32; ++i)
            at(image)[i] = (uint8_t)noise();
        texture(f, f, 32, 32, image, f % 2 ? row + 10 : 0, palette, part, f % 3 == 0);
        triangle(20, 10, 120, 90, 0.5f, 0xffffffff, f);
        submit();
        memset(at(image), 0x11, (row + 10) * 32);
        if (f % 4 == 0) {
            texture(f, f, 16, 32, image, 0, palette, 0, 0);     /* another size */
            triangle(100, 0, 60, 40, 0.5f, 0xffffffff, f);
        }
        flush();
        snprintf(name, sizeof(name), "textures: format %u", f);
        dump_bitmap(name, &b);
        texture_free(f);
    }
    context(1, 1);
}

static void scene_direct(void)
{
    struct bitmap b = bitmap(128, 80, RGB16, 0);
    struct r3d_state s = plain_state(SMOOTH | W3D_BLENDING);

    context(1, 0), target(&b), state(&s);
    flush();                    /* nothing drawn: nothing written */
    dump_bitmap("direct: a flush alone", &b);
    for (uint32_t i = 0; i < 6; ++i) {
        triangle((float)(10 * i), 5, 60, 70, 0.5f, 0x60ff0000u >> i, 0);
        submit();
        triangle(30, (float)(5 * i), 60, 40, 0.5f, 0x600000ffu << i, 0);
        flush();
        submit();               /* W3D_LockHardware: the program's turn */
        for (uint32_t y = 0; y < b.height; y += 3)
            memset(at(b.address + y * b.bytes_per_row + 20 * i), (int)(0x21 * i + y), 30);
        if (i == 2)
            flush();
    }
    triangle(0, 0, 128, 80, 0.5f, 0x40ffffff, 0);
    flush(), flush();
    dump_bitmap("direct: drawing and writing in turn", &b);
    context(1, 1);
}

/* ---- the GL stream ---- */

static void gl_words(uint32_t function, int n, const uint32_t *words)
{
    uint32_t *k = command(R3D_GL_CALL, (uint32_t)(8 + 4 * n));

    k[0] = function;
    memcpy(k + 2, words, 4 * (size_t)n);
}

static uint32_t bits(float f)
{
    uint32_t v;

    memcpy(&v, &f, 4);
    return v;
}

/* coloured rectangles: glScissor and glClear */
static void gl_box(uint32_t x, uint32_t y, uint32_t w, uint32_t h, float r, float g, float b)
{
    gl_words(GLF_glScissor, 4, (const uint32_t[]){x, y, w, h});
    gl_words(GLF_glClearColor, 4, (const uint32_t[]){bits(r), bits(g), bits(b), bits(0.5f)});
    gl_words(GLF_glClear, 1, (const uint32_t[]){0x4000});
}

static void gl_swap(const struct bitmap *b, int32_t x, int32_t y, uint32_t w, uint32_t h, int32_t sx, int32_t sy)
{
    struct r3d_gl_swap *k = command(R3D_GL_SWAP, sizeof(*k));

    k->address = b->address, k->bytes_per_row = b->bytes_per_row, k->format = b->format;
    k->x = x, k->y = y, k->width = w, k->height = h, k->source_x = sx, k->source_y = sy;
}

static void scene_gl(uint32_t api, const char *which)
{
    struct bitmap w3d = bitmap(100, 60, RGB16, 0);
    struct r3d_gl_context *k = command(R3D_GL_CONTEXT, sizeof(*k));
    struct r3d_gl_current *c;
    struct r3d_state s = plain_state(SMOOTH);
    char name[64];

    k->id = 1, k->api = api, k->flags = R3D_GL_DEPTH | R3D_GL_STENCIL;
    c = command(R3D_GL_CURRENT, sizeof(*c));
    c->id = 1, c->width = 100, c->height = 60;
    gl_words(GLF_glEnable, 1, (const uint32_t[]){0x0C11});      /* GL_SCISSOR_TEST */
    for (unsigned int f = 1; f < FORMATS; ++f)
        for (uint32_t gap = 0; gap < 32; gap += 20) {
            struct bitmap b = bitmap(100, 60, f, gap);

            gl_box(0, 0, 100, 60, 0.1f * (float)(f % 10), 0.4f, 0.6f);
            for (uint32_t i = 0; i < 8; ++i)
                gl_box(9 * i, 6 * i, 20, 12, (float)i / 8, 1 - (float)i / 8, (float)(i * f % 8) / 8);
            gl_swap(&b, 0, 0, 100, 60, 0, 0);
            snprintf(name, sizeof(name), "%s: swap %s +%u", which, formats[f].name, gap);
            dump_bitmap(name, &b);
            gl_swap(&b, 13, 7, 41, 30, 20, 11);
            snprintf(name, sizeof(name), "%s: a part %s +%u", which, formats[f].name, gap);
            dump_bitmap(name, &b);
        }
    /* GL and Warp3D in turn */
    context(1, 0), target(&w3d), state(&s);
    for (uint32_t i = 0; i < 6; ++i) {
        triangle((float)(10 * i), 0, 40, 50, 0.5f, 0xffff8000 >> i, 0);
        gl_box(5 * i, 40, 30, 10, 1, 0, (float)i / 6);
        if (i == 3)
            submit();
    }
    flush();
    snprintf(name, sizeof(name), "%s in turn: Warp3D", which);
    dump_bitmap(name, &w3d);
    gl_swap(&w3d, 0, 0, 100, 60, 0, 0);
    triangle(0, 0, 100, 60, 0.5f, 0xff008000, 0);
    flush();
    snprintf(name, sizeof(name), "%s in turn: both in one bitmap", which);
    dump_bitmap(name, &w3d);
    context(1, 1);
    k = command(R3D_GL_CONTEXT, sizeof(*k));
    k->id = 1, k->destroy = 1;
    submit();
}

/* ---- the fixed scenes for counting ------------------------------------------------------ */

static void count_start(unsigned int frames, struct timespec *from)
{
    submit();
#ifndef WITHOUT_COUNTS
    memset(&render3d_counts, 0, sizeof(render3d_counts));
    render3d_count_frames = frames;
#endif
    clock_gettime(CLOCK_MONOTONIC, from);
}

static void count_end(unsigned int frames, const struct timespec *from)
{
    struct timespec to;
    double ms;

    clock_gettime(CLOCK_MONOTONIC, &to);
    ms = (double)(to.tv_sec - from->tv_sec) * 1e3 + (double)(to.tv_nsec - from->tv_nsec) / 1e6;
    printf("# %u frames in %.1f ms, %.2f ms each\n", frames, ms, ms / frames);
}

/* A 640x480x16 screen: Z cleared, then the colours, or, with "over", not
 * the colours: drawn over what the bitmap shows. 1000 single triangles in
 * 100 groups of their own state, a texture updated in part. */
static void count(unsigned int frames, int over)
{
    static const uint32_t part[4] = {0, 0, 32, 16};
    struct bitmap b = bitmap(640, 480, RGB16, 0);
    struct r3d_state s = plain_state(SMOOTH | W3D_ZBUFFER | W3D_TEXMAPPING);
    uint32_t image = take_noise(64 * 64 * 2, 99);
    struct timespec from;

    context(1, 0), target(&b), buffers(1, 0);
    for (uint32_t t = 1; t <= 4; ++t)
        texture(t, W3D_R5G6B5, 64, 64, image, 0, 0, 0, 0);
    clear(R3D_CLEAR_COLOR | R3D_CLEAR_DEPTH, 0, 1.0f, 0);
    flush();
    count_start(frames, &from);
    for (unsigned int frame = 0; frame < frames; ++frame) {
        noise_state = 5;
        clear(R3D_CLEAR_DEPTH, 0, 1.0f, 0);
        if (!over)
            clear(R3D_CLEAR_COLOR, 0xff000040, 0, 0);
        texture(1, W3D_R5G6B5, 64, 64, image, 0, 0, part, 0);
        for (uint32_t i = 0; i < 1000; ++i) {
            if (i % 10 == 0) {
                s.texture_env = i % 20 ? W3D_REPLACE : W3D_MODULATE;
                state(&s);
            }
            triangle((float)(noise() % 620), (float)(noise() % 460), 20, 20, (float)(i % 97) / 97.0f, noise(),
                     1 + i / 10 % 4);
        }
        flush();
        submit();
    }
    count_end(frames, &from);
    dump_bitmap(over ? "counted: drawn over the bitmap" : "counted: colours cleared", &b);
    context(1, 1);
    submit();
}

/* The GL libraries: 500 clears of small boxes and a buffer swap. */
static void count_gl(unsigned int frames)
{
    struct bitmap b = bitmap(640, 480, RGB16, 0);
    struct r3d_gl_context *k = command(R3D_GL_CONTEXT, sizeof(*k));
    struct r3d_gl_current *c;
    struct timespec from;

    k->id = 1, k->api = R3D_GL_API_COMPAT;
    c = command(R3D_GL_CURRENT, sizeof(*c));
    c->id = 1, c->width = 640, c->height = 480;
    gl_words(GLF_glEnable, 1, (const uint32_t[]){0x0C11});      /* GL_SCISSOR_TEST */
    count_start(frames, &from);
    for (unsigned int frame = 0; frame < frames; ++frame) {
        noise_state = 6;
        for (uint32_t i = 0; i < 500; ++i)
            gl_box(noise() % 620, noise() % 460, 20, 20, (float)(i % 7) / 7, (float)(i % 5) / 5, (float)(i % 3) / 3);
        gl_swap(&b, 0, 0, 640, 480, 0, 0);
        submit();
    }
    count_end(frames, &from);
    dump_bitmap("counted: GL", &b);
}

int main(int argc, char **argv)
{
    EGLDisplay display;
    EGLint major, minor;
    char why[256];
    int serve = 0;
    unsigned int frames = 0;

    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--serve"))
            serve = 1;
        else if (!strcmp(argv[i], "--counts") && i + 1 < argc)
            frames = (unsigned int)atoi(argv[++i]);
        else
            die("unknown argument");
    setvbuf(stdout, 0, _IOLBF, 0);
    if (mmap(at(AMIGA), AMIGA_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1,
             0) != at(AMIGA))
        die("the memory cannot be had at its address");
    display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor))
        die("no surfaceless EGL display");
    render3d_gl21 = getenv("R3D_GL21") != 0;    /* the renderer's OpenGL 2.1 side */
    if (serve) {
        doorbell.work.address = AMIGA;
        doorbell.work.size = RING_BYTES;
        doorbell.work.generation = 1;
        doorbell.work.pid = (uint32_t)getpid();
        if (render3d_serve_start(display))
            die("the server does not start");
    } else {
        renderer = render3d_new(display, why, sizeof(why));
        if (!renderer)
            die(why);
        printf("# %s\n", (const char *)glGetString(GL_VERSION));
    }
    palette = take_noise(1024, 3);
    scene_formats();
    scene_clears();
    scene_stencil();
    scene_regions();
    scene_batches();
    scene_targets();
    scene_contexts();
    scene_textures();
    scene_direct();
    scene_gl(R3D_GL_API_COMPAT, "GL");
    scene_gl(R3D_GL_API_ES3, "ES");
    if (frames)
        count(frames, 0), count(frames, 1), count_gl(frames);
    return 0;
}
