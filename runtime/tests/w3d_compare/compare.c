/* SPDX-License-Identifier: MIT */
/* The same calls into the original Warp3D.library (with its Permedia2
 * driver) or into ours, one line of results a case: "name: result". See
 * run.sh for how the two are compared.
 *
 *   w3d_compare original Warp3D.library W3D_Permedia2.library
 *   w3d_compare ours build/warp3d/Warp3D.library
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../../include/amithlon_warp3d.h"
#include "machine.h"

/* the functions, by LVO (Warp3D.fd) */
#define CREATE_CONTEXT 30
#define DESTROY_CONTEXT 36
#define GET_STATE 42
#define SET_STATE 48
#define LOCK 60
#define UNLOCK 66
#define QUERY 84
#define GET_TEX_FMT_INFO 90
#define ALLOC_TEX_OBJ 96
#define SET_FILTER 120
#define SET_TEX_ENV 126
#define SET_WRAP_MODE 132
#define UPDATE_TEX_IMAGE 138
#define DRAW_LINE 150
#define DRAW_POINT 156
#define DRAW_TRIANGLE 162
#define DRAW_TRI_FAN 168
#define DRAW_TRI_STRIP 174
#define SET_ALPHA_MODE 180
#define SET_BLEND_MODE 186
#define SET_DRAW_REGION 192
#define SET_FOG_PARAMS 198
#define ALLOC_Z_BUFFER 216
#define FREE_Z_BUFFER 222
#define CLEAR_Z_BUFFER 228
#define READ_Z_PIXEL 234
#define SET_Z_COMPARE_MODE 246
#define SET_LOGIC_OP 288
#define SET_DRAW_REGION_WBM 300
#define SET_CURRENT_COLOR 360
#define UPDATE_TEX_SUB_IMAGE 372
#define SET_SCISSOR 426
#define SET_CHROMA_TEST_BOUNDS 444
#define CLEAR_DRAW_REGION 450
#define DRAW_TRIANGLE_V 456
#define DRAW_TRI_FAN_V 462
#define DRAW_TRI_STRIP_V 468
#define VERTEX_POINTER 492
#define TEX_COORD_POINTER 498
#define BIND_TEXTURE 510
#define DRAW_ARRAY 516

/* W3D_Context's public fields (Warp3D.h) */
#define C_STATE 0x1c
#define C_DRAWREGION 0x20
#define C_FORMAT 0x28
#define C_YOFFSET 0x2c
#define C_BPROW 0x30
#define C_WIDTH 0x34
#define C_HEIGHT 0x38
#define C_ZBUFFERALLOC 0x44
#define C_HWLOCKED 0x48
#define C_MAXTEXWIDTH 0x68
#define C_SCISSOR 0x78
#define C_ENVSUPMASK 0xa0
#define C_GLOBALTEXENVMODE 0xac

#define R(...) ((struct registers){__VA_ARGS__})
static int call(int lvo, struct registers r) { return (int)w3d(lvo, r); }
#define CALL(lvo, ...) call(lvo, R(__VA_ARGS__))

static uint32_t c, error, screen;       /* the context, and its bitmap */

static void line(const char *name, const char *format, ...)
{
    va_list list;

    printf("%s: ", name);
    va_start(list, format);
    vprintf(format, list);
    va_end(list);
    printf("\n");
}

static uint32_t tags(int n, ...)
{
    uint32_t block = amiga_alloc(8u * (uint32_t)n + 8);
    va_list list;

    va_start(list, n);
    for (int i = 0; i < 2 * n; ++i)
        put32(block + 4u * (uint32_t)i, va_arg(list, uint32_t));
    va_end(list);
    return block;
}

static uint32_t floats(int n, ...)
{
    uint32_t block = amiga_alloc(4u * (uint32_t)n);
    va_list list;

    va_start(list, n);
    for (int i = 0; i < n; ++i)
        putf(block + 4u * (uint32_t)i, (float)va_arg(list, double));
    va_end(list);
    return block;
}

static uint32_t rectangle(int x, int y, int width, int height)
{
    uint32_t r = amiga_alloc(16);

    put32(r, (uint32_t)x), put32(r + 4, (uint32_t)y), put32(r + 8, (uint32_t)width), put32(r + 12, (uint32_t)height);
    return r;
}

static uint32_t context_on(uint32_t bm)
{
    return w3d(CREATE_CONTEXT, R({0}, {error, tags(4, W3D_CC_BITMAP, bm, W3D_CC_YOFFSET, 0u, W3D_CC_DRIVERTYPE,
                                                   W3D_DRIVER_BEST, W3D_CC_MODEID, 1u)}));
}

/* Forgets what was drawn so far. */
static void reset(void)
{
    machine_finish(c);
    memset(&seen, 0, sizeof(seen));
}

/* A new context on a 640x480 R5G6B5 bitmap, locked; what earlier cases
 * did does not reach it. */
static void fresh(void)
{
    if (c) {
        CALL(UNLOCK, {0}, {c});
        CALL(DESTROY_CONTEXT, {0}, {c});
    }
    screen = bitmap(W3D_FMT_R5G6B5, 640, 480, 0);
    c = context_on(screen);
    CALL(LOCK, {0}, {c});
    reset();
}

static int state(uint32_t bit, int on) { return CALL(SET_STATE, {bit, on ? W3D_ENABLE : W3D_DISABLE}, {c}); }

static uint32_t texture_of(uint32_t format, uint32_t width, uint32_t height, uint32_t mask)
{
    uint32_t image = amiga_alloc(width * height * 4 + 64), palette = amiga_alloc(1024);

    return w3d(ALLOC_TEX_OBJ, R({0}, {c, error, tags(6, W3D_ATO_IMAGE, image, W3D_ATO_FORMAT, format, W3D_ATO_WIDTH,
                                                     width, W3D_ATO_HEIGHT, height, W3D_ATO_PALETTE, palette,
                                                     mask ? W3D_ATO_MIPMAP : 1u /* TAG_IGNORE */, mask)}));
}

static uint32_t texture(void) { return texture_of(W3D_A8R8G8B8, 16, 16, 0); }

static void vertex(uint32_t at, float x, float y)
{
    putf(at + W3D_VERTEX_X, x);
    putf(at + W3D_VERTEX_Y, y);
    putd(at + W3D_VERTEX_Z, 0.5);
    putf(at + W3D_VERTEX_W, 1);
    for (uint32_t i = 0; i < 4; ++i)
        putf(at + W3D_VERTEX_COLOR + 4 * i, 1);
}

static uint32_t vertices(void)
{
    uint32_t v = amiga_alloc(3 * W3D_VERTEX_SIZE);

    vertex(v, 10, 10);
    vertex(v + W3D_VERTEX_SIZE, 100, 10);
    vertex(v + 2 * W3D_VERTEX_SIZE, 10, 100);
    return v;
}

static uint32_t pointers(void)
{
    uint32_t v = vertices(), p = amiga_alloc(12);

    for (uint32_t i = 0; i < 3; ++i)
        put32(p + 4 * i, v + i * W3D_VERTEX_SIZE);
    return p;
}

/* W3D_Triangles and W3D_TrianglesV: a count, the vertices, the texture */
static uint32_t triangles(uint32_t count, uint32_t v, uint32_t tex)
{
    uint32_t t = amiga_alloc(16);

    put32(t + W3D_TRIANGLES_COUNT, count);
    put32(t + W3D_TRIANGLES_V, v);
    put32(t + W3D_TRIANGLES_TEX, tex);
    return t;
}

static int triangle(uint32_t tex)
{
    uint32_t v = vertices(), t = amiga_alloc(W3D_TRIANGLE_TEX + 8);

    for (uint32_t i = 0; i < 3 * W3D_VERTEX_SIZE; i += 4)
        put32(t + i, get32(v + i));
    put32(t + W3D_TRIANGLE_TEX, tex);
    reset();
    return CALL(DRAW_TRIANGLE, {0}, {c, t});
}

static int array(void)
{
    uint32_t v = amiga_alloc(36);

    putf(v, 10), putf(v + 4, 10), putf(v + 8, 0.5f);
    putf(v + 12, 100), putf(v + 16, 10), putf(v + 20, 0.5f);
    putf(v + 24, 10), putf(v + 28, 100), putf(v + 32, 0.5f);
    CALL(VERTEX_POINTER, {12, W3D_VERTEX_F_F_F, 0}, {c, v});
    CALL(TEX_COORD_POINTER, {12, 0, 4, 8, 0}, {c, floats(9, 0.0, 0.0, 1.0, 16.0, 0.0, 1.0, 0.0, 16.0, 1.0)});
    reset();
    return CALL(DRAW_ARRAY, {W3D_PRIMITIVE_TRIANGLES, 0, 3}, {c});
}

/* What the last drawing did: the result, and where and how. */
static void drawn(const char *name, int result)
{
    machine_finish(c);
    if (!seen.draws)
        line(name, "%d, nothing drawn", result);
    else
        line(name, "%d, drawn at row %d clip %d,%d %dx%d%s%s%s%s%s", result, seen.row, seen.x, seen.y, seen.width,
             seen.height, seen.textured ? " textured" : "", seen.blending ? " blended" : "",
             seen.fogging ? " fogged" : "", seen.keyed ? " keyed" : "",
             !seen.depth_test ? "" : seen.depth_write ? " Z-tested Z-written" : " Z-tested");
}

static void cleared(const char *name, int result, int depth)
{
    machine_finish(c);
    if (!seen.clears)
        line(name, "%d, nothing cleared", result);
    else if (depth)
        line(name, "%d, %d,%d %dx%d to %.3f", result, seen.clear_x, seen.clear_y, seen.clear_width,
             seen.clear_height, seen.clear_depth);
    else
        line(name, "%d, %d,%d %dx%d to %d/%d/%d", result, seen.clear_x, seen.clear_y, seen.clear_width,
             seen.clear_height, seen.clear_red, seen.clear_green, seen.clear_blue);
}

static int clear(void)
{
    reset();
    return CALL(CLEAR_DRAW_REGION, {0xffff8000}, {c});
}

static int clear_z(uint32_t value)
{
    reset();
    return CALL(CLEAR_Z_BUFFER, {0}, {c, value});
}

static void region(const char *name, int result)
{
    line(name, "%d, %s bitmap, %dx%d at %d, scissor %d,%d %dx%d", result,
         get32(c + C_DRAWREGION) == screen ? "the first" : get32(c + C_DRAWREGION) ? "another" : "no",
         (int)get32(c + C_WIDTH), (int)get32(c + C_HEIGHT), (int)get32(c + C_YOFFSET), (int)get32(c + C_SCISSOR),
         (int)get32(c + C_SCISSOR + 4), (int)get32(c + C_SCISSOR + 8), (int)get32(c + C_SCISSOR + 12));
}

/* results of one call for a range of values, on one line */
#define SWEEP(name, from, to, call) \
    do { \
        char text[600]; \
        int at = 0; \
        for (uint32_t i = (from); i <= (to); ++i) \
            at += snprintf(text + at, sizeof(text) - (size_t)at, "%s%d", at ? " " : "", (int)(call)); \
        line(name, "%s", text); \
    } while (0)

static void contexts(void)
{
    uint32_t bm = bitmap(W3D_FMT_R5G6B5, 640, 480, 0), x;

    w3d(CREATE_CONTEXT, R({0}, {error, tags(2, W3D_CC_YOFFSET, 0u, W3D_CC_DRIVERTYPE, W3D_DRIVER_BEST)}));
    line("create without a bitmap", "%d", (int)get32(error));
    w3d(CREATE_CONTEXT, R({0}, {error, tags(2, W3D_CC_BITMAP, bm, W3D_CC_DRIVERTYPE, W3D_DRIVER_BEST)}));
    line("create without a Y offset", "%d", (int)get32(error));
    w3d(CREATE_CONTEXT, R({0}, {error, tags(2, W3D_CC_BITMAP, bm, W3D_CC_YOFFSET, 0u)}));
    line("create without a driver type", "%d", (int)get32(error));
    for (uint32_t bit = 0; bit < 15; ++bit) {
        char name[40];

        x = context_on(bitmap(1u << bit, 640, 480, 0));
        snprintf(name, sizeof(name), "create on format bit %u", bit);
        line(name, "%d", x ? 0 : (int)get32(error));
    }
    fresh();
    line("a context's state", "%08x", get32(c + C_STATE));
    region("a context's region", 0);
    line("a context's largest texture", "%d %d", (int)get32(c + C_MAXTEXWIDTH), (int)get32(c + C_MAXTEXWIDTH + 4));
    line("a context's environments", "mask %x, mode %d", get32(c + C_ENVSUPMASK), (int)get32(c + C_GLOBALTEXENVMODE));
    line("lock again", "%d", CALL(LOCK, {0}, {c}));
}

static void states(void)
{
    static const struct { const char *name; uint32_t bit; } bits[] = {
        {"AUTOTEXMANAGEMENT", W3D_AUTOTEXMANAGEMENT}, {"SYNCHRON", W3D_SYNCHRON}, {"FAST", W3D_FAST},
        {"TEXMAPPING", W3D_TEXMAPPING}, {"PERSPECTIVE", W3D_PERSPECTIVE}, {"GOURAUD", W3D_GOURAUD},
        {"ZBUFFER", W3D_ZBUFFER}, {"ZBUFFERUPDATE", W3D_ZBUFFERUPDATE}, {"BLENDING", W3D_BLENDING},
        {"FOGGING", W3D_FOGGING}, {"DITHERING", W3D_DITHERING}, {"ALPHATEST", W3D_ALPHATEST},
        {"SCISSOR", W3D_SCISSOR}, {"CHROMATEST", W3D_CHROMATEST}, {"CULLFACE", W3D_CULLFACE},
    };

    for (unsigned int i = 0; i < sizeof(bits) / sizeof(bits[0]); ++i) {
        char name[40];
        int first, on, now_on, off, now_off;
        uint32_t public_on;

        fresh();
        first = CALL(GET_STATE, {0, bits[i].bit}, {c});
        on = state(bits[i].bit, 1), now_on = CALL(GET_STATE, {0, bits[i].bit}, {c});
        public_on = get32(c + C_STATE) & bits[i].bit;
        off = state(bits[i].bit, 0), now_off = CALL(GET_STATE, {0, bits[i].bit}, {c});
        snprintf(name, sizeof(name), "state %s", bits[i].name);
        line(name, "at first %d, enable %d gives %d, disable %d gives %d, in the context %d/%d", first, on, now_on, off,
             now_off, public_on != 0, (get32(c + C_STATE) & bits[i].bit) != 0);
    }
    fresh();
    state(W3D_TEXMAPPING, 1), state(W3D_BLENDING, 0);
    line("GetState of one on and one off", "%d", CALL(GET_STATE, {0, W3D_TEXMAPPING | W3D_BLENDING}, {c}));
    line("GetState of two off", "%d", CALL(GET_STATE, {0, W3D_FOGGING | W3D_BLENDING}, {c}));
}

static void modes(void)
{
    static const float fogs[][3] = {{1, 0, 1}, {0, 1, 1}, {0.5f, 0.5f, 1}, {1, 0.1f, 0}, {1, 0.1f, -1},
                                    {-0.4f, 0.83f, 1}, {0.83f, -0.4f, 1}};
    uint32_t half = floats(1, 0.5);

    fresh();
    SWEEP("SetAlphaMode 0..9", 0, 9, CALL(SET_ALPHA_MODE, {0, i}, {c, half}));
    SWEEP("SetZCompareMode 0..9", 0, 9, CALL(SET_Z_COMPARE_MODE, {0, i}, {c}));
    SWEEP("SetLogicOp 0..17", 0, 17, CALL(SET_LOGIC_OP, {0, i}, {c}));
    for (uint32_t source = 0; source <= 16; ++source) {
        char name[40];

        snprintf(name, sizeof(name), "SetBlendMode %u with 0..16", source);
        SWEEP(name, 0, 16, CALL(SET_BLEND_MODE, {source, i}, {c}));
    }
    for (unsigned int f = 0; f < sizeof(fogs) / sizeof(fogs[0]); ++f) {
        uint32_t fog = floats(6, (double)fogs[f][0], (double)fogs[f][1], (double)fogs[f][2], 1.0, 1.0, 1.0);
        char name[80];

        snprintf(name, sizeof(name), "SetFogParams %g..%g density %g, modes 0..5", (double)fogs[f][0], (double)fogs[f][1],
                 (double)fogs[f][2]);
        SWEEP(name, 0, 5, CALL(SET_FOG_PARAMS, {0, i}, {c, fog}));
    }
    line("SetFogParams without parameters", "%d", CALL(SET_FOG_PARAMS, {0, W3D_FOG_INTERPOLATED}, {c, 0}));
}

static void textures(void)
{
    static const uint32_t sizes[][2] = {{1, 1}, {2, 2}, {3, 3}, {15, 16}, {16, 24}, {256, 8}, {8, 256}, {2048, 16},
                                        {0, 16}};
    uint32_t t, image = amiga_alloc(2048), color = floats(4, 1.0, 1.0, 1.0, 1.0);

    fresh();
    for (unsigned int i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        char name[40];

        t = texture_of(W3D_A8R8G8B8, sizes[i][0], sizes[i][1], 0);
        snprintf(name, sizeof(name), "texture of %ux%u", sizes[i][0], sizes[i][1]);
        line(name, "%d", t ? 0 : (int)get32(error));
    }
    SWEEP("texture formats 0..12", 0, 12, texture_of(i, 16, 16, 0) ? 0 : get32(error));
    t = w3d(ALLOC_TEX_OBJ, R({0}, {c, error, tags(4, W3D_ATO_IMAGE, image, W3D_ATO_FORMAT, W3D_CHUNKY, W3D_ATO_WIDTH,
                                                  16u, W3D_ATO_HEIGHT, 16u)}));
    line("texture CHUNKY without a palette", "%d", t ? 0 : (int)get32(error));
    t = texture();
    SWEEP("SetFilter min 0..7, mag NEAREST", 0, 7, CALL(SET_FILTER, {i, W3D_NEAREST}, {c, t}));
    SWEEP("SetFilter min NEAREST, mag 0..3", 0, 3, CALL(SET_FILTER, {W3D_NEAREST, i}, {c, t}));
    SWEEP("SetTexEnv 0..5", 0, 5, CALL(SET_TEX_ENV, {0, i}, {c, t, color}));
    SWEEP("SetWrapMode 0..3 with REPEAT", 0, 3, CALL(SET_WRAP_MODE, {i, W3D_REPEAT}, {c, t, color}));
    SWEEP("SetWrapMode REPEAT with 0..3", 0, 3, CALL(SET_WRAP_MODE, {W3D_REPEAT, i}, {c, t, color}));
    line("UpdateTexImage", "%d", CALL(UPDATE_TEX_IMAGE, {0, 0}, {c, t, image, 0}));
    line("UpdateTexImage level 1 without mipmaps", "%d", CALL(UPDATE_TEX_IMAGE, {0, 1}, {c, t, image, 0}));
    line("UpdateTexImage level 1 with mipmaps", "%d",
         CALL(UPDATE_TEX_IMAGE, {0, 1}, {c, texture_of(W3D_A8R8G8B8, 16, 16, 0xf), image, 0}));
    line("UpdateTexSubImage", "%d", CALL(UPDATE_TEX_SUB_IMAGE, {16, 0}, {c, t, image, 0, rectangle(4, 4, 4, 4)}));
    line("UpdateTexSubImage without an image", "%d",
         CALL(UPDATE_TEX_SUB_IMAGE, {0, 0}, {c, t, 0, 0, rectangle(4, 4, 4, 4)}));
}

static void drawing(void)
{
    static const struct { const char *name; int lvo; } kinds[] = {
        {"DrawLine", DRAW_LINE}, {"DrawPoint", DRAW_POINT}, {"DrawTriFan", DRAW_TRI_FAN},
        {"DrawTriStrip", DRAW_TRI_STRIP}, {"DrawTriangleV", DRAW_TRIANGLE_V}, {"DrawTriFanV", DRAW_TRI_FAN_V},
        {"DrawTriStripV", DRAW_TRI_STRIP_V},
    };
    uint32_t t, clip = rectangle(20, 30, 40, 50);
    int result;

    fresh(), drawn("triangle", triangle(0));
    fresh(), t = texture(), drawn("triangle with a texture, TEXMAPPING off", triangle(t));
    fresh(), t = texture(), state(W3D_TEXMAPPING, 1), drawn("triangle with a texture", triangle(t));
    fresh(), state(W3D_TEXMAPPING, 1), drawn("triangle without a texture, TEXMAPPING on", triangle(0));
    line("the triangle after it, TEXMAPPING off", "%d", (state(W3D_TEXMAPPING, 0), triangle(0)));
    /* the others: with TEXMAPPING off, then on without a texture */
    for (unsigned int i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i)
        for (int on = 0; on < 2; ++on) {
            uint32_t p = amiga_alloc(W3D_LINE_WIDTH + 32), v = vertices();
            char name[60];

            switch (kinds[i].lvo) {
            case DRAW_LINE: case DRAW_POINT:
                for (uint32_t k = 0; k < 2 * W3D_VERTEX_SIZE && (kinds[i].lvo == DRAW_LINE || k < W3D_VERTEX_SIZE); k += 4)
                    put32(p + k, get32(v + k));
                putf(p + (kinds[i].lvo == DRAW_LINE ? W3D_LINE_WIDTH : W3D_POINT_SIZE), 1);
                break;
            case DRAW_TRIANGLE_V:
                for (uint32_t k = 0; k < 3; ++k)
                    put32(p + 4 * k, v + k * W3D_VERTEX_SIZE);
                break;
            case DRAW_TRI_FAN: case DRAW_TRI_STRIP: p = triangles(3, v, 0); break;
            default: p = triangles(3, pointers(), 0); break;
            }
            fresh();
            state(W3D_TEXMAPPING, on);
            reset();
            result = CALL(kinds[i].lvo, {0}, {c, p});
            snprintf(name, sizeof(name), "%s%s", kinds[i].name, on ? " without a texture, TEXMAPPING on" : "");
            drawn(name, result);
        }
    fresh(), drawn("DrawArray", array());
    fresh(), t = texture(), state(W3D_TEXMAPPING, 1), CALL(BIND_TEXTURE, {0}, {c, t});
    drawn("DrawArray with a texture", array());
    fresh(), state(W3D_TEXMAPPING, 1), drawn("DrawArray without a texture, TEXMAPPING on", array());
    for (uint32_t n = 0; n < 3; ++n) {
        char name[40];

        fresh();
        reset();
        result = CALL(DRAW_TRI_FAN, {0}, {c, triangles(n, vertices(), 0)});
        snprintf(name, sizeof(name), "DrawTriFan of %u vertices", n);
        drawn(name, result);
    }

    fresh(), CALL(ALLOC_Z_BUFFER, {0}, {c}), state(W3D_ZBUFFER, 1), drawn("Z: ZBUFFER enabled", triangle(0));
    state(W3D_ZBUFFERUPDATE, 0), drawn("Z: ZBUFFERUPDATE disabled", triangle(0));
    state(W3D_ZBUFFERUPDATE, 1), drawn("Z: ZBUFFERUPDATE enabled again", triangle(0));
    fresh(), CALL(ALLOC_Z_BUFFER, {0}, {c}), drawn("Z: ZBUFFER never enabled", triangle(0));
    fresh(), state(W3D_ZBUFFER, 1), drawn("Z: ZBUFFER enabled without a Z buffer", triangle(0));

    fresh(), t = texture(), state(W3D_TEXMAPPING, 1);
    CALL(SET_CHROMA_TEST_BOUNDS, {0, 0x101010, W3D_CHROMATEST_EXCLUSIVE}, {c, t});
    drawn("chroma: bounds set", triangle(t));
    state(W3D_CHROMATEST, 0), drawn("chroma: CHROMATEST disabled", triangle(t));
    state(W3D_CHROMATEST, 1), drawn("chroma: CHROMATEST enabled again", triangle(t));
    CALL(SET_CHROMA_TEST_BOUNDS, {0, 0, W3D_CHROMATEST_NONE}, {c, t}), drawn("chroma: mode NONE", triangle(t));

    fresh(), state(W3D_BLENDING, 1), CALL(SET_BLEND_MODE, {W3D_ONE, W3D_ONE}, {c}), drawn("blending", triangle(0));
    fresh(), CALL(SET_FOG_PARAMS, {0, W3D_FOG_INTERPOLATED}, {c, floats(6, 1.0, 0.1, 1.0, 1.0, 1.0, 1.0)});
    state(W3D_FOGGING, 1), drawn("fogging", triangle(0));

    fresh(), CALL(SET_SCISSOR, {0}, {c, clip}), region("scissor: SetScissor", 0);
    drawn("scissor: drawing, SCISSOR never enabled", triangle(0)), cleared("scissor: ClearDrawRegion", clear(), 0);
    CALL(ALLOC_Z_BUFFER, {0}, {c}), cleared("scissor: ClearZBuffer", clear_z(0), 1);
    CALL(SET_SCISSOR, {0}, {c, 0}), region("scissor: SetScissor(NULL)", 0), drawn("scissor: drawing after it", triangle(0));
    fresh(), state(W3D_SCISSOR, 1), drawn("scissor: SCISSOR enabled, none set", triangle(0));
    CALL(SET_SCISSOR, {0}, {c, clip}), state(W3D_SCISSOR, 0);
    drawn("scissor: SCISSOR disabled after SetScissor", triangle(0));
    cleared("scissor: ClearDrawRegion, SCISSOR disabled", clear(), 0);
    fresh(), CALL(SET_DRAW_REGION, {0, 0}, {c, screen, clip}), drawn("scissor: from SetDrawRegion", triangle(0));
}

static void regions(void)
{
    uint32_t clip = rectangle(20, 30, 40, 50), other = bitmap(W3D_FMT_R5G6B5, 640, 480, 1);
    uint32_t small = bitmap(W3D_FMT_R5G6B5, 320, 200, 2);

    fresh(), region("SetDrawRegion to another bitmap", CALL(SET_DRAW_REGION, {0, 0}, {c, other, 0}));
    fresh(), region("SetDrawRegion to a smaller bitmap", CALL(SET_DRAW_REGION, {0, 0}, {c, small, 0}));
    fresh(), region("SetDrawRegion(NULL)", CALL(SET_DRAW_REGION, {0, 0}, {c, 0, 0})), drawn("SetDrawRegion(NULL): drawing", triangle(0));
    fresh(), region("SetDrawRegion(NULL) with a Y offset", CALL(SET_DRAW_REGION, {0, 100}, {c, 0, 0}));
    drawn("SetDrawRegion(NULL) with a Y offset: drawing", triangle(0));
    fresh(), region("SetDrawRegion(NULL) with a scissor", CALL(SET_DRAW_REGION, {0, 0}, {c, 0, clip}));
    drawn("SetDrawRegion(NULL) with a scissor: drawing", triangle(0));
    region("SetDrawRegion(NULL) without one after it", CALL(SET_DRAW_REGION, {0, 0}, {c, 0, 0}));
    drawn("SetDrawRegion(NULL) without one after it: drawing", triangle(0));
    fresh(), CALL(SET_DRAW_REGION, {0, 0}, {c, other, 0}), state(W3D_ZBUFFER, 0);
    region("SetDrawRegion(NULL) after another bitmap", CALL(SET_DRAW_REGION, {0, 0}, {c, 0, 0}));
    fresh(), CALL(UNLOCK, {0}, {c});
    region("SetDrawRegion(NULL) unlocked", CALL(SET_DRAW_REGION, {0, 100}, {c, 0, clip}));
    line("SetDrawRegion(NULL) unlocked: locked", "%d", CALL(LOCK, {0}, {c})), drawn("SetDrawRegion(NULL) unlocked: drawing", triangle(0));
    fresh(), line("SetDrawRegionWBM(NULL)", "%d", CALL(SET_DRAW_REGION_WBM, {0}, {c, 0, 0}));
}

static void z_buffer(void)
{
    uint32_t one = amiga_alloc(8), quarter = amiga_alloc(8);

    putd(one, 1.0), putd(quarter, 0.25);
    fresh();
    line("Z buffer functions without one", "free %d clear %d read %d", CALL(FREE_Z_BUFFER, {0}, {c}), clear_z(one),
         CALL(READ_Z_PIXEL, {0, 0}, {c, one}));
    line("AllocZBuffer", "%d, again %d", CALL(ALLOC_Z_BUFFER, {0}, {c}), CALL(ALLOC_Z_BUFFER, {0}, {c}));
    cleared("ClearZBuffer(1.0)", clear_z(one), 1);
    cleared("ClearZBuffer(0.25)", clear_z(quarter), 1);
    cleared("ClearZBuffer(NULL)", clear_z(0), 1);
    line("FreeZBuffer", "%d, again %d", CALL(FREE_Z_BUFFER, {0}, {c}), CALL(FREE_Z_BUFFER, {0}, {c}));
    fresh(), cleared("ClearDrawRegion", clear(), 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "original"))
        machine_original(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "ours"))
        machine_ours(argv[2]);
    else
        return fprintf(stderr, "w3d_compare original Warp3D.library W3D_Permedia2.library\n"
                               "w3d_compare ours Warp3D.library\n"), 2;
    error = amiga_alloc(4);
    contexts();
    states();
    modes();
    textures();
    drawing();
    regions();
    z_buffer();
    return 0;
}
