// SPDX-License-Identifier: GPL-2.0-only
/*
 * amithlon-gl: the supervisor's presenter, drawn by the GPU.
 *
 * Started by the supervisor's presenter process in its place (see
 * amithlon_display_abi.h for what it is given). It shows the emulator's
 * video memory on the screen with OpenGL ES 3 through Mesa (GBM and EGL on
 * the KMS device), in the screen's own video mode:
 *
 *   1. the rows of video memory that amithlon_fb says were written are
 *      uploaded into a texture of the Amiga's picture (8, 16 or 32 bits as
 *      they are);
 *   2. a shader turns that into colours (palette lookup for 8 bits, RGB565
 *      and XRGB8888 unpacked) in a texture of the same size, only when
 *      something changed;
 *   3. that is scaled onto the screen: by a whole factor with nearest
 *      pixels (amithlon.scale=integer), or with "sharp bilinear" filtering,
 *      which keeps pixels square and only blends at their edges (fit,
 *      stretch); and shown with a page flip at the next vertical blank.
 *
 * The mouse pointer is the KMS cursor, as in the CPU presenter.
 *
 * It also has the renderer of the Amiga's 3D libraries, in a thread
 * (render3d_serve.c). As "amithlon-gl --3d-only" it is nothing but that, in
 * a process beside the CPU presenter, for a PC whose graphics chip cannot do
 * the above: no screen, no graphics card, Mesa's software renderer.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <gbm.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include "amithlon_display_abi.h"
#include "amithlon_fb_abi.h"

enum scale { SCALE_FIT, SCALE_INTEGER, SCALE_STRETCH };

static struct display_shared *display;
static int control = AMITHLON_CONTROL_FD;
static const uint8_t *video_memory;
static size_t video_memory_bytes;

static void say(const char *format, ...)
{
    va_list list;

    fputs("display: ", stdout);
    va_start(list, format);
    vprintf(format, list);
    va_end(list);
    fflush(stdout);
}

#include "render3d.h"

/* the 3D renderer's lines (render3d.c), in our log */
void render3d_log(const char *format, ...)
{
    va_list list;

    fputs("display: ", stdout);
    va_start(list, format);
    vprintf(format, list);
    va_end(list);
    fflush(stdout);
}

static uint64_t now_ns(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

/* A boot option amithlon.NAME=VALUE from the kernel's command line. */
static int boot_option(const char *name, char *value, size_t size)
{
    char line[4096], key[64];
    size_t length;
    FILE *f = fopen("/proc/cmdline", "r");
    char *word, *rest;

    if (!f)
        return 0;
    length = fread(line, 1, sizeof(line) - 1, f);
    fclose(f);
    line[length] = 0;
    snprintf(key, sizeof(key), "%s=", name);
    for (word = strtok_r(line, " \n", &rest); word; word = strtok_r(0, " \n", &rest))
        if (!strncmp(word, key, strlen(key))) {
            snprintf(value, size, "%s", word + strlen(key));
            return 1;
        }
    return 0;
}

#ifdef AMITHLON_TEST_MESA
/* Only in test builds: amithlon.test_mesa=NAME=VALUE,NAME=VALUE sets
 * variables for Mesa, e.g. MESA_GLES_VERSION_OVERRIDE=2.0 for a chip
 * without OpenGL ES 3. */
static void test_mesa(void)
{
    char list[512], *rest, *value;

    if (!boot_option("amithlon.test_mesa", list, sizeof(list)))
        return;
    for (char *one = strtok_r(list, ",", &rest); one; one = strtok_r(0, ",", &rest))
        if ((value = strchr(one, '='))) {
            *value++ = 0;
            setenv(one, value, 1);
            say("TEST BUILD: %s=%s\n", one, value);
        }
}
#endif

static int display_lock(void)
{
    for (int i = 0; i < 10000; ++i) {
        if (!__atomic_exchange_n(&display->lock, 1, __ATOMIC_ACQUIRE))
            return 0;
        sched_yield();
    }
    return -1;
}

static void display_unlock(void)
{
    __atomic_store_n(&display->lock, 0, __ATOMIC_RELEASE);
}

#include "picture_gl.h"

/* ---- KMS ---------------------------------------------------------------- */

struct output {
    int card;
    uint32_t connector, crtc;
    drmModeModeInfo mode;
    drmModeCrtc *saved;
};

static int connector_internal(uint32_t type)
{
    return type == DRM_MODE_CONNECTOR_eDP || type == DRM_MODE_CONNECTOR_LVDS || type == DRM_MODE_CONNECTOR_DSI;
}

/* The connected output (a built-in panel first), its preferred mode and a
 * CRTC that can drive it. */
static int output_find(struct output *output)
{
    drmModeRes *resources = drmModeGetResources(output->card);
    drmModeConnector *best = 0;

    if (!resources)
        return -1;
    for (int i = 0; i < resources->count_connectors; ++i) {
        drmModeConnector *c = drmModeGetConnector(output->card, resources->connectors[i]);

        if (!c)
            continue;
        if (c->connection == DRM_MODE_CONNECTED && c->count_modes &&
            (!best || (connector_internal(c->connector_type) && !connector_internal(best->connector_type)))) {
            if (best)
                drmModeFreeConnector(best);
            best = c;
        } else {
            drmModeFreeConnector(c);
        }
    }
    if (!best) {
        drmModeFreeResources(resources);
        return -1;
    }
    output->connector = best->connector_id;
    output->mode = best->modes[0];
    for (int m = 0; m < best->count_modes; ++m)
        if (best->modes[m].type & DRM_MODE_TYPE_PREFERRED) {
            output->mode = best->modes[m];
            break;
        }
    output->crtc = 0;
    for (int e = 0; e < best->count_encoders && !output->crtc; ++e) {
        drmModeEncoder *encoder = drmModeGetEncoder(output->card, best->encoders[e]);

        if (!encoder)
            continue;
        for (int c = 0; c < resources->count_crtcs; ++c)
            if (encoder->possible_crtcs & (1U << c)) {
                output->crtc = resources->crtcs[c];
                break;
            }
        drmModeFreeEncoder(encoder);
    }
    drmModeFreeConnector(best);
    drmModeFreeResources(resources);
    if (!output->crtc)
        return -1;
    output->saved = drmModeGetCrtc(output->card, output->crtc);
    return 0;
}

/* ---- GBM and EGL -------------------------------------------------------- */

struct gpu {
    struct gbm_device *device;
    struct gbm_surface *surface;
    EGLDisplay egl;
    EGLContext context;
    EGLSurface window;
    struct gbm_bo *shown_bo;
    uint32_t shown_fb;
    int flip_pending, mode_set;
    int gl21;                   /* desktop OpenGL 2.1 and not OpenGL ES 3 */
};

/* The same screen with desktop OpenGL 2.1, for a graphics chip without
 * OpenGL ES 3 (unless amithlon.gl21=0). 0 if the chip can do it. */
static int gpu_start_21(struct gpu *gpu, const struct output *output)
{
    static const EGLint config_wanted[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
    static const EGLint none[] = {EGL_NONE};
    EGLConfig configs[64], chosen = 0;
    EGLint count = 0;
    GLint largest = 0;
    const char *name;
    char why[512] = "";

    if (gpu->egl == EGL_NO_DISPLAY || !eglBindAPI(EGL_OPENGL_API) ||
        !eglChooseConfig(gpu->egl, config_wanted, configs, 64, &count))
        return -1;
    for (EGLint i = 0; i < count && !chosen; ++i) {
        EGLint visual = 0;

        if (eglGetConfigAttrib(gpu->egl, configs[i], EGL_NATIVE_VISUAL_ID, &visual) &&
            (uint32_t)visual == GBM_FORMAT_XRGB8888)
            chosen = configs[i];
    }
    if (!chosen)
        return -1;
    gpu->context = eglCreateContext(gpu->egl, chosen, EGL_NO_CONTEXT, none);
    if (gpu->context == EGL_NO_CONTEXT)
        return -1;
    gpu->window = eglCreateWindowSurface(gpu->egl, chosen, (EGLNativeWindowType)gpu->surface, 0);
    /* Made current for its name, then the 3D renderer tries itself. */
    if (gpu->window == EGL_NO_SURFACE || !eglMakeCurrent(gpu->egl, gpu->window, gpu->window, gpu->context))
        return -1;
    name = (const char *)glGetString(GL_RENDERER);
    if (!name || strstr(name, "llvmpipe") || strstr(name, "softpipe")) {
        /* drawn by the CPU all the same: then rather by the supervisor */
#ifdef AMITHLON_TEST_MESA
        say("TEST BUILD: a software renderer is taken for a graphics chip\n");
#else
        return -1;
#endif
    }
    /* An Amiga screen may be as large as the monitor, and is one texture:
     * Radeons of the 9500 to the X850 and Intel's of that time end at 2048. */
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
    if (largest < output->mode.hdisplay || largest < output->mode.vdisplay) {
        say("GPU presenter: OpenGL 2.1 of %s has textures up to %d, the screen is %ux%u\n", name ? name : "(no name)",
            largest, output->mode.hdisplay, output->mode.vdisplay);
        return -1;
    }
    render3d_gl21 = 1;
    if (render3d_check(gpu->egl, why, sizeof(why))) {
        say("GPU presenter: OpenGL 2.1 of %s does not pass the test: %s\n", name ? name : "(no name)", why);
        return -1;
    }
    return eglBindAPI(EGL_OPENGL_API) && eglMakeCurrent(gpu->egl, gpu->window, gpu->window, gpu->context) ? 0 : -1;
}

static int gpu_start_es3(struct gpu *gpu, struct output *output)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    static const EGLint config_wanted[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    static const EGLint context_wanted[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    EGLConfig configs[64], chosen = 0;
    EGLint count = 0, major, minor;

    gpu->device = gbm_create_device(output->card);
    if (!gpu->device || !get_display)
        return -1;
    gpu->surface = gbm_surface_create(gpu->device, output->mode.hdisplay, output->mode.vdisplay,
                                      GBM_FORMAT_XRGB8888, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    if (!gpu->surface)
        return -1;
    gpu->egl = get_display(EGL_PLATFORM_GBM_KHR, gpu->device, 0);
    if (gpu->egl == EGL_NO_DISPLAY || !eglInitialize(gpu->egl, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
        return -1;
    if (!eglChooseConfig(gpu->egl, config_wanted, configs, 64, &count))
        return -1;
    /* The configuration whose native format is the surface's. */
    for (EGLint i = 0; i < count && !chosen; ++i) {
        EGLint visual = 0;

        if (eglGetConfigAttrib(gpu->egl, configs[i], EGL_NATIVE_VISUAL_ID, &visual) &&
            (uint32_t)visual == GBM_FORMAT_XRGB8888)
            chosen = configs[i];
    }
    if (!chosen)
        return -1;
    gpu->context = eglCreateContext(gpu->egl, chosen, EGL_NO_CONTEXT, context_wanted);
    if (gpu->context == EGL_NO_CONTEXT)
        return -1;
    gpu->window = eglCreateWindowSurface(gpu->egl, chosen, (EGLNativeWindowType)gpu->surface, 0);
    if (gpu->window == EGL_NO_SURFACE || !eglMakeCurrent(gpu->egl, gpu->window, gpu->window, gpu->context))
        return -1;
    return 0;
}

static int gpu_start(struct gpu *gpu, struct output *output)
{
    char option[8];

    if (gpu_start_es3(gpu, output)) {
        if (boot_option("amithlon.gl21", option, sizeof(option)) && !strcmp(option, "0")) {
            if (gpu->egl != EGL_NO_DISPLAY && eglQueryString(gpu->egl, EGL_VERSION))
                say("GPU presenter: no OpenGL ES 3, and amithlon.gl21=0: OpenGL 2.1 is not tried\n");
            return -1;
        }
        if (gpu_start_21(gpu, output))
            return -1;
        gpu->gl21 = 1;
        display->replaceable = 1;
    }
    say("GPU presenter: %s, %s (EGL %s), %ux%u@%u on the screen\n", glGetString(GL_RENDERER),
        glGetString(GL_VERSION), eglQueryString(gpu->egl, EGL_VERSION), output->mode.hdisplay, output->mode.vdisplay,
        output->mode.vrefresh);
    return 0;
}

static void flip_done(int card, unsigned int sequence, unsigned int seconds, unsigned int microseconds,
                      void *data)
{
    (void)card, (void)sequence, (void)seconds, (void)microseconds;
    *(int *)data = 0;
}

static void bo_destroyed(struct gbm_bo *bo, void *data)
{
    uint32_t fb = (uint32_t)(uintptr_t)data;

    if (fb)
        drmModeRmFB(gbm_device_get_fd(gbm_bo_get_device(bo)), fb);
}

/* Waits for a page flip that is still pending. */
static void flip_wait(struct gpu *gpu, struct output *output)
{
    drmEventContext events = {.version = 2, .page_flip_handler = flip_done};

    while (gpu->flip_pending) {
        struct pollfd wait = {.fd = output->card, .events = POLLIN};

        if (poll(&wait, 1, 1000) <= 0) {
            gpu->flip_pending = 0;      /* a flip that never comes: go on */
            break;
        }
        drmHandleEvent(output->card, &events);
    }
}

/* Shows what was drawn: at the next vertical blank, or by setting the
 * mode the first time. */
static int gpu_present(struct gpu *gpu, struct output *output)
{
    struct gbm_bo *bo;
    uint32_t fb;

    flip_wait(gpu, output);
    if (!eglSwapBuffers(gpu->egl, gpu->window))
        return -1;
    bo = gbm_surface_lock_front_buffer(gpu->surface);
    if (!bo)
        return -1;
    fb = (uint32_t)(uintptr_t)gbm_bo_get_user_data(bo);
    if (!fb) {
        uint32_t handles[4] = {gbm_bo_get_handle(bo).u32}, pitches[4] = {gbm_bo_get_stride(bo)}, offsets[4] = {0};

        if (drmModeAddFB2(output->card, gbm_bo_get_width(bo), gbm_bo_get_height(bo), GBM_FORMAT_XRGB8888,
                          handles, pitches, offsets, &fb, 0)) {
            gbm_surface_release_buffer(gpu->surface, bo);
            return -1;
        }
        gbm_bo_set_user_data(bo, (void *)(uintptr_t)fb, bo_destroyed);
    }
    if (!gpu->mode_set) {
        if (drmModeSetCrtc(output->card, output->crtc, fb, 0, 0, &output->connector, 1, &output->mode)) {
            gbm_surface_release_buffer(gpu->surface, bo);
            return -1;
        }
        gpu->mode_set = 1;
    } else if (!drmModePageFlip(output->card, output->crtc, fb, DRM_MODE_PAGE_FLIP_EVENT, &gpu->flip_pending)) {
        gpu->flip_pending = 1;
    } else if (drmModeSetCrtc(output->card, output->crtc, fb, 0, 0, &output->connector, 1, &output->mode)) {
        gbm_surface_release_buffer(gpu->surface, bo);
        return -1;
    }
    if (gpu->shown_bo)
        gbm_surface_release_buffer(gpu->surface, gpu->shown_bo);
    gpu->shown_bo = bo;
    gpu->shown_fb = fb;
    return 0;
}

/* ---- Shaders ------------------------------------------------------------ */

static const char *vertex_source =
    "#version 300 es\n"
    "out vec2 at;\n"
    "void main() {\n"
    "    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));\n"
    "    at = corner;\n"
    "    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

/* Pass 1: the Amiga's pixels to colours, one to one. */
static const char *convert_source =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "uniform highp sampler2D frame;\n"
    "uniform highp sampler2D palette;\n"
    "uniform int depth;\n"
    "uniform int format;\n"             /* AMITHLON_FORMAT_*: 5 and 11 0rrrrrgggggbbbbb, 10 and 11 big-endian, 6 ARGB */
    "in vec2 at;\n"
    "out vec4 colour;\n"
    "void main() {\n"
    /* Row y of the colour texture is row y of the Amiga's picture, as in
     * the uploaded one; the scaling pass turns it the right way up. */
    "    ivec2 texel = ivec2(gl_FragCoord.xy);\n"
    "    vec4 v = texelFetch(frame, texel, 0);\n"
    "    if (depth == 8)\n"
    "        colour = texelFetch(palette, ivec2(int(v.r * 255.0 + 0.5), 0), 0);\n"
    "    else if (depth == 32 && format == 6)\n"
    "        colour = vec4(v.g, v.b, v.a, 1.0);\n"   /* A8R8G8B8: A, R, G, B in memory */
    "    else if (depth == 32)\n"
    "        colour = vec4(v.b, v.g, v.r, 1.0);\n"   /* XRGB8888 little-endian: B, G, R, X in memory */
    "    else if (format == 5 || format == 10 || format == 11) {\n"
    /* uploaded as 5:6:5; the 16 bits again, swapped if big-endian, then
     * as 1:5:5:5 or 5:6:5 */
    "        int p = int(v.r * 31.0 + 0.5) << 11 | int(v.g * 63.0 + 0.5) << 5 | int(v.b * 31.0 + 0.5);\n"
    "        if (format != 5) p = (p >> 8 | p << 8) & 65535;\n"
    "        if (format == 10)\n"
    "            colour = vec4(float(p >> 11) / 31.0, float(p >> 5 & 63) / 63.0, float(p & 31) / 31.0, 1.0);\n"
    "        else\n"
    "            colour = vec4(vec3(float(p >> 10 & 31), float(p >> 5 & 31), float(p & 31)) / 31.0, 1.0);\n"
    "    } else\n"
    "        colour = vec4(v.rgb, 1.0);\n"
    "}\n";

/* Pass 2: onto the screen. With "sharp" the texture coordinate is moved so
 * that bilinear filtering only blends across the edge of an Amiga pixel,
 * over the width of one screen pixel. */
static const char *scale_source =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform sampler2D picture;\n"
    "uniform vec2 size;\n"          /* the Amiga's picture, in pixels */
    "uniform vec2 factor;\n"        /* screen pixels per Amiga pixel */
    "uniform int sharp;\n"
    "in vec2 at;\n"
    "out vec4 colour;\n"
    "void main() {\n"
    "    vec2 uv = vec2(at.x, 1.0 - at.y);\n"
    "    if (sharp == 1) {\n"
    /* Centres of Amiga pixels at whole numbers: between two of them
     * the colour is the nearer one's, except within half a screen pixel
     * of their common edge (at .5), where it blends from one to the next. */
    "        vec2 t = uv * size - 0.5;\n"
    "        vec2 whole = floor(t);\n"
    "        vec2 blend = clamp((t - whole - 0.5) * factor + 0.5, 0.0, 1.0);\n"
    "        uv = (whole + blend + 0.5) / size;\n"
    "    }\n"
    "    colour = texture(picture, uv);\n"
    "}\n";

/* The same for OpenGL 2.1 (GLSL 1.20, without whole numbers and bits). The
 * conversion is one program for each kind of screen: MODE is 0 for 8 bits,
 * 1 for XRGB8888, 2 for ARGB, 3 for 5:6:5, and for the 16-bit formats that
 * come as two bytes each, 4 for 1:5:5:5, 5 for big-endian 5:6:5, 6 for
 * big-endian 1:5:5:5. */
static const char *vertex_source_21 =
    "attribute vec2 corner;\n"
    "varying vec2 at;\n"
    "void main() {\n"
    "    at = corner;\n"
    "    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char *convert_source_21 =
    "uniform sampler2D frame, palette;\n"
    "varying vec2 at;\n"
    "void main() {\n"
    "    vec4 v = texture2D(frame, at);\n"     /* nearest, one to one: the middle of its texel */
    "#if MODE == 0\n"
    "    gl_FragColor = texture2D(palette, vec2((v.r * 255.0 + 0.5) / 256.0, 0.5));\n"
    "#elif MODE == 1\n"
    "    gl_FragColor = vec4(v.b, v.g, v.r, 1.0);\n"
    "#elif MODE == 2\n"
    "    gl_FragColor = vec4(v.g, v.b, v.a, 1.0);\n"
    "#elif MODE == 3\n"
    "    gl_FragColor = vec4(v.rgb, 1.0);\n"
    "#else\n"
    "#if MODE == 4\n"                          /* the high byte, then the low one */
    "    vec2 b = floor(v.ar * 255.0 + 0.5);\n"
    "#else\n"
    "    vec2 b = floor(v.ra * 255.0 + 0.5);\n"
    "#endif\n"
    "    float low = floor(b.y / 32.0);\n"     /* green's bits in the low byte */
    "    float blue = b.y - low * 32.0;\n"
    "#if MODE == 5\n"
    "    float red = floor(b.x / 8.0);\n"
    "    gl_FragColor = vec4(red / 31.0, ((b.x - red * 8.0) * 8.0 + low) / 63.0, blue / 31.0, 1.0);\n"
    "#else\n"
    "    float red = floor(b.x / 4.0);\n"
    "    float green = (b.x - red * 4.0) * 8.0 + low;\n"
    "    gl_FragColor = vec4((red - floor(red / 32.0) * 32.0) / 31.0, green / 31.0, blue / 31.0, 1.0);\n"
    "#endif\n"
    "#endif\n"
    "}\n";
#define MODES_21 7

static const char *scale_source_21 =
    "uniform sampler2D picture;\n"
    "uniform vec2 size, factor;\n"
    "uniform int sharp;\n"
    "varying vec2 at;\n"
    "void main() {\n"
    "    vec2 uv = vec2(at.x, 1.0 - at.y);\n"
    "    if (sharp == 1) {\n"
    "        vec2 t = uv * size - 0.5;\n"
    "        vec2 whole = floor(t);\n"
    "        uv = (whole + clamp((t - whole - 0.5) * factor + 0.5, 0.0, 1.0) + 0.5) / size;\n"
    "    }\n"
    "    gl_FragColor = texture2D(picture, uv);\n"
    "}\n";

static GLuint shader(GLenum kind, const char *head, const char *source)
{
    GLuint s = glCreateShader(kind);
    GLint ok = 0;
    const char *parts[2] = {head, source};

    glShaderSource(s, 2, parts, 0);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];

        glGetShaderInfoLog(s, sizeof(log), 0, log);
        say("GPU presenter: a shader does not compile: %s\n", log);
        return 0;
    }
    return s;
}

/* head: for OpenGL 2.1 the lines before both shaders, else 0 */
static GLuint program(const char *head, const char *fragment)
{
    GLuint v = shader(GL_VERTEX_SHADER, head ? head : "", head ? vertex_source_21 : vertex_source),
           f = shader(GL_FRAGMENT_SHADER, head ? head : "", fragment), p;
    GLint ok = 0;

    if (!v || !f)
        return 0;
    p = glCreateProgram();
    if (head)
        glBindAttribLocation(p, 0, "corner");
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok ? p : 0;
}

/* ---- The picture -------------------------------------------------------- */

struct picture {
    int gl21;
    GLuint converts[MODES_21];  /* OpenGL 2.1: the program of each kind of screen, once it was needed */
    GLuint convert, scale, frame, palette, colours, framebuffer, vertices;
    struct screen_mode mode;    /* what the textures are made for */
    struct palette shown_palette;
    int valid;
    uint64_t tracked[65536 / 64];
    struct amithlon_fb_changes changes;
};

static void texture_parameters(GLint filter)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static int mode_21(const struct screen_mode *mode)
{
    if (mode->bpp == 8)
        return 0;
    if (mode->bpp == 32)
        return mode->format == 6 ? 2 : 1;
    return mode->format == 5 ? 4 : mode->format == 10 ? 5 : mode->format == 11 ? 6 : 3;
}

/* The texture of the Amiga's picture as it is in video memory. */
static void frame_format(const struct picture *p, const struct screen_mode *mode, GLint *inside, GLenum *format,
                         GLenum *type)
{
    *type = GL_UNSIGNED_BYTE;
    if (mode->bpp == 32) {
        *inside = GL_RGBA8, *format = GL_RGBA;
    } else if (mode->bpp == 16 && (!p->gl21 || mode_21(mode) == 3)) {
        *inside = GL_RGB565, *format = GL_RGB, *type = GL_UNSIGNED_SHORT_5_6_5;
        if (p->gl21)
            *inside = GL_RGB;   /* GL_RGB565 is OpenGL ES's */
    } else if (mode->bpp == 16) {
        *inside = 0x8045, *format = GL_LUMINANCE_ALPHA;     /* GL_LUMINANCE8_ALPHA8 */
    } else if (p->gl21) {
        *inside = 0x8040, *format = GL_LUMINANCE;           /* GL_LUMINANCE8 */
    } else {
        *inside = GL_R8, *format = GL_RED;
    }
}

/* The four corners, with the program in use. */
static void picture_quad(const struct picture *p)
{
    static const GLfloat corners[] = {0, 0, 1, 0, 0, 1, 1, 1};

    if (p->gl21) {
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
        glEnableVertexAttribArray(0);
    } else {
        glBindVertexArray(p->vertices);
    }
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static int picture_start(struct picture *p, int gl21)
{
    p->gl21 = gl21;
    if (gl21) {
        /* all of them now: one that the chip does not take is known before
         * the first picture */
        for (int i = 0; i < MODES_21; ++i) {
            char head[48];

            snprintf(head, sizeof(head), "#version 120\n#define MODE %d\n", i);
            p->converts[i] = program(head, convert_source_21);
            if (!p->converts[i])
                return -1;
        }
        p->scale = program("#version 120\n", scale_source_21);
    } else {
        p->convert = program(0, convert_source);
        p->scale = program(0, scale_source);
    }
    if ((!gl21 && !p->convert) || !p->scale)
        return -1;
    glGenTextures(1, &p->frame);
    glGenTextures(1, &p->palette);
    glGenTextures(1, &p->colours);
    glGenFramebuffers(1, &p->framebuffer);
    if (!gl21)
        glGenVertexArrays(1, &p->vertices);
    glBindTexture(GL_TEXTURE_2D, p->palette);
    texture_parameters(GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    return 0;
}

static void upload_rows(const struct picture *p, const struct screen_mode *mode, uint32_t first, uint32_t last)
{
    uint32_t size = mode->bpp / 8;
    GLint inside;
    GLenum format, type;
    size_t origin = ((size_t)mode->yoffset * mode->xres_virtual + mode->xoffset) * size;

    frame_format(p, mode, &inside, &format, &type);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)mode->xres_virtual);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)first, (GLsizei)mode->xres, (GLsizei)(last - first + 1),
                    format, type, video_memory + origin + (size_t)first * mode->xres_virtual * size);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

/* The first and last visible rows on pages written since the last call;
 * returns 0 if there are none. */
static int written_rows(struct picture *p, const struct screen_mode *mode, uint32_t *first, uint32_t *last)
{
    uint64_t size = mode->bpp / 8, row_bytes = (uint64_t)mode->xres_virtual * size;
    uint64_t origin = ((uint64_t)mode->yoffset * mode->xres_virtual + mode->xoffset) * size;
    uint64_t end = origin + (uint64_t)mode->yres * row_bytes;
    int any = 0;

    p->changes.pages = (uint64_t)(uintptr_t)p->tracked;
    p->changes.page_bits = sizeof(p->tracked) * 8;     /* in: the room there is */
    render3d_memory_lock();
    if (ioctl(control, AMITHLON_FB_GET_CHANGES, &p->changes)) {
        render3d_memory_unlock();
        return -1;
    }
    render3d_memory_unlock();
    if (p->changes.lost)
        any = 1, *first = 0, *last = mode->yres - 1;
    for (uint32_t word = 0; word < sizeof(p->tracked) / 8 && !(any && *first == 0 && *last == mode->yres - 1);
         ++word) {
        uint64_t bits = p->tracked[word];

        while (bits) {
            uint64_t page = (uint64_t)word * 64 + (uint64_t)__builtin_ctzll(bits);
            uint64_t from = page * 4096, to = from + 4096;

            bits &= bits - 1;
            if (to <= origin || from >= end)
                continue;
            uint32_t top = from <= origin ? 0 : (uint32_t)((from - origin) / row_bytes);
            uint32_t bottom = (uint32_t)((to - 1 - origin) / row_bytes);

            if (bottom >= mode->yres)
                bottom = mode->yres - 1;
            if (!any || top < *first)
                *first = top;
            if (!any || bottom > *last)
                *last = bottom;
            any = 1;
        }
    }
    return any;
}

/* Brings the colour texture up to date. Returns 1 if it changed. */
static int picture_update(struct picture *p, const struct screen_mode *mode, const struct palette *palette)
{
    uint32_t first = 0, last = 0;
    int rows, all = !p->valid || memcmp(&p->mode, mode, sizeof(*mode)) != 0;
    int new_palette = mode->bpp == 8 && (all || memcmp(&p->shown_palette, palette, sizeof(*palette)) != 0);

    if (all && (!p->valid || p->mode.xres != mode->xres || p->mode.yres != mode->yres ||
                p->mode.bpp != mode->bpp || (p->gl21 && p->mode.format != mode->format))) {
        GLint inside;
        GLenum format, type;

        frame_format(p, mode, &inside, &format, &type);
        glBindTexture(GL_TEXTURE_2D, p->frame);
        texture_parameters(GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, inside, (GLsizei)mode->xres, (GLsizei)mode->yres, 0, format, type, 0);
        glBindTexture(GL_TEXTURE_2D, p->colours);
        texture_parameters(GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)mode->xres, (GLsizei)mode->yres, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, p->framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p->colours, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    rows = written_rows(p, mode, &first, &last);
    if (rows < 0)
        return -1;
    if (all)
        first = 0, last = mode->yres - 1, rows = 1;
    if (!rows && !new_palette)
        return 0;
    if (rows) {
        glBindTexture(GL_TEXTURE_2D, p->frame);
        upload_rows(p, mode, first, last);
    }
    if (new_palette) {
        uint8_t rgba[256][4];

        for (int i = 0; i < 256; ++i) {
            rgba[i][0] = (uint8_t)(palette->rgb[i][0] >> 8);
            rgba[i][1] = (uint8_t)(palette->rgb[i][1] >> 8);
            rgba[i][2] = (uint8_t)(palette->rgb[i][2] >> 8);
            rgba[i][3] = 255;
        }
        glBindTexture(GL_TEXTURE_2D, p->palette);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        p->shown_palette = *palette;
    }
    /* Pass 1, over the rows that changed (all of them for a new palette). */
    glBindFramebuffer(GL_FRAMEBUFFER, p->framebuffer);
    glViewport(0, 0, (GLsizei)mode->xres, (GLsizei)mode->yres);
    if (!new_palette && !all) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, (GLint)first, (GLsizei)mode->xres, (GLsizei)(last - first + 1));
    }
    if (p->gl21)
        p->convert = p->converts[mode_21(mode)];
    glUseProgram(p->convert);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, p->frame);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, p->palette);
    glUniform1i(glGetUniformLocation(p->convert, "frame"), 0);
    glUniform1i(glGetUniformLocation(p->convert, "palette"), 1);
    glUniform1i(glGetUniformLocation(p->convert, "depth"), (GLint)mode->bpp);
    glUniform1i(glGetUniformLocation(p->convert, "format"), (GLint)mode->format);
    picture_quad(p);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    p->mode = *mode;
    p->valid = 1;
    return 1;
}

struct place {
    uint32_t left, top, width, height;
};

static struct place place_picture(enum scale scale, const struct screen_mode *mode, const drmModeModeInfo *screen)
{
    struct place at;
    uint32_t w = screen->hdisplay, h = screen->vdisplay;

    if (scale == SCALE_STRETCH) {
        at.width = w, at.height = h;
    } else if (scale == SCALE_INTEGER) {
        uint32_t f = w / mode->xres < h / mode->yres ? w / mode->xres : h / mode->yres;

        if (!f)
            f = 1;
        at.width = mode->xres * f, at.height = mode->yres * f;
    } else if ((uint64_t)w * mode->yres <= (uint64_t)h * mode->xres) {
        at.width = w, at.height = (uint32_t)((uint64_t)w * mode->yres / mode->xres);
    } else {
        at.height = h, at.width = (uint32_t)((uint64_t)h * mode->xres / mode->yres);
    }
    if (at.width > w)
        at.width = w;
    if (at.height > h)
        at.height = h;
    at.left = (w - at.width) / 2;
    at.top = (h - at.height) / 2;
    return at;
}

/* Pass 2: the whole screen. */
static void picture_draw(struct picture *p, enum scale scale, const struct place *at, const drmModeModeInfo *screen)
{
    glViewport(0, 0, screen->hdisplay, screen->vdisplay);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport((GLint)at->left, (GLint)(screen->vdisplay - at->top - at->height), (GLsizei)at->width,
               (GLsizei)at->height);
    glUseProgram(p->scale);
    glBindTexture(GL_TEXTURE_2D, p->colours);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, scale == SCALE_INTEGER ? GL_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, scale == SCALE_INTEGER ? GL_NEAREST : GL_LINEAR);
    glUniform1i(glGetUniformLocation(p->scale, "picture"), 0);
    glUniform2f(glGetUniformLocation(p->scale, "size"), (float)p->mode.xres, (float)p->mode.yres);
    glUniform2f(glGetUniformLocation(p->scale, "factor"), (float)at->width / (float)p->mode.xres,
                (float)at->height / (float)p->mode.yres);
    glUniform1i(glGetUniformLocation(p->scale, "sharp"), scale != SCALE_INTEGER);
    picture_quad(p);
}

/* ---- The pointer: the KMS cursor ------------------------------------------ */

struct pointer {
    int on, shown, have_image;
    uint32_t size, handle[2], next, *view[2];
    int32_t at_x, at_y;
    uint32_t for_width, for_columns;
    uint32_t image[1024];
    struct amithlon_fb_cursor state;
};

static void pointer_start(struct output *output, struct pointer *pointer)
{
    char option[8] = "";
    uint64_t width = 64;
    uint32_t shown = 1;

    if (boot_option("amithlon.cursor", option, sizeof(option)) && !strcmp(option, "0")) {
        say("amithlon.cursor=0: the emulator draws the mouse pointer itself\n");
        return;
    }
    if (!drmGetCap(output->card, DRM_CAP_CURSOR_WIDTH, &width) && width >= 64 && width <= 256)
        pointer->size = (uint32_t)width;
    else
        pointer->size = 64;
    for (int i = 0; i < 2; ++i) {
        struct drm_mode_create_dumb create = {.width = pointer->size, .height = pointer->size, .bpp = 32};
        struct drm_mode_map_dumb map = {0};
        void *view;

        if (drmIoctl(output->card, DRM_IOCTL_MODE_CREATE_DUMB, &create) || create.pitch != pointer->size * 4)
            goto none;
        pointer->handle[i] = create.handle;
        map.handle = create.handle;
        if (drmIoctl(output->card, DRM_IOCTL_MODE_MAP_DUMB, &map))
            goto none;
        view = mmap(0, (size_t)pointer->size * pointer->size * 4, PROT_READ | PROT_WRITE, MAP_SHARED, output->card,
                    (off_t)map.offset);
        if (view == MAP_FAILED)
            goto none;
        pointer->view[i] = view;
        memset(view, 0, (size_t)pointer->size * pointer->size * 4);
    }
    if (drmModeSetCursor(output->card, output->crtc, pointer->handle[0], pointer->size, pointer->size))
        goto none;
    drmModeSetCursor(output->card, output->crtc, 0, 0, 0);
    if (ioctl(control, AMITHLON_FB_SET_POINTER, &shown))
        goto none;
    pointer->on = 1;
    say("the mouse pointer is the graphics card's cursor (%ux%u; amithlon.cursor=0 leaves it to the emulator)\n",
        pointer->size, pointer->size);
    return;
none:
    say("the graphics device has no cursor that can be used: the emulator draws the mouse pointer itself\n");
}

static void pointer_update(struct output *output, struct pointer *pointer, const struct place *at,
                           const struct screen_mode *mode)
{
    uint32_t drawn;
    int new_image;
    int32_t x, y;

    if (!pointer->on || ioctl(control, AMITHLON_FB_GET_CURSOR, &pointer->state))
        return;
    if (!pointer->state.visible) {
        if (pointer->shown)
            drmModeSetCursor(output->card, output->crtc, 0, 0, 0);
        pointer->shown = 0;
        return;
    }
    drawn = (uint32_t)(32ULL * at->width / mode->xres);
    if (drawn > pointer->size)
        drawn = pointer->size;
    if (!drawn)
        drawn = 1;
    new_image = !pointer->have_image || memcmp(pointer->image, pointer->state.image, sizeof(pointer->image)) ||
                pointer->for_width != at->width || pointer->for_columns != mode->xres;
    if (new_image) {
        uint32_t *out = pointer->view[pointer->next];

        for (uint32_t row = 0; row < pointer->size; ++row)
            for (uint32_t column = 0; column < pointer->size; ++column)
                out[row * pointer->size + column] =
                    row < drawn && column < drawn
                        ? pointer->state.image[(row * 32 / drawn) * 32 + column * 32 / drawn] : 0;
        memcpy(pointer->image, pointer->state.image, sizeof(pointer->image));
        pointer->have_image = 1;
        pointer->for_width = at->width;
        pointer->for_columns = mode->xres;
        drmModeSetCursor(output->card, output->crtc, pointer->handle[pointer->next], pointer->size, pointer->size);
        pointer->next ^= 1;
        pointer->shown = 1;
        pointer->at_x = pointer->at_y = INT32_MIN;
    } else if (!pointer->shown) {
        drmModeSetCursor(output->card, output->crtc, pointer->handle[pointer->next ^ 1], pointer->size,
                         pointer->size);
        pointer->shown = 1;
        pointer->at_x = pointer->at_y = INT32_MIN;
    }
    x = (int32_t)at->left + (int32_t)((int64_t)pointer->state.x * at->width / mode->xres);
    y = (int32_t)at->top + (int32_t)((int64_t)pointer->state.y * at->height / mode->yres);
    if (x != pointer->at_x || y != pointer->at_y) {
        drmModeMoveCursor(output->card, output->crtc, x, y);
        pointer->at_x = x;
        pointer->at_y = y;
    }
}

/* The pages of the screen written directly so far, by the processor: a number
 * that grows with each page written for the first time since GET_CHANGES.
 * Drawing commands are not in it. */
static uint64_t pages_written(void)
{
    struct amithlon_fb_stats stats;

    memset(&stats, 0, sizeof(stats));
    return ioctl(control, AMITHLON_FB_GET_STATS, &stats) ? 0 : stats.write_faults;
}

/* Something has just woken the presenter. If it was a direct write, it is
 * perhaps only the first: a program without double buffering (Velocity)
 * copies its next frame into the visible screen from the top down, and a
 * picture taken now would have that frame's first rows above the last frame.
 * So wait until nothing new was written for a millisecond, about five at
 * most, for programs that draw all the time. What drawing commands or a
 * change of the visible part have made is complete and is not waited for.
 * The pointer goes on moving. Only with amithlon.settle=1: it costs a
 * millisecond or more, and was only ever seen to help in QEMU. */
static void writes_settle(struct output *output, struct pointer *pointer, const struct place *at,
                          const struct screen_mode *mode)
{
    static uint64_t settled;
    uint64_t start = now_ns(), now;

    while ((now = pages_written()) != settled) {
        settled = now;
        if (now_ns() - start >= 5000000)
            return;
        usleep(1000);
        pointer_update(output, pointer, at, mode);
    }
}

/* ---- Main ----------------------------------------------------------------- */

static int give_up(const char *why)
{
    say("GPU presenter: %s; the supervisor draws the screen itself instead\n", why);
    if (display)
        __atomic_store_n(&display->ready, 2, __ATOMIC_RELEASE);
    return 1;
}

/* The boot options of the 3D renderer. Returns 0 if there is to be none. */
static int options_3d(void)
{
    char option[16];

    render3d_trace_states = boot_option("amithlon.trace3d", option, sizeof(option)) && strcmp(option, "0");
    if (boot_option("amithlon.count3d", option, sizeof(option)))
        render3d_count_frames = (unsigned int)strtoul(option, 0, 10);
    return !boot_option("amithlon.3d", option, sizeof(option)) || strcmp(option, "0");
}

/* --3d-only: the 3D renderer without a screen. */
static int only_3d(void)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay egl;
    EGLint major, minor;
    char page[32];

    if (!options_3d())
        return 0;
#ifdef AMITHLON_TEST_MESA
    /* amithlon.test_end3d=SECONDS: the renderer dies then */
    if (boot_option("amithlon.test_end3d", page, sizeof(page)))
        alarm((unsigned int)strtoul(page, 0, 10));
#endif
    egl = get_display ? get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0) : EGL_NO_DISPLAY;
    if (egl == EGL_NO_DISPLAY || !eglInitialize(egl, &major, &minor)) {
        say("3D: Mesa cannot be started without a screen (EGL error 0x%x); no 3D\n", eglGetError());
        return 1;
    }
    snprintf(page, sizeof(page), "/proc/self/fd/%d", AMITHLON_DISPLAY_FD);
    render3d_serve_alone(egl, page);
    return 1;
}

int main(int argc, char **argv)
{
    static struct output output;
    static struct gpu gpu;
    static struct picture picture;
    static struct pointer pointer;
    enum scale scale = SCALE_FIT;
    char option[16];
    struct place at = {0};
    int ready = 0, redraw = 1, settle;
    uint64_t frames = 0, uploads = 0, since;

    signal(SIGPIPE, SIG_IGN);
    /* The names the supervisor gave these processes went with its execve;
     * /hotkeys looks for "display" to ask it for a picture. */
    prctl(PR_SET_NAME, argc > 1 && !strcmp(argv[1], "--3d-only") ? "render3d" : "display");
    if (argc > 1 && !strcmp(argv[1], "--3d-only"))
        return only_3d();
#ifdef AMITHLON_TEST_MESA
    test_mesa();    /* not for the above: the software renderer is no old chip */
#endif
    display = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, AMITHLON_DISPLAY_FD, 0);
    if (display == MAP_FAILED) {
        display = 0;
        return give_up("the shared page is not there");
    }
    /* As much video memory as the module was given. */
    {
        FILE *f = fopen("/sys/module/amithlon_fb/parameters/vram_mb", "r");
        unsigned int megabytes = 0;

        if (!f || fscanf(f, "%u", &megabytes) != 1 || megabytes < 16 || megabytes > 256)
            megabytes = 64;
        if (f)
            fclose(f);
        video_memory_bytes = (size_t)megabytes << 20;
    }
    video_memory = mmap(0, video_memory_bytes, PROT_READ, MAP_SHARED, control, 0);
    if (video_memory == MAP_FAILED)
        return give_up("the video memory cannot be mapped");
    if (boot_option("amithlon.scale", option, sizeof(option)))
        scale = !strcmp(option, "integer") ? SCALE_INTEGER : !strcmp(option, "stretch") ? SCALE_STRETCH : SCALE_FIT;
    settle = boot_option("amithlon.settle", option, sizeof(option)) && strcmp(option, "0");
    if (settle)
        say("GPU presenter: waits for direct writes to the screen to end (amithlon.settle)\n");

    output.card = open(argc > 1 ? argv[1] : "/dri-card0", O_RDWR | O_CLOEXEC);
    if (output.card < 0)
        return give_up("the graphics device cannot be opened");
    if (output_find(&output))
        return give_up("the graphics device has no usable output");
    if (gpu_start(&gpu, &output))
        return give_up("OpenGL ES 3 through Mesa cannot be started on this device");
    if (picture_start(&picture, gpu.gl21))
        return give_up("the shaders cannot be made");
    /* Warp3D's renderer, in a thread of its own with a context of its own:
     * it serves /dev/amithlon_3d (amithlon.3d=0 leaves it out) */
    if (options_3d())
        render3d_serve_start(gpu.egl);
#ifdef AMITHLON_TEST_MESA
    /* amithlon.test_endgl=SECONDS: this process dies then */
    if (boot_option("amithlon.test_endgl", option, sizeof(option)))
        alarm((unsigned int)strtoul(option, 0, 10));
#endif
    display->limit_width = output.mode.hdisplay;
    display->limit_height = output.mode.vdisplay;
    pointer_start(&output, &pointer);
    since = now_ns();

    while (!__atomic_load_n(&display->stop, __ATOMIC_ACQUIRE)) {
        struct screen_mode mode;
        struct palette palette;
        struct pollfd wait = {.fd = control, .events = POLLIN | POLLPRI};
        int changed, wanted;

        if (display_lock())
            return give_up("the shared page stays locked");
        mode = display->mode;
        palette = display->palette;
        display_unlock();
        if (!mode.xres || !mode.yres || mode.xres > 8192 || mode.yres > 8192 ||
            (mode.bpp != 8 && mode.bpp != 16 && mode.bpp != 32) ||
            ((uint64_t)(mode.yoffset + mode.yres) * mode.xres_virtual + mode.xoffset) * (mode.bpp / 8) >
                video_memory_bytes) {
            usleep(30000);
            continue;
        }
        if (!picture.valid || picture.mode.xres != mode.xres || picture.mode.yres != mode.yres)
            redraw = 1;
        changed = picture_update(&picture, &mode, &palette);
        if (changed < 0)
            return give_up("amithlon_fb does not answer");
        wanted = picture_wanted();
        if (changed || redraw || wanted) {
            at = place_picture(scale, &mode, &output.mode);
            picture_draw(&picture, scale, &at, &output.mode);
            if (wanted)
                picture_of_frame(output.card, output.mode.hdisplay, output.mode.vdisplay);
            if (gpu_present(&gpu, &output)) {
                if (!ready)
                    return give_up("the picture cannot be shown");
                say("GPU presenter: a frame could not be shown\n");
            }
            ++frames;
            uploads += changed > 0;
            redraw = 0;
            if (!ready) {
                ready = 1;
                __atomic_store_n(&display->ready, 1, __ATOMIC_RELEASE);
            }
        }
        pointer_update(&output, &pointer, &at, &mode);
        if (now_ns() - since > 60000000000ULL) {
            struct amithlon_fb_stats stats;
            static uint64_t last_faults, last_ops;
            uint64_t ops = 0;

            memset(&stats, 0, sizeof(stats));
            ioctl(control, AMITHLON_FB_GET_STATS, &stats);
            for (int i = 0; i < 8; ++i)
                ops += stats.done[i];
            say("GPU presenter: %lu frames shown in the last minute (%lu with new pixels; %llu write faults, "
                "%llu drawing commands)\n",
                (unsigned long)frames, (unsigned long)uploads, (unsigned long long)(stats.write_faults - last_faults),
                (unsigned long long)(ops - last_ops));
            last_faults = stats.write_faults;
            last_ops = ops;
            frames = uploads = 0;
            since = now_ns();
        }
        /* Until something is written or the pointer moves; at least every
         * 30 ms, for changes of mode and palette. At most one frame per
         * vertical blank: gpu_present waits for the last flip. */
        if (poll(&wait, 1, 30) > 0 && (wait.revents & POLLIN) && settle)
            writes_settle(&output, &pointer, &at, &mode);
    }
    flip_wait(&gpu, &output);
    if (output.saved)
        drmModeSetCrtc(output.card, output.saved->crtc_id, output.saved->buffer_id, output.saved->x,
                       output.saved->y, &output.connector, 1, &output.saved->mode);
    return 0;
}
