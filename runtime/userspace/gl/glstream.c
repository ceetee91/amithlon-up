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

struct glcontext {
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
    int away;                       /* a GL context is current, not home */
    void *blocks[64];
    int n_blocks;
    int loaded;
    unsigned long calls, unknown;
    unsigned char seen[(GLF_COUNT + 7) / 8];    /* functions logged once */
    int image_logs;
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
    EGLint es2[] = {EGL_CONTEXT_MAJOR_VERSION, 2, EGL_NONE};
    EGLint es3[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};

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
    if (k->share && k->share < CONTEXTS && gs->contexts[k->share].egl)
        share = &gs->contexts[k->share];
    if (!eglBindAPI(k->api == R3D_GL_API_COMPAT ? EGL_OPENGL_API : EGL_OPENGL_ES_API)) {
        render3d_log("GL: the API cannot be had (0x%x)\n", eglGetError());
        return -1;
    }
    c->egl = eglCreateContext(gs->display, EGL_NO_CONFIG_KHR, share ? share->egl : EGL_NO_CONTEXT,
                              k->api == R3D_GL_API_COMPAT ? compat : k->api == R3D_GL_API_ES2 ? es2 : es3);
    eglBindAPI(EGL_OPENGL_ES_API);  /* as the Warp3D renderer has it */
    if (!c->egl) {
        render3d_log("GL: no context for API %u (0x%x)\n", k->api, eglGetError());
        return -1;
    }
    c->api = k->api;
    c->flags = k->flags;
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
    if (k->id >= CONTEXTS || !gs->contexts[k->id].egl)
        return -1;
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
    GLint read_framebuffer;

    if (!c || !c->framebuffer || !k->width || !k->height)
        return -1;
    rgba = arena_take(gs, (size_t)k->width * k->height * 4 + (size_t)k->width * 4);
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
    gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_framebuffer);
    for (int i = 0; i < 5; ++i)
        if (i < 4 || c->api == R3D_GL_API_COMPAT)
            gl.glPixelStorei(pack_names[i], pack[i]);
    bpp = render3d_pack_rgba(k->format, 0, 0, 0);
    if (!bpp) {
        render3d_log("GL: no pixel format 0x%x to show the picture in\n", k->format);
        return -1;
    }
    for (uint32_t y = 0; y < k->height; ++y) {
        const uint8_t *from = rgba + (size_t)(k->height - 1 - y) * k->width * 4;

        render3d_pack_rgba(k->format, from, row, k->width);
        if (memory->write(memory->self, k->address + (uint32_t)(k->y + (int32_t)y) * k->bytes_per_row +
                                            (uint32_t)k->x * bpp, row, (size_t)k->width * bpp))
            return -1;
    }
    return 0;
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

static int call_command(struct glstream *gs, const struct r3d_memory *memory, const uint8_t *body, size_t bytes)
{
    struct glstream_call s = {0};
    struct glcontext *c = gs->current;
    struct r3d_gl_call k;
    const uint8_t *p = body + sizeof(k);

    if (bytes < sizeof(k))
        return -1;
    memcpy(&k, body, sizeof(k));
    if (!c)
        return 0;
    s.gs = gs;
    s.memory = memory;
    s.reply = k.reply;
    s.end = body + bytes;
    gs->calls++;
    if (k.function < GLF_COUNT) {
        /* each function the first time (images the first 12 times), with its first arguments as
         * words: what programs use */
        int image = k.function == GLF_glTexImage2D || k.function == GLF_glTexSubImage2D ||
                    k.function == GLF_glPixelStorei || k.function == GLF_glDrawPixels ||
                    k.function == GLF_glReadPixels || k.function == GLF_glCopyTexImage2D ||
                    k.function == GLF_glCopyTexSubImage2D || k.function == GLF_glPixelZoom ||
                    k.function == GLF_glRasterPos2i || k.function == GLF_glRasterPos2f;

        if (!(gs->seen[k.function / 8] & 1 << k.function % 8) || (image && gs->image_logs < 40)) {
            uint32_t w[10] = {0};

            gs->seen[k.function / 8] |= (unsigned char)(1 << k.function % 8);
            if (image)
                gs->image_logs++;
            memcpy(w, p, bytes - sizeof(k) < sizeof(w) ? bytes - sizeof(k) : sizeof(w));
            render3d_log("GL: %s (%x %x %x %x %x %x %x %x %x %x) %u bytes\n", gl_function_names[k.function], w[0],
                         w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], (unsigned)(bytes - sizeof(k)));
        }
    }
    switch (k.function) {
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
