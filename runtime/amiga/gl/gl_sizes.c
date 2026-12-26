/* SPDX-License-Identifier: MIT */
/* The sizes of the arrays that gl.xml gives as COMPSIZE(...): how many
 * values (bytes, for images) a GL function reads or writes, by its
 * arguments a[] (gl_client.h). The values per parameter name are those of
 * the OpenGL 1.2 specification and its extensions. */
#include "gl_client.h"

/* ---- by parameter name ---- */

static uint32_t get_count(uint32_t pname)
{
    /* lists as long as another answer says */
    if (pname == 0x86A3)    /* GL_COMPRESSED_TEXTURE_FORMATS */
        return (uint32_t)gl_get_integer(0x86A2);
    if (pname == 0x8DF8)    /* GL_SHADER_BINARY_FORMATS */
        return (uint32_t)gl_get_integer(0x8DF9);
    if (pname == 0x87FF)    /* GL_PROGRAM_BINARY_FORMATS */
        return (uint32_t)gl_get_integer(0x87FE);
    if (pname == 0x92BE)    /* GL_PRIMITIVE_BOUNDING_BOX */
        return 8;
    switch (pname) {
    case 0x0BA6:    /* GL_MODELVIEW_MATRIX */
    case 0x0BA7:    /* GL_PROJECTION_MATRIX */
    case 0x0BA8:    /* GL_TEXTURE_MATRIX */
    case 0x80B1:    /* GL_COLOR_MATRIX */
    case 0x84E3:    /* GL_TRANSPOSE_MODELVIEW_MATRIX */
    case 0x84E4:    /* GL_TRANSPOSE_PROJECTION_MATRIX */
    case 0x84E5:    /* GL_TRANSPOSE_TEXTURE_MATRIX */
    case 0x84E6:    /* GL_TRANSPOSE_COLOR_MATRIX */
        return 16;
    case 0x0B00:    /* GL_CURRENT_COLOR */
    case 0x0B02:    /* GL_CURRENT_TEXTURE_COORDS */
    case 0x0B04:    /* GL_CURRENT_RASTER_COLOR */
    case 0x0B06:    /* GL_CURRENT_RASTER_TEXTURE_COORDS */
    case 0x0B07:    /* GL_CURRENT_RASTER_POSITION */
    case 0x0B53:    /* GL_LIGHT_MODEL_AMBIENT */
    case 0x0B66:    /* GL_FOG_COLOR */
    case 0x0BA2:    /* GL_VIEWPORT */
    case 0x0C10:    /* GL_SCISSOR_BOX */
    case 0x0C22:    /* GL_COLOR_CLEAR_VALUE */
    case 0x0C23:    /* GL_COLOR_WRITEMASK */
    case 0x0B80:    /* GL_ACCUM_CLEAR_VALUE */
    case 0x8005:    /* GL_BLEND_COLOR */
    case 0x0DD3:    /* GL_MAP2_GRID_DOMAIN */
        return 4;
    case 0x0B03:    /* GL_CURRENT_NORMAL */
    case 0x8129:    /* GL_POINT_DISTANCE_ATTENUATION */
        return 3;
    case 0x0B70:    /* GL_DEPTH_RANGE */
    case 0x0B22:    /* GL_LINE_WIDTH_RANGE */
    case 0x0B12:    /* GL_POINT_SIZE_RANGE */
    case 0x0DD0:    /* GL_MAP1_GRID_DOMAIN */
    case 0x0DD2:    /* GL_MAP2_GRID_SEGMENTS */
    case 0x0D3A:    /* GL_MAX_VIEWPORT_DIMS */
    case 0x0B40:    /* GL_POLYGON_MODE */
    case 0x846D:    /* GL_ALIASED_POINT_SIZE_RANGE */
    case 0x846E:    /* GL_ALIASED_LINE_WIDTH_RANGE */
        return 2;
    default:
        return 1;
    }
}

uint32_t cs_glGetBooleanv(const uint64_t *a) { return get_count((uint32_t)a[0]); }
uint32_t cs_glGetDoublev(const uint64_t *a) { return get_count((uint32_t)a[0]); }
uint32_t cs_glGetFloatv(const uint64_t *a) { return get_count((uint32_t)a[0]); }
uint32_t cs_glGetIntegerv(const uint64_t *a) { return get_count((uint32_t)a[0]); }

static uint32_t light_count(uint32_t pname)
{
    switch (pname) {
    case 0x1200: case 0x1201: case 0x1202: case 0x1203:  /* AMBIENT, DIFFUSE, SPECULAR, POSITION */
        return 4;
    case 0x1204:    /* GL_SPOT_DIRECTION */
        return 3;
    default:
        return 1;
    }
}

uint32_t cs_glLightfv(const uint64_t *a) { return light_count((uint32_t)a[1]); }
uint32_t cs_glLightiv(const uint64_t *a) { return light_count((uint32_t)a[1]); }
uint32_t cs_glGetLightfv(const uint64_t *a) { return light_count((uint32_t)a[1]); }
uint32_t cs_glGetLightiv(const uint64_t *a) { return light_count((uint32_t)a[1]); }

static uint32_t material_count(uint32_t pname)
{
    switch (pname) {
    case 0x1200: case 0x1201: case 0x1202: case 0x1600: case 0x1602:  /* ..., EMISSION, AMBIENT_AND_DIFFUSE */
        return 4;
    case 0x1603:    /* GL_COLOR_INDEXES */
        return 3;
    default:
        return 1;
    }
}

uint32_t cs_glMaterialfv(const uint64_t *a) { return material_count((uint32_t)a[1]); }
uint32_t cs_glMaterialiv(const uint64_t *a) { return material_count((uint32_t)a[1]); }
uint32_t cs_glGetMaterialfv(const uint64_t *a) { return material_count((uint32_t)a[1]); }
uint32_t cs_glGetMaterialiv(const uint64_t *a) { return material_count((uint32_t)a[1]); }

/* LIGHT_MODEL_AMBIENT, FOG_COLOR, TEXTURE_ENV_COLOR, TEXTURE_BORDER_COLOR,
 * the planes of texture coordinate generation: four values, else one */
static uint32_t four_if(uint32_t pname, uint32_t which, uint32_t other)
{
    return pname == which || (other && pname == other) ? 4 : 1;
}

uint32_t cs_glLightModelfv(const uint64_t *a) { return four_if((uint32_t)a[0], 0x0B53, 0); }
uint32_t cs_glLightModeliv(const uint64_t *a) { return four_if((uint32_t)a[0], 0x0B53, 0); }
uint32_t cs_glFogfv(const uint64_t *a) { return four_if((uint32_t)a[0], 0x0B66, 0); }
uint32_t cs_glFogiv(const uint64_t *a) { return four_if((uint32_t)a[0], 0x0B66, 0); }
uint32_t cs_glTexEnvfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2201, 0); }
uint32_t cs_glTexEnviv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2201, 0); }
uint32_t cs_glGetTexEnvfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2201, 0); }
uint32_t cs_glGetTexEnviv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2201, 0); }
uint32_t cs_glTexGendv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2501, 0x2502); }
uint32_t cs_glTexGenfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2501, 0x2502); }
uint32_t cs_glTexGeniv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2501, 0x2502); }
uint32_t cs_glGetTexGendv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2501, 0x2502); }
uint32_t cs_glGetTexGenfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2501, 0x2502); }
uint32_t cs_glGetTexGeniv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x2501, 0x2502); }
uint32_t cs_glTexParameterfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glTexParameteriv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glGetTexParameterfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glGetTexParameteriv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glGetTexLevelParameterfv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetTexLevelParameteriv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glPointParameterfvEXT(const uint64_t *a) { return (uint32_t)a[0] == 0x8129 ? 3 : 1; }
/* GL_COLOR_TABLE_SCALE and _BIAS have four values */
uint32_t cs_glGetColorTableParameterfvEXT(const uint64_t *a)
{
    return (uint32_t)a[1] == 0x80D6 || (uint32_t)a[1] == 0x80D7 ? 4 : 1;
}
uint32_t cs_glGetColorTableParameterivEXT(const uint64_t *a) { return cs_glGetColorTableParameterfvEXT(a); }

/* ---- evaluators ---- */

static uint32_t map_components(uint32_t target)
{
    switch (target) {
    case 0x0D90: case 0x0DB0: return 1;     /* MAP1_INDEX, MAP2_INDEX */
    case 0x0D93: case 0x0DB3: return 1;     /* TEXTURE_COORD_1 */
    case 0x0D94: case 0x0DB4: return 2;     /* TEXTURE_COORD_2 */
    case 0x0D92: case 0x0DB2: return 3;     /* NORMAL */
    case 0x0D95: case 0x0DB5: return 3;     /* TEXTURE_COORD_3 */
    case 0x0D97: case 0x0DB7: return 3;     /* VERTEX_3 */
    default: return 4;                      /* COLOR_4, TEXTURE_COORD_4, VERTEX_4 */
    }
}

/* glMap1(target, u1, u2, stride, order, points) */
static uint32_t map1(const uint64_t *a)
{
    int32_t stride = (int32_t)a[3], order = (int32_t)a[4];

    if (order < 1 || stride < 0)
        return 0;
    return (uint32_t)((order - 1) * stride) + map_components((uint32_t)a[0]);
}

/* glMap2(target, u1, u2, ustride, uorder, v1, v2, vstride, vorder, points) */
static uint32_t map2(const uint64_t *a)
{
    int32_t us = (int32_t)a[3], uo = (int32_t)a[4], vs = (int32_t)a[7], vo = (int32_t)a[8];

    if (uo < 1 || vo < 1 || us < 0 || vs < 0)
        return 0;
    return (uint32_t)((uo - 1) * us + (vo - 1) * vs) + map_components((uint32_t)a[0]);
}

uint32_t cs_glMap1d(const uint64_t *a) { return map1(a); }
uint32_t cs_glMap1f(const uint64_t *a) { return map1(a); }
uint32_t cs_glMap2d(const uint64_t *a) { return map2(a); }
uint32_t cs_glMap2f(const uint64_t *a) { return map2(a); }

/* glGetMap(target, query, v): COEFF needs the order, which is asked first */
static uint32_t get_map(const uint64_t *a)
{
    uint32_t target = (uint32_t)a[0], query = (uint32_t)a[1];
    int two = target >= 0x0DB0;

    switch (query) {
    case 0x0A01:    /* GL_ORDER */
        return two ? 2 : 1;
    case 0x0A02:    /* GL_DOMAIN */
        return two ? 4 : 2;
    default: {      /* GL_COEFF */
        int32_t order = gl_query2(GLF_glGetMapiv, target, 0x0A01);

        /* with two orders only the first comes back here; ask big enough */
        if (two)
            order = order * 32;
        return (uint32_t)(order > 0 ? order : 1) * map_components(target);
    }
    }
}

uint32_t cs_glGetMapdv(const uint64_t *a) { return get_map(a); }
uint32_t cs_glGetMapfv(const uint64_t *a) { return get_map(a); }
uint32_t cs_glGetMapiv(const uint64_t *a) { return get_map(a); }

/* glGetPixelMap(map, values): the size is GL_PIXEL_MAP_*_SIZE, 0x0CB0 + (map - 0x0C70) */
static uint32_t pixel_map(const uint64_t *a)
{
    int32_t n = gl_get_integer((uint32_t)a[0] - 0x0C70 + 0x0CB0);

    return n > 0 ? (uint32_t)n : 1;
}

uint32_t cs_glGetPixelMapfv(const uint64_t *a) { return pixel_map(a); }
uint32_t cs_glGetPixelMapuiv(const uint64_t *a) { return pixel_map(a); }
uint32_t cs_glGetPixelMapusv(const uint64_t *a) { return pixel_map(a); }

/* ---- images: bytes as the pixel storage lays them out ---- */

/* glBitmap(width, height, xorig, yorig, xmove, ymove, bitmap) */
uint32_t cs_glBitmap(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[0], (int32_t)a[1], 1, 0x1900, 0x1A00);
}

uint32_t cs_glPolygonStipple(const uint64_t *a)
{
    (void)a;
    return gl_image_bytes(gl_unpack(), 32, 32, 1, 0x1900, 0x1A00);
}

uint32_t cs_glGetPolygonStipple(const uint64_t *a)
{
    (void)a;
    return gl_image_bytes(gl_pack(), 32, 32, 1, 0x1900, 0x1A00);
}

/* glDrawPixels(width, height, format, type, pixels) */
uint32_t cs_glDrawPixels(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[0], (int32_t)a[1], 1, (uint32_t)a[2], (uint32_t)a[3]);
}

/* glReadPixels(x, y, width, height, format, type, pixels) */
uint32_t cs_glReadPixels(const uint64_t *a)
{
    return gl_image_bytes(gl_pack(), (int32_t)a[2], (int32_t)a[3], 1, (uint32_t)a[4], (uint32_t)a[5]);
}

/* glTexImage1D(target, level, internalformat, width, border, format, type, pixels) */
uint32_t cs_glTexImage1D(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[3], 1, 1, (uint32_t)a[5], (uint32_t)a[6]);
}

/* glTexImage2D(target, level, internalformat, width, height, border, format, type, pixels) */
uint32_t cs_glTexImage2D(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[3], (int32_t)a[4], 1, (uint32_t)a[6], (uint32_t)a[7]);
}

/* glTexImage3D(target, level, internalformat, width, height, depth, border, format, type, pixels) */
uint32_t cs_glTexImage3D(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[3], (int32_t)a[4], (int32_t)a[5], (uint32_t)a[7], (uint32_t)a[8]);
}

uint32_t cs_glTexImage3DEXT(const uint64_t *a) { return cs_glTexImage3D(a); }

/* glTexSubImage1D(target, level, xoffset, width, format, type, pixels) */
uint32_t cs_glTexSubImage1D(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[3], 1, 1, (uint32_t)a[4], (uint32_t)a[5]);
}

/* glTexSubImage2D(target, level, xoffset, yoffset, width, height, format, type, pixels) */
uint32_t cs_glTexSubImage2D(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[4], (int32_t)a[5], 1, (uint32_t)a[6], (uint32_t)a[7]);
}

/* glTexSubImage3D(target, level, xoffset, yoffset, zoffset, width, height, depth, format, type, pixels) */
uint32_t cs_glTexSubImage3D(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[5], (int32_t)a[6], (int32_t)a[7], (uint32_t)a[8], (uint32_t)a[9]);
}

uint32_t cs_glTexSubImage3DEXT(const uint64_t *a) { return cs_glTexSubImage3D(a); }

/* glGetTexImage(target, level, format, type, pixels): the level's size is asked first */
uint32_t cs_glGetTexImage(const uint64_t *a)
{
    uint32_t target = (uint32_t)a[0], level = (uint32_t)a[1];
    int32_t w = gl_get_tex_level(target, level, 0x1000);   /* GL_TEXTURE_WIDTH */
    int32_t h = gl_get_tex_level(target, level, 0x1001);   /* GL_TEXTURE_HEIGHT */
    int32_t d = target == 0x806F ? gl_get_tex_level(target, level, 0x8071) : 1;    /* 3D: GL_TEXTURE_DEPTH */

    return gl_image_bytes(gl_pack(), w, h > 0 ? h : 1, d > 0 ? d : 1, (uint32_t)a[2], (uint32_t)a[3]);
}

/* glColorTableEXT(target, internalformat, width, format, type, table) */
uint32_t cs_glColorTableEXT(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[2], 1, 1, (uint32_t)a[3], (uint32_t)a[4]);
}

/* glColorSubTableEXT(target, start, count, format, type, data) */
uint32_t cs_glColorSubTableEXT(const uint64_t *a)
{
    return gl_image_bytes(gl_unpack(), (int32_t)a[2], 1, 1, (uint32_t)a[3], (uint32_t)a[4]);
}

/* glGetColorTableEXT(target, format, type, data): the width is asked first */
uint32_t cs_glGetColorTableEXT(const uint64_t *a)
{
    int32_t w = gl_query2(GLF_glGetColorTableParameterivEXT, (uint32_t)a[0], 0x80D9);  /* GL_COLOR_TABLE_WIDTH */

    return gl_image_bytes(gl_pack(), w, 1, 1, (uint32_t)a[1], (uint32_t)a[2]);
}

/* ---- OpenGL ES ---- */

/* one value, but for the four of GL_BLEND_COLOR-like answers none of these have */
uint32_t cs_glGetBufferParameteriv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetFramebufferAttachmentParameteriv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetRenderbufferParameteriv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetShaderiv(const uint64_t *a) { (void)a; return 1; }
/* GL_COMPUTE_WORK_GROUP_SIZE (ES 3.1) has three */
uint32_t cs_glGetProgramiv(const uint64_t *a) { return (uint32_t)a[1] == 0x8267 ? 3 : 1; }
/* a uniform's value: its size is the uniform's type, which the location does
 * not tell; four values (a vec4) are written back */
uint32_t cs_glGetUniformfv(const uint64_t *a) { (void)a; return 4; }
uint32_t cs_glGetUniformiv(const uint64_t *a) { (void)a; return 4; }

/* ---- OpenGL ES 3 ---- */

uint32_t cs_glGetInteger64v(const uint64_t *a) { return get_count((uint32_t)a[0]); }
/* indexed values: one, but for a draw buffer's colour mask */
uint32_t cs_glGetIntegeri_v(const uint64_t *a) { return (uint32_t)a[0] == 0x0C23 ? 4 : 1; }
uint32_t cs_glGetInteger64i_v(const uint64_t *a) { return (uint32_t)a[0] == 0x0C23 ? 4 : 1; }
uint32_t cs_glGetBooleani_v(const uint64_t *a) { return (uint32_t)a[0] == 0x0C23 ? 4 : 1; }
uint32_t cs_glGetBufferParameteri64v(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetUniformuiv(const uint64_t *a) { (void)a; return 4; }
uint32_t cs_glSamplerParameteriv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glSamplerParameterfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glGetSamplerParameteriv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glGetSamplerParameterfv(const uint64_t *a) { return four_if((uint32_t)a[1], 0x1004, 0); }
uint32_t cs_glGetQueryiv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetQueryivEXT(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetQueryObjectuiv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetQueryObjectuivEXT(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetFramebufferParameteriv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetProgramInterfaceiv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetProgramPipelineiv(const uint64_t *a) { (void)a; return 1; }
uint32_t cs_glGetMultisamplefv(const uint64_t *a) { (void)a; return 2; }
/* program, uniform count, indices, pname, params: a value a uniform */
uint32_t cs_glGetActiveUniformsiv(const uint64_t *a) { return (uint32_t)a[1]; }
/* program, block, pname, params: the indices of the block's uniforms are as
 * many as GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS says */
uint32_t cs_glGetActiveUniformBlockiv(const uint64_t *a)
{
    if ((uint32_t)a[2] == 0x8A43) {     /* GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES */
        int32_t n = gl_query3(GLF_glGetActiveUniformBlockiv, (uint32_t)a[0], (uint32_t)a[1], 0x8A42);

        return n > 0 ? (uint32_t)n : 0;
    }
    return 1;
}
/* buffer, draw buffer, value: four for a colour buffer */
uint32_t cs_glClearBufferiv(const uint64_t *a) { return (uint32_t)a[0] == 0x1800 ? 4 : 1; }
uint32_t cs_glClearBufferuiv(const uint64_t *a) { return (uint32_t)a[0] == 0x1800 ? 4 : 1; }
uint32_t cs_glClearBufferfv(const uint64_t *a) { return (uint32_t)a[0] == 0x1800 ? 4 : 1; }
uint32_t cs_glTexImage3DOES(const uint64_t *a) { return cs_glTexImage3D(a); }
uint32_t cs_glTexSubImage3DOES(const uint64_t *a) { return cs_glTexSubImage3D(a); }
/* the renderer's own (glstream.c); programs reach them through the hand-written draws */
uint32_t cs_glDrawElementsBaseVertex(const uint64_t *a) { return (uint32_t)a[1] * gl_type_bytes((uint32_t)a[2]); }
uint32_t cs_glDrawElementsInstancedBaseVertex(const uint64_t *a)
{
    return (uint32_t)a[1] * gl_type_bytes((uint32_t)a[2]);
}
