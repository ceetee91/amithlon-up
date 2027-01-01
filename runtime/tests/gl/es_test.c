/* SPDX-License-Identifier: MIT */
/* es_test: ogles2.library (or ogles3.library) in Amithlon, through its
 * dispatch table as the SDKs' programs use it. A textured quad (a buffer of big-endian
 * floats, 16-bit indices in an element buffer) and a turning triangle
 * (arrays in the program's memory), in the window ogles2 opens itself on
 * the Workbench and in a window of the program's on a 16-bit screen; the
 * pixels read back are checked. With "3", ogles3.library: the same in
 * OpenGL ES 3.0 contexts, and the parts of ES 3 that work differently here
 * (vertex array objects, instancing from the program's memory, uniform
 * buffers, mapped buffers, sync objects, glGetStringi).
 *
 *   es_test [seconds a window] [3]
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <exec/types.h>
#include <intuition/intuition.h>
#include <graphics/modeid.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#include "../../amiga/gl/es_table.auto.h"      /* ES_NUMBER_* */

struct Library *OGLES2Base;
static int es3;                 /* ogles3.library, ES 3.0 contexts */

static const struct {
    ULONG abi_version, struct_size, backend_flags, reserved;
    APTR entries[1];
} *table;

static void *ctx;

/* every entry: the context first, then a longword an argument (floats as
 * their bits, as the prototypes would pass them) */
typedef ULONG (*entry_fn)(void *, ...);
#define GL(name) ((entry_fn)table->entries[ES_NUMBER_##name])
#define CALL(name, ...) GL(name)(ctx, ##__VA_ARGS__)

static ULONG fb(float f)
{
    union {
        float f;
        ULONG u;
    } x = {f};

    return x.u;
}

static int checks, failures;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok)
        failures++;
    printf("es_test: %s %s\n", ok ? "ok  " : "FAIL", what);
}

#define OGLES2_CCT_MIN (TAG_USER + 0x4f4c0000UL)
#define OGLES2_CCT_WINDOW (OGLES2_CCT_MIN + 1)
#define OGLES2_CCT_DEPTH (OGLES2_CCT_MIN + 3)
#define OGLES2_CCT_GET_WIDTH (OGLES2_CCT_MIN + 7)
#define OGLES2_CCT_GET_HEIGHT (OGLES2_CCT_MIN + 8)
#define OGLES2_CCT_PISTORM_STATE_ONLY (OGLES2_CCT_MIN + 0x1001)
#define OGLES2_CCT_PISTORM_WIDTH (OGLES2_CCT_MIN + 0x1002)
#define OGLES2_CCT_PISTORM_HEIGHT (OGLES2_CCT_MIN + 0x1003)
#define OGLES2_CCT_PISTORM_GET_WINDOW (OGLES2_CCT_MIN + 0x1004)
#define OGLES3_CCT_PISTORM_ES_VERSION (OGLES2_CCT_MIN + 0x1006)

#define GL_TRIANGLES 4
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_FLOAT 0x1406
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_NEAREST 0x2600
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02

static const char *vertex_text =
    "attribute vec2 pos; attribute vec2 uv; attribute vec4 col;\n"
    "uniform vec2 rot; uniform vec2 center;\n"
    "varying vec2 v_uv; varying vec4 v_col;\n"
    "void main() {\n"
    "    vec2 p = pos - center;\n"
    "    p = vec2(p.x * rot.x - p.y * rot.y, p.x * rot.y + p.y * rot.x) + center;\n"
    "    v_uv = uv; v_col = col; gl_Position = vec4(p, 0.0, 1.0);\n"
    "}\n";
static const char *fragment_text =
    "precision mediump float;\n"
    "uniform sampler2D tex; uniform float textured;\n"
    "varying vec2 v_uv; varying vec4 v_col;\n"
    "void main() { gl_FragColor = mix(v_col, texture2D(tex, v_uv), textured); }\n";

static UBYTE texels[64 * 64 * 3];
/* the quad: x, y, u, v */
static const float quad[4][4] = {{-0.9f, -0.9f, 0, 0}, {-0.1f, -0.9f, 1, 0}, {-0.1f, 0.9f, 1, 1}, {-0.9f, 0.9f, 0, 1}};
static const UWORD quad_indices[6] = {0, 1, 2, 0, 2, 3};
static const float triangle[3][2] = {{0.1f, -0.9f}, {0.9f, -0.9f}, {0.5f, 0.9f}};
static const ULONG triangle_colours[3] = {0x00ff00ff, 0x00ff00ff, 0x00ff00ff};     /* r, g, b, a bytes */

static ULONG program, loc_rot, loc_center, loc_textured, buffers[2], texture;

static ULONG shader(ULONG type, const char *text)
{
    ULONG s = CALL(glCreateShader, type);
    LONG status = 0;

    CALL(glShaderSource, s, 1, &text, 0);
    CALL(glCompileShader, s);
    CALL(glGetShaderiv, s, GL_COMPILE_STATUS, &status);
    if (!status) {
        static char log[512];

        CALL(glGetShaderInfoLog, s, sizeof(log), 0, log);
        printf("es_test: shader: %s\n", log);
    }
    check(type == GL_VERTEX_SHADER ? "the vertex shader compiles" : "the fragment shader compiles", status != 0);
    return s;
}

static void setup(void)
{
    LONG status = 0;

    program = CALL(glCreateProgram);
    CALL(glAttachShader, program, shader(GL_VERTEX_SHADER, vertex_text));
    CALL(glAttachShader, program, shader(GL_FRAGMENT_SHADER, fragment_text));
    CALL(glBindAttribLocation, program, 0, "pos");
    CALL(glBindAttribLocation, program, 1, "uv");
    CALL(glBindAttribLocation, program, 2, "col");
    CALL(glLinkProgram, program);
    CALL(glGetProgramiv, program, GL_LINK_STATUS, &status);
    check("the program links", status != 0);
    CALL(glUseProgram, program);
    loc_rot = CALL(glGetUniformLocation, program, "rot");
    loc_center = CALL(glGetUniformLocation, program, "center");
    loc_textured = CALL(glGetUniformLocation, program, "textured");
    {
        ULONG tex = CALL(glGetUniformLocation, program, "tex");

        CALL(glUniform1i, tex, 0);
    }

    CALL(glGenTextures, 1, &texture);
    CALL(glBindTexture, GL_TEXTURE_2D, texture);
    CALL(glTexParameteri, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    CALL(glTexParameteri, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    CALL(glTexImage2D, GL_TEXTURE_2D, 0, GL_RGB, 64, 64, 0, GL_RGB, GL_UNSIGNED_BYTE, texels);

    CALL(glGenBuffers, 2, buffers);
    CALL(glBindBuffer, GL_ARRAY_BUFFER, buffers[0]);
    CALL(glBufferData, GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    CALL(glBindBuffer, GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
    CALL(glBufferData, GL_ELEMENT_ARRAY_BUFFER, sizeof(quad_indices), quad_indices, GL_STATIC_DRAW);
}

static void scene(ULONG width, ULONG height, double angle)
{
    CALL(glViewport, 0, 0, width, height);
    CALL(glClearColor, fb(0.1f), fb(0.2f), fb(0.4f), fb(1.0f));
    CALL(glClear, GL_COLOR_BUFFER_BIT);
    /* the quad, from the buffers */
    CALL(glUniform2f, loc_rot, fb(1.0f), fb(0.0f));
    CALL(glUniform2f, loc_center, fb(0.0f), fb(0.0f));
    CALL(glUniform1f, loc_textured, fb(1.0f));
    CALL(glBindBuffer, GL_ARRAY_BUFFER, buffers[0]);
    CALL(glVertexAttribPointer, 0, 2, GL_FLOAT, 0, 16, 0);
    CALL(glVertexAttribPointer, 1, 2, GL_FLOAT, 0, 16, 8);
    CALL(glEnableVertexAttribArray, 0);
    CALL(glEnableVertexAttribArray, 1);
    CALL(glDisableVertexAttribArray, 2);
    CALL(glVertexAttrib4f, 2, fb(1.0f), fb(1.0f), fb(1.0f), fb(1.0f));
    CALL(glDrawElements, GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);
    /* the triangle, from the program's memory */
    CALL(glBindBuffer, GL_ARRAY_BUFFER, 0);
    CALL(glUniform2f, loc_rot, fb((float)cos(angle)), fb((float)sin(angle)));
    CALL(glUniform2f, loc_center, fb(0.5f), fb(-0.3f));
    CALL(glUniform1f, loc_textured, fb(0.0f));
    CALL(glVertexAttribPointer, 0, 2, GL_FLOAT, 0, 0, triangle);
    CALL(glVertexAttribPointer, 2, 4, GL_UNSIGNED_BYTE, 1, 0, triangle_colours);
    CALL(glDisableVertexAttribArray, 1);
    CALL(glVertexAttrib2f, 1, fb(0.0f), fb(0.0f));
    CALL(glEnableVertexAttribArray, 2);
    CALL(glDrawArrays, GL_TRIANGLES, 0, 3);
}

static void pixel_at(ULONG width, ULONG height, float x, float y, UBYTE *px)
{
    LONG gx = (LONG)((x + 1.0f) * 0.5f * (float)width), gy = (LONG)((y + 1.0f) * 0.5f * (float)height);

    CALL(glReadPixels, gx, gy, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
}

static void run(const char *where, struct TagItem *tags, int seconds)
{
    ULONG error = 99, width = 0, height = 0;
    struct Window *window = 0;
    struct TagItem *t;
    UBYTE px[4];
    char what[96];
    int frames = 0;
    ULONG start[2], now[2];

    for (t = tags; t->ti_Tag != TAG_DONE; ++t) {
        if (t->ti_Tag == OGLES2_CCT_GET_WIDTH)
            t->ti_Data = (ULONG)&width;
        if (t->ti_Tag == OGLES2_CCT_GET_HEIGHT)
            t->ti_Data = (ULONG)&height;
        if (t->ti_Tag == OGLES2_CCT_PISTORM_GET_WINDOW)
            t->ti_Data = (ULONG)&window;
    }
    ctx = ((void *(*)(ULONG *, struct TagItem *))table->entries[ES_NUMBER_aglCreateContext2])(&error, tags);
    sprintf(what, "%s: a context (error %lu, %lu x %lu)", where, (unsigned long)error, (unsigned long)width,
            (unsigned long)height);
    check(what, ctx != 0 && error == 0 && width > 0 && height > 0);
    if (!ctx)
        return;
    ((void (*)(void *))table->entries[ES_NUMBER_aglMakeCurrent])(ctx);
    setup();
    scene(width, height, 0.0);
    pixel_at(width, height, -0.5f, 0.0f, px);
    sprintf(what, "%s: the textured quad, from buffers (%u %u %u)", where, px[0], px[1], px[2]);
    check(what, px[0] > 240 && px[2] < 16);
    pixel_at(width, height, 0.5f, -0.6f, px);
    sprintf(what, "%s: the triangle, from the program's memory (%u %u %u)", where, px[0], px[1], px[2]);
    check(what, px[0] < 16 && px[1] > 240 && px[2] < 16);
    pixel_at(width, height, 0.95f, 0.95f, px);
    sprintf(what, "%s: the clear colour (%u %u %u)", where, px[0], px[1], px[2]);
    check(what, px[0] >= 24 && px[0] <= 28 && px[1] >= 49 && px[1] <= 53 && px[2] >= 100 && px[2] <= 104);
    check("glGetError is GL_NO_ERROR", CALL(glGetError) == 0);
    sprintf(what, "%s: the window for input", where);
    check(what, window != 0);
    CurrentTime(&start[0], &start[1]);
    for (;;) {
        scene(width, height, frames * 0.1);
        ((void (*)(void *))table->entries[ES_NUMBER_aglSwapBuffers])(ctx);
        frames++;
        CurrentTime(&now[0], &now[1]);
        if ((LONG)(now[0] - start[0]) >= seconds)
            break;
    }
    printf("es_test: %s: %d frames in %d seconds\n", where, frames, seconds);
    ((void (*)(void *))table->entries[ES_NUMBER_aglDestroyContext])(ctx);
    ctx = 0;
}


/* ---- OpenGL ES 3 ---- */

#define GL_NUM_EXTENSIONS 0x821D
#define GL_EXTENSIONS 0x1F03
#define GL_TRIANGLE_STRIP 5
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_MAP_READ_BIT 1
#define GL_MAP_WRITE_BIT 2
#define GL_MAP_INVALIDATE_RANGE_BIT 4

/* A context of ES 3.1: made, and then it is one, or refused as unsupported
 * (a chip with ES 3.0). */
static void es31_checks(void)
{
    struct TagItem tags[] = {
        {OGLES2_CCT_PISTORM_STATE_ONLY, TRUE}, {OGLES3_CCT_PISTORM_ES_VERSION, 31}, {OGLES2_CCT_PISTORM_WIDTH, 64},
        {OGLES2_CCT_PISTORM_HEIGHT, 64}, {TAG_DONE, 0},
    };
    ULONG error = 99, minor = 0;

    ctx = ((void *(*)(ULONG *, struct TagItem *))table->entries[ES_NUMBER_aglCreateContext2])(&error, tags);
    if (!ctx) {
        printf("es_test: OpenGL ES 3.1 is refused, error %lu\n", (unsigned long)error);
        check("ES 3.1: refused as unsupported", error == 5);
        return;
    }
    CALL(glGetIntegerv, 0x821C, &minor);    /* GL_MINOR_VERSION */
    printf("es_test: OpenGL ES 3.1 asked for, 3.%lu there\n", (unsigned long)minor);
    check("ES 3.1: the context has it", error == 0 && minor >= 1);
    CALL(aglDestroyContext);
    ctx = 0;
}

static void es3_checks(void)
{
    struct TagItem tags[] = {
        {OGLES2_CCT_PISTORM_STATE_ONLY, TRUE}, {OGLES3_CCT_PISTORM_ES_VERSION, 30}, {OGLES2_CCT_PISTORM_WIDTH, 64},
        {OGLES2_CCT_PISTORM_HEIGHT, 64}, {TAG_DONE, 0},
    };
    static const float quad[4][2] = {{-1, -1}, {0, -1}, {-1, 0}, {0, 0}};
    static const float shifts[2][2] = {{0, 0}, {0, 1}};
    static const float colour[4] = {1, 0, 1, 1};
    ULONG error = 99, buffers[2], vao, prog, block, n = 0, sync, r;
    const char *s;
    UBYTE px[4];
    char what[96];

    ctx = ((void *(*)(ULONG *, struct TagItem *))table->entries[ES_NUMBER_aglCreateContext2])(&error, tags);
    check("ES 3: a context of OpenGL ES 3.0", ctx != 0 && error == 0);
    if (!ctx)
        return;
    s = (const char *)CALL(glGetString, GL_VERSION);
    printf("es_test: %s, %s\n", s ? s : "(none)", (const char *)CALL(glGetString, 0x8B8C));
    check("ES 3: glGetString(GL_VERSION) says 3.0", s && s[10] == '3');
    CALL(glGetIntegerv, GL_NUM_EXTENSIONS, &n);
    s = (const char *)CALL(glGetStringi, GL_EXTENSIONS, n - 1);
    sprintf(what, "ES 3: %lu extensions, the last %s", (unsigned long)n, s ? s : "(none)");
    check(what, n > 10 && s != 0 && CALL(glGetStringi, GL_EXTENSIONS, n) == 0);

    {
        ULONG vs = CALL(glCreateShader, GL_VERTEX_SHADER), fs = CALL(glCreateShader, GL_FRAGMENT_SHADER);
        const char *vt = "#version 300 es\n"
                         "layout(location = 0) in vec2 pos; layout(location = 1) in vec2 shift;\n"
                         "void main() { gl_Position = vec4(pos + shift, 0.0, 1.0); }\n";
        const char *ft = "#version 300 es\nprecision mediump float;\n"
                         "layout(std140) uniform Colours { vec4 colour; };\n"
                         "out vec4 result; void main() { result = colour; }\n";
        LONG status = 0;

        CALL(glShaderSource, vs, 1, &vt, 0);
        CALL(glCompileShader, vs);
        CALL(glShaderSource, fs, 1, &ft, 0);
        CALL(glCompileShader, fs);
        prog = CALL(glCreateProgram);
        CALL(glAttachShader, prog, vs);
        CALL(glAttachShader, prog, fs);
        CALL(glLinkProgram, prog);
        CALL(glGetProgramiv, prog, GL_LINK_STATUS, &status);
        check("ES 3: a GLSL ES 3.00 program links", status != 0);
        CALL(glUseProgram, prog);
    }
    CALL(glGenBuffers, 2, buffers);
    CALL(glGenVertexArrays, 1, &vao);
    CALL(glBindVertexArray, vao);
    CALL(glBindBuffer, GL_ARRAY_BUFFER, buffers[0]);
    CALL(glBufferData, GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    CALL(glVertexAttribPointer, 0, 2, GL_FLOAT, 0, 0, 0);
    CALL(glEnableVertexAttribArray, 0);
    CALL(glBindBuffer, GL_ARRAY_BUFFER, 0);
    CALL(glVertexAttribPointer, 1, 2, GL_FLOAT, 0, 0, shifts);
    CALL(glVertexAttribDivisor, 1, 1);
    CALL(glEnableVertexAttribArray, 1);
    /* the uniform buffer, written through a mapping */
    CALL(glBindBuffer, GL_UNIFORM_BUFFER, buffers[1]);
    CALL(glBufferData, GL_UNIFORM_BUFFER, 16, 0, GL_STATIC_DRAW);
    {
        float *m = (float *)CALL(glMapBufferRange, GL_UNIFORM_BUFFER, 0, 16, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT);

        check("ES 3: glMapBufferRange for writing", m != 0);
        if (m)
            for (int i = 0; i < 4; ++i)
                m[i] = colour[i];
        check("ES 3: glUnmapBuffer", CALL(glUnmapBuffer, GL_UNIFORM_BUFFER) == 1);
    }
    {
        const float *m = (const float *)CALL(glMapBufferRange, GL_UNIFORM_BUFFER, 4, 8, GL_MAP_READ_BIT);

        check("ES 3: glMapBufferRange for reading gives what was written", m && m[0] == 0.0f && m[1] == 1.0f);
        CALL(glUnmapBuffer, GL_UNIFORM_BUFFER);
    }
    block = CALL(glGetUniformBlockIndex, prog, "Colours");
    CALL(glUniformBlockBinding, prog, block, 1);
    CALL(glBindBufferBase, GL_UNIFORM_BUFFER, 1, buffers[1]);
    CALL(glViewport, 0, 0, 64, 64);
    CALL(glClearColor, fb(0.0f), fb(0.0f), fb(0.0f), fb(1.0f));
    CALL(glClear, GL_COLOR_BUFFER_BIT);
    CALL(glDrawArraysInstanced, GL_TRIANGLE_STRIP, 0, 4, 2);
    CALL(glReadPixels, 16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    sprintf(what, "ES 3: instance 1, colour from a uniform buffer (%u %u %u)", px[0], px[1], px[2]);
    check(what, px[0] > 240 && px[1] < 16 && px[2] > 240);
    CALL(glReadPixels, 16, 48, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    sprintf(what, "ES 3: instance 2, shifted from the program's memory (%u %u %u)", px[0], px[1], px[2]);
    check(what, px[0] > 240 && px[1] < 16 && px[2] > 240);
    CALL(glReadPixels, 48, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    check("ES 3: nothing where no instance is", px[0] < 16 && px[1] < 16 && px[2] < 16);
    sync = CALL(glFenceSync, 0x9117, 0);
    r = CALL(glClientWaitSync, sync, 1, 0, 1000000000);    /* a 64-bit timeout: two longwords */
    check("ES 3: a sync object, waited for", sync != 0 && (r == 0x911A || r == 0x911C));
    CALL(glDeleteSync, sync);
    check("ES 3: glGetError is GL_NO_ERROR", CALL(glGetError) == 0);
    ((void (*)(void *))table->entries[ES_NUMBER_aglDestroyContext])(ctx);
    ctx = 0;
}

int main(int argc, char **argv)
{
    int seconds = argc > 1 ? atoi(argv[1]) : 30;
    const char *library = "ogles2.library";
    struct Screen *s;
    struct Window *w;
    ULONG mode;

    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            UBYTE *t = texels + (y * 64 + x) * 3;

            t[0] = 255;
            t[1] = ((x / 8 + y / 8) & 1) ? 255 : 0;
            t[2] = 0;
        }
    es3 = argc > 2 && argv[2][0] == '3';
    if (es3)
        library = "ogles3.library";
    OGLES2Base = OpenLibrary(library, 1);
    check(es3 ? "ogles3.library opens" : "ogles2.library opens", OGLES2Base != 0);
    if (!OGLES2Base)
        return 20;
    {
        register struct Library *a6 __asm("a6") = OGLES2Base;
        register const void *d0 __asm("d0");

        __asm volatile("jsr -30(%%a6)" : "=r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
        table = d0;
    }
    check("the dispatch table",
          table && table->abi_version == 1 && table->struct_size == 16 + 4 * (es3 ? ES_ENTRIES : ES2_ENTRIES));
    if (!table)
        return 20;

    /* a context with no picture */
    {
        struct TagItem tags[] = {{OGLES2_CCT_PISTORM_STATE_ONLY, TRUE}, {TAG_DONE, 0}};
        ULONG error = 99;
        const char *r;

        ctx = ((void *(*)(ULONG *, struct TagItem *))table->entries[ES_NUMBER_aglCreateContext2])(&error, tags);
        check("a state-only context", ctx != 0 && error == 0);
        if (ctx) {
            r = (const char *)CALL(glGetString, GL_RENDERER);
            printf("es_test: renderer %s, %s\n", r ? r : "(none)", (const char *)CALL(glGetString, GL_VERSION));
            check("glGetString(GL_RENDERER)", r != 0);
            ((void (*)(void *))table->entries[ES_NUMBER_aglDestroyContext])(ctx);
            ctx = 0;
        }
    }

    if (es3)
        es3_checks(), es31_checks();

    /* the window ogles2 opens */
    {
        struct TagItem tags[] = {
            {OGLES2_CCT_PISTORM_WIDTH, 300}, {OGLES2_CCT_PISTORM_HEIGHT, 200}, {OGLES2_CCT_DEPTH, 16},
            {OGLES2_CCT_GET_WIDTH, 0}, {OGLES2_CCT_GET_HEIGHT, 0}, {OGLES2_CCT_PISTORM_GET_WINDOW, 0},
            {es3 ? OGLES3_CCT_PISTORM_ES_VERSION : TAG_IGNORE, 30}, {TAG_DONE, 0},
        };

        run("the library's window", tags, seconds);
    }

    /* the program's window, on a 16-bit screen */
    mode = BestModeID(BIDTAG_NominalWidth, 640, BIDTAG_NominalHeight, 480, BIDTAG_Depth, 16, TAG_DONE);
    s = mode != INVALID_ID ? OpenScreenTags(0, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 16,
                                            SA_Title, (ULONG) "es_test: 16 bits", SA_Type, CUSTOMSCREEN, TAG_DONE)
                           : 0;
    check("a 16-bit screen", s != 0);
    if (s) {
        w = OpenWindowTags(0, WA_CustomScreen, (ULONG)s, WA_Left, 100, WA_Top, 60, WA_InnerWidth, 320,
                           WA_InnerHeight, 240, WA_Title, (ULONG) "es_test: 16 bits", WA_DragBar, TRUE,
                           WA_Activate, TRUE, TAG_DONE);
        check("a window on it", w != 0);
        if (w) {
            struct TagItem tags[] = {
                {OGLES2_CCT_WINDOW, (ULONG)w}, {OGLES2_CCT_GET_WIDTH, 0}, {OGLES2_CCT_GET_HEIGHT, 0},
                {OGLES2_CCT_PISTORM_GET_WINDOW, 0}, {es3 ? OGLES3_CCT_PISTORM_ES_VERSION : TAG_IGNORE, 30},
                {TAG_DONE, 0},
            };

            run("16 bits", tags, seconds);
            CloseWindow(w);
        }
        CloseScreen(s);
    }
    CloseLibrary(OGLES2Base);
    printf("es_test: %d of %d checks passed\n", checks - failures, checks);
    return failures ? 10 : 0;
}
