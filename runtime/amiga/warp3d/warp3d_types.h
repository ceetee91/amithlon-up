/* SPDX-License-Identifier: MIT */
/* The structures Warp3D programs share with the library, for the 68k
 * side: the layouts of the Warp3D API (V3), written from those facts. The
 * byte offsets the native side reads are in include/amithlon_warp3d.h; the
 * assertions at the end hold the two together.
 */
#ifndef WARP3D_TYPES_H
#define WARP3D_TYPES_H

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <graphics/gfx.h>
#include <graphics/displayinfo.h>

#include "../../include/amithlon_warp3d.h"
#include "warp3d_native.h"

typedef short W3D_Bool;
#define W3D_MAX_TMU 16
typedef float W3D_Float;
typedef double W3D_Double;

typedef struct { W3D_Float r, g, b, a; } W3D_Color;
typedef struct { W3D_Float r, g, b; } W3D_ColorRGB;

typedef struct {
    W3D_Float x, y;
    W3D_Double z;
    W3D_Float w, u, v, tex3d;
    W3D_Color color;
    W3D_ColorRGB spec;
    W3D_Float l;
} W3D_Vertex;

typedef struct {
    struct Node link;
    W3D_Bool resident, mipmap, dirty, matchfmt, reserved1, reserved2;
    ULONG mipmapmask;
    void *texsource;
    void *mipmaps[16];
    int texfmtsrc;
    ULONG *palette;
    void *texdata, *texdest;
    int texdestsize, texwidth, texwidthexp, texheight, texheightexp, bytesperpix, bytesperrow;
    void *driver;
} W3D_Texture;

typedef struct {
    W3D_Vertex v1;
    W3D_Texture *tex;
    W3D_Float pointsize;
} W3D_Point;

typedef struct {
    W3D_Vertex v1, v2;
    W3D_Texture *tex;
    W3D_Float linewidth;
    W3D_Bool st_enable;
    unsigned short st_pattern;
    int st_factor;
} W3D_Line;

typedef struct {
    int vertexcount;
    W3D_Vertex *v;
    W3D_Texture *tex;
    W3D_Float linewidth;
    W3D_Bool st_enable;
    unsigned short st_pattern;
    int st_factor;
} W3D_Lines;

typedef struct {
    W3D_Vertex v1, v2, v3;
    W3D_Texture *tex;
    unsigned char *st_pattern;
} W3D_Triangle;

typedef struct {
    W3D_Vertex *v1, *v2, *v3;
    W3D_Texture *tex;
    unsigned char *st_pattern;
} W3D_TriangleV;

typedef struct {
    int vertexcount;
    W3D_Vertex *v;
    W3D_Texture *tex;
    unsigned char *st_pattern;
} W3D_Triangles;

typedef struct {
    int vertexcount;
    W3D_Vertex **v;
    W3D_Texture *tex;
    unsigned char *st_pattern;
} W3D_TrianglesV;

typedef struct {
    W3D_Float fog_start, fog_end, fog_density;
    W3D_ColorRGB fog_color;
} W3D_Fog;

typedef struct { int left, top, width, height; } W3D_Scissor;

typedef struct { UBYTE *data; ULONG size; UBYTE *current; } W3D_Queue;

typedef struct {
    void *driver, *gfxdriver;
    int drivertype;
    void *regbase, *vmembase, *zbuffer, *stencilbuffer;
    ULONG state;
    struct BitMap *drawregion;
    ULONG supportedfmt, format;
    int yoffset, bprow, width, height, depth;
    W3D_Bool chunky, destalpha, zbufferalloc, stbufferalloc, HWlocked, w3dbitmap, reserved2, reserved3;
    struct MinList restex, tex;
    int maxtexwidth, maxtexheight, maxtexwidthp, maxtexheightp;
    W3D_Scissor scissor;
    W3D_Fog fog;
    ULONG envsupmask;
    W3D_Queue *queue;
    void *drawmem;
    ULONG globaltexenvmode;
    W3D_Float globaltexenvcolor[4];
    struct Library *DriverBase;
    ULONG EnableMask, DisableMask, CurrentChip, DriverVersion;
    /* V4: the vertex arrays */
    void *VertexPointer;
    int VPStride;
    ULONG VPMode, VPFlags;
    void *TexCoordPointer[W3D_MAX_TMU];
    int TPStride[W3D_MAX_TMU];
    W3D_Texture *CurrentTex[W3D_MAX_TMU];
    int TPVOffs[W3D_MAX_TMU], TPWOffs[W3D_MAX_TMU], TPFlags[W3D_MAX_TMU];
    void *ColorPointer;
    int CPStride;
    ULONG CPMode, CPFlags;
    ULONG FrontFaceOrder;
    void *specialbuffer;
} W3D_Context;

typedef struct {
    int bprow, width, height;
    ULONG format;
    void *dest;
} W3D_Bitmap;

typedef struct {
    ULONG ChipID, formats;
    char *name;
    W3D_Bool swdriver;
} W3D_Driver;

typedef struct {
    ULONG ModeID, Width, Height, Depth;
    char DisplayName[DISPLAYNAMELEN];
    W3D_Driver *Driver;
    void *Next;
} W3D_ScreenMode;

#define W3D_OFFSET(type, field) __builtin_offsetof(type, field)
#define LAYOUT_AT(line, condition) _Static_assert(condition, "layout " #line)
LAYOUT_AT(1, sizeof(W3D_Vertex) == W3D_VERTEX_SIZE);
LAYOUT_AT(2, W3D_OFFSET(W3D_Vertex, z) == W3D_VERTEX_Z && W3D_OFFSET(W3D_Vertex, color) == W3D_VERTEX_COLOR &&
                 W3D_OFFSET(W3D_Vertex, spec) == W3D_VERTEX_SPEC && W3D_OFFSET(W3D_Vertex, u) == W3D_VERTEX_U);
LAYOUT_AT(3, W3D_OFFSET(W3D_Triangle, tex) == W3D_TRIANGLE_TEX && W3D_OFFSET(W3D_TriangleV, tex) == W3D_TRIANGLEV_TEX);
LAYOUT_AT(4, W3D_OFFSET(W3D_Triangles, v) == W3D_TRIANGLES_V && W3D_OFFSET(W3D_Triangles, tex) == W3D_TRIANGLES_TEX &&
                 W3D_OFFSET(W3D_TrianglesV, tex) == W3D_TRIANGLES_TEX);
LAYOUT_AT(5, W3D_OFFSET(W3D_Point, tex) == W3D_POINT_TEX && W3D_OFFSET(W3D_Point, pointsize) == W3D_POINT_SIZE);
LAYOUT_AT(6, W3D_OFFSET(W3D_Line, tex) == W3D_LINE_TEX && W3D_OFFSET(W3D_Line, linewidth) == W3D_LINE_WIDTH);
LAYOUT_AT(7, W3D_OFFSET(W3D_Lines, tex) == W3D_LINES_TEX && W3D_OFFSET(W3D_Lines, linewidth) == W3D_LINES_WIDTH);
LAYOUT_AT(8, W3D_OFFSET(W3D_Texture, driver) == W3D_TEXTURE_DRIVER && sizeof(W3D_Texture) == W3D_TEXTURE_SIZE);
LAYOUT_AT(9, sizeof(W3D_Fog) == W3D_FOG_SIZE && sizeof(W3D_Scissor) == W3D_SCISSOR_SIZE);

#endif
