/* SPDX-License-Identifier: GPL-2.0-only */
/* The 3D renderer: Warp3D's drawing, with OpenGL ES 3.
 *
 * Each Warp3D context has a framebuffer of the size of its target: a
 * colour texture (RGBA8) and, once it has a Z or stencil buffer, a
 * depth-stencil texture. The rows of the framebuffer are the rows of the
 * target from the top, so that reading it back needs no flip.
 *
 * Drawing goes onto what the bitmap shows: before the first drawing after a
 * flush, the target's pixels are loaded into the colour texture (unless
 * the drawing begins with clearing all of it). R3D_FLUSH writes back the
 * rectangle that was drawn on since, converted to the target's format.
 *
 * Successive R3D_DRAW commands of lists (triangles, lines, points) with the
 * same texture and size are drawn together: Warp3D programs draw one
 * triangle per call.
 */
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "render3d.h"
#include "glstream.h"
#include "../../include/amithlon_gl_ring.h"

#define MAX_CONTEXTS 32
#define MAX_TARGET 4096
#define MAX_TEXTURE 4096
#define BATCH_VERTICES 65536

/* What a texture's texels mean, for the texture environment (as in
 * OpenGL 1: alpha, luminance, intensity and colour textures differ). */
enum texel_kind { KIND_RGB, KIND_RGBA, KIND_ALPHA, KIND_LUMINANCE, KIND_LUMINANCE_ALPHA, KIND_INTENSITY };

struct texture {
    uint32_t id;
    GLuint name;
    uint32_t width, height;
    enum texel_kind kind;
    uint32_t format;            /* W3D_*, for the trace */
    int has_mipmaps;
    uint32_t min_filter;
    struct texture *next;
};

struct context {
    uint32_t id;
    int used;
    struct r3d_target target;
    struct r3d_state state;
    int have_state, have_depth, have_stencil;
    GLuint framebuffer, color, depth_stencil;
    GLsizei width, height;      /* of the textures: the largest target so far */
    int complete;               /* the framebuffer has these textures attached and was checked */
    int loaded;                 /* the colour texture holds the target's pixels */
    int drawn;                  /* since the last flush, within [x0, x1) x [y0, y1) */
    int x0, y0, x1, y1;
    /* an 8-bit (CLUT) target: the screen's colours as the library last
     * read them (target.palette points at 256 of 0x00RRGGBB), and for
     * each colour of 15 bits the nearest of them */
    uint32_t palette[256];
    int have_palette;
    uint8_t nearest[32768];
};

struct batch {
    uint32_t primitive, texture;
    float size;
    uint32_t count;
};

struct render3d {
    EGLDisplay display;
    EGLContext egl;
    GLuint program, vertex_array, vertex_buffer;
    GLint u_target_size, u_perspective, u_depth_test, u_texture_size, u_point_size, u_texturing, u_kind, u_env,
        u_env_color, u_gouraud, u_specular, u_alpha_function, u_alpha_reference, u_fog_mode, u_fog,
        u_fog_color, u_chroma, u_chroma_low, u_chroma_high, u_sampler;
    /* reading and writing depth and stencil values */
    GLuint depth_program, write_program, plain_program, probe_framebuffer, probe_color;
    GLint u_depth_sampler, u_depth_origin, u_write_size, u_plain_color, u_plain_size;
    GLsizei probe_width, probe_height;

    struct context contexts[MAX_CONTEXTS];
    struct context *current;
    struct context *applied;    /* whose state GL has */
    struct context *bound;      /* whose framebuffer is GL_FRAMEBUFFER, 0: another one (framebuffer_bind) */
    struct texture *textures;

    struct batch batch;
    struct r3d_vertex *vertices;

    uint8_t *pixels;            /* scratch for loads, flushes, textures */
    size_t pixels_size;
    struct render3d_stats stats;
    int said_stencil_read, said_logic_op;
    struct glstream *gl;        /* the GL libraries' contexts (glstream.c) */
    int gl_used;                /* by this batch of the doorbell, or its context is current */
};

/* ---- shaders ---------------------------------------------------------------- */

static const char vertex_source[] =
    "#version 300 es\n"
    "layout(location = 0) in vec4 position;\n"   /* x, y in pixels; z 0..1; w = 1/z */
    "layout(location = 1) in vec2 texcoord;\n"   /* texels */
    "layout(location = 2) in vec4 color;\n"
    "layout(location = 3) in vec3 specular;\n"
    "uniform vec2 target_size, texture_size;\n"
    "uniform bool perspective, depth_test;\n"
    "uniform float point_size;\n"
    "out vec2 uv;\n"
    "out vec4 shade;\n"
    "flat out vec4 flat_shade;\n"
    "out vec3 highlight;\n"
    "out float distance;\n"
    "void main() {\n"
    "    float q = perspective && position.w > 0.0 ? 1.0 / position.w : 1.0;\n"
    "    vec2 ndc = position.xy / target_size * 2.0 - 1.0;\n"
    "    gl_Position = vec4(ndc * q, depth_test ? (position.z * 2.0 - 1.0) * q : 0.0, q);\n"
    "    uv = texcoord / texture_size;\n"
    "    shade = color;\n"
    "    flat_shade = color;\n"
    "    highlight = specular;\n"
    "    distance = position.w > 0.0 ? 1.0 / position.w : position.z;\n"
    "    gl_PointSize = point_size;\n"
    "}\n";

static const char fragment_source[] =
    "#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;\n"
    "in vec4 shade;\n"
    "flat in vec4 flat_shade;\n"
    "in vec3 highlight;\n"
    "in float distance;\n"
    "uniform sampler2D sampler;\n"
    "uniform bool texturing, gouraud, specular;\n"
    "uniform int kind, env;\n"           /* enum texel_kind; W3D_REPLACE ... */
    "uniform vec4 env_color;\n"
    "uniform int alpha_function;\n"      /* W3D_A_*, 0 for none */
    "uniform float alpha_reference;\n"
    "uniform int fog_mode;\n"            /* W3D_FOG_*, 0 for none */
    "uniform vec3 fog, fog_color;\n"     /* start, end, density */
    "uniform int chroma;\n"              /* W3D_CHROMATEST_*, 0 for none */
    "uniform vec3 chroma_low, chroma_high;\n"
    "out vec4 result;\n"
    "void main() {\n"
    "    vec4 c = gouraud ? shade : flat_shade;\n"
    "    if (texturing) {\n"
    "        vec4 t = texture(sampler, uv);\n"
    "        if (chroma > 1) {\n"
    "            bool inside = all(greaterThanEqual(t.rgb, chroma_low)) && all(lessThanEqual(t.rgb, chroma_high));\n"
    "            if (inside != (chroma == 2)) discard;\n"
    "        }\n"
    "        bool has_color = kind != 2, has_alpha = kind == 1 || kind == 2 || kind == 4 || kind == 5;\n"
    "        if (env == 1) {\n"                          /* REPLACE */
    "            c = vec4(has_color ? t.rgb : c.rgb, has_alpha ? t.a : c.a);\n"
    "        } else if (env == 2) {\n"                   /* DECAL */
    "            c.rgb = kind == 1 ? mix(c.rgb, t.rgb, t.a) : has_color ? t.rgb : c.rgb;\n"
    "        } else if (env == 4) {\n"                   /* BLEND */
    "            if (has_color) c.rgb = mix(c.rgb, env_color.rgb, t.rgb);\n"
    "            c.a = kind == 5 ? mix(c.a, env_color.a, t.a) : has_alpha ? c.a * t.a : c.a;\n"
    "        } else {\n"                                 /* MODULATE */
    "            c = vec4(has_color ? c.rgb * t.rgb : c.rgb, has_alpha ? c.a * t.a : c.a);\n"
    "        }\n"
    "    }\n"
    "    if (specular) c.rgb = min(c.rgb + highlight, vec3(1.0));\n"
    "    if (fog_mode != 0) {\n"
    "        float f = fog_mode == 2 ? exp(-fog.z * distance)\n"
    "                : fog_mode == 3 ? exp(-(fog.z * distance) * (fog.z * distance))\n"
    "                : (fog.y - distance) / max(fog.y - fog.x, 1e-6);\n"
    "        c.rgb = mix(fog_color, c.rgb, clamp(f, 0.0, 1.0));\n"
    "    }\n"
    "    float a = c.a, r = alpha_reference;\n"
    "    if (alpha_function == 1 || (alpha_function == 2 && !(a < r)) || (alpha_function == 3 && !(a >= r)) ||\n"
    "        (alpha_function == 4 && !(a <= r)) || (alpha_function == 5 && !(a > r)) ||\n"
    "        (alpha_function == 6 && a == r) || (alpha_function == 7 && a != r))\n"
    "        discard;\n"
    "    result = c;\n"
    "}\n";

/* Depth values of a row, 24 bits each in red, green and blue. */
static const char depth_vertex_source[] =
    "#version 300 es\n"
    "layout(location = 0) in vec2 corner;\n"
    "void main() { gl_Position = vec4(corner, 0.0, 1.0); }\n";
static const char depth_fragment_source[] =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform highp sampler2D depth;\n"
    "uniform ivec2 origin;\n"
    "out vec4 result;\n"
    "void main() {\n"
    "    float d = texelFetch(depth, origin + ivec2(int(gl_FragCoord.x), 0), 0).r;\n"
    /* in floats: llvmpipe's uint() of a depth value came out wrong */
    "    float v = floor(clamp(d, 0.0, 1.0) * 16777215.0 + 0.5);\n"
    "    float high = floor(v / 65536.0), middle = floor((v - high * 65536.0) / 256.0);\n"
    "    result = vec4(high, middle, v - high * 65536.0 - middle * 256.0, 255.0) / 255.0;\n"
    "}\n";
/* Points that write a depth value each. */
static const char write_vertex_source[] =
    "#version 300 es\n"
    "layout(location = 0) in vec3 point;\n"    /* x, y in pixels; depth */
    "uniform vec2 size;\n"
    "out float depth;\n"
    "void main() {\n"
    "    gl_Position = vec4((point.xy + 0.5) / size * 2.0 - 1.0, 0.0, 1.0);\n"
    "    gl_PointSize = 1.0;\n"
    "    depth = point.z;\n"
    "}\n";
static const char write_fragment_source[] =
    "#version 300 es\n"
    "precision highp float;\n"
    "in float depth;\n"
    "out vec4 result;\n"
    "void main() { gl_FragDepth = depth; result = vec4(0.0); }\n";
/* One colour, for reading the stencil buffer bit by bit. */
static const char plain_fragment_source[] =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform vec4 color;\n"
    "out vec4 result;\n"
    "void main() { result = color; }\n";

static GLuint shader(GLenum type, const char *source, char *why, size_t why_size)
{
    GLuint name = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(name, 1, &source, 0);
    glCompileShader(name);
    glGetShaderiv(name, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";

        glGetShaderInfoLog(name, sizeof(log), 0, log);
        snprintf(why, why_size, "a shader does not compile: %s", log);
        glDeleteShader(name);
        return 0;
    }
    return name;
}

static GLuint program(const char *vertex, const char *fragment, char *why, size_t why_size)
{
    GLuint v = shader(GL_VERTEX_SHADER, vertex, why, why_size), f, name;
    GLint ok = 0;

    if (!v)
        return 0;
    f = shader(GL_FRAGMENT_SHADER, fragment, why, why_size);
    if (!f) {
        glDeleteShader(v);
        return 0;
    }
    name = glCreateProgram();
    glAttachShader(name, v);
    glAttachShader(name, f);
    glLinkProgram(name);
    glDeleteShader(v);
    glDeleteShader(f);
    glGetProgramiv(name, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512] = "";

        glGetProgramInfoLog(name, sizeof(log), 0, log);
        snprintf(why, why_size, "a program does not link: %s", log);
        glDeleteProgram(name);
        return 0;
    }
    return name;
}

/* ---- the context ------------------------------------------------------------ */

struct render3d *render3d_new(EGLDisplay display, char *why, size_t why_size)
{
    static const EGLint config_attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    static const EGLint context_attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    struct render3d *r = calloc(1, sizeof(*r));
    EGLConfig config = 0;
    EGLint count = 0;
    const char *extensions = eglQueryString(display, EGL_EXTENSIONS);

    if (!r) {
        snprintf(why, why_size, "no memory");
        return 0;
    }
    r->display = display;
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        snprintf(why, why_size, "EGL has no OpenGL ES");
        goto fail;
    }
    /* Without a surface: the configless and surfaceless extensions, or any
     * ES 3 configuration. */
    if (!extensions || !strstr(extensions, "EGL_KHR_surfaceless_context")) {
        snprintf(why, why_size, "EGL cannot draw without a surface (EGL_KHR_surfaceless_context)");
        goto fail;
    }
    if (!strstr(extensions, "EGL_KHR_no_config_context") && !strstr(extensions, "EGL_MESA_configless_context")) {
        if (!eglChooseConfig(display, config_attributes, &config, 1, &count) || count < 1) {
            snprintf(why, why_size, "EGL has no OpenGL ES 3 configuration");
            goto fail;
        }
    }
    r->egl = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attributes);
    if (r->egl == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, r->egl)) {
        snprintf(why, why_size, "no OpenGL ES 3 context (EGL error 0x%x)", eglGetError());
        goto fail;
    }
    r->program = program(vertex_source, fragment_source, why, why_size);
    r->depth_program = r->program ? program(depth_vertex_source, depth_fragment_source, why, why_size) : 0;
    r->write_program = r->depth_program ? program(write_vertex_source, write_fragment_source, why, why_size) : 0;
    r->plain_program = r->write_program ? program(depth_vertex_source, plain_fragment_source, why, why_size) : 0;
    if (!r->plain_program)
        goto fail;
#define UNIFORM(field, name) r->field = glGetUniformLocation(r->program, name)
    UNIFORM(u_target_size, "target_size");
    UNIFORM(u_perspective, "perspective");
    UNIFORM(u_depth_test, "depth_test");
    UNIFORM(u_texture_size, "texture_size");
    UNIFORM(u_point_size, "point_size");
    UNIFORM(u_texturing, "texturing");
    UNIFORM(u_kind, "kind");
    UNIFORM(u_env, "env");
    UNIFORM(u_env_color, "env_color");
    UNIFORM(u_gouraud, "gouraud");
    UNIFORM(u_specular, "specular");
    UNIFORM(u_alpha_function, "alpha_function");
    UNIFORM(u_alpha_reference, "alpha_reference");
    UNIFORM(u_fog_mode, "fog_mode");
    UNIFORM(u_fog, "fog");
    UNIFORM(u_fog_color, "fog_color");
    UNIFORM(u_chroma, "chroma");
    UNIFORM(u_chroma_low, "chroma_low");
    UNIFORM(u_chroma_high, "chroma_high");
    UNIFORM(u_sampler, "sampler");
#undef UNIFORM
    r->u_depth_sampler = glGetUniformLocation(r->depth_program, "depth");
    r->u_depth_origin = glGetUniformLocation(r->depth_program, "origin");
    r->u_write_size = glGetUniformLocation(r->write_program, "size");
    r->u_plain_color = glGetUniformLocation(r->plain_program, "color");

    glGenVertexArrays(1, &r->vertex_array);
    glGenBuffers(1, &r->vertex_buffer);
    glGenFramebuffers(1, &r->probe_framebuffer);
    glGenTextures(1, &r->probe_color);
    r->vertices = malloc(sizeof(*r->vertices) * BATCH_VERTICES);
    if (!r->vertices) {
        snprintf(why, why_size, "no memory");
        goto fail;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glDisable(GL_DITHER);
    r->gl = glstream_new(display, r->egl);
    if (!r->gl)
        render3d_log("3D: no memory for the GL contexts\n");
    return r;
fail:
    if (r->egl != EGL_NO_CONTEXT && r->egl) {
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(display, r->egl);
    }
    free(r);
    return 0;
}

void render3d_take_stats(struct render3d *r, struct render3d_stats *stats)
{
    *stats = r->stats;
    memset(&r->stats, 0, sizeof(r->stats));
}

struct render3d_counts render3d_counts;
unsigned int render3d_count_frames;

/* Warp3D's commands need no glFinish here. All that a client may look at
 * when it is told that they are done is in Amiga memory, and the CPU wrote
 * it before this: the bitmap (flush) and the values of a span (span_read)
 * after a glReadPixels, which waits for the drawing. What the commands
 * read there (the ring, texture images, palettes) was copied. Warp3D has no
 * fences or queries that would tell how far the GPU is. glFlush: the GPU
 * goes on while the next commands come.
 *
 * The GL libraries' programs have those (glClientWaitSync, glGetSynciv,
 * GL_QUERY_RESULT_AVAILABLE; shaders' writes without a barrier), and may
 * count on what they always saw: with one of their commands in the batch
 * everything is finished, as it always was. */
void render3d_batch_done(struct render3d *r)
{
    struct render3d_counts *n = &render3d_counts;

    if (r->gl_used) {
        glFinish();
        n->finishes++;
    } else {
        glFlush();
    }
    r->gl_used = glstream_away(r->gl);
    n->served++;
    if (!render3d_count_frames || n->frames < render3d_count_frames)
        return;
    render3d_log("3D: %lu frames: %lu batches served, %lu finishes; %lu draws in %lu batches, %lu triangles, "
                 "%lu states, %lu framebuffers, %lu Z clears; %lu textures (%lu bytes), %lu loads (%lu), "
                 "%lu readbacks (%lu), %lu reads, %lu writes; %lu GL calls\n",
                 n->frames, n->served, n->finishes, n->draws, n->batches, n->triangles, n->states, n->framebuffers,
                 n->depth_clears, n->textures, n->texture_bytes, n->loads, n->load_bytes, n->readbacks,
                 n->readback_bytes, n->reads, n->writes, n->gl_calls);
    memset(n, 0, sizeof(*n));
}

static uint8_t *scratch(struct render3d *r, size_t bytes)
{
    if (bytes > r->pixels_size) {
        uint8_t *bigger = realloc(r->pixels, bytes);

        if (!bigger)
            return 0;
        r->pixels = bigger;
        r->pixels_size = bytes;
    }
    return r->pixels;
}

/* Every change of the framebuffer binding goes through here; c 0: to a
 * framebuffer that is no context's. The binding is the EGL context's own,
 * so the GL libraries' contexts do not touch it. */
static void framebuffer_bind(struct render3d *r, struct context *c, GLuint framebuffer)
{
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    r->bound = c;
}

static void context_free(struct render3d *r, struct context *c)
{
    if (r->bound == c)
        r->bound = 0;           /* GL goes back to framebuffer 0 */
    if (c->framebuffer)
        glDeleteFramebuffers(1, &c->framebuffer);
    if (c->color)
        glDeleteTextures(1, &c->color);
    if (c->depth_stencil)
        glDeleteTextures(1, &c->depth_stencil);
    memset(c, 0, sizeof(*c));
}

void render3d_reset(struct render3d *r)
{
    struct texture *t, *next;

    glstream_reset(r->gl);

    for (unsigned int i = 0; i < MAX_CONTEXTS; ++i)
        if (r->contexts[i].used)
            context_free(r, &r->contexts[i]);
    for (t = r->textures; t; t = next) {
        next = t->next;
        glDeleteTextures(1, &t->name);
        free(t);
    }
    r->textures = 0;
    r->current = r->applied = 0;
    r->batch.count = 0;
}

/* ---- pixels of the target ----------------------------------------------------- */

/* How a destination format keeps its pixels. 16-bit formats: positions of
 * the fields in the pixel, which is little-endian ("PC") or big-endian.
 * 24- and 32-bit formats: the byte of each component (-1: none). */
struct layout {
    uint32_t format;
    unsigned int bytes;
    int little_endian;
    int red_shift, green_shift, blue_shift, green_bits;
    int red, green, blue, alpha;
};

static const struct layout layouts[] = {
    {W3D_FMT_CLUT, 1, 0, 0, 0, 0, 0, 0, 0, 0, -1},
    {W3D_FMT_R5G5B5, 2, 0, 10, 5, 0, 5, 0, 0, 0, 0},
    {W3D_FMT_B5G5R5, 2, 0, 0, 5, 10, 5, 0, 0, 0, 0},
    {W3D_FMT_R5G5B5PC, 2, 1, 10, 5, 0, 5, 0, 0, 0, 0},
    {W3D_FMT_B5G5R5PC, 2, 1, 0, 5, 10, 5, 0, 0, 0, 0},
    {W3D_FMT_R5G6B5, 2, 0, 11, 5, 0, 6, 0, 0, 0, 0},
    {W3D_FMT_B5G6R5, 2, 0, 0, 5, 11, 6, 0, 0, 0, 0},
    {W3D_FMT_R5G6B5PC, 2, 1, 11, 5, 0, 6, 0, 0, 0, 0},
    {W3D_FMT_B5G6R5PC, 2, 1, 0, 5, 11, 6, 0, 0, 0, 0},
    {W3D_FMT_R8G8B8, 3, 0, 0, 0, 0, 0, 0, 1, 2, -1},
    {W3D_FMT_B8G8R8, 3, 0, 0, 0, 0, 0, 2, 1, 0, -1},
    {W3D_FMT_A8R8G8B8, 4, 0, 0, 0, 0, 0, 1, 2, 3, 0},
    {W3D_FMT_A8B8G8R8, 4, 0, 0, 0, 0, 0, 3, 2, 1, 0},
    {W3D_FMT_R8G8B8A8, 4, 0, 0, 0, 0, 0, 0, 1, 2, 3},
    {W3D_FMT_B8G8R8A8, 4, 0, 0, 0, 0, 0, 2, 1, 0, 3},
};

static const struct layout *layout_of(uint32_t format)
{
    for (unsigned int i = 0; i < sizeof(layouts) / sizeof(layouts[0]); ++i)
        if (layouts[i].format == format)
            return &layouts[i];
    return 0;
}

static void unpack_row(const struct layout *l, const uint8_t *from, uint8_t *rgba, unsigned int width)
{
    if (l->bytes == 2) {
        unsigned int gmax = (1u << l->green_bits) - 1;

        for (unsigned int x = 0; x < width; ++x, from += 2, rgba += 4) {
            unsigned int v = l->little_endian ? from[0] | from[1] << 8 : from[0] << 8 | from[1];
            unsigned int r5 = (v >> l->red_shift) & 31, g = (v >> l->green_shift) & gmax, b5 = (v >> l->blue_shift) & 31;

            rgba[0] = (uint8_t)(r5 << 3 | r5 >> 2);
            rgba[1] = (uint8_t)(l->green_bits == 6 ? (g << 2 | g >> 4) : (g << 3 | g >> 2));
            rgba[2] = (uint8_t)(b5 << 3 | b5 >> 2);
            rgba[3] = 255;
        }
        return;
    }
    for (unsigned int x = 0; x < width; ++x, from += l->bytes, rgba += 4) {
        rgba[0] = from[l->red];
        rgba[1] = from[l->green];
        rgba[2] = from[l->blue];
        rgba[3] = l->alpha >= 0 ? from[l->alpha] : 255;
    }
}

static void pack_row(const struct layout *l, const uint8_t *rgba, uint8_t *to, unsigned int width)
{
    if (l->bytes == 2) {
        for (unsigned int x = 0; x < width; ++x, to += 2, rgba += 4) {
            unsigned int g = l->green_bits == 6 ? rgba[1] >> 2 : rgba[1] >> 3;
            unsigned int v = (unsigned int)(rgba[0] >> 3) << l->red_shift | g << l->green_shift |
                             (unsigned int)(rgba[2] >> 3) << l->blue_shift;

            if (l->little_endian) {
                to[0] = (uint8_t)v;
                to[1] = (uint8_t)(v >> 8);
            } else {
                to[0] = (uint8_t)(v >> 8);
                to[1] = (uint8_t)v;
            }
        }
        return;
    }
    for (unsigned int x = 0; x < width; ++x, to += l->bytes, rgba += 4) {
        to[l->red] = rgba[0];
        to[l->green] = rgba[1];
        to[l->blue] = rgba[2];
        if (l->alpha >= 0)
            to[l->alpha] = rgba[3];
    }
}

unsigned int render3d_pack_rgba(uint32_t format, const uint8_t *rgba, uint8_t *to, unsigned int width)
{
    const struct layout *l = layout_of(format);

    if (!l || l->bytes == 1)
        return 0;
    if (rgba)
        pack_row(l, rgba, to, width);
    return l->bytes;
}

static void attach(struct render3d *r, struct context *c)
{
    framebuffer_bind(r, c, c->framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
                           c->have_depth || c->have_stencil ? c->depth_stencil : 0, 0);
}

/* The depth and stencil values of a context into a larger buffer, which has
 * been cleared; the old one goes away. */
static void depth_move(struct render3d *r, struct context *c, GLuint old, GLsizei width, GLsizei height)
{
    GLuint from;

    glGenFramebuffers(1, &from);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, old, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, c->framebuffer);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);
    glDeleteFramebuffers(1, &from);
    glDeleteTextures(1, &old);
    framebuffer_bind(r, c, c->framebuffer);
    r->applied = 0;
}

/* The framebuffer, at least the size of the target; 0 on success. It only
 * grows: the Z buffer belongs to the context, not to the bitmap, and a
 * program that draws into two halves of a bitmap in turn, by
 * W3D_SetDrawRegion's Y offset, has two targets of different heights and
 * expects the Z values to stay (MadWizards' demos do). What is drawn past
 * the target is not written to the bitmap (flush). Its textures are attached
 * and checked when one of them changed (complete), not for each batch. */
static int context_storage(struct render3d *r, struct context *c)
{
    GLsizei width = (GLsizei)c->target.width, height = (GLsizei)c->target.height;
    GLsizei old_width = c->width, old_height = c->height;
    GLuint old_depth = 0;

    if (c->complete && width <= c->width && height <= c->height) {
        if (r->bound != c)
            framebuffer_bind(r, c, c->framebuffer);
        return 0;
    }
    c->complete = 0;
    if (!c->framebuffer)
        glGenFramebuffers(1, &c->framebuffer);
    if (c->color) {
        if (width < c->width)
            width = c->width;
        if (height < c->height)
            height = c->height;
    }
    if (!c->color || c->width != width || c->height != height) {
        if (c->color)
            glDeleteTextures(1, &c->color);
        old_depth = c->depth_stencil;
        c->depth_stencil = 0;
        glGenTextures(1, &c->color);
        glBindTexture(GL_TEXTURE_2D, c->color);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
        framebuffer_bind(r, c, c->framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->color, 0);
        c->width = width;
        c->height = height;
        c->loaded = 0;
        r->applied = 0;
    }
    if ((c->have_depth || c->have_stencil) && !c->depth_stencil) {
        glGenTextures(1, &c->depth_stencil);
        glBindTexture(GL_TEXTURE_2D, c->depth_stencil);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH24_STENCIL8, width, height);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        /* a new buffer starts cleared */
        attach(r, c);
        glDepthMask(GL_TRUE);
        glStencilMask(0xff);
        glDisable(GL_SCISSOR_TEST);
        glClearDepthf(1.0f);
        glClearStencil(0);
        glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        r->applied = 0;
        if (old_depth)
            depth_move(r, c, old_depth, old_width, old_height);
    } else if (old_depth) {
        glDeleteTextures(1, &old_depth);
    }
    attach(r, c);
    render3d_counts.framebuffers++;
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        render3d_log("3D: the framebuffer of context %u (%dx%d) is incomplete\n", c->id, width, height);
        return -1;
    }
    c->complete = 1;
    return 0;
}

/* An 8-bit target's colours, read again before each load and flush: the
 * program may change them at any time. 0 on success. */
static int palette_update(const struct r3d_memory *memory, struct context *c)
{
    uint8_t bytes[1024];
    uint32_t colours[256];

    if (!c->target.palette || memory->read(memory->self, c->target.palette, bytes, sizeof(bytes)))
        return -1;
    for (unsigned int i = 0; i < 256; ++i)
        colours[i] = (uint32_t)bytes[4 * i + 1] << 16 | (uint32_t)bytes[4 * i + 2] << 8 | bytes[4 * i + 3];
    if (c->have_palette && !memcmp(colours, c->palette, sizeof(colours)))
        return 0;
    memcpy(c->palette, colours, sizeof(colours));
    for (unsigned int v = 0; v < 32768; ++v) {
        int r = (int)(v >> 10 << 3 | v >> 12), g = (int)((v >> 5 & 31) << 3 | (v >> 7 & 7)),
            b = (int)((v & 31) << 3 | (v >> 2 & 7));
        unsigned int best = 0, best_distance = ~0u;

        for (unsigned int i = 0; i < 256 && best_distance; ++i) {
            int dr = r - (int)(colours[i] >> 16), dg = g - (int)(colours[i] >> 8 & 255), db = b - (int)(colours[i] & 255);
            /* weighted a little as the eye weighs them */
            unsigned int distance = (unsigned int)(3 * dr * dr + 4 * dg * dg + 2 * db * db);

            if (distance < best_distance)
                best_distance = distance, best = i;
        }
        c->nearest[v] = (uint8_t)best;
    }
    c->have_palette = 1;
    return 0;
}

static void unpack_clut(const struct context *c, const uint8_t *from, uint8_t *rgba, unsigned int width)
{
    for (unsigned int x = 0; x < width; ++x, rgba += 4) {
        uint32_t v = c->palette[from[x]];

        rgba[0] = (uint8_t)(v >> 16);
        rgba[1] = (uint8_t)(v >> 8);
        rgba[2] = (uint8_t)v;
        rgba[3] = 255;
    }
}

static void pack_clut(const struct context *c, const uint8_t *rgba, uint8_t *to, unsigned int width)
{
    for (unsigned int x = 0; x < width; ++x, rgba += 4)
        to[x] = c->nearest[(rgba[0] >> 3) << 10 | (rgba[1] >> 3) << 5 | rgba[2] >> 3];
}

/* Pictures go from and to Amiga memory in one piece if their rows follow
 * each other there without a gap: each piece costs a system call, and the
 * presenter cannot come between the rows of one. Otherwise row by row: what
 * is between the rows is not the picture's. The rows a piece has: */
static uint32_t piece_rows(size_t row, uint32_t bytes_per_row, uint32_t height)
{
    return row == bytes_per_row ? height : 1;
}

/* The target's pixels into the colour texture. */
static int load(struct render3d *r, const struct r3d_memory *memory, struct context *c)
{
    const struct layout *l = layout_of(c->target.format);
    size_t row = (size_t)c->target.width * l->bytes;
    uint32_t rows = piece_rows(row, c->target.bytes_per_row, c->target.height);
    uint8_t *pixels = scratch(r, row * rows + (size_t)c->target.width * c->target.height * 4), *rgba;

    if (!pixels || (l->bytes == 1 && palette_update(memory, c)))
        return -1;
    rgba = pixels + row * rows;
    for (uint32_t y = 0; y < c->target.height; ++y) {
        const uint8_t *from = pixels + row * (y % rows);

        if (y % rows == 0) {
            render3d_counts.reads++;
            if (memory->read(memory->self, c->target.address + y * c->target.bytes_per_row, pixels, row * rows))
                return -1;
        }
        if (l->bytes == 1)
            unpack_clut(c, from, rgba + (size_t)y * c->target.width * 4, c->target.width);
        else
            unpack_row(l, from, rgba + (size_t)y * c->target.width * 4, c->target.width);
    }
    glBindTexture(GL_TEXTURE_2D, c->color);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)c->target.width, (GLsizei)c->target.height, GL_RGBA,
                    GL_UNSIGNED_BYTE, rgba);
    c->loaded = 1;
    r->stats.loads++;
    render3d_counts.loads++;
    render3d_counts.load_bytes += (unsigned long)c->target.width * c->target.height * 4;
    return 0;
}

static void drawn(struct context *c, int x0, int y0, int x1, int y1)
{
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > (int)c->target.width)
        x1 = (int)c->target.width;
    if (y1 > (int)c->target.height)
        y1 = (int)c->target.height;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (!c->drawn) {
        c->x0 = x0, c->y0 = y0, c->x1 = x1, c->y1 = y1;
        c->drawn = 1;
        return;
    }
    if (x0 < c->x0)
        c->x0 = x0;
    if (y0 < c->y0)
        c->y0 = y0;
    if (x1 > c->x1)
        c->x1 = x1;
    if (y1 > c->y1)
        c->y1 = y1;
}

/* What was drawn since the last flush, into the target's memory. */
static int flush(struct render3d *r, const struct r3d_memory *memory, struct context *c)
{
    const struct layout *l;
    unsigned int width, height;
    uint32_t rows;
    uint8_t *pixels, *rgba;
    size_t row;

    if (!c || !c->drawn || !c->target.address)
        goto done;
    l = layout_of(c->target.format);
    width = (unsigned int)(c->x1 - c->x0);
    height = (unsigned int)(c->y1 - c->y0);
    row = (size_t)width * l->bytes;
    rows = piece_rows(row, c->target.bytes_per_row, height);
    pixels = scratch(r, (size_t)width * height * 4 + row * rows);
    if (!pixels || (l->bytes == 1 && palette_update(memory, c)))
        return -1;
    rgba = pixels + row * rows;
    if (r->bound != c)
        framebuffer_bind(r, c, c->framebuffer);
    glReadPixels(c->x0, c->y0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    render3d_counts.readbacks++;
    render3d_counts.readback_bytes += (unsigned long)width * height * 4;
    if (render3d_trace_states && width >= 16 && height >= 8) {
        /* now and then what was drawn, as 16x8 mean colours (rows as GL
         * reads them, from the bottom) */
        static unsigned int flushes, said;

        if (++flushes % 300 == 100 && said++ < 12) {
            render3d_log("3D: flush %u of %ux%u at (%d,%d) to 0x%08x:\n", flushes, width, height, c->x0, c->y0,
                         c->target.address);
            for (unsigned int gy = 0; gy < 8; ++gy) {
                char line[16 * 7 + 1];

                for (unsigned int gx = 0; gx < 16; ++gx) {
                    unsigned long sum[3] = {0, 0, 0}, n = 0;

                    for (unsigned int y = gy * height / 8; y < (gy + 1) * height / 8; ++y)
                        for (unsigned int x = gx * width / 16; x < (gx + 1) * width / 16; ++x, ++n)
                            for (int k = 0; k < 3; ++k)
                                sum[k] += rgba[((size_t)y * width + x) * 4 + (size_t)k];
                    snprintf(line + gx * 7, 8, "%02lx%02lx%02lx ", sum[0] / n, sum[1] / n, sum[2] / n);
                }
                render3d_log("3D:   %s\n", line);
            }
        }
    }
    for (unsigned int y = 0; y < height; y += rows) {
        for (unsigned int i = 0; i < rows; ++i)
            if (l->bytes == 1)
                pack_clut(c, rgba + (size_t)(y + i) * width * 4, pixels + row * i, width);
            else
                pack_row(l, rgba + (size_t)(y + i) * width * 4, pixels + row * i, width);
        render3d_counts.writes++;
        if (memory->write(memory->self,
                          c->target.address + (uint32_t)(c->y0 + (int)y) * c->target.bytes_per_row +
                              (uint32_t)c->x0 * l->bytes,
                          pixels, row * rows))
            return -1;
    }
    r->stats.flushes++;
    render3d_counts.frames++;
done:
    if (c) {
        c->drawn = 0;
        c->loaded = 0;          /* the program may draw on the bitmap now */
    }
    return 0;
}

/* What prepare() is for: drawing onto what the bitmap shows, a clear of
 * all of its colours, or a clear of Z or stencil values alone. The last one
 * does not touch the colours: if the bitmap is not loaded yet, the first
 * drawing after it still does that. */
enum purpose { DRAWING, WHOLE_CLEAR, NO_COLOR };

/* Ready to draw into the current context; 0 if it is. */
static int prepare(struct render3d *r, const struct r3d_memory *memory, enum purpose purpose)
{
    struct context *c = r->current;

    if (!c || !c->target.address)
        return -1;
    if (context_storage(r, c))
        return -1;
    if (!c->loaded && purpose == DRAWING && load(r, memory, c))
        return -1;
    if (purpose != NO_COLOR)
        c->loaded = 1;
    glViewport(0, 0, c->width, c->height);
    return 0;
}

/* ---- state ---------------------------------------------------------------------- */

static GLenum blend_factor(uint32_t w)
{
    static const GLenum factors[] = {
        GL_ONE, GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_DST_COLOR, GL_ONE_MINUS_SRC_COLOR,
        GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA,
        GL_ONE_MINUS_DST_ALPHA, GL_SRC_ALPHA_SATURATE, GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR,
        GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA,
    };
    return w < sizeof(factors) / sizeof(factors[0]) ? factors[w] : GL_ONE;
}

static GLenum compare(uint32_t w)       /* W3D_Z_* and W3D_A_* */
{
    static const GLenum functions[] = {GL_ALWAYS, GL_NEVER, GL_LESS, GL_GEQUAL, GL_LEQUAL,
                                       GL_GREATER, GL_NOTEQUAL, GL_EQUAL, GL_ALWAYS};
    return w < 9 ? functions[w] : GL_ALWAYS;
}

static GLenum stencil_function(uint32_t w)
{
    static const GLenum functions[] = {GL_ALWAYS, GL_NEVER, GL_ALWAYS, GL_LESS, GL_LEQUAL,
                                       GL_EQUAL, GL_GEQUAL, GL_GREATER, GL_NOTEQUAL};
    return w < 9 ? functions[w] : GL_ALWAYS;
}

static GLenum stencil_operation(uint32_t w)
{
    static const GLenum operations[] = {GL_KEEP, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT};
    return w < 7 ? operations[w] : GL_KEEP;
}

static void scissor(struct context *c)
{
    const struct r3d_state *s = &c->state;

    if (c->have_state && (s->enable & W3D_SCISSOR)) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(s->scissor_x, s->scissor_y, s->scissor_width > 0 ? s->scissor_width : 0,
                  s->scissor_height > 0 ? s->scissor_height : 0);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
}

/* The context's state into GL, for drawing. */
static void apply(struct render3d *r, struct context *c)
{
    const struct r3d_state *s = &c->state;
    uint32_t e = c->have_state ? s->enable : W3D_GOURAUD;

    glUseProgram(r->program);
    glUniform2f(r->u_target_size, (float)c->width, (float)c->height);
    glUniform1i(r->u_perspective, (e & W3D_PERSPECTIVE) != 0);
    glUniform1i(r->u_gouraud, (e & W3D_GOURAUD) != 0);
    glUniform1i(r->u_specular, (e & W3D_SPECULAR) != 0);
    glUniform1i(r->u_env, (int)s->texture_env);
    glUniform4fv(r->u_env_color, 1, s->env_color);
    glUniform1i(r->u_alpha_function, (e & W3D_ALPHATEST) ? (int)s->alpha_function : 0);
    glUniform1f(r->u_alpha_reference, s->alpha_reference);
    glUniform1i(r->u_fog_mode, (e & W3D_FOGGING) ? (int)(s->fog_mode == W3D_FOG_INTERPOLATED ? W3D_FOG_LINEAR
                                                                                              : s->fog_mode)
                                                 : 0);
    /* fog_start and fog_end are W (1/z) values, start > end: the drivers
     * of Warp3D 4.2a keep their reciprocals (W3D_Virge's SetFogParams) and
     * compare a vertex's W with them, so linear fog runs over the
     * distance from 1/fog_start to 1/fog_end. ReBirth gives 1 and 5.2e-5
     * with white fog; taken as distances everything came out white.
     * A negative start is a distance behind the eye, as the ViRGE driver
     * and OpenGL take it (New Age: -0.4 and 0.83, fog from -2.5 to 1.2). */
    glUniform3f(r->u_fog, s->fog_start != 0.0f ? 1.0f / s->fog_start : 0.0f,
                s->fog_end > 0.0f ? 1.0f / s->fog_end : 1e30f, s->fog_density);
    glUniform3fv(r->u_fog_color, 1, s->fog_color);
    glUniform1i(r->u_chroma, (e & W3D_CHROMATEST) ? (int)s->chroma_mode : 0);
    glUniform3f(r->u_chroma_low, (float)(s->chroma_low >> 16 & 255) / 255.0f,
                (float)(s->chroma_low >> 8 & 255) / 255.0f, (float)(s->chroma_low & 255) / 255.0f);
    glUniform3f(r->u_chroma_high, (float)(s->chroma_high >> 16 & 255) / 255.0f,
                (float)(s->chroma_high >> 8 & 255) / 255.0f, (float)(s->chroma_high & 255) / 255.0f);
    glUniform1i(r->u_sampler, 0);

    if (e & W3D_BLENDING) {
        glEnable(GL_BLEND);
        glBlendFunc(blend_factor(s->blend_source), blend_factor(s->blend_destination));
    } else {
        glDisable(GL_BLEND);
    }
    if ((e & W3D_ZBUFFER) && c->have_depth) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(compare(s->depth_function));
        glDepthMask((e & W3D_ZBUFFERUPDATE) ? GL_TRUE : GL_FALSE);
        glUniform1i(r->u_depth_test, 1);
    } else {
        /* Without the Z test nothing looks at Z, and programs leave
         * anything in it: StormMESA's clipper gives the vertices it makes
         * no Z then (3.5e18 and the like), and OpenGL clipped those
         * polygons away whole. The backgrounds of Plus and New Age lost
         * every tile that touches the edge of the picture. */
        glUniform1i(r->u_depth_test, 0);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
    }
    if ((e & W3D_STENCILBUFFER) && c->have_stencil) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(stencil_function(s->stencil_function), (GLint)s->stencil_reference, s->stencil_mask);
        glStencilOp(stencil_operation(s->stencil_fail), stencil_operation(s->stencil_depth_fail),
                    stencil_operation(s->stencil_pass));
        glStencilMask(s->stencil_write_mask);
    } else {
        glDisable(GL_STENCIL_TEST);
    }
    glColorMask(c->have_state ? (s->color_mask & 1) != 0 : 1, c->have_state ? (s->color_mask & 2) != 0 : 1,
                c->have_state ? (s->color_mask & 4) != 0 : 1, c->have_state ? (s->color_mask & 8) != 0 : 1);
    if ((e & W3D_LOGICOP) && s->logic_op != W3D_LO_COPY && !r->said_logic_op) {
        render3d_log("3D: logic operation %u is not drawn (OpenGL ES has none)\n", s->logic_op);
        r->said_logic_op = 1;
    }
    if (c->have_state && s->cull != R3D_CULL_NONE) {
        /* the target's y goes down and becomes OpenGL's y going up
         * unchanged: an order clockwise on the target is counter-clockwise
         * to OpenGL */
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glFrontFace(s->cull == R3D_CULL_FRONT_CW ? GL_CCW : GL_CW);
    } else {
        glDisable(GL_CULL_FACE);
    }
    scissor(c);
    r->applied = c;
    render3d_counts.states++;
}

/* ---- textures ----------------------------------------------------------------------- */

static struct texture *texture_find(struct render3d *r, uint32_t id)
{
    for (struct texture *t = r->textures; t; t = t->next)
        if (t->id == id)
            return t;
    return 0;
}

static const unsigned int texel_bytes[W3D_TEXFORMATS] = {0, 1, 2, 2, 3, 2, 4, 1, 1, 2, 1, 4};

static enum texel_kind kind_of(uint32_t format)
{
    switch (format) {
    case W3D_A1R5G5B5: case W3D_A4R4G4B4: case W3D_A8R8G8B8: case W3D_R8G8B8A8:
        return KIND_RGBA;
    case W3D_A8:
        return KIND_ALPHA;
    case W3D_L8:
        return KIND_LUMINANCE;
    case W3D_L8A8:
        return KIND_LUMINANCE_ALPHA;
    case W3D_I8:
        return KIND_INTENSITY;
    default:
        return KIND_RGB;
    }
}

/* A row of texels in a Warp3D format (big-endian) as RGBA. */
static void texels(uint32_t format, const uint8_t *from, const uint8_t *palette, uint8_t *to, unsigned int width)
{
    for (unsigned int x = 0; x < width; ++x, to += 4) {
        unsigned int v;

        switch (format) {
        case W3D_CHUNKY: {
            const uint8_t *p = palette + from[x] * 4u;      /* A R G B */

            to[0] = p[1], to[1] = p[2], to[2] = p[3], to[3] = 255;
            break;
        }
        case W3D_A1R5G5B5:
            v = from[2 * x] << 8 | from[2 * x + 1];
            to[0] = (uint8_t)((v >> 10 & 31) << 3 | (v >> 12 & 7));
            to[1] = (uint8_t)((v >> 5 & 31) << 3 | (v >> 7 & 7));
            to[2] = (uint8_t)((v & 31) << 3 | (v >> 2 & 7));
            to[3] = v & 0x8000 ? 255 : 0;
            break;
        case W3D_R5G6B5:
            v = from[2 * x] << 8 | from[2 * x + 1];
            to[0] = (uint8_t)((v >> 11) << 3 | (v >> 13));
            to[1] = (uint8_t)((v >> 5 & 63) << 2 | (v >> 9 & 3));
            to[2] = (uint8_t)((v & 31) << 3 | (v >> 2 & 7));
            to[3] = 255;
            break;
        case W3D_R8G8B8:
            to[0] = from[3 * x], to[1] = from[3 * x + 1], to[2] = from[3 * x + 2], to[3] = 255;
            break;
        case W3D_A4R4G4B4:
            v = from[2 * x] << 8 | from[2 * x + 1];
            to[0] = (uint8_t)((v >> 8 & 15) * 17);
            to[1] = (uint8_t)((v >> 4 & 15) * 17);
            to[2] = (uint8_t)((v & 15) * 17);
            to[3] = (uint8_t)((v >> 12) * 17);
            break;
        case W3D_A8R8G8B8:
            to[0] = from[4 * x + 1], to[1] = from[4 * x + 2], to[2] = from[4 * x + 3], to[3] = from[4 * x];
            break;
        case W3D_A8:
            to[0] = to[1] = to[2] = 255, to[3] = from[x];
            break;
        case W3D_L8:
            to[0] = to[1] = to[2] = from[x], to[3] = 255;
            break;
        case W3D_L8A8:
            to[0] = to[1] = to[2] = from[2 * x], to[3] = from[2 * x + 1];
            break;
        case W3D_I8:
            to[0] = to[1] = to[2] = to[3] = from[x];
            break;
        case W3D_R8G8B8A8:
            to[0] = from[4 * x], to[1] = from[4 * x + 1], to[2] = from[4 * x + 2], to[3] = from[4 * x + 3];
            break;
        default:
            to[0] = to[1] = to[2] = to[3] = 255;
        }
    }
}

/* body: what follows the structure in its command, for inline_data */
static int texture_image(struct render3d *r, const struct r3d_memory *memory, const struct r3d_texture *t,
                         const uint8_t *body, size_t body_bytes)
{
    struct texture *texture = texture_find(r, t->id);
    uint32_t x = t->x, y = t->y, width = t->part_width ? t->part_width : t->width,
             height = t->part_width ? t->part_height : t->height;
    unsigned int bytes;
    uint32_t row, rows;
    uint8_t palette[1024], *pixels, *source;

    if (!t->id || t->format < 1 || t->format >= W3D_TEXFORMATS || !t->width || !t->height ||
        t->width > MAX_TEXTURE || t->height > MAX_TEXTURE || t->level > 12 || x + width > t->width ||
        y + height > t->height || !width || !height)
        return -1;
    bytes = texel_bytes[t->format];
    row = t->bytes_per_row ? t->bytes_per_row : t->width * bytes;
    if (t->inline_data) {
        size_t before = t->format == W3D_CHUNKY ? 1024 : 0;

        if (body_bytes < before + (size_t)width * height * bytes)
            return -1;
        if (before)
            memcpy(palette, body, 1024);
        body += before;
    } else if (t->format == W3D_CHUNKY && (!t->palette || memory->read(memory->self, t->palette, palette, 1024)))
        return -1;
    if (!texture) {
        if (t->level)
            return -1;
        texture = calloc(1, sizeof(*texture));
        if (!texture)
            return -1;
        texture->id = t->id;
        glGenTextures(1, &texture->name);
        texture->next = r->textures;
        r->textures = texture;
        texture->min_filter = W3D_LINEAR;
        glBindTexture(GL_TEXTURE_2D, texture->name);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    glBindTexture(GL_TEXTURE_2D, texture->name);
    if (!t->level && (texture->width != t->width || texture->height != t->height || !t->part_width)) {
        if (texture->width != t->width || texture->height != t->height) {
            /* a texture of a new size: all of it */
            if (t->inline_data && (width != t->width || height != t->height))
                return -1;
            x = y = 0;
            width = t->width;
            height = t->height;
        }
        texture->width = t->width;
        texture->height = t->height;
        texture->has_mipmaps = 0;
    }
    texture->kind = kind_of(t->format);
    texture->format = t->format;

    rows = piece_rows((size_t)width * bytes, row, height);
    pixels = scratch(r, (size_t)width * height * 4 + (size_t)width * bytes * rows);
    if (!pixels)
        return -1;
    source = pixels + (size_t)width * height * 4;
    for (uint32_t i = 0; i < height; ++i) {
        if (t->inline_data) {
            texels(t->format, body + (size_t)i * width * bytes, palette, pixels + (size_t)i * width * 4, width);
            continue;
        }
        if (i % rows == 0) {
            render3d_counts.reads++;
            if (memory->read(memory->self, t->address + (y + i) * row + x * bytes, source,
                             (size_t)width * bytes * rows))
                return -1;
        }
        texels(t->format, source + (size_t)width * bytes * (i % rows), palette, pixels + (size_t)i * width * 4, width);
    }
    if (render3d_trace_states) {
        /* what came: the mean colour, and the mean difference of
         * neighbouring texels (pictures: small, noise: large) */
        uint64_t sum[4] = {0, 0, 0, 0}, step = 0;
        size_t n = (size_t)width * height;

        for (size_t i = 0; i < n; ++i)
            for (unsigned int k = 0; k < 4; ++k) {
                sum[k] += pixels[i * 4 + k];
                if (i % width)
                    step += (uint64_t)abs((int)pixels[i * 4 + k] - (int)pixels[i * 4 + k - 4]);
            }
        render3d_log("3D: texture %u level %u: format %u, %ux%u (part %u,%u %ux%u), %u bytes a row, at 0x%x: "
                     "mean RGBA %u %u %u %u, neighbour difference %u\n",
                     t->id, t->level, t->format, t->width, t->height, x, y, width, height, row, t->address,
                     (unsigned int)(sum[0] / n), (unsigned int)(sum[1] / n), (unsigned int)(sum[2] / n),
                     (unsigned int)(sum[3] / n), (unsigned int)(step / (n * 4)));
    }
    if (width == t->width && height == t->height)
        glTexImage2D(GL_TEXTURE_2D, (GLint)t->level, GL_RGBA8, (GLsizei)width, (GLsizei)height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, pixels);
    else
        glTexSubImage2D(GL_TEXTURE_2D, (GLint)t->level, (GLint)x, (GLint)y, (GLsizei)width, (GLsizei)height,
                        GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (!t->level && (t->mipmaps || (texture->min_filter >= W3D_NEAREST_MIP_NEAREST))) {
        glGenerateMipmap(GL_TEXTURE_2D);
        texture->has_mipmaps = 1;
    } else if (t->level) {
        texture->has_mipmaps = 1;
    }
    r->stats.textures++;
    render3d_counts.textures++;
    render3d_counts.texture_bytes += (unsigned long)width * height * bytes;
    return 0;
}

static int texture_params(struct render3d *r, const struct r3d_texture_params *p)
{
    static const GLenum minifying[] = {GL_LINEAR, GL_NEAREST, GL_LINEAR, GL_NEAREST_MIPMAP_NEAREST,
                                       GL_LINEAR_MIPMAP_NEAREST, GL_NEAREST_MIPMAP_LINEAR,
                                       GL_LINEAR_MIPMAP_LINEAR};
    struct texture *t = texture_find(r, p->id);

    if (!t)
        return 0;   /* freed meanwhile */
    t->min_filter = p->min_filter <= W3D_LINEAR_MIP_LINEAR ? p->min_filter : W3D_LINEAR;
    glBindTexture(GL_TEXTURE_2D, t->name);
    if (t->min_filter >= W3D_NEAREST_MIP_NEAREST && !t->has_mipmaps) {
        glGenerateMipmap(GL_TEXTURE_2D);
        t->has_mipmaps = 1;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)minifying[t->min_filter]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, p->mag_filter == W3D_NEAREST ? GL_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, p->wrap_s == W3D_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, p->wrap_t == W3D_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    return 0;
}

static void texture_free(struct render3d *r, uint32_t id)
{
    for (struct texture **link = &r->textures; *link; link = &(*link)->next)
        if ((*link)->id == id) {
            struct texture *t = *link;

            *link = t->next;
            glDeleteTextures(1, &t->name);
            free(t);
            return;
        }
}

/* ---- drawing ---------------------------------------------------------------------------- */

static int is_list(uint32_t primitive)
{
    return primitive == R3D_TRIANGLES || primitive == R3D_LINES || primitive == R3D_POINTS;
}

int render3d_trace_states;

/* With render3d_trace_states, each new way of drawing once in the log:
 * the states that decide what a pixel becomes. */
static void trace_state(const struct context *c, const struct texture *t, uint32_t enable)
{
    static uint32_t seen[96][11];
    static unsigned int count;
    const struct r3d_state *s = &c->state;
    uint32_t key[11] = {enable, s->blend_source << 16 | s->blend_destination, s->texture_env,
                        t ? t->format : 0, s->chroma_mode, s->chroma_low, s->chroma_high,
                        s->alpha_function, (uint32_t)(s->alpha_reference * 255.0f), s->depth_function,
                        (uint32_t)(s->fog_color[0] * 255.0f) << 16 | s->fog_mode};

    for (unsigned int i = 0; i < count; ++i)
        if (!memcmp(seen[i], key, sizeof(key)))
            return;
    if (count == sizeof(seen) / sizeof(seen[0]))
        return;
    memcpy(seen[count++], key, sizeof(key));
    render3d_log("3D: drawn with states 0x%x, blend %u/%u, env %u, texture format %u (%ux%u), chroma %u "
                 "0x%x..0x%x, alpha test %u at %u, fog %u %g..%g density %g colour %.2f %.2f %.2f, Z %u\n",
                 enable, s->blend_source, s->blend_destination, s->texture_env, key[3], t ? t->width : 0,
                 t ? t->height : 0, s->chroma_mode, s->chroma_low, s->chroma_high, s->alpha_function, key[8],
                 s->fog_mode, s->fog_start, s->fog_end, s->fog_density, s->fog_color[0], s->fog_color[1],
                 s->fog_color[2], s->depth_function);
}

static unsigned int trace_depth_clears, trace_depth_probes;     /* with render3d_trace_states */

static void batch_draw(struct render3d *r)
{
    static const GLenum modes[R3D_PRIMITIVES] = {GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN, GL_LINES,
                                                  GL_LINE_STRIP, GL_LINE_LOOP, GL_POINTS};
    struct context *c = r->current;
    struct batch *b = &r->batch;
    uint32_t enable = c->have_state ? c->state.enable : W3D_GOURAUD;
    struct texture *t = (enable & W3D_TEXMAPPING) && b->texture ? texture_find(r, b->texture) : 0;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f, grow;

    if (!b->count)
        return;
    if (r->applied != c)
        apply(r, c);
    if (render3d_trace_states)
        trace_state(c, t, enable);
    glUniform1i(r->u_texturing, t != 0);
    if (t) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, t->name);
        glUniform2f(r->u_texture_size, (float)t->width, (float)t->height);
        glUniform1i(r->u_kind, (int)t->kind);
    } else {
        glUniform2f(r->u_texture_size, 1.0f, 1.0f);
    }
    glUniform1f(r->u_point_size, b->size > 0 ? b->size : 1.0f);
    if (b->primitive >= R3D_LINES && b->primitive <= R3D_LINE_LOOP)
        glLineWidth(b->size > 0 ? b->size : 1.0f);

    glBindVertexArray(r->vertex_array);
    glBindBuffer(GL_ARRAY_BUFFER, r->vertex_buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(b->count * sizeof(struct r3d_vertex)), r->vertices, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(struct r3d_vertex), (void *)offsetof(struct r3d_vertex, x));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(struct r3d_vertex), (void *)offsetof(struct r3d_vertex, u));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(struct r3d_vertex), (void *)offsetof(struct r3d_vertex, r));
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(struct r3d_vertex),
                          (void *)offsetof(struct r3d_vertex, specular));
    if (render3d_trace_states) {
        /* the first vertices of every 500th batch, 60 times */
        static unsigned int traced, batches;

        for (uint32_t i = 0; traced < 60 && batches % 500 == 0 && i < b->count && i < 3; ++i) {
            const struct r3d_vertex *v = &r->vertices[i];

            render3d_log("3D: batch %u (%u vertices, primitive %u, texture %ux%u) vertex %u: xyzw %.2f %.2f %.4f %.4f "
                         "uv %.3f %.3f rgba %.3f %.3f %.3f %.3f\n",
                         traced, b->count, b->primitive, t ? t->width : 0, t ? t->height : 0, i, (double)v->x,
                         (double)v->y, (double)v->z, (double)v->w, (double)v->u, (double)v->v, (double)v->r,
                         (double)v->g, (double)v->b, (double)v->a);
        }
        if (traced < 60 && batches % 500 == 0)
            traced++;
        batches++;
    }
    if (render3d_trace_states && (enable & W3D_ZBUFFER) && trace_depth_clears >= 100 && trace_depth_probes < 24) {
        /* whether anything of a Z-tested batch is drawn, and if not, if
         * it would be without the Z test or without the scissor */
        GLuint query;
        GLuint passed[3] = {0, 0, 0};

        trace_depth_probes++;
        glGenQueries(1, &query);
        for (int pass = 0; pass < 3; ++pass) {
            if (pass) {
                glColorMask(0, 0, 0, 0);
                glDepthMask(GL_FALSE);
                if (pass == 1)
                    glDisable(GL_DEPTH_TEST);
                else
                    glDisable(GL_SCISSOR_TEST);
            }
            glBeginQuery(GL_ANY_SAMPLES_PASSED, query);
            glDrawArrays(modes[b->primitive], 0, (GLsizei)b->count);
            glEndQuery(GL_ANY_SAMPLES_PASSED);
            glGetQueryObjectuiv(query, GL_QUERY_RESULT, &passed[pass]);
            if (passed[0])
                break;
        }
        glDeleteQueries(1, &query);
        render3d_log("3D: Z probe: %u vertices at %.1f,%.1f z %.4f: drawn %u, without the Z test %u, without the "
                     "scissor %u; scissor %s %d,%d %dx%d\n", b->count, (double)r->vertices[0].x,
                     (double)r->vertices[0].y, (double)r->vertices[0].z, passed[0], passed[1], passed[2],
                     (enable & W3D_SCISSOR) ? "on" : "off", c->state.scissor_x, c->state.scissor_y,
                     c->state.scissor_width, c->state.scissor_height);
        r->applied = 0;
    } else
        glDrawArrays(modes[b->primitive], 0, (GLsizei)b->count);
    r->stats.draws++;
    r->stats.vertices += b->count;
    render3d_counts.batches++;
    if (b->primitive == R3D_TRIANGLES)
        render3d_counts.triangles += b->count / 3;
    else if (b->primitive <= R3D_TRIANGLE_FAN && b->count > 2)
        render3d_counts.triangles += b->count - 2;
    /* where it may have drawn: the vertices' box, and the scissor */
    for (uint32_t i = 0; i < b->count; ++i) {
        const struct r3d_vertex *v = &r->vertices[i];

        if (v->x < x0) x0 = v->x;
        if (v->y < y0) y0 = v->y;
        if (v->x > x1) x1 = v->x;
        if (v->y > y1) y1 = v->y;
    }
    grow = (b->size > 1 ? b->size : 1) / 2 + 1;
    if ((enable & W3D_SCISSOR) && c->have_state) {
        const struct r3d_state *s = &c->state;

        if (x0 < (float)s->scissor_x) x0 = (float)s->scissor_x;
        if (y0 < (float)s->scissor_y) y0 = (float)s->scissor_y;
        if (x1 > (float)(s->scissor_x + s->scissor_width)) x1 = (float)(s->scissor_x + s->scissor_width);
        if (y1 > (float)(s->scissor_y + s->scissor_height)) y1 = (float)(s->scissor_y + s->scissor_height);
    }
    if (x0 <= x1 && y0 <= y1 && x0 < 1e9f && y0 < 1e9f && x1 > -1e9f && y1 > -1e9f)
        drawn(c, (int)floorf(x0 - grow), (int)floorf(y0 - grow), (int)ceilf(x1 + grow), (int)ceilf(y1 + grow));
    b->count = 0;
}

static int draw(struct render3d *r, const struct r3d_memory *memory, const struct r3d_draw *d,
                const struct r3d_vertex *vertices)
{
    struct batch *b = &r->batch;

    if (d->primitive >= R3D_PRIMITIVES || d->count > BATCH_VERTICES)
        return -1;
    if (!r->current)
        return -1;
    if (b->count && !(is_list(d->primitive) && b->primitive == d->primitive && b->texture == d->texture &&
                      b->size == d->size && b->count + d->count <= BATCH_VERTICES))
        batch_draw(r);
    if (!b->count) {
        if (prepare(r, memory, DRAWING))
            return -1;
        b->primitive = d->primitive;
        b->texture = d->texture;
        b->size = d->size;
    }
    memcpy(r->vertices + b->count, vertices, d->count * sizeof(*vertices));
    b->count += d->count;
    render3d_counts.draws++;
    if (!is_list(d->primitive))
        batch_draw(r);
    return 0;
}

static int clear(struct render3d *r, const struct r3d_memory *memory, const struct r3d_clear *k)
{
    struct context *c = r->current;
    const struct r3d_state *s;
    int scissored, whole;
    GLbitfield bits = 0;

    if (!c)
        return -1;
    s = &c->state;
    scissored = c->have_state && (s->enable & W3D_SCISSOR);
    whole = (k->buffers & R3D_CLEAR_COLOR) &&
            (!scissored || (s->scissor_x <= 0 && s->scissor_y <= 0 &&
                            s->scissor_x + s->scissor_width >= (int)c->target.width &&
                            s->scissor_y + s->scissor_height >= (int)c->target.height));
    if (prepare(r, memory, whole ? WHOLE_CLEAR : k->buffers & R3D_CLEAR_COLOR ? DRAWING : NO_COLOR))
        return -1;
    if (k->buffers & R3D_CLEAR_COLOR) {
        glColorMask(1, 1, 1, 1);
        glClearColor((float)(k->color >> 16 & 255) / 255.0f, (float)(k->color >> 8 & 255) / 255.0f,
                     (float)(k->color & 255) / 255.0f, (float)(k->color >> 24) / 255.0f);
        bits |= GL_COLOR_BUFFER_BIT;
        if (scissored)
            drawn(c, s->scissor_x, s->scissor_y, s->scissor_x + s->scissor_width, s->scissor_y + s->scissor_height);
        else
            drawn(c, 0, 0, (int)c->target.width, (int)c->target.height);
    }
    if ((k->buffers & R3D_CLEAR_DEPTH) && c->have_depth) {
        if (render3d_trace_states && ++trace_depth_clears >= 100 && trace_depth_clears < 106)
            render3d_log("3D: Z clear %u to %g, scissor %s %d,%d %dx%d\n", trace_depth_clears, k->depth,
                         scissored ? "on" : "off", s->scissor_x, s->scissor_y, s->scissor_width, s->scissor_height);
        glDepthMask(GL_TRUE);
        glClearDepthf(k->depth);
        bits |= GL_DEPTH_BUFFER_BIT;
        render3d_counts.depth_clears++;
    }
    if ((k->buffers & R3D_CLEAR_STENCIL) && c->have_stencil) {
        glStencilMask(0xff);
        glClearStencil((GLint)k->stencil);
        bits |= GL_STENCIL_BUFFER_BIT;
    }
    scissor(c);
    if (bits)
        glClear(bits);
    r->applied = 0;
    return 0;
}

/* ---- depth and stencil values ---------------------------------------------------------- */

static int probe_size(struct render3d *r, GLsizei width, GLsizei height)
{
    if (r->probe_width < width || r->probe_height < height) {
        glDeleteTextures(1, &r->probe_color);
        glGenTextures(1, &r->probe_color);
        glBindTexture(GL_TEXTURE_2D, r->probe_color);
        r->probe_width = width > r->probe_width ? width : r->probe_width;
        r->probe_height = height > r->probe_height ? height : r->probe_height;
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, r->probe_width, r->probe_height);
    }
    framebuffer_bind(r, 0, r->probe_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r->probe_color, 0);
    return 0;
}

static void quad(void)
{
    static const float corners[] = {-1, -1, 1, -1, -1, 1, 1, 1};

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static int span_read(struct render3d *r, const struct r3d_memory *memory, const struct r3d_span *s)
{
    struct context *c = r->current;
    uint8_t *pixels;
    uint32_t *values;

    if (!c || !s->count || s->count > MAX_TARGET || s->x < 0 || s->y < 0 ||
        s->x + (int64_t)s->count > (int64_t)c->target.width || s->y >= (int)c->target.height)
        return -1;
    if (context_storage(r, c))
        return -1;
    pixels = scratch(r, (size_t)s->count * 8);
    if (!pixels)
        return -1;
    values = (uint32_t *)(void *)(pixels + (size_t)s->count * 4);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glColorMask(1, 1, 1, 1);
    r->applied = 0;
    if (s->buffer == R3D_SPAN_DEPTH) {
        if (!c->have_depth)
            return -1;
        probe_size(r, (GLsizei)s->count, 1);
        glDisable(GL_STENCIL_TEST);
        glViewport(0, 0, (GLsizei)s->count, 1);
        glUseProgram(r->depth_program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, c->depth_stencil);
        glUniform1i(r->u_depth_sampler, 0);
        glUniform2i(r->u_depth_origin, s->x, s->y);
        quad();
        glReadPixels(0, 0, (GLsizei)s->count, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        for (uint32_t i = 0; i < s->count; ++i) {
            float d = (float)((uint32_t)pixels[4 * i] << 16 | (uint32_t)pixels[4 * i + 1] << 8 | pixels[4 * i + 2]) /
                      16777215.0f;
            memcpy(&values[i], &d, 4);
        }
        return memory->write(memory->self, s->reply, values, (size_t)s->count * 4);
    }
    if (s->buffer != R3D_SPAN_STENCIL || !c->have_stencil)
        return -1;
    /* bit by bit: where the bit is set, add its value to red */
    probe_size(r, (GLsizei)c->width, (GLsizei)c->height);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, c->depth_stencil, 0);
    glViewport(0, 0, c->width, c->height);
    glEnable(GL_SCISSOR_TEST);
    glScissor(s->x, s->y, (GLsizei)s->count, 1);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(r->plain_program);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_STENCIL_TEST);
    glStencilMask(0);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    for (unsigned int bit = 0; bit < 8; ++bit) {
        glStencilFunc(GL_EQUAL, 1 << bit, 1u << bit);
        glUniform4f(r->u_plain_color, (float)(1u << bit) / 255.0f, 0, 0, 0);
        quad();
    }
    glReadPixels(s->x, s->y, (GLsizei)s->count, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    for (uint32_t i = 0; i < s->count; ++i)
        pixels[i] = pixels[4 * i];
    return memory->write(memory->self, s->reply, pixels, s->count);
}

static int span_write(struct render3d *r, const struct r3d_span *s, const uint8_t *data, size_t bytes)
{
    struct context *c = r->current;
    size_t values = s->buffer == R3D_SPAN_DEPTH ? (size_t)s->count * 4 : ((size_t)s->count + 3) & ~(size_t)3;
    const uint8_t *mask = s->has_mask ? data + values : 0;

    if (!c || !s->count || s->count > MAX_TARGET || bytes < values + (mask ? s->count : 0) || s->x < 0 ||
        s->y < 0 || s->x + (int64_t)s->count > (int64_t)c->target.width || s->y >= (int)c->target.height)
        return -1;
    if (context_storage(r, c))
        return -1;
    glViewport(0, 0, c->width, c->height);
    glDisable(GL_BLEND);
    r->applied = 0;
    if (s->buffer == R3D_SPAN_DEPTH) {
        float *points;
        uint32_t n = 0;

        if (!c->have_depth)
            return -1;
        points = (float *)(void *)scratch(r, (size_t)s->count * 12);
        if (!points)
            return -1;
        for (uint32_t i = 0; i < s->count; ++i) {
            if (mask && !mask[i])
                continue;
            points[3 * n] = (float)(s->x + (int)i);
            points[3 * n + 1] = (float)s->y;
            memcpy(&points[3 * n + 2], data + 4 * i, 4);
            n++;
        }
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_ALWAYS);
        glDepthMask(GL_TRUE);
        glColorMask(0, 0, 0, 0);
        glUseProgram(r->write_program);
        glUniform2f(r->u_write_size, (float)c->width, (float)c->height);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindVertexArray(0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, points);
        if (n)
            glDrawArrays(GL_POINTS, 0, (GLsizei)n);
        return 0;
    }
    if (s->buffer != R3D_SPAN_STENCIL || !c->have_stencil)
        return -1;
    glEnable(GL_SCISSOR_TEST);
    glStencilMask(s->stencil_write_mask);
    for (uint32_t i = 0; i < s->count; ++i) {
        if (mask && !mask[i])
            continue;
        glScissor(s->x + (int)i, s->y, 1, 1);
        glClearStencil(data[i]);
        glClear(GL_STENCIL_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);
    return 0;
}

/* ---- commands --------------------------------------------------------------------------- */

static struct context *context_select(struct render3d *r, const struct r3d_context *k)
{
    struct context *free_one = 0;

    for (unsigned int i = 0; i < MAX_CONTEXTS; ++i) {
        struct context *c = &r->contexts[i];

        if (c->used && c->id == k->id) {
            if (k->destroy) {
                /* the commands after it are still for the context before */
                struct context *current = r->current == c ? 0 : r->current;

                if (r->applied == c)
                    r->applied = 0;
                context_free(r, c);
                return current;
            }
            return c;
        }
        if (!c->used && !free_one)
            free_one = c;
    }
    if (k->destroy)
        return r->current;
    if (!free_one)
        return 0;
    free_one->used = 1;
    free_one->id = k->id;
    return free_one;
}

static int target(struct render3d *r, const struct r3d_memory *memory, const struct r3d_target *t)
{
    struct context *c = r->current;
    const struct layout *l = layout_of(t->format);

    if (!c || !l || !t->width || !t->height || t->width > MAX_TARGET || t->height > MAX_TARGET ||
        t->bytes_per_row < t->width * l->bytes)
        return -1;
    if (c->drawn && flush(r, memory, c))
        return -1;
    if (c->target.address != t->address || c->target.format != t->format || c->target.width != t->width ||
        c->target.height != t->height || c->target.bytes_per_row != t->bytes_per_row)
        c->loaded = 0;
    if (l->bytes == 1 && !t->palette)
        return -1;
    c->target = *t;
    return 0;
}

#define BODY(type) ((const struct type *)(const void *)(header + 1))
#define NEEDS(type) do { if (header->bytes < sizeof(*header) + sizeof(struct type)) goto malformed; } while (0)

int render3d_execute(struct render3d *r, const struct r3d_memory *memory, const void *commands, size_t bytes)
{
    const uint8_t *at = commands, *end = at + bytes;

    while (at < end) {
        const struct r3d_header *header = (const void *)at;

        if ((size_t)(end - at) < sizeof(*header) || header->bytes < sizeof(*header) || (header->bytes & 7) ||
            header->bytes > (size_t)(end - at))
            goto malformed;
        r->stats.commands++;
        /* anything but more drawing ends a batch */
        if (header->op != R3D_DRAW && header->op != R3D_NOP && r->batch.count)
            batch_draw(r);
        if (header->op >= R3D_GL_FIRST && header->op < R3D_GL_OPS) {
            /* the GL libraries' commands: a failed one is skipped alone */
            r->gl_used = 1;
            if (glstream_execute(r->gl, memory, header->op, at + sizeof(*header), header->bytes - sizeof(*header)) &&
                r->stats.gl_failed++ < 20)
                render3d_log("GL: command %u not done\n", (unsigned int)header->op);
            at += header->bytes;
            continue;
        }
        if (header->op != R3D_NOP && header->op != R3D_WRAP)
            glstream_leave(r->gl);
        switch (header->op) {
        case R3D_NOP:
            break;
        case R3D_WRAP:
            return 0;
        case R3D_CONTEXT:
            NEEDS(r3d_context);
            r->current = context_select(r, BODY(r3d_context));
            break;
        case R3D_TARGET:
            NEEDS(r3d_target);
            if (render3d_trace_states) {
                static unsigned int said;
                static uint32_t last;
                const struct r3d_target *k = BODY(r3d_target);

                if (k->address != last && said++ < 40)
                    render3d_log("3D: target 0x%08x, %ux%u, %u bytes a row, format %u\n", k->address, k->width,
                                 k->height, k->bytes_per_row, k->format);
                last = k->address;
            }
            if (target(r, memory, BODY(r3d_target)))
                goto malformed;
            break;
        case R3D_STATE:
            NEEDS(r3d_state);
            if (!r->current)
                goto malformed;
            r->current->state = *BODY(r3d_state);
            r->current->have_state = 1;
            if (r->applied == r->current)
                r->applied = 0;
            break;
        case R3D_CLEAR:
            NEEDS(r3d_clear);
            if (render3d_trace_states) {
                static unsigned int said;
                const struct r3d_clear *k = BODY(r3d_clear);

                if (said++ < 20)
                    render3d_log("3D: clear %u: colour 0x%08x, Z %g, stencil %u\n", k->buffers, k->color, k->depth,
                                 k->stencil);
            }
            if (clear(r, memory, BODY(r3d_clear)))
                goto malformed;
            break;
        case R3D_DRAW: {
            const struct r3d_draw *d = BODY(r3d_draw);

            NEEDS(r3d_draw);
            if (header->bytes < sizeof(*header) + sizeof(*d) + (size_t)d->count * sizeof(struct r3d_vertex) ||
                draw(r, memory, d, (const struct r3d_vertex *)(const void *)(d + 1)))
                goto malformed;
            break;
        }
        case R3D_TEXTURE:
            NEEDS(r3d_texture);
            if (texture_image(r, memory, BODY(r3d_texture), (const uint8_t *)(BODY(r3d_texture) + 1),
                              header->bytes - sizeof(*header) - sizeof(struct r3d_texture)))
                render3d_log("3D: texture %u: image not taken\n", BODY(r3d_texture)->id);
            break;
        case R3D_TEXTURE_PARAMS:
            NEEDS(r3d_texture_params);
            texture_params(r, BODY(r3d_texture_params));
            break;
        case R3D_TEXTURE_FREE:
            NEEDS(r3d_id);
            texture_free(r, BODY(r3d_id)->id);
            break;
        case R3D_FLUSH:
            if (flush(r, memory, r->current))
                goto malformed;
            break;
        case R3D_BUFFERS:
            NEEDS(r3d_buffers);
            if (!r->current)
                goto malformed;
            r->current->have_depth = BODY(r3d_buffers)->depth != 0;
            r->current->have_stencil = BODY(r3d_buffers)->stencil != 0;
            r->current->complete = 0;
            if (!r->current->have_depth && !r->current->have_stencil && r->current->depth_stencil) {
                glDeleteTextures(1, &r->current->depth_stencil);
                r->current->depth_stencil = 0;
            }
            r->applied = 0;
            break;
        case R3D_READ:
            NEEDS(r3d_span);
            if (span_read(r, memory, BODY(r3d_span)))
                render3d_log("3D: a span of the %s buffer could not be read\n",
                             BODY(r3d_span)->buffer == R3D_SPAN_DEPTH ? "Z" : "stencil");
            break;
        case R3D_WRITE:
            NEEDS(r3d_span);
            if (span_write(r, BODY(r3d_span), (const uint8_t *)(BODY(r3d_span) + 1),
                           header->bytes - sizeof(*header) - sizeof(struct r3d_span)))
                render3d_log("3D: a span of the %s buffer could not be written\n",
                             BODY(r3d_span)->buffer == R3D_SPAN_DEPTH ? "Z" : "stencil");
            break;
        default:
            goto malformed;
        }
        at += header->bytes;
    }
    if (r->batch.count)
        batch_draw(r);
    return 0;
malformed:
    render3d_log("3D: command %u at byte %u of %u is not valid; the rest is skipped\n",
                 (unsigned int)((const struct r3d_header *)(const void *)at)->op,
                 (unsigned int)(at - (const uint8_t *)commands), (unsigned int)bytes);
    r->batch.count = 0;
    return -1;
}
