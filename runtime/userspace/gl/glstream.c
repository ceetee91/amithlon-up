/* SPDX-License-Identifier: GPL-2.0-only */
/* OpenGL from the Amiga's GL libraries (see glstream.h and
 * include/amithlon_gl_ring.h).
 *
 * Every Amiga GL context is an EGL context without a surface. It draws
 * into a framebuffer object the size the library gives (R3D_GL_CURRENT),
 * and R3D_GL_SWAP writes that picture into a bitmap in Amiga memory, rows
 * turned over (GL counts them from the bottom).
 *
 * The client copied and converted the arrays of a call already; images
 * come in the byte order of the 68k program, and GL turns them round
 * itself: the compatibility contexts start with GL_UNPACK_SWAP_BYTES and
 * GL_PACK_SWAP_BYTES set, and the program's own setting of those is
 * turned over on the way.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "../../include/amithlon_gl_ring.h"
#include "glstream.h"
#include "glstream_internal.h"

#define CONTEXTS 33

struct es_state;
struct glcontext;
static void es_free(struct glcontext *c);
static struct es_state *es_new(void);
static const void *es_pixel_offset(struct glstream_call *s, int pack, uint32_t unit, uint32_t offset, uint32_t bytes);
static void sync_forget(struct glstream_call *s, uint32_t id);
static void outs_done(struct glstream_call *s);

struct glcontext {
    struct es_state *es;            /* OpenGL ES contexts: buffers and attributes */
    EGLContext egl;
    uint32_t api, flags;
    GLuint framebuffer, color, depth_stencil;
    GLsizei width, height;
    unsigned int enabled_arrays;    /* bit per array kind, as the host has them */
    /* glSelectBuffer / glFeedbackBuffer: the renderer's buffer and where it goes */
    void *select;
    uint32_t select_bytes, select_address;
};

struct glstream {
    EGLDisplay display;
    EGLContext home;
    struct glcontext contexts[CONTEXTS];
    struct glcontext *current;      /* the context of the R3D_GL_CALLs */
    GLsync syncs[GLSTREAM_SYNCS];   /* by number - 1 */
    int away;                       /* a GL context is current, not home */
    void *blocks[64];
    int n_blocks;
    int loaded;
    unsigned long calls, unknown;
    unsigned char seen[(GLF_COUNT + 7) / 8];    /* functions logged once */
    int image_logs;
    int said_es30;
};

static void arena_reset(struct glstream *gs);

static void *get_proc(const char *name)
{
    return (void *)eglGetProcAddress(name);
}

struct glstream *glstream_new(EGLDisplay display, EGLContext home)
{
    struct glstream *gs = calloc(1, sizeof(*gs));

    if (!gs)
        return 0;
    gs->display = display;
    gs->home = home;
    return gs;
}

static void context_end(struct glstream *gs, struct glcontext *c)
{
    if (!c->egl)
        return;
    eglMakeCurrent(gs->display, EGL_NO_SURFACE, EGL_NO_SURFACE, c->egl);
    if (c->framebuffer)
        gl.glDeleteFramebuffers(1, &c->framebuffer);
    if (c->color)
        gl.glDeleteRenderbuffers(1, &c->color);
    if (c->depth_stencil)
        gl.glDeleteRenderbuffers(1, &c->depth_stencil);
    eglMakeCurrent(gs->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(gs->display, c->egl);
    free(c->select);
    es_free(c);
    memset(c, 0, sizeof(*c));
    gs->away = 1;
}

void glstream_leave(struct glstream *gs)
{
    if (!gs || !gs->away)
        return;
    eglMakeCurrent(gs->display, EGL_NO_SURFACE, EGL_NO_SURFACE, gs->home);
    gs->away = 0;
}

int glstream_away(const struct glstream *gs)
{
    return gs && gs->away;
}

void glstream_reset(struct glstream *gs)
{
    if (!gs)
        return;
    for (int i = 0; i < CONTEXTS; ++i)
        context_end(gs, &gs->contexts[i]);
    gs->current = 0;
    glstream_leave(gs);
}

void glstream_free(struct glstream *gs)
{
    if (!gs)
        return;
    glstream_reset(gs);
    arena_reset(gs);
    free(gs);
}

static int enter(struct glstream *gs, struct glcontext *c)
{
    if (!eglMakeCurrent(gs->display, EGL_NO_SURFACE, EGL_NO_SURFACE, c->egl)) {
        render3d_log("GL: a context cannot be made current (0x%x)\n", eglGetError());
        return -1;
    }
    gs->away = 1;
    return 0;
}

/* ---- per call memory: blocks that the end of the command frees ---- */

#define BLOCKS 64

static void *arena_take(struct glstream *gs, size_t bytes)
{
    void *p;

    if (gs->n_blocks == BLOCKS)
        return 0;
    p = malloc(bytes ? bytes : 1);
    if (p)
        gs->blocks[gs->n_blocks++] = p;
    return p;
}

static void arena_reset(struct glstream *gs)
{
    while (gs->n_blocks)
        free(gs->blocks[--gs->n_blocks]);
}

static void swap_values(uint8_t *data, uint32_t bytes, uint32_t unit)
{
    if (unit < 2)
        return;
    for (uint32_t i = 0; i + unit <= bytes; i += unit)
        for (uint32_t k = 0; k < unit / 2; ++k) {
            uint8_t t = data[i + k];

            data[i + k] = data[i + unit - 1 - k];
            data[i + unit - 1 - k] = t;
        }
}

const void *in_array(struct glstream_call *s, const uint8_t **p)
{
    uint32_t bytes = take_u32(p), unit = take_u32(p);

    if ((bytes & R3D_GL_OFFSET) == R3D_GL_OFFSET)
        return es_pixel_offset(s, 0, unit, take_u32(p), bytes & R3D_GL_BYTES);
    if (bytes & R3D_GL_NULL)
        return 0;
    if (bytes & R3D_GL_BY_ADDRESS) {
        uint32_t address = take_u32(p);
        uint8_t *data;

        bytes &= R3D_GL_BYTES;
        data = arena_take(s->gs, bytes ? bytes : 1);
        if (!data || s->memory->read(s->memory->self, address, data, bytes)) {
            s->bad = 1;
            return 0;
        }
        swap_values(data, bytes, unit);
        return data;
    }
    {
        const uint8_t *data = *p;

        *p += (bytes + 3) & ~3u;
        if (*p > s->end) {
            s->bad = 1;
            return 0;
        }
        return data;
    }
}

void *out_array(struct glstream_call *s, const uint8_t **p)
{
    uint32_t bytes = take_u32(p), unit = take_u32(p), where = take_u32(p);
    struct glstream_out *o;
    size_t room;

    if ((bytes & R3D_GL_OFFSET) == R3D_GL_OFFSET)
        return (void *)es_pixel_offset(s, 1, unit, where, bytes & R3D_GL_BYTES);
    if (bytes & R3D_GL_NULL)
        return 0;
    if (s->n_outs == GLSTREAM_OUTS) {
        s->bad = 1;
        return 0;
    }
    o = &s->outs[s->n_outs++];
    o->by_address = (bytes & R3D_GL_BY_ADDRESS) != 0;
    o->bytes = bytes & R3D_GL_BYTES;
    o->unit = unit;
    o->address = o->by_address ? where : s->reply + where;
    /* room for more than asked: a query may answer with more values than
     * the client's tables expect */
    room = o->bytes < 1024 ? 1024 : o->bytes;
    o->data = arena_take(s->gs, room);
    if (!o->data) {
        s->bad = 1;
        s->n_outs--;
        return 0;
    }
    memset(o->data, 0, room);
    /* an image goes back over what is there: the parts GL does not write
     * (padding, skipped pixels) stay as they were */
    if (o->by_address && unit == 0 && s->memory->read(s->memory->self, o->address, o->data, o->bytes))
        s->bad = 1;
    return o->data;
}

void result(struct glstream_call *s, uint64_t value)
{
    if (s->reply)
        s->memory->write(s->memory->self, s->reply, &value, 8);
}

static void outs_done(struct glstream_call *s)
{
    for (int i = 0; i < s->n_outs; ++i) {
        struct glstream_out *o = &s->outs[i];

        if (o->by_address)
            swap_values(o->data, o->bytes, o->unit);    /* big-endian in Amiga memory */
        s->memory->write(s->memory->self, o->address, o->data, o->bytes);
    }
}

/* ---- contexts ---- */

static int context_command(struct glstream *gs, const struct r3d_gl_context *k)
{
    struct glcontext *c, *share = 0;
    EGLint compat[] = {EGL_NONE};
    /* ES 2 programs too: ES 3 has all of ES 2 */
    EGLint es31[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
    EGLint es30[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};

    if (k->id == 0 || k->id >= CONTEXTS)
        return -1;
    c = &gs->contexts[k->id];
    if (k->destroy) {
        if (gs->current == c)
            gs->current = 0;
        context_end(gs, c);
        return 0;
    }
    if (c->egl)
        context_end(gs, c);
    if (k->api != R3D_GL_API_COMPAT && k->api != R3D_GL_API_ES2 && k->api != R3D_GL_API_ES3) {
        render3d_log("GL: there is no API %u\n", k->api);
        return -1;
    }
    if (k->share && k->share < CONTEXTS && gs->contexts[k->share].egl)
        share = &gs->contexts[k->share];
    if (!eglBindAPI(k->api == R3D_GL_API_COMPAT ? EGL_OPENGL_API : EGL_OPENGL_ES_API)) {
        render3d_log("GL: the API cannot be had (0x%x)\n", eglGetError());
        return -1;
    }
    c->egl = eglCreateContext(gs->display, EGL_NO_CONFIG_KHR, share ? share->egl : EGL_NO_CONTEXT,
                              k->api == R3D_GL_API_COMPAT ? compat : es31);
    if (!c->egl && k->api != R3D_GL_API_COMPAT) {
        /* a chip with ES 3.0 only (Intel's Sandy Bridge); ogles3.library asks
         * the context for its version before it promises 3.1 */
        c->egl = eglCreateContext(gs->display, EGL_NO_CONFIG_KHR, share ? share->egl : EGL_NO_CONTEXT, es30);
        if (c->egl && !gs->said_es30++)
            render3d_log("GL: no OpenGL ES 3.1 here; 3.0 it is\n");
    }
    eglBindAPI(EGL_OPENGL_ES_API);  /* as the Warp3D renderer has it */
    if (!c->egl) {
        render3d_log("GL: no context for API %u (0x%x)\n", k->api, eglGetError());
        return -1;
    }
    c->api = k->api;
    c->flags = k->flags;
    if (c->api != R3D_GL_API_COMPAT && !(c->es = es_new()))
        return -1;
    if (enter(gs, c))
        return -1;
    if (!gs->loaded) {
        gl_load(get_proc);
        gs->loaded = 1;
    }
    if (c->api == R3D_GL_API_COMPAT) {
        gl.glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_TRUE);
        gl.glPixelStorei(GL_PACK_SWAP_BYTES, GL_TRUE);
    }
    render3d_log("GL: context %u: %s, %s\n", k->id, (const char *)gl.glGetString(GL_VERSION),
                 (const char *)gl.glGetString(GL_RENDERER));
    return 0;
}

static int framebuffer(struct glcontext *c, GLsizei width, GLsizei height)
{
    if (c->framebuffer && c->width == width && c->height == height)
        return 0;
    render3d_log("GL: a picture of %dx%d\n", (int)width, (int)height);
    if (!c->framebuffer)
        gl.glGenFramebuffers(1, &c->framebuffer);
    if (!c->color)
        gl.glGenRenderbuffers(1, &c->color);
    gl.glBindRenderbuffer(GL_RENDERBUFFER, c->color);
    gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
    gl.glBindFramebuffer(GL_FRAMEBUFFER, c->framebuffer);
    gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c->color);
    if (c->flags & (R3D_GL_DEPTH | R3D_GL_STENCIL)) {
        if (!c->depth_stencil)
            gl.glGenRenderbuffers(1, &c->depth_stencil);
        gl.glBindRenderbuffer(GL_RENDERBUFFER, c->depth_stencil);
        gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
        gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, c->depth_stencil);
    }
    if (gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        render3d_log("GL: the framebuffer (%dx%d) is not complete\n", width, height);
        return -1;
    }
    if (c->api == R3D_GL_API_COMPAT) {
        gl.glDrawBuffer(GL_COLOR_ATTACHMENT0);
        gl.glReadBuffer(GL_COLOR_ATTACHMENT0);
    }
    /* a new framebuffer starts cleared, as a new window does */
    gl.glClearColor(0, 0, 0, 0);
    gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    if (!c->width)
        gl.glViewport(0, 0, width, height);     /* GL's first viewport is the drawable */
    c->width = width;
    c->height = height;
    return 0;
}

static int current_command(struct glstream *gs, const struct r3d_gl_current *k)
{
    struct glcontext *c;
    GLint clear[4], viewport[4];

    if (k->id == 0) {
        gs->current = 0;
        return 0;
    }
    if (k->id >= CONTEXTS || !gs->contexts[k->id].egl) {
        gs->current = 0;    /* one that could not be made: its calls are not for the context before */
        return -1;
    }
    c = &gs->contexts[k->id];
    if (enter(gs, c))
        return -1;
    gs->current = c;
    if (!k->width || !k->height)
        return 0;
    if (c->framebuffer && (c->width != (GLsizei)k->width || c->height != (GLsizei)k->height)) {
        /* keep the program's clear colour and viewport over the new buffer */
        gl.glGetIntegerv(GL_VIEWPORT, viewport);
        gl.glGetIntegerv(GL_COLOR_CLEAR_VALUE, clear);
        if (framebuffer(c, (GLsizei)k->width, (GLsizei)k->height))
            return -1;
        gl.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        gl.glClearColor(clear[0] / 2147483647.0f, clear[1] / 2147483647.0f, clear[2] / 2147483647.0f,
                        clear[3] / 2147483647.0f);
        return 0;
    }
    return framebuffer(c, (GLsizei)k->width, (GLsizei)k->height);
}

/* ---- presenting ---- */

static int swap_command(struct glstream *gs, const struct r3d_memory *memory, const struct r3d_gl_swap *k)
{
    struct glcontext *c = gs->current;
    GLint pack[5];
    static const GLenum pack_names[5] = {GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS,
                                         GL_PACK_SKIP_PIXELS, GL_PACK_SWAP_BYTES};
    uint8_t *rgba, *row;
    unsigned int bpp;
    uint32_t rows;
    GLint read_framebuffer = c ? (GLint)c->framebuffer : 0;

    if (!c || !c->framebuffer || !k->width || !k->height)
        return -1;
    bpp = render3d_pack_rgba(k->format, 0, 0, 0);
    /* in one piece if the rows follow each other without a gap (see
     * render3d.c, piece_rows) */
    rows = bpp && (size_t)k->width * bpp == k->bytes_per_row ? k->height : 1;
    rgba = arena_take(gs, (size_t)k->width * k->height * 4 + (size_t)k->width * 4 * rows);
    if (!rgba)
        return -1;
    row = rgba + (size_t)k->width * k->height * 4;
    for (int i = 0; i < 5; ++i)
        gl.glGetIntegerv(pack_names[i], &pack[i]);
    gl.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_framebuffer);
    gl.glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    gl.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    gl.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    if (c->api == R3D_GL_API_COMPAT)
        gl.glPixelStorei(GL_PACK_SWAP_BYTES, GL_FALSE);
    gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, c->framebuffer);
    gl.glReadPixels(k->source_x, k->source_y, (GLsizei)k->width, (GLsizei)k->height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    render3d_counts.readbacks++;
    render3d_counts.readback_bytes += (unsigned long)k->width * k->height * 4;
    gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_framebuffer);
    for (int i = 0; i < 5; ++i)
        if (i < 4 || c->api == R3D_GL_API_COMPAT)
            gl.glPixelStorei(pack_names[i], pack[i]);
    if (!bpp) {
        render3d_log("GL: no pixel format 0x%x to show the picture in\n", k->format);
        return -1;
    }
    for (uint32_t y = 0; y < k->height; y += rows) {
        for (uint32_t i = 0; i < rows; ++i)
            render3d_pack_rgba(k->format, rgba + (size_t)(k->height - 1 - y - i) * k->width * 4,
                               row + (size_t)k->width * bpp * i, k->width);
        render3d_counts.writes++;
        if (memory->write(memory->self, k->address + (uint32_t)(k->y + (int32_t)y) * k->bytes_per_row +
                                            (uint32_t)k->x * bpp, row, (size_t)k->width * bpp * rows))
            return -1;
    }
    render3d_counts.frames++;
    return 0;
}

/* amithlon.gl_trace=N on the kernel's command line: the first N calls are
 * all logged, not only each function's first */
static int trace_all(void)
{
    static long left = -1;

    if (left < 0) {
        FILE *f = fopen("/proc/cmdline", "r");
        char line[1024] = "";
        const char *at;

        left = 0;
        if (f) {
            if (fgets(line, sizeof(line), f) && (at = strstr(line, "amithlon.gl_trace=")))
                left = strtol(at + 18, 0, 10);
            fclose(f);
        }
    }
    if (!left)
        return 0;
    left--;
    return 1;
}

/* ---- calls ---- */

static const GLenum array_caps[] = {GL_VERTEX_ARRAY, GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_INDEX_ARRAY,
                                    GL_EDGE_FLAG_ARRAY};

/* xDrawArrays and xDrawElements: the client's arrays, then the draw. The
 * arrays start at element "first". */
static void set_arrays(struct glstream_call *s, struct glcontext *c, const uint8_t **p, uint32_t first)
{
    uint32_t n = take_u32(p);
    unsigned int wanted = 0;

    for (uint32_t i = 0; i < n && !s->bad; ++i) {
        uint32_t kind = take_u32(p), size = take_u32(p), type = take_u32(p), stride = take_u32(p);
        const uint8_t *data = in_array(s, p);
        const uint8_t *base;

        if (!data || kind >= 13)
            continue;
        base = data - (size_t)first * stride;
        wanted |= 1u << kind;
        switch (kind) {
        case 0: gl.glVertexPointer((GLint)size, type, (GLsizei)stride, base); break;
        case 1: gl.glNormalPointer(type, (GLsizei)stride, base); break;
        case 2: gl.glColorPointer((GLint)size, type, (GLsizei)stride, base); break;
        case 3: gl.glIndexPointer(type, (GLsizei)stride, base); break;
        case 4: gl.glEdgeFlagPointer((GLsizei)stride, base); break;
        default:
            gl.glClientActiveTexture(GL_TEXTURE0 + kind - 5);
            gl.glTexCoordPointer((GLint)size, type, (GLsizei)stride, base);
            break;
        }
    }
    for (unsigned int kind = 0; kind < 13; ++kind) {
        unsigned int bit = 1u << kind;

        if ((wanted & bit) == (c->enabled_arrays & bit))
            continue;
        if (kind >= 5)
            gl.glClientActiveTexture(GL_TEXTURE0 + kind - 5);
        if (wanted & bit)
            gl.glEnableClientState(kind < 5 ? array_caps[kind] : GL_TEXTURE_COORD_ARRAY);
        else
            gl.glDisableClientState(kind < 5 ? array_caps[kind] : GL_TEXTURE_COORD_ARRAY);
    }
    c->enabled_arrays = wanted;
}

static void pseudo_draw_arrays(struct glstream_call *s, struct glcontext *c, const uint8_t *p)
{
    uint32_t mode = take_u32(&p), first = take_u32(&p), count = take_u32(&p);

    set_arrays(s, c, &p, first);
    if (!s->bad)
        gl.glDrawArrays(mode, (GLint)first, (GLsizei)count);
}

static void pseudo_draw_elements(struct glstream_call *s, struct glcontext *c, const uint8_t *p)
{
    uint32_t mode = take_u32(&p), count = take_u32(&p), type = take_u32(&p), low = take_u32(&p);
    const void *indices = in_array(s, &p);

    set_arrays(s, c, &p, low);
    if (!s->bad && indices)
        gl.glDrawElements(mode, (GLsizei)count, type, indices);
}

static GLenum fbo_buffer(GLenum mode)
{
    switch (mode) {
    case GL_NONE:
        return GL_NONE;
    default:    /* FRONT, BACK, LEFT, FRONT_AND_BACK, AUXi: the one picture there is */
        return GL_COLOR_ATTACHMENT0;
    }
}


/* ---- OpenGL ES: buffers and vertex attributes ---- */

/* A buffer's contents come as the program wrote them, big-endian, and have
 * no type until something reads them: the renderer keeps them so (the
 * shadow) and gives GL a copy with the values of each way they are read
 * (offset, stride, size of a value, values a vertex; a count of 0: to the
 * end) turned round. What the GPU writes into a buffer (transform feedback,
 * shaders' storage, pixels read) is taken back into the shadow before the
 * buffer is changed or read. */
#define ES_ATTRIBS 16
#define ES_SWAPS 16
#define ES_INDEXED 16

struct es_swap {
    uint32_t offset, stride, unit, count;
};

struct es_buffer {
    struct es_buffer *next;
    GLuint name;
    uint8_t *shadow;
    size_t size;
    int dirty;                  /* GL's copy is not the shadow's */
    int gpu_written;            /* the GPU may have written GL's copy */
    struct es_swap swaps[ES_SWAPS];
    int n_swaps;
};

struct es_attrib {
    int enabled, integer;
    GLint size;
    GLenum type;
    GLboolean normalized;
    GLsizei stride;
    uint32_t offset, divisor;
    GLuint buffer;
};

struct es_vao {
    struct es_vao *next;
    GLuint name;
    GLuint element_buffer;
    struct es_attrib attribs[ES_ATTRIBS];
};

/* the buffer bindings the renderer follows */
enum es_target {
    T_ARRAY, T_PACK, T_UNPACK, T_UNIFORM, T_COPY_READ, T_COPY_WRITE, T_FEEDBACK, T_DRAW_INDIRECT,
    T_DISPATCH_INDIRECT, T_STORAGE, T_ATOMIC, T_COUNT
};

/* the indexed ones */
enum es_indexed { I_UNIFORM, I_FEEDBACK, I_STORAGE, I_ATOMIC, I_COUNT };

struct es_state {
    GLuint bound[T_COUNT];
    GLuint indexed[I_COUNT][ES_INDEXED];
    struct es_vao vao0, *vao, *vaos;
    struct es_buffer *buffers[64];
    GLuint scratch[ES_ATTRIBS], scratch_elements;
    GLuint draw_framebuffer, read_framebuffer;      /* the program's: 0 the picture */
};

static int es_target_of(GLenum target)
{
    switch (target) {
    case GL_ARRAY_BUFFER: return T_ARRAY;
    case GL_PIXEL_PACK_BUFFER: return T_PACK;
    case GL_PIXEL_UNPACK_BUFFER: return T_UNPACK;
    case GL_UNIFORM_BUFFER: return T_UNIFORM;
    case GL_COPY_READ_BUFFER: return T_COPY_READ;
    case GL_COPY_WRITE_BUFFER: return T_COPY_WRITE;
    case GL_TRANSFORM_FEEDBACK_BUFFER: return T_FEEDBACK;
    case GL_DRAW_INDIRECT_BUFFER: return T_DRAW_INDIRECT;
    case GL_DISPATCH_INDIRECT_BUFFER: return T_DISPATCH_INDIRECT;
    case GL_SHADER_STORAGE_BUFFER: return T_STORAGE;
    case GL_ATOMIC_COUNTER_BUFFER: return T_ATOMIC;
    default: return -1;
    }
}

static int es_indexed_of(GLenum target)
{
    switch (target) {
    case GL_UNIFORM_BUFFER: return I_UNIFORM;
    case GL_TRANSFORM_FEEDBACK_BUFFER: return I_FEEDBACK;
    case GL_SHADER_STORAGE_BUFFER: return I_STORAGE;
    case GL_ATOMIC_COUNTER_BUFFER: return I_ATOMIC;
    default: return -1;
    }
}

static void vao_init(struct es_vao *v, GLuint name)
{
    memset(v, 0, sizeof(*v));
    v->name = name;
    for (int i = 0; i < ES_ATTRIBS; ++i) {
        v->attribs[i].size = 4;
        v->attribs[i].type = GL_FLOAT;
    }
}

static struct es_state *es_new(void)
{
    struct es_state *es = calloc(1, sizeof(struct es_state));

    if (es) {
        vao_init(&es->vao0, 0);
        es->vao = &es->vao0;
    }
    return es;
}

static void es_free(struct glcontext *c)
{
    struct es_state *es = c->es;

    if (!es)
        return;
    for (int i = 0; i < 64; ++i)
        while (es->buffers[i]) {
            struct es_buffer *b = es->buffers[i];

            es->buffers[i] = b->next;
            free(b->shadow);
            free(b);
        }
    while (es->vaos) {
        struct es_vao *v = es->vaos;

        es->vaos = v->next;
        free(v);
    }
    free(es);
    c->es = 0;
}

static struct es_buffer *es_buffer(struct es_state *es, GLuint name, int make)
{
    struct es_buffer **slot = &es->buffers[name % 64], *b;

    if (!name)
        return 0;
    for (b = *slot; b; b = b->next)
        if (b->name == name)
            return b;
    if (!make || !(b = calloc(1, sizeof(*b))))
        return 0;
    b->name = name;
    b->next = *slot;
    *slot = b;
    return b;
}

static GLuint es_bound(struct es_state *es, GLenum target)
{
    int t = es_target_of(target);

    if (target == GL_ELEMENT_ARRAY_BUFFER)
        return es->vao->element_buffer;
    return t < 0 ? 0 : es->bound[t];
}

static unsigned int es_type_bytes(GLenum type)
{
    switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
    case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_HALF_FLOAT: case 0x8D61: return 2;     /* HALF_FLOAT_OES */
    default: return 4;  /* int, unsigned int, float, fixed, 2_10_10_10 */
    }
}

/* Every value of the buffer is turned round once, however many ways of
 * reading it cover it: positions and then normals in one buffer, or two
 * ranges of indices, used to be swapped by each way from its offset to the
 * buffer's end, and so twice where two of them met. Where two ways disagree
 * about a byte, the later one (the draw at hand) has it. */
static void es_swap_all(struct es_buffer *b, uint8_t *data)
{
    uint8_t *taken = b->n_swaps > 1 ? calloc(1, b->size) : 0;

    for (int i = b->n_swaps - 1; i >= 0; --i) {
        const struct es_swap *w = &b->swaps[i];
        size_t run = w->count ? (size_t)w->count * w->unit : (b->size > w->offset ? b->size - w->offset : 0);
        size_t stride = w->stride && w->count ? w->stride : 0;

        for (size_t at = w->offset; at + run <= b->size && run; at += stride) {
            if (!taken)
                swap_values(data + at, (uint32_t)run, w->unit);
            else
                for (size_t p = at; p + w->unit <= at + run; p += w->unit) {
                    uint32_t k;

                    for (k = 0; k < w->unit && !taken[p + k]; ++k)
                        ;
                    if (k < w->unit)
                        continue;
                    memset(taken + p, 1, w->unit);
                    swap_values(data + p, w->unit, w->unit);
                }
            if (!stride)
                break;
        }
        if (b->n_swaps > 1 && !taken)
            break;      /* no memory: the latest way alone */
    }
    free(taken);
}

/* What the GPU wrote, back into the shadow (big-endian again) */
static void es_refresh(struct es_buffer *b)
{
    const uint8_t *gpu;

    if (!b || !b->gpu_written || !b->size)
        return;
    b->gpu_written = 0;
    gl.glBindBuffer(GL_COPY_READ_BUFFER, b->name);
    gpu = gl.glMapBufferRange ? gl.glMapBufferRange(GL_COPY_READ_BUFFER, 0, (GLsizeiptr)b->size, GL_MAP_READ_BIT) : 0;
    if (gpu) {
        memcpy(b->shadow, gpu, b->size);
        gl.glUnmapBuffer(GL_COPY_READ_BUFFER);
        es_swap_all(b, b->shadow);
    }
    gl.glBindBuffer(GL_COPY_READ_BUFFER, 0);
}

/* a way to read the buffer: values to turn round when it goes to GL */
static void es_need(struct es_buffer *b, uint32_t offset, uint32_t stride, uint32_t unit, uint32_t count)
{
    struct es_swap w = {offset, count ? (stride ? stride : unit * count) : 0, unit, count};

    if (!b || unit < 2)
        return;
    for (int i = 0; i < b->n_swaps; ++i) {
        struct es_swap *e = &b->swaps[i];

        if (!memcmp(e, &w, sizeof(w)))
            return;
        /* the same layout from another place in step with it (a second mesh,
         * another range of indices): one way that begins at the lower of the two */
        if (e->unit == w.unit && e->stride == w.stride && e->count == w.count && w.stride &&
            e->offset % w.stride == w.offset % w.stride) {
            if (w.offset < e->offset) {
                es_refresh(b);
                e->offset = w.offset;
                b->dirty = 1;
            }
            return;
        }
    }
    es_refresh(b);
    if (b->n_swaps == ES_SWAPS)
        memmove(b->swaps, b->swaps + 1, sizeof(w) * (ES_SWAPS - 1)), b->n_swaps--;
    b->swaps[b->n_swaps++] = w;
    b->dirty = 1;
}

/* GL's copy of the buffer, if the shadow or the ways it is read changed */
static void es_upload(struct es_buffer *b)
{
    uint8_t *copy;

    if (!b || !b->dirty || !b->size)
        return;
    b->dirty = 0;
    copy = malloc(b->size);
    if (!copy)
        return;
    memcpy(copy, b->shadow, b->size);
    es_swap_all(b, copy);
    gl.glBindBuffer(GL_COPY_WRITE_BUFFER, b->name);
    gl.glBufferSubData(GL_COPY_WRITE_BUFFER, 0, (GLsizeiptr)b->size, copy);
    gl.glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    free(copy);
}

/* The buffers that shaders write may have changed after a draw or a dispatch */
static void es_after_gpu(struct es_state *es)
{
    for (int k = I_STORAGE; k <= I_ATOMIC; ++k)
        for (int i = 0; i < ES_INDEXED; ++i) {
            struct es_buffer *b = es_buffer(es, es->indexed[k][i], 0);

            if (b)
                b->gpu_written = 1;
        }
}

/* An image call's pixel buffer: its values swapped as the image's type says
 * (packing: the GPU writes it); the offset as GL takes it */
static const void *es_pixel_offset(struct glstream_call *s, int pack, uint32_t unit, uint32_t offset, uint32_t bytes)
{
    struct glcontext *c = s->gs->current;
    struct es_buffer *b;

    if (!c || !c->es)
        return (const void *)(uintptr_t)offset;
    b = es_buffer(c->es, c->es->bound[pack ? T_PACK : T_UNPACK], 0);
    if (b) {
        es_need(b, offset, 0, unit, unit > 1 ? bytes / unit : 0);
        if (pack) {
            es_upload(b);
            b->gpu_written = 1;
        } else {
            es_upload(b);
        }
    }
    return (const void *)(uintptr_t)offset;
}

/* the range of indices of a draw out of the element buffer's shadow */
static int es_index_range(struct es_state *es, uint32_t offset, uint32_t count, GLenum type, uint32_t *low,
                          uint32_t *high)
{
    struct es_buffer *b = es_buffer(es, es->vao->element_buffer, 0);
    unsigned int size = type == GL_UNSIGNED_INT ? 4 : type == GL_UNSIGNED_SHORT ? 2 : 1;

    if (!b || (size_t)offset + (size_t)count * size > b->size)
        return -1;
    es_refresh(b);
    *low = 0xffffffffu, *high = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *q = b->shadow + offset + (size_t)i * size;
        uint32_t v = size == 1 ? q[0] : size == 2 ? (uint32_t)q[0] << 8 | q[1]
                                                  : (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3];

        *low = v < *low ? v : *low;
        *high = v > *high ? v : *high;
    }
    return 0;
}

/* the attributes in buffers, and the element buffer, ready for a draw */
static void es_prepare(struct es_state *es, int elements, GLenum type, uint32_t offset)
{
    for (int i = 0; i < ES_ATTRIBS; ++i) {
        const struct es_attrib *v = &es->vao->attribs[i];

        if (v->enabled && v->buffer) {
            struct es_buffer *b = es_buffer(es, v->buffer, 0);
            unsigned int unit = es_type_bytes(v->type);

            es_need(b, v->offset, v->stride ? (uint32_t)v->stride : (uint32_t)v->size * unit, unit, (uint32_t)v->size);
            es_upload(b);
        }
    }
    if (elements) {
        struct es_buffer *b = es_buffer(es, es->vao->element_buffer, 0);
        unsigned int size = type == GL_UNSIGNED_INT ? 4 : type == GL_UNSIGNED_SHORT ? 2 : 1;

        es_need(b, offset, size, size, 1);
        es_upload(b);
    }
}

/* xAttribDraw (amiga/gl/gl_client.c, es_draw) */
#define ES_NORMALIZED 1
#define ES_INTEGER 2

static void es_draw(struct glstream_call *s, struct glcontext *c, const uint8_t *p)
{
    struct es_state *es = c->es;
    uint32_t kind = take_u32(&p), mode = take_u32(&p), first = take_u32(&p), count = take_u32(&p);
    uint32_t type = take_u32(&p), basevertex = take_u32(&p), instances = take_u32(&p), client_indices = take_u32(&p);
    uint32_t n;
    const void *indices = 0;
    uintptr_t offset = 0;

    if (kind == 1) {
        if (client_indices)
            indices = in_array(s, &p);
        else
            offset = take_u32(&p);
    }
    es_prepare(es, kind == 1 && !client_indices, type, (uint32_t)offset);
    /* the attributes in the program's memory */
    n = take_u32(&p);
    for (uint32_t k = 0; k < n && !s->bad; ++k) {
        uint32_t index = take_u32(&p), size = take_u32(&p), atype = take_u32(&p), flags = take_u32(&p);
        uint32_t stride = take_u32(&p), divisor = take_u32(&p), how = take_u32(&p), low, high, bytes = 0;
        const void *data;
        void *read = 0;

        (void)divisor;
        if (how == 0) {
            /* from element low on, as many bytes as the array's header says */
            low = take_u32(&p);
            memcpy(&bytes, p, 4);
            bytes &= R3D_GL_BYTES;
            data = in_array(s, &p);
        } else {
            uint32_t address = take_u32(&p);
            unsigned int unit = es_type_bytes(atype);

            if (es_index_range(es, (uint32_t)offset, count, type, &low, &high))
                continue;
            low += basevertex, high += basevertex;
            bytes = (high - low) * stride + size * unit;
            read = malloc(bytes);
            if (!read || s->memory->read(s->memory->self, address + low * stride, read, bytes)) {
                free(read);
                continue;
            }
            swap_values(read, bytes, unit);
            data = read;
        }
        if (index >= ES_ATTRIBS || !data) {
            free(read);
            continue;
        }
        if (!es->scratch[index])
            gl.glGenBuffers(1, &es->scratch[index]);
        gl.glBindBuffer(GL_ARRAY_BUFFER, es->scratch[index]);
        gl.glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)low * stride + bytes, 0, GL_STREAM_DRAW);
        gl.glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)low * stride, bytes, data);
        if (flags & ES_INTEGER)
            gl.glVertexAttribIPointer(index, (GLint)size, atype, (GLsizei)stride, 0);
        else
            gl.glVertexAttribPointer(index, (GLint)size, atype, (GLboolean)(flags & ES_NORMALIZED), (GLsizei)stride, 0);
        free(read);
    }
    gl.glBindBuffer(GL_ARRAY_BUFFER, es->bound[T_ARRAY]);
    if (s->bad)
        return;
    if (kind == 0) {
        if (instances > 1)
            gl.glDrawArraysInstanced(mode, (GLint)first, (GLsizei)count, (GLsizei)instances);
        else
            gl.glDrawArrays(mode, (GLint)first, (GLsizei)count);
    } else {
        if (client_indices) {
            unsigned int size = type == GL_UNSIGNED_INT ? 4 : type == GL_UNSIGNED_SHORT ? 2 : 1;

            if (!indices)
                return;
            if (!es->scratch_elements)
                gl.glGenBuffers(1, &es->scratch_elements);
            gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, es->scratch_elements);
            gl.glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)count * size, indices, GL_STREAM_DRAW);
            offset = 0;
        }
        if (basevertex && instances > 1)
            gl.glDrawElementsInstancedBaseVertex(mode, (GLsizei)count, type, (const void *)offset, (GLsizei)instances,
                                                 (GLint)basevertex);
        else if (basevertex)
            gl.glDrawElementsBaseVertex(mode, (GLsizei)count, type, (const void *)offset, (GLint)basevertex);
        else if (instances > 1)
            gl.glDrawElementsInstanced(mode, (GLsizei)count, type, (const void *)offset, (GLsizei)instances);
        else
            gl.glDrawElements(mode, (GLsizei)count, type, (const void *)offset);
        if (client_indices)
            gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, es->vao->element_buffer);
    }
    /* attributes from the program's memory point into the scratch buffers
     * now: the program sets them again before it draws from them otherwise */
    es_after_gpu(es);
}

static void es_forget_buffer(struct es_state *es, GLuint name)
{
    struct es_buffer **slot = &es->buffers[name % 64];

    while (*slot && (*slot)->name != name)
        slot = &(*slot)->next;
    if (*slot) {
        struct es_buffer *b = *slot;

        *slot = b->next;
        free(b->shadow);
        free(b);
    }
    for (int t = 0; t < T_COUNT; ++t)
        if (es->bound[t] == name)
            es->bound[t] = 0;
    for (int k = 0; k < I_COUNT; ++k)
        for (int i = 0; i < ES_INDEXED; ++i)
            if (es->indexed[k][i] == name)
                es->indexed[k][i] = 0;
    if (es->vao->element_buffer == name)
        es->vao->element_buffer = 0;
    for (int k = 0; k < ES_ATTRIBS; ++k)
        if (es->vao->attribs[k].buffer == name)
            es->vao->attribs[k].buffer = 0;
}

/* GL_BACK, GL_COLOR, GL_DEPTH, GL_STENCIL of the program's framebuffer 0, as the picture's framebuffer has them */
static GLenum es_default_attachment(GLenum a)
{
    switch (a) {
    case GL_BACK: case 0x1800: return GL_COLOR_ATTACHMENT0;     /* GL_COLOR */
    case 0x1801: return GL_DEPTH_ATTACHMENT;                    /* GL_DEPTH */
    case 0x1802: return GL_STENCIL_ATTACHMENT;                  /* GL_STENCIL */
    default: return a;
    }
}

static int es_default_framebuffer(struct es_state *es, GLenum target)
{
    return target == GL_READ_FRAMEBUFFER ? !es->read_framebuffer : !es->draw_framebuffer;
}

/* The calls the renderer does itself for OpenGL ES; 1 if it did */
static int es_call(struct glstream_call *s, struct glcontext *c, uint32_t function, const uint8_t *p)
{
    struct es_state *es = c->es;

    switch (function) {
    case GLF_glBindBuffer: {
        GLenum target = take_u32(&p);
        GLuint name = take_u32(&p);
        int t = es_target_of(target);

        if (target == GL_ELEMENT_ARRAY_BUFFER)
            es->vao->element_buffer = name;
        else if (t >= 0)
            es->bound[t] = name;
        es_buffer(es, name, 1);
        gl.glBindBuffer(target, name);
        return 1;
    }
    case GLF_glBindBufferBase:
    case GLF_glBindBufferRange: {
        GLenum target = take_u32(&p);
        GLuint index = take_u32(&p), name = take_u32(&p);
        int t = es_target_of(target), k = es_indexed_of(target);
        struct es_buffer *b = es_buffer(es, name, 1);

        if (t >= 0)
            es->bound[t] = name;
        if (k >= 0 && index < ES_INDEXED)
            es->indexed[k][index] = name;
        /* what shaders read and write there: 32-bit values */
        es_need(b, 0, 0, 4, 0);
        es_upload(b);
        if (function == GLF_glBindBufferBase) {
            gl.glBindBufferBase(target, index, name);
        } else {
            uint32_t offset = take_u32(&p), size = take_u32(&p);

            gl.glBindBufferRange(target, index, name, offset, size);
        }
        if (target == GL_TRANSFORM_FEEDBACK_BUFFER && b)
            b->gpu_written = 1;
        return 1;
    }
    case GLF_glBufferData: {
        GLenum target = take_u32(&p);
        uint32_t size = take_u32(&p);
        const void *data = in_array(s, &p);
        GLenum usage = take_u32(&p);
        struct es_buffer *b = es_buffer(es, es_bound(es, target), 1);

        if (s->bad)
            return 1;
        if (b) {
            uint8_t *shadow = realloc(b->shadow, size ? size : 1);

            if (shadow) {
                b->shadow = shadow;
                b->size = size;
                if (data)
                    memcpy(shadow, data, size);
                else
                    memset(shadow, 0, size);
                b->gpu_written = 0;
                b->dirty = b->n_swaps > 0;
            }
        }
        gl.glBufferData(target, size, data, usage);     /* as it is, until something says how to read it */
        if (b && b->dirty)
            es_upload(b);
        return 1;
    }
    case GLF_glBufferSubData: {
        GLenum target = take_u32(&p);
        uint32_t offset = take_u32(&p), size = take_u32(&p);
        const void *data = in_array(s, &p);
        struct es_buffer *b = es_buffer(es, es_bound(es, target), 0);

        if (s->bad || !data)
            return 1;
        if (b && (size_t)offset + size <= b->size) {
            es_refresh(b);
            memcpy(b->shadow + offset, data, size);
            b->dirty = 1;
            es_upload(b);
        } else {
            gl.glBufferSubData(target, offset, size, data);
        }
        return 1;
    }
    case GLF_glCopyBufferSubData: {
        GLenum from_target = take_u32(&p), to_target = take_u32(&p);
        uint32_t from_offset = take_u32(&p), to_offset = take_u32(&p), size = take_u32(&p);
        struct es_buffer *from = es_buffer(es, es_bound(es, from_target), 0);
        struct es_buffer *to = es_buffer(es, es_bound(es, to_target), 0);

        if (from && to && (size_t)from_offset + size <= from->size && (size_t)to_offset + size <= to->size) {
            es_refresh(from);
            es_refresh(to);
            memmove(to->shadow + to_offset, from->shadow + from_offset, size);
            to->dirty = 1;
            es_upload(to);
        } else {
            gl.glCopyBufferSubData(from_target, to_target, from_offset, to_offset, size);
        }
        return 1;
    }
    case GLF_glDeleteBuffers: {
        GLsizei n = (GLsizei)take_u32(&p);
        const GLuint *names = in_array(s, &p);

        if (s->bad || !names)
            return 1;
        for (GLsizei i = 0; i < n; ++i)
            es_forget_buffer(es, names[i]);
        gl.glDeleteBuffers(n, names);
        return 1;
    }
    case GLF_xGetBufferData: {
        GLenum target = take_u32(&p);
        uint32_t offset = take_u32(&p), size = take_u32(&p);
        uint8_t *to = out_array(s, &p);
        struct es_buffer *b = es_buffer(es, es_bound(es, target), 0);

        if (s->bad || !to)
            return 1;
        if (b && (size_t)offset + size <= b->size) {
            es_refresh(b);
            memcpy(to, b->shadow + offset, size);
            result(s, 1);
        }
        outs_done(s);
        return 1;
    }
    case GLF_glVertexAttribPointer:
    case GLF_glVertexAttribIPointer: {
        uint32_t index = take_u32(&p);
        struct es_attrib v = {0};

        v.integer = function == GLF_glVertexAttribIPointer;
        v.size = (GLint)take_u32(&p);
        v.type = take_u32(&p);
        v.normalized = v.integer ? GL_FALSE : (GLboolean)take_u32(&p);
        v.stride = (GLsizei)take_u32(&p);
        v.offset = take_u32(&p);
        v.buffer = es->bound[T_ARRAY];
        if (index >= ES_ATTRIBS)
            return 1;
        v.enabled = es->vao->attribs[index].enabled;
        v.divisor = es->vao->attribs[index].divisor;
        es->vao->attribs[index] = v;
        if (v.integer)
            gl.glVertexAttribIPointer(index, v.size, v.type, v.stride, (const void *)(uintptr_t)v.offset);
        else
            gl.glVertexAttribPointer(index, v.size, v.type, v.normalized, v.stride, (const void *)(uintptr_t)v.offset);
        return 1;
    }
    case GLF_glVertexAttribDivisor:
    case GLF_glVertexAttribDivisorEXT: {
        uint32_t index = take_u32(&p), divisor = take_u32(&p);

        if (index < ES_ATTRIBS)
            es->vao->attribs[index].divisor = divisor;
        gl.glVertexAttribDivisor(index, divisor);
        return 1;
    }
    case GLF_glEnableVertexAttribArray:
    case GLF_glDisableVertexAttribArray: {
        uint32_t index = take_u32(&p);

        if (index < ES_ATTRIBS)
            es->vao->attribs[index].enabled = function == GLF_glEnableVertexAttribArray;
        if (function == GLF_glEnableVertexAttribArray)
            gl.glEnableVertexAttribArray(index);
        else
            gl.glDisableVertexAttribArray(index);
        return 1;
    }
    case GLF_glBindVertexArray:
    case GLF_glBindVertexArrayOES: {
        GLuint name = take_u32(&p);
        struct es_vao *v = &es->vao0;

        if (name) {
            for (v = es->vaos; v && v->name != name; v = v->next)
                ;
            if (!v) {
                v = malloc(sizeof(*v));
                if (!v)
                    return 1;
                vao_init(v, name);
                v->next = es->vaos;
                es->vaos = v;
            }
        }
        es->vao = v;
        gl.glBindVertexArray(name);
        return 1;
    }
    case GLF_glDeleteVertexArrays:
    case GLF_glDeleteVertexArraysOES: {
        GLsizei n = (GLsizei)take_u32(&p);
        const GLuint *names = in_array(s, &p);

        if (s->bad || !names)
            return 1;
        for (GLsizei i = 0; i < n; ++i) {
            struct es_vao **v = &es->vaos;

            while (*v && (*v)->name != names[i])
                v = &(*v)->next;
            if (*v) {
                struct es_vao *gone = *v;

                *v = gone->next;
                if (es->vao == gone)
                    es->vao = &es->vao0;
                free(gone);
            }
        }
        gl.glDeleteVertexArrays(n, names);
        return 1;
    }
    case GLF_glShaderSource: {
        GLuint shader = take_u32(&p);
        uint32_t bytes = take_u32(&p);
        const GLchar *text = (const GLchar *)p;
        GLint length = (GLint)bytes;

        if (p + bytes > s->end)
            return 1;
        gl.glShaderSource(shader, 1, &text, &length);
        return 1;
    }
    case GLF_glCreateShaderProgramv: {
        GLenum type = take_u32(&p);
        uint32_t bytes = take_u32(&p);
        char *text;

        if (p + bytes > s->end || !(text = arena_take(s->gs, bytes + 1)))
            return 1;
        memcpy(text, p, bytes);
        text[bytes] = 0;
        result(s, gl.glCreateShaderProgramv(type, 1, (const GLchar **)&text));
        return 1;
    }
    case GLF_glTransformFeedbackVaryings:
    case GLF_glGetUniformIndices: {
        GLuint program = take_u32(&p);
        uint32_t count = take_u32(&p);
        GLenum mode = function == GLF_glTransformFeedbackVaryings ? take_u32(&p) : 0;
        uint32_t bytes = take_u32(&p);
        const char *text = (const char *)p, **names;

        if (p + bytes > s->end || count > 4096 || !(names = arena_take(s->gs, sizeof(char *) * (count + 1))))
            return 1;
        for (uint32_t i = 0; i < count; ++i) {
            names[i] = text;
            text += strnlen(text, (size_t)((const char *)p + bytes - text)) + 1;
        }
        p += (bytes + 3) & ~3u;
        if (function == GLF_glTransformFeedbackVaryings) {
            gl.glTransformFeedbackVaryings(program, (GLsizei)count, names, mode);
        } else {
            GLuint *indices = out_array(s, &p);

            if (!s->bad && indices) {
                gl.glGetUniformIndices(program, (GLsizei)count, names, indices);
                outs_done(s);
            }
        }
        return 1;
    }
    case GLF_glDrawArraysIndirect:
    case GLF_glDrawElementsIndirect: {
        GLenum mode = take_u32(&p);
        GLenum type = function == GLF_glDrawElementsIndirect ? take_u32(&p) : 0;
        uint32_t offset = take_u32(&p);
        struct es_buffer *b = es_buffer(es, es->bound[T_DRAW_INDIRECT], 0);

        es_prepare(es, function == GLF_glDrawElementsIndirect, type, 0);
        es_need(b, offset, 0, 4, function == GLF_glDrawElementsIndirect ? 5 : 4);
        es_upload(b);
        if (function == GLF_glDrawArraysIndirect)
            gl.glDrawArraysIndirect(mode, (const void *)(uintptr_t)offset);
        else
            gl.glDrawElementsIndirect(mode, type, (const void *)(uintptr_t)offset);
        es_after_gpu(es);
        return 1;
    }
    case GLF_glDispatchCompute:
        return 0;   /* drawn as generated; es_after_gpu below */
    case GLF_glDispatchComputeIndirect: {
        uint32_t offset = take_u32(&p);
        struct es_buffer *b = es_buffer(es, es->bound[T_DISPATCH_INDIRECT], 0);

        es_need(b, offset, 0, 4, 3);
        es_upload(b);
        gl.glDispatchComputeIndirect((GLintptr)offset);
        es_after_gpu(es);
        return 1;
    }
    case GLF_glEndTransformFeedback:
        gl.glEndTransformFeedback();
        for (int i = 0; i < ES_INDEXED; ++i) {
            struct es_buffer *b = es_buffer(es, es->indexed[I_FEEDBACK][i], 0);

            if (b)
                b->gpu_written = 1;
        }
        return 1;
    case GLF_glBindFramebuffer: {
        /* the program's framebuffer 0 is the picture's */
        GLenum target = take_u32(&p);
        GLuint name = take_u32(&p);

        if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER)
            es->draw_framebuffer = name;
        if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER)
            es->read_framebuffer = name;
        gl.glBindFramebuffer(target, name ? name : c->framebuffer);
        return 1;
    }
    case GLF_glDrawBuffers:
    case GLF_glDrawBuffersEXT: {
        GLsizei n = (GLsizei)take_u32(&p);
        GLenum *buffers = (GLenum *)in_array(s, &p);

        if (s->bad || !buffers || n < 0)
            return 1;
        if (!es->draw_framebuffer)
            for (GLsizei i = 0; i < n; ++i)
                buffers[i] = buffers[i] == GL_BACK ? GL_COLOR_ATTACHMENT0 : buffers[i];
        gl.glDrawBuffers(n, buffers);
        return 1;
    }
    case GLF_glReadBuffer: {
        GLenum buffer = take_u32(&p);

        gl.glReadBuffer(!es->read_framebuffer && buffer == GL_BACK ? GL_COLOR_ATTACHMENT0 : buffer);
        return 1;
    }
    case GLF_glInvalidateFramebuffer:
    case GLF_glInvalidateSubFramebuffer:
    case GLF_glDiscardFramebufferEXT: {
        GLenum target = take_u32(&p);
        GLsizei n = (GLsizei)take_u32(&p);
        GLenum *attachments = (GLenum *)in_array(s, &p);

        if (s->bad || !attachments || n < 0)
            return 1;
        if (es_default_framebuffer(es, target))
            for (GLsizei i = 0; i < n; ++i)
                attachments[i] = es_default_attachment(attachments[i]);
        if (function == GLF_glInvalidateSubFramebuffer) {
            GLint x = (GLint)take_u32(&p), y = (GLint)take_u32(&p);
            GLsizei w = (GLsizei)take_u32(&p), h = (GLsizei)take_u32(&p);

            gl.glInvalidateSubFramebuffer(target, n, attachments, x, y, w, h);
        } else {
            gl.glInvalidateFramebuffer(target, n, attachments);
        }
        return 1;
    }
    case GLF_glDeleteSync: {
        uint32_t id = take_u32(&p);
        GLsync sync = sync_of(s, id);

        if (sync)
            gl.glDeleteSync(sync);
        sync_forget(s, id);
        return 1;
    }
    case GLF_xAttribDraw:
        es_draw(s, c, p);
        return 1;
    default:
        return 0;
    }
}

/* ---- sync objects: GLsync are the PC's pointers, the Amiga has numbers for them ---- */

GLsync sync_of(struct glstream_call *s, uint32_t id)
{
    return id >= 1 && id <= GLSTREAM_SYNCS ? s->gs->syncs[id - 1] : 0;
}

uint64_t sync_id(struct glstream_call *s, GLsync sync)
{
    if (!sync)
        return 0;
    for (int i = 0; i < GLSTREAM_SYNCS; ++i)
        if (!s->gs->syncs[i]) {
            s->gs->syncs[i] = sync;
            return (uint64_t)i + 1;
        }
    gl.glDeleteSync(sync);
    return 0;
}

static void sync_forget(struct glstream_call *s, uint32_t id)
{
    if (id >= 1 && id <= GLSTREAM_SYNCS)
        s->gs->syncs[id - 1] = 0;
}

static int call_command(struct glstream *gs, const struct r3d_memory *memory, const uint8_t *body, size_t bytes)
{
    struct glstream_call s = {0};
    struct glcontext *c = gs->current;
    struct r3d_gl_call k;
    const uint8_t *p = body + sizeof(k);

    if (bytes < sizeof(k))
        return -1;
    memcpy(&k, body, sizeof(k));
    if (!c) {
        /* no context: what is asked is answered with zeros, not with what
         * the reply area has from an earlier call */
        static const uint8_t zeros[64];

        if (k.reply)
            memory->write(memory->self, k.reply, zeros, sizeof(zeros));
        return 0;
    }
    s.gs = gs;
    s.memory = memory;
    s.reply = k.reply;
    s.end = body + bytes;
    gs->calls++;
    render3d_counts.gl_calls++;
    if (k.function < GLF_COUNT) {
        /* each function the first time (images the first 12 times), with its first arguments as
         * words: what programs use */
        int image = k.function == GLF_glTexImage2D || k.function == GLF_glTexSubImage2D ||
                    k.function == GLF_glPixelStorei || k.function == GLF_glDrawPixels ||
                    k.function == GLF_glReadPixels || k.function == GLF_glCopyTexImage2D ||
                    k.function == GLF_glCopyTexSubImage2D || k.function == GLF_glPixelZoom ||
                    k.function == GLF_glRasterPos2i || k.function == GLF_glRasterPos2f;

        if (!(gs->seen[k.function / 8] & 1 << k.function % 8) || (image && gs->image_logs < 40) ||
            trace_all()) {
            uint32_t w[10] = {0};

            gs->seen[k.function / 8] |= (unsigned char)(1 << k.function % 8);
            if (image)
                gs->image_logs++;
            memcpy(w, p, bytes - sizeof(k) < sizeof(w) ? bytes - sizeof(k) : sizeof(w));
            render3d_log("GL: %s (%x %x %x %x %x %x %x %x %x %x) %u bytes\n", gl_function_names[k.function], w[0],
                         w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], (unsigned)(bytes - sizeof(k)));
        }
    }
    if (c->es && es_call(&s, c, k.function, p))
        return s.bad ? -1 : 0;
    if (c->es && k.function == GLF_glDispatchCompute)
        es_after_gpu(c->es);
    switch (k.function) {
    case GLF_glBindFramebuffer: {
        /* the program's framebuffer 0 is the picture's */
        GLenum target = take_u32(&p);
        GLuint name = take_u32(&p);

        gl.glBindFramebuffer(target, name ? name : c->framebuffer);
        return 0;
    }
    case GLF_xDrawArrays:
        pseudo_draw_arrays(&s, c, p);
        return s.bad ? -1 : 0;
    case GLF_xDrawElements:
        pseudo_draw_elements(&s, c, p);
        return s.bad ? -1 : 0;
    case GLF_glPixelStorei:
    case GLF_glPixelStoref: {
        GLenum pname = take_u32(&p);

        if (c->api == R3D_GL_API_COMPAT && (pname == GL_UNPACK_SWAP_BYTES || pname == GL_PACK_SWAP_BYTES)) {
            GLint value = k.function == GLF_glPixelStorei ? (GLint)take_u32(&p) : take_f32(&p) != 0;

            gl.glPixelStorei(pname, !value);    /* the program's data is big-endian */
            return 0;
        }
        break;
    }
    case GLF_glDrawBuffer:
        if (c->api == R3D_GL_API_COMPAT) {
            gl.glDrawBuffer(fbo_buffer(take_u32(&p)));
            return 0;
        }
        break;
    case GLF_glReadBuffer:
        if (c->api == R3D_GL_API_COMPAT) {
            gl.glReadBuffer(fbo_buffer(take_u32(&p)));
            return 0;
        }
        break;
    case GLF_glSelectBuffer:
    case GLF_glFeedbackBuffer: {
        GLsizei size = (GLsizei)take_u32(&p);
        GLenum type = k.function == GLF_glFeedbackBuffer ? take_u32(&p) : 0;
        uint32_t array_bytes = take_u32(&p), unit = take_u32(&p), address = take_u32(&p);

        (void)unit;
        (void)array_bytes;
        free(c->select);
        c->select = calloc((size_t)(size > 0 ? size : 1), 4);
        c->select_bytes = (uint32_t)(size > 0 ? size : 0) * 4;
        c->select_address = address;
        if (!c->select)
            return -1;
        if (k.function == GLF_glSelectBuffer)
            gl.glSelectBuffer(size, c->select);
        else
            gl.glFeedbackBuffer(size, type, c->select);
        return 0;
    }
    case GLF_glRenderMode: {
        GLint before;
        GLint hits;

        gl.glGetIntegerv(GL_RENDER_MODE, &before);
        hits = gl.glRenderMode(take_u32(&p));
        if ((before == GL_SELECT || before == GL_FEEDBACK) && c->select && c->select_address) {
            uint32_t n = hits < 0 ? c->select_bytes : (uint32_t)hits * 4;

            if (before == GL_SELECT && hits > 0) {
                /* hits counts records; the buffer holds as many as fit */
                n = c->select_bytes;
            }
            if (n > c->select_bytes)
                n = c->select_bytes;
            swap_values(c->select, n, 4);
            memory->write(memory->self, c->select_address, c->select, n);
            swap_values(c->select, n, 4);
        }
        result(&s, (uint64_t)(int64_t)hits);
        return 0;
    }
    default:
        break;
    }
    p = body + sizeof(k);
    if (gl_decode(&s, k.function, p)) {
        if (gs->unknown++ < 10)
            render3d_log("GL: function %u is not known here\n", k.function);
        return -1;
    }
    if (s.bad)
        return -1;
    outs_done(&s);
    return 0;
}

int glstream_execute(struct glstream *gs, const struct r3d_memory *memory, uint16_t op, const uint8_t *body,
                     size_t bytes)
{
    if (!gs)
        return -1;
    switch (op) {
    case R3D_GL_CONTEXT: {
        struct r3d_gl_context k;

        if (bytes < sizeof(k))
            return -1;
        memcpy(&k, body, sizeof(k));
        return context_command(gs, &k);
    }
    case R3D_GL_CURRENT: {
        struct r3d_gl_current k;

        if (bytes < sizeof(k))
            return -1;
        memcpy(&k, body, sizeof(k));
        return current_command(gs, &k);
    }
    case R3D_GL_CALL: {
        int r;

        if (gs->current && !gs->away && enter(gs, gs->current))
            return -1;
        r = call_command(gs, memory, body, bytes);
        arena_reset(gs);
        return r;
    }
    case R3D_GL_SWAP: {
        struct r3d_gl_swap k;

        if (bytes < sizeof(k))
            return -1;
        memcpy(&k, body, sizeof(k));
        if (gs->current && !gs->away && enter(gs, gs->current))
            return -1;
        {
            int r = swap_command(gs, memory, &k);

            arena_reset(gs);
            return r;
        }
    }
    default:
        return -1;
    }
}
