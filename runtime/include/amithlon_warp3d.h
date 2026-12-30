/* SPDX-License-Identifier: MIT */
/* The Warp3D API (V3, Warp3D 3.0 of 2000) as far as our implementation
 * needs it: the numbers a program passes and expects, and where the fields
 * of the structures it shares with the library are (m68k layout: 2-byte
 * alignment, big-endian). These are facts of the interface, which programs
 * built against the original SDK depend on; written here in our own words.
 * The original header is not part of this tree.
 *
 * Plain C, no types of AmigaOS: included by the 68k library, the native
 * client (i386) and the renderer (x86-64).
 */
#ifndef AMITHLON_WARP3D_H
#define AMITHLON_WARP3D_H

/* ---- results -------------------------------------------------------------- */
#define W3D_SUCCESS 0
#define W3D_BUSY (-1)
#define W3D_ILLEGALINPUT (-2)
#define W3D_NOMEMORY (-3)
#define W3D_NODRIVER (-4)
#define W3D_NOTEXTURE (-5)
#define W3D_TEXNOTRESIDENT (-6)
#define W3D_NOMIPMAPS (-7)
#define W3D_NOGFXMEM (-8)
#define W3D_NOTVISIBLE (-9)
#define W3D_UNSUPPORTEDFILTER (-10)
#define W3D_UNSUPPORTEDTEXENV (-11)
/* with W3D_BLEND in W3D_SetTexEnv: do it, which Warp3D 4.2a's drivers did not */
#define AMITHLON_TEXENV 0x414d0000u
#define W3D_UNSUPPORTEDWRAPMODE (-12)
#define W3D_UNSUPPORTEDZCMP (-13)
#define W3D_UNSUPPORTEDATEST (-14)
#define W3D_UNSUPPORTEDBLEND (-15)
#define W3D_UNSUPPORTEDFOG (-16)
#define W3D_UNSUPPORTEDSTATE (-17)
#define W3D_UNSUPPORTEDFMT (-18)
#define W3D_UNSUPPORTEDTEXSIZE (-19)
#define W3D_UNSUPPORTEDLOGICOP (-20)
#define W3D_UNSUPPORTEDSTTEST (-21)
#define W3D_ILLEGALBITMAP (-22)
#define W3D_NOZBUFFER (-23)
#define W3D_NOPALETTE (-24)
#define W3D_MASKNOTSUPPORTED (-25)
#define W3D_NOSTENCILBUFFER (-26)
#define W3D_QUEUEFAILED (-27)
#define W3D_UNSUPPORTEDTEXFMT (-28)
#define W3D_WARNING (-29)
#define W3D_UNSUPPORTED (-30)

#define W3D_TRUE 1
#define W3D_FALSE 0

/* ---- tags (TAG_USER is 0x80000000) ------------------------------------------- */
#define W3D_CC_BITMAP 0x80200000u
#define W3D_CC_YOFFSET 0x80200001u
#define W3D_CC_DRIVERTYPE 0x80200002u
#define W3D_CC_W3DBM 0x80200003u
#define W3D_CC_INDIRECT 0x80200004u
#define W3D_CC_GLOBALTEXENV 0x80200005u
#define W3D_CC_DOUBLEHEIGHT 0x80200006u
#define W3D_CC_FAST 0x80200007u
#define W3D_CC_MODEID 0x80200008u

#define W3D_ATO_IMAGE 0x80201000u
#define W3D_ATO_FORMAT 0x80201001u
#define W3D_ATO_WIDTH 0x80201002u
#define W3D_ATO_HEIGHT 0x80201003u
#define W3D_ATO_MIPMAP 0x80201004u
#define W3D_ATO_PALETTE 0x80201005u
#define W3D_ATO_MIPMAPPTRS 0x80201006u

#define W3D_SMR_DRIVER 0x80202000u
#define W3D_SMR_DESTFMT 0x80202001u
#define W3D_SMR_TYPE 0x80202002u
#define W3D_SMR_SIZEFILTER 0x80202003u
#define W3D_SMR_MODEMASK 0x80202004u

#define W3D_BMI_DRIVER 0x80203000u
#define W3D_BMI_WIDTH 0x80203001u
#define W3D_BMI_HEIGHT 0x80203002u
#define W3D_BMI_DEPTH 0x80203003u

/* ---- drivers ------------------------------------------------------------------ */
#define W3D_DRIVER_UNAVAILABLE (1u << 0)
#define W3D_DRIVER_BEST (1u << 1)
#define W3D_DRIVER_3DHW (1u << 2)
#define W3D_DRIVER_CPU (1u << 3)

#define W3D_CHIP_UNKNOWN 1

/* ---- texture formats -------------------------------------------------------------- */
#define W3D_CHUNKY 1
#define W3D_A1R5G5B5 2
#define W3D_R5G6B5 3
#define W3D_R8G8B8 4
#define W3D_A4R4G4B4 5
#define W3D_A8R8G8B8 6
#define W3D_A8 7
#define W3D_L8 8
#define W3D_L8A8 9
#define W3D_I8 10
#define W3D_R8G8B8A8 11
#define W3D_TEXFORMATS 12

#define W3D_TEXFMT_SUPPORTED (1u << 0)
#define W3D_TEXFMT_UNSUPPORTED (1u << 1)
#define W3D_TEXFMT_FAST (1u << 16)
#define W3D_TEXFMT_CLUTFAST (1u << 17)
#define W3D_TEXFMT_ARGBFAST (1u << 18)

/* ---- destination (bitmap) formats ---------------------------------------------- */
#define W3D_FMT_CLUT (1u << 0)
#define W3D_FMT_R5G5B5 (1u << 1)
#define W3D_FMT_B5G5R5 (1u << 2)
#define W3D_FMT_R5G5B5PC (1u << 3)
#define W3D_FMT_B5G5R5PC (1u << 4)
#define W3D_FMT_R5G6B5 (1u << 5)
#define W3D_FMT_B5G6R5 (1u << 6)
#define W3D_FMT_R5G6B5PC (1u << 7)
#define W3D_FMT_B5G6R5PC (1u << 8)
#define W3D_FMT_R8G8B8 (1u << 9)
#define W3D_FMT_B8G8R8 (1u << 10)
#define W3D_FMT_A8R8G8B8 (1u << 11)
#define W3D_FMT_A8B8G8R8 (1u << 12)
#define W3D_FMT_R8G8B8A8 (1u << 13)
#define W3D_FMT_B8G8R8A8 (1u << 14)
/* everything but CLUT: what our renderer draws into */
#define W3D_FMT_DRAWABLE 0x7ffeu

/* ---- states (W3D_SetState, W3D_GetState) ------------------------------------- */
#define W3D_AUTOTEXMANAGEMENT (1u << 1)
#define W3D_SYNCHRON (1u << 2)
#define W3D_INDIRECT (1u << 3)
#define W3D_GLOBALTEXENV (1u << 4)
#define W3D_DOUBLEHEIGHT (1u << 5)
#define W3D_FAST (1u << 6)
#define W3D_AUTOCLIP (1u << 7)
#define W3D_TEXMAPPING (1u << 8)
#define W3D_PERSPECTIVE (1u << 9)
#define W3D_GOURAUD (1u << 10)
#define W3D_ZBUFFER (1u << 11)
#define W3D_ZBUFFERUPDATE (1u << 12)
#define W3D_BLENDING (1u << 13)
#define W3D_FOGGING (1u << 14)
#define W3D_ANTI_POINT (1u << 15)
#define W3D_ANTI_LINE (1u << 16)
#define W3D_ANTI_POLYGON (1u << 17)
#define W3D_ANTI_FULLSCREEN (1u << 18)
#define W3D_DITHERING (1u << 19)
#define W3D_LOGICOP (1u << 20)
#define W3D_STENCILBUFFER (1u << 21)
#define W3D_ALPHATEST (1u << 22)
#define W3D_SPECULAR (1u << 23)
#define W3D_TEXMAPPING3D (1u << 24)
#define W3D_SCISSOR (1u << 25)
#define W3D_CHROMATEST (1u << 26)
#define W3D_CULLFACE (1u << 27)          /* V4 */

#define W3D_ENABLE 1
#define W3D_ENABLED 1
#define W3D_DISABLE 2
#define W3D_DISABLED 2

/* ---- W3D_Query ----------------------------------------------------------------- */
#define W3D_FULLY_SUPPORTED 3
#define W3D_PARTIALLY_SUPPORTED 4
#define W3D_NOT_SUPPORTED 5

#define W3D_Q_DRAW_POINT 1
#define W3D_Q_DRAW_LINE 2
#define W3D_Q_DRAW_TRIANGLE 3
#define W3D_Q_DRAW_POINT_X 4
#define W3D_Q_DRAW_LINE_X 5
#define W3D_Q_DRAW_LINE_ST 6
#define W3D_Q_DRAW_POLY_ST 7
#define W3D_Q_DRAW_POINT_FX 8
#define W3D_Q_DRAW_LINE_FX 9
#define W3D_Q_TEXMAPPING 11
#define W3D_Q_MIPMAPPING 12
#define W3D_Q_BILINEARFILTER 13
#define W3D_Q_MMFILTER 14
#define W3D_Q_LINEAR_REPEAT 15
#define W3D_Q_LINEAR_CLAMP 16
#define W3D_Q_PERSPECTIVE 17
#define W3D_Q_PERSP_REPEAT 18
#define W3D_Q_PERSP_CLAMP 19
#define W3D_Q_ENV_REPLACE 20
#define W3D_Q_ENV_DECAL 21
#define W3D_Q_ENV_MODULATE 22
#define W3D_Q_ENV_BLEND 23
#define W3D_Q_WRAP_ASYM 24
#define W3D_Q_SPECULAR 25
#define W3D_Q_BLEND_DECAL_FOG 26
#define W3D_Q_TEXMAPPING3D 27
#define W3D_Q_CHROMATEST 28
#define W3D_Q_FLATSHADING 31
#define W3D_Q_GOURAUDSHADING 32
#define W3D_Q_ZBUFFER 41
#define W3D_Q_ZBUFFERUPDATE 42
#define W3D_Q_ZCOMPAREMODES 43
#define W3D_Q_ALPHATEST 51
#define W3D_Q_ALPHATESTMODES 52
#define W3D_Q_BLENDING 61
#define W3D_Q_SRCFACTORS 62
#define W3D_Q_DESTFACTORS 63
#define W3D_Q_ONE_ONE 64
#define W3D_Q_FOGGING 71
#define W3D_Q_LINEAR 72
#define W3D_Q_EXPONENTIAL 73
#define W3D_Q_S_EXPONENTIAL 74
#define W3D_Q_INTERPOLATED 75
#define W3D_Q_ANTIALIASING 81
#define W3D_Q_ANTI_POINT 82
#define W3D_Q_ANTI_LINE 83
#define W3D_Q_ANTI_POLYGON 84
#define W3D_Q_ANTI_FULLSCREEN 85
#define W3D_Q_DITHERING 91
#define W3D_Q_PALETTECONV 92
#define W3D_Q_SCISSOR 101
#define W3D_Q_MAXTEXWIDTH 111
#define W3D_Q_MAXTEXHEIGHT 112
#define W3D_Q_MAXTEXWIDTH_P 113
#define W3D_Q_MAXTEXHEIGHT_P 114
#define W3D_Q_RECTTEXTURES 115
#define W3D_Q_LOGICOP 121
#define W3D_Q_MASKING 131
#define W3D_Q_STENCILBUFFER 141
#define W3D_Q_STENCIL_MASK 142
#define W3D_Q_STENCIL_FUNC 143
#define W3D_Q_STENCIL_SFAIL 144
#define W3D_Q_STENCIL_DPFAIL 145
#define W3D_Q_STENCIL_DPPASS 146
#define W3D_Q_STENCIL_WRMASK 147
#define W3D_Q_DRAW_POINT_TEX 160
#define W3D_Q_DRAW_LINE_TEX 161
#define W3D_Q_CULLFACE 162

/* V4: vertex arrays (W3D_VertexPointer, W3D_TexCoordPointer,
 * W3D_ColorPointer, W3D_DrawArray, W3D_DrawElements) and the front face */
#define W3D_VERTEX_F_F_F 0
#define W3D_VERTEX_F_F_D 1
#define W3D_VERTEX_D_D_D 2
#define W3D_COLOR_FLOAT (0x01u << 30)
#define W3D_COLOR_UBYTE (0x02u << 30)
#define W3D_CMODE_RGB 0x01
#define W3D_CMODE_BGR 0x02
#define W3D_CMODE_RGBA 0x04
#define W3D_CMODE_ARGB 0x08
#define W3D_CMODE_BGRA 0x10
#define W3D_PRIMITIVE_TRIANGLES 0
#define W3D_PRIMITIVE_TRIFAN 1
#define W3D_PRIMITIVE_TRISTRIP 2
#define W3D_PRIMITIVE_POINTS 3
#define W3D_PRIMITIVE_LINES 4
#define W3D_PRIMITIVE_LINELOOP 5
#define W3D_PRIMITIVE_LINESTRIP 6
#define W3D_INDEX_UBYTE 0
#define W3D_INDEX_UWORD 1
#define W3D_INDEX_ULONG 2
#define W3D_TEXCOORD_NORMALIZED (1u << 0)
#define W3D_CW 0
#define W3D_CCW 1

/* w3dn_draw_array's block of longwords */
#define W3DN_ARRAY_PRIMITIVE 0      /* W3D_PRIMITIVE_* */
#define W3DN_ARRAY_BASE 4           /* the first vertex (W3D_DrawArray) */
#define W3DN_ARRAY_COUNT 8
#define W3DN_ARRAY_INDEX_TYPE 12    /* W3D_INDEX_*, or 0xffffffff: no indices (W3D_DrawArray) */
#define W3DN_ARRAY_INDICES 16
#define W3DN_ARRAY_VERTICES 20      /* W3D_VertexPointer's pointer, stride, mode */
#define W3DN_ARRAY_VSTRIDE 24
#define W3DN_ARRAY_VMODE 28
#define W3DN_ARRAY_TEXCOORDS 32     /* unit 0's W3D_TexCoordPointer: pointer, stride, off_v, off_w, flags */
#define W3DN_ARRAY_TSTRIDE 36
#define W3DN_ARRAY_TOFF_V 40
#define W3DN_ARRAY_TOFF_W 44
#define W3DN_ARRAY_TFLAGS 48
#define W3DN_ARRAY_COLORS 52        /* W3D_ColorPointer's pointer, stride, format, mode */
#define W3DN_ARRAY_CSTRIDE 56
#define W3DN_ARRAY_CFORMAT 60
#define W3DN_ARRAY_CMODE 64
#define W3DN_ARRAY_TEXTURE 68       /* unit 0's W3D_BindTexture */
#define W3DN_ARRAY_COLOR 72         /* without colours: W3D_SetCurrentColor's, 4 floats */
#define W3DN_ARRAY_BYTES 88

/* ---- blending, filters, fog, environment, wrapping ------------------------------- */
#define W3D_ZERO 1
#define W3D_ONE 2
#define W3D_SRC_COLOR 3
#define W3D_DST_COLOR 4
#define W3D_ONE_MINUS_SRC_COLOR 5
#define W3D_ONE_MINUS_DST_COLOR 6
#define W3D_SRC_ALPHA 7
#define W3D_ONE_MINUS_SRC_ALPHA 8
#define W3D_DST_ALPHA 9
#define W3D_ONE_MINUS_DST_ALPHA 10
#define W3D_SRC_ALPHA_SATURATE 11
#define W3D_CONSTANT_COLOR 12
#define W3D_ONE_MINUS_CONSTANT_COLOR 13
#define W3D_CONSTANT_ALPHA 14
#define W3D_ONE_MINUS_CONSTANT_ALPHA 15

#define W3D_NEAREST 1
#define W3D_LINEAR 2
#define W3D_NEAREST_MIP_NEAREST 3
#define W3D_NEAREST_MIP_LINEAR 4
#define W3D_LINEAR_MIP_NEAREST 5
#define W3D_LINEAR_MIP_LINEAR 6

#define W3D_FOG_LINEAR 1
#define W3D_FOG_EXP 2
#define W3D_FOG_EXP_2 3
#define W3D_FOG_INTERPOLATED 4

#define W3D_REPLACE 1
#define W3D_DECAL 2
#define W3D_MODULATE 3
#define W3D_BLEND 4

#define W3D_REPEAT 1
#define W3D_CLAMP 2

/* alpha test and Z compare share their numbers: NEVER 1, LESS 2, GEQUAL 3,
 * LEQUAL 4, GREATER 5, NOTEQUAL 6, EQUAL 7, ALWAYS 8 */
#define W3D_A_NEVER 1
#define W3D_A_LESS 2
#define W3D_A_GEQUAL 3
#define W3D_A_LEQUAL 4
#define W3D_A_GREATER 5
#define W3D_A_NOTEQUAL 6
#define W3D_A_EQUAL 7
#define W3D_A_ALWAYS 8
#define W3D_Z_NEVER 1
#define W3D_Z_LESS 2
#define W3D_Z_GEQUAL 3
#define W3D_Z_LEQUAL 4
#define W3D_Z_GREATER 5
#define W3D_Z_NOTEQUAL 6
#define W3D_Z_EQUAL 7
#define W3D_Z_ALWAYS 8

#define W3D_LO_CLEAR 1
#define W3D_LO_COPY 4
#define W3D_LO_SET 16

/* stencil functions: NEVER 1, ALWAYS 2, then LESS ... NOTEQUAL; operations */
#define W3D_ST_NEVER 1
#define W3D_ST_ALWAYS 2
#define W3D_ST_LESS 3
#define W3D_ST_LEQUAL 4
#define W3D_ST_EQUAL 5
#define W3D_ST_GEQUAL 6
#define W3D_ST_GREATER 7
#define W3D_ST_NOTEQUAL 8
#define W3D_ST_KEEP 1
#define W3D_ST_ZERO 2
#define W3D_ST_REPLACE 3
#define W3D_ST_INCR 4
#define W3D_ST_DECR 5
#define W3D_ST_INVERT 6

#define W3D_CHROMATEST_NONE 1
#define W3D_CHROMATEST_INCLUSIVE 2
#define W3D_CHROMATEST_EXCLUSIVE 3

#define W3D_H_FAST 1
#define W3D_H_AVERAGE 2
#define W3D_H_NICE 3

/* ---- structure layouts: byte offsets, m68k ------------------------------------- */
/* W3D_Vertex, 64 bytes: floats but z, a double */
#define W3D_VERTEX_X 0
#define W3D_VERTEX_Y 4
#define W3D_VERTEX_Z 8          /* double */
#define W3D_VERTEX_W 16
#define W3D_VERTEX_U 20
#define W3D_VERTEX_V 24
#define W3D_VERTEX_TEX3D 28
#define W3D_VERTEX_COLOR 32     /* r, g, b, a */
#define W3D_VERTEX_SPEC 48      /* r, g, b */
#define W3D_VERTEX_L 60
#define W3D_VERTEX_SIZE 64

/* W3D_Triangle: three vertices, then tex, st_pattern */
#define W3D_TRIANGLE_TEX 192
/* W3D_TriangleV: three vertex pointers, tex, st_pattern */
#define W3D_TRIANGLEV_TEX 12
/* W3D_Triangles and W3D_TrianglesV: vertexcount, v, tex, st_pattern */
#define W3D_TRIANGLES_COUNT 0
#define W3D_TRIANGLES_V 4
#define W3D_TRIANGLES_TEX 8
/* W3D_Point: v1, tex, pointsize */
#define W3D_POINT_TEX 64
#define W3D_POINT_SIZE 68
/* W3D_Line: v1, v2, tex, linewidth, st_enable (word), st_pattern (word), st_factor */
#define W3D_LINE_TEX 128
#define W3D_LINE_WIDTH 132
/* W3D_Lines: vertexcount, v, tex, linewidth, ... */
#define W3D_LINES_COUNT 0
#define W3D_LINES_V 4
#define W3D_LINES_TEX 8
#define W3D_LINES_WIDTH 12

/* W3D_Fog: fog_start, fog_end, fog_density, fog_color r, g, b (floats) */
#define W3D_FOG_SIZE 24
/* W3D_Scissor: left, top, width, height (longs) */
#define W3D_SCISSOR_SIZE 16
/* W3D_Color: r, g, b, a (floats) */

#endif
