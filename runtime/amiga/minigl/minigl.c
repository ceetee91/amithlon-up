/* SPDX-License-Identifier: MIT */
/* MiniGL for Amithlon: OpenGL 1.1 (the part MiniGL has) on Warp3D, for 68k
 * programs, as a link library. A new implementation, not derived from
 * Hyperion's MiniGL.
 *
 * The geometry is done here, as MiniGL does it: vertices go through the
 * modelview and projection matrices, primitives are clipped against the
 * view volume, culled, and handed to Warp3D in window coordinates, with
 * w = 1/w for perspective correct texturing and fog. Warp3D.library sends
 * them on to the PC's graphics card (amiga/warp3d).
 *
 * The display is a screen with screen buffers (double or triple
 * buffering), or a window on the Workbench with a bitmap of its own that
 * mglSwitchDisplay copies into it.
 */
#include <math.h>
#include <string.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#include "include/mgl/gl.h"
#include "../warp3d/warp3d_calls.h"

struct Library *Warp3DBase;

/* ---- state --------------------------------------------------------------------- */

typedef struct { GLfloat m[16]; } matrix;   /* column major, as GL has it */

typedef struct {
    GLfloat x, y, z, w;     /* clip coordinates */
    GLfloat r, g, b, a;
    GLfloat s, t;
} vertex;

struct texture {
    W3D_Texture *w3d;
    UBYTE *image;
    int width, height, bytes, texel;
    ULONG format;
    GLenum min, mag, wrap_s, wrap_t;
    ULONG env_serial;       /* the environment last given to Warp3D for it */
    int used;
};

#define STACK 32
#define CLIP_MAX 80

static struct {
    /* chosen before the context */
    GLboolean window_mode, sync;
    GLint vertex_buffer, buffers, depth, texture_names;
    GLenum lock_mode;

    /* the display */
    W3D_Context *w3d;
    struct Screen *screen;
    struct Window *window;
    struct ScreenBuffer *buffer[3];
    struct BitMap *bitmap;          /* window mode: what we draw in */
    int nbuffers, back;
    int width, height;
    int locked;
    LONG lock_ticks;

    /* GL */
    GLenum error;
    matrix stack[3][STACK];
    int depth_of[3];
    int mode;                       /* 0 modelview, 1 projection, 2 texture */
    matrix mvp;
    int mvp_dirty, texture_identity;
    GLfloat color[4], tex[2];
    GLint vp_x, vp_y, vp_w, vp_h;
    GLdouble depth_near, depth_far;
    GLint sc_x, sc_y, sc_w, sc_h;
    GLboolean scissor_test, cull, depth_test, depth_mask, texture_2d, blend, alpha_test, fog, dither;
    GLenum cull_face, front_face, shade, polygon_front, polygon_back;
    GLenum depth_func, alpha_func, blend_s, blend_d;
    GLfloat alpha_ref;
    GLenum fog_mode;
    W3D_Fog fog_params;
    GLfloat clear_color[4];
    GLdouble clear_depth;
    GLenum env_mode;
    W3D_Color env_color;
    ULONG env_serial;
    GLint unpack_alignment, unpack_row_length, pack_alignment;
    ULONG palette[256];             /* glColorTable, as 0xAARRGGBB */

    /* what Warp3D has now */
    int w3d_texmapping;

    /* glBegin .. glEnd */
    GLenum primitive;
    int inside;
    vertex *vb;
    int vb_count, vb_size;
    W3D_Vertex *wb;
    int wb_size;

    /* textures */
    struct texture **names;
    GLuint bound, next_name;
    LONG tex_bytes, tex_peak;

    /* the main loop */
    int running;
    IdleFn *idle;
    KeyHandlerFn key;
    MouseHandlerFn mouse;
    SpecialHandlerFn special;
    GLbitfield buttons;
} g = {
    .window_mode = GL_FALSE, .sync = GL_TRUE, .vertex_buffer = 40, .buffers = 2, .depth = 15,
    .texture_names = 2048, .lock_mode = MGL_LOCK_AUTOMATIC,
};

static void error(GLenum e)
{
    if (!g.error)
        g.error = e;
}

/* ---- matrices -------------------------------------------------------------------- */

static void identity(matrix *m)
{
    memset(m, 0, sizeof(*m));
    m->m[0] = m->m[5] = m->m[10] = m->m[15] = 1.0f;
}

static void multiply(matrix *r, const matrix *a, const matrix *b)
{
    matrix t;

    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            t.m[c * 4 + row] = a->m[row] * b->m[c * 4] + a->m[4 + row] * b->m[c * 4 + 1] +
                               a->m[8 + row] * b->m[c * 4 + 2] + a->m[12 + row] * b->m[c * 4 + 3];
    *r = t;
}

static matrix *top(void)
{
    return &g.stack[g.mode][g.depth_of[g.mode]];
}

static void changed(void)
{
    if (g.mode == 2) {
        const matrix *t = top();
        matrix i;

        identity(&i);
        g.texture_identity = !memcmp(t, &i, sizeof(i));
    } else {
        g.mvp_dirty = 1;
    }
}

static void apply(const matrix *m)
{
    multiply(top(), top(), m);
    changed();
}

void glMatrixMode(GLenum mode)
{
    if (mode == GL_MODELVIEW)
        g.mode = 0;
    else if (mode == GL_PROJECTION)
        g.mode = 1;
    else if (mode == GL_TEXTURE)
        g.mode = 2;
    else
        error(GL_INVALID_ENUM);
}

void glLoadIdentity(void)
{
    identity(top());
    changed();
}

void glLoadMatrixf(const GLfloat *m)
{
    memcpy(top()->m, m, sizeof(top()->m));
    changed();
}

void glLoadMatrixd(const GLdouble *m)
{
    for (int i = 0; i < 16; ++i)
        top()->m[i] = (GLfloat)m[i];
    changed();
}

void glMultMatrixf(const GLfloat *m)
{
    matrix t;

    memcpy(t.m, m, sizeof(t.m));
    apply(&t);
}

void glMultMatrixd(const GLdouble *m)
{
    matrix t;

    for (int i = 0; i < 16; ++i)
        t.m[i] = (GLfloat)m[i];
    apply(&t);
}

void glPushMatrix(void)
{
    if (g.depth_of[g.mode] + 1 >= STACK) {
        error(GL_STACK_OVERFLOW);
        return;
    }
    g.stack[g.mode][g.depth_of[g.mode] + 1] = *top();
    g.depth_of[g.mode]++;
}

void glPopMatrix(void)
{
    if (!g.depth_of[g.mode]) {
        error(GL_STACK_UNDERFLOW);
        return;
    }
    g.depth_of[g.mode]--;
    changed();
}

void glTranslatef(GLfloat x, GLfloat y, GLfloat z)
{
    matrix t;

    identity(&t);
    t.m[12] = x, t.m[13] = y, t.m[14] = z;
    apply(&t);
}

void glTranslated(GLdouble x, GLdouble y, GLdouble z)
{
    glTranslatef((GLfloat)x, (GLfloat)y, (GLfloat)z);
}

void glScalef(GLfloat x, GLfloat y, GLfloat z)
{
    matrix t;

    identity(&t);
    t.m[0] = x, t.m[5] = y, t.m[10] = z;
    apply(&t);
}

void glScaled(GLdouble x, GLdouble y, GLdouble z)
{
    glScalef((GLfloat)x, (GLfloat)y, (GLfloat)z);
}

void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
    GLfloat length = sqrtf(x * x + y * y + z * z), a = angle * (GLfloat)M_PI / 180.0f;
    GLfloat c = cosf(a), s = sinf(a), k = 1.0f - c;
    matrix t;

    if (length == 0.0f)
        return;
    x /= length, y /= length, z /= length;
    identity(&t);
    t.m[0] = x * x * k + c, t.m[4] = x * y * k - z * s, t.m[8] = x * z * k + y * s;
    t.m[1] = y * x * k + z * s, t.m[5] = y * y * k + c, t.m[9] = y * z * k - x * s;
    t.m[2] = x * z * k - y * s, t.m[6] = y * z * k + x * s, t.m[10] = z * z * k + c;
    apply(&t);
}

void glRotated(GLdouble angle, GLdouble x, GLdouble y, GLdouble z)
{
    glRotatef((GLfloat)angle, (GLfloat)x, (GLfloat)y, (GLfloat)z);
}

void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    matrix m;

    if (n <= 0 || f <= 0 || l == r || b == t || n == f) {
        error(GL_INVALID_VALUE);
        return;
    }
    memset(&m, 0, sizeof(m));
    m.m[0] = (GLfloat)(2 * n / (r - l));
    m.m[5] = (GLfloat)(2 * n / (t - b));
    m.m[8] = (GLfloat)((r + l) / (r - l));
    m.m[9] = (GLfloat)((t + b) / (t - b));
    m.m[10] = (GLfloat)(-(f + n) / (f - n));
    m.m[11] = -1.0f;
    m.m[14] = (GLfloat)(-2 * f * n / (f - n));
    apply(&m);
}

void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    matrix m;

    if (l == r || b == t || n == f) {
        error(GL_INVALID_VALUE);
        return;
    }
    identity(&m);
    m.m[0] = (GLfloat)(2 / (r - l));
    m.m[5] = (GLfloat)(2 / (t - b));
    m.m[10] = (GLfloat)(-2 / (f - n));
    m.m[12] = (GLfloat)(-(r + l) / (r - l));
    m.m[13] = (GLfloat)(-(t + b) / (t - b));
    m.m[14] = (GLfloat)(-(f + n) / (f - n));
    apply(&m);
}

void gluPerspective(GLdouble fovy, GLdouble aspect, GLdouble n, GLdouble f)
{
    GLdouble h = n * tan(fovy * M_PI / 360.0), w = h * aspect;

    glFrustum(-w, w, -h, h, n, f);
}

void gluOrtho2D(GLdouble l, GLdouble r, GLdouble b, GLdouble t)
{
    glOrtho(l, r, b, t, -1, 1);
}

void gluLookAt(GLdouble ex, GLdouble ey, GLdouble ez, GLdouble cx, GLdouble cy, GLdouble cz, GLdouble ux,
               GLdouble uy, GLdouble uz)
{
    GLdouble f[3] = {cx - ex, cy - ey, cz - ez}, s[3], u[3], length;
    matrix m;

    length = sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (length == 0)
        return;
    f[0] /= length, f[1] /= length, f[2] /= length;
    s[0] = f[1] * uz - f[2] * uy, s[1] = f[2] * ux - f[0] * uz, s[2] = f[0] * uy - f[1] * ux;
    length = sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    if (length == 0)
        return;
    s[0] /= length, s[1] /= length, s[2] /= length;
    u[0] = s[1] * f[2] - s[2] * f[1], u[1] = s[2] * f[0] - s[0] * f[2], u[2] = s[0] * f[1] - s[1] * f[0];
    identity(&m);
    m.m[0] = (GLfloat)s[0], m.m[4] = (GLfloat)s[1], m.m[8] = (GLfloat)s[2];
    m.m[1] = (GLfloat)u[0], m.m[5] = (GLfloat)u[1], m.m[9] = (GLfloat)u[2];
    m.m[2] = (GLfloat)-f[0], m.m[6] = (GLfloat)-f[1], m.m[10] = (GLfloat)-f[2];
    apply(&m);
    glTranslated(-ex, -ey, -ez);
}

/* ---- Warp3D state ------------------------------------------------------------------ */

static ULONG compare(GLenum f)
{
    /* GL_NEVER .. GL_ALWAYS as W3D_Z_* (W3D_A_* has the same numbers) */
    static const UBYTE map[8] = {W3D_Z_NEVER, W3D_Z_LESS, W3D_Z_EQUAL, W3D_Z_LEQUAL,
                                 W3D_Z_GREATER, W3D_Z_NOTEQUAL, W3D_Z_GEQUAL, W3D_Z_ALWAYS};

    return f >= GL_NEVER && f <= GL_ALWAYS ? map[f - GL_NEVER] : W3D_Z_LESS;
}

static ULONG factor(GLenum f)
{
    switch (f) {
    case GL_ZERO: return W3D_ZERO;
    case GL_ONE: return W3D_ONE;
    case GL_SRC_COLOR: return W3D_SRC_COLOR;
    case GL_ONE_MINUS_SRC_COLOR: return W3D_ONE_MINUS_SRC_COLOR;
    case GL_SRC_ALPHA: return W3D_SRC_ALPHA;
    case GL_ONE_MINUS_SRC_ALPHA: return W3D_ONE_MINUS_SRC_ALPHA;
    case GL_DST_ALPHA: return W3D_DST_ALPHA;
    case GL_ONE_MINUS_DST_ALPHA: return W3D_ONE_MINUS_DST_ALPHA;
    case GL_DST_COLOR: return W3D_DST_COLOR;
    case GL_ONE_MINUS_DST_COLOR: return W3D_ONE_MINUS_DST_COLOR;
    case GL_SRC_ALPHA_SATURATE: return W3D_SRC_ALPHA_SATURATE;
    default: return W3D_ONE;
    }
}

static void state(ULONG bit, int on)
{
    if (g.w3d)
        W3D_SetState(g.w3d, bit, on ? W3D_ENABLE : W3D_DISABLE);
}

static void send_scissor(void)
{
    W3D_Scissor s;

    if (!g.w3d)
        return;
    if (g.scissor_test) {
        s.left = g.sc_x, s.top = g.height - (g.sc_y + g.sc_h), s.width = g.sc_w, s.height = g.sc_h;
        if (s.left < 0)
            s.width += s.left, s.left = 0;
        if (s.top < 0)
            s.height += s.top, s.top = 0;
        if (s.width < 0)
            s.width = 0;
        if (s.height < 0)
            s.height = 0;
    } else {
        s.left = s.top = 0, s.width = g.width, s.height = g.height;
    }
    W3D_SetScissor(g.w3d, &s);
}

static void send_fog(void)
{
    ULONG mode = g.fog_mode == GL_EXP ? W3D_FOG_EXP : g.fog_mode == GL_EXP2 ? W3D_FOG_EXP_2 : W3D_FOG_LINEAR;

    W3D_Fog fog = g.fog_params;

    /* Warp3D takes the fog's start and end as W (1/z), as its drivers
     * read them (W3D_Virge's SetFogParams keeps 1/fog_start and
     * 1/fog_end); GL gives distances. */
    fog.fog_start = g.fog_params.fog_start != 0.0f ? 1.0f / g.fog_params.fog_start : 1e30f;
    fog.fog_end = g.fog_params.fog_end > 0.0f ? 1.0f / g.fog_params.fog_end : 1e30f;
    if (g.w3d)
        W3D_SetFogParams(g.w3d, &fog, mode);
}

/* Everything GL keeps that Warp3D needs, to a new Warp3D context. */
static void send_all(void)
{
    W3D_Float ref = g.alpha_ref;

    state(W3D_PERSPECTIVE, 1);
    state(W3D_GOURAUD, g.shade == GL_SMOOTH);
    state(W3D_ZBUFFER, g.depth_test);
    state(W3D_ZBUFFERUPDATE, g.depth_test && g.depth_mask);
    W3D_SetZCompareMode(g.w3d, compare(g.depth_func));
    state(W3D_BLENDING, g.blend);
    W3D_SetBlendMode(g.w3d, factor(g.blend_s), factor(g.blend_d));
    state(W3D_ALPHATEST, g.alpha_test);
    W3D_SetAlphaMode(g.w3d, compare(g.alpha_func), &ref);
    state(W3D_FOGGING, g.fog);
    send_fog();
    state(W3D_SCISSOR, 1);
    send_scissor();
    state(W3D_TEXMAPPING, 0);
    g.w3d_texmapping = 0;
    g.env_serial++;
}

/* ---- the display --------------------------------------------------------------------- */

static LONG ticks(void)
{
    struct DateStamp now;

    DateStamp(&now);
    return now.ds_Minute * 3000 + now.ds_Tick;
}

static void lock(void)
{
    if (!g.locked && g.w3d) {
        W3D_LockHardware(g.w3d);
        g.locked = 1;
        g.lock_ticks = ticks();
    }
}

static void unlock(void)
{
    if (g.locked) {
        W3D_UnLockHardware(g.w3d);
        g.locked = 0;
    }
}

/* After drawing: smart and automatic locking let go now and then. */
static void drawn(void)
{
    if (g.lock_mode != MGL_LOCK_MANUAL && g.locked && ticks() - g.lock_ticks > 2)
        unlock();
}

static struct BitMap *draw_bitmap(void)
{
    if (g.bitmap)
        return g.bitmap;
    if (g.nbuffers > 1)
        return g.buffer[g.back]->sb_BitMap;
    return g.screen->RastPort.BitMap;
}

static void close_display(void)
{
    unlock();
    if (g.window) {
        CloseWindow(g.window);
        g.window = 0;
    }
    if (g.bitmap) {
        if (g.w3d)
            W3D_WaitIdle(g.w3d);
        FreeBitMap(g.bitmap);
        g.bitmap = 0;
    }
    for (int i = 0; i < 3; ++i)
        if (g.buffer[i]) {
            FreeScreenBuffer(g.screen, g.buffer[i]);
            g.buffer[i] = 0;
        }
    if (g.screen) {
        CloseScreen(g.screen);
        g.screen = 0;
    }
    g.nbuffers = 0;
}

static int open_display(ULONG mode, int width, int height)
{
    g.width = width, g.height = height;
    if (g.window_mode) {
        struct Screen *wb = LockPubScreen(0);

        if (!wb)
            return 0;
        g.window = OpenWindowTags(0, WA_PubScreen, (ULONG)wb, WA_InnerWidth, width, WA_InnerHeight, height,
                                  WA_Title, (ULONG)"MiniGL", WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                                  WA_CloseGadget, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE, TAG_DONE);
        UnlockPubScreen(0, wb);
        if (!g.window)
            return 0;
        g.bitmap = AllocBitMap(width, height, GetBitMapAttr(g.window->RPort->BitMap, BMA_DEPTH),
                               BMF_MINPLANES | BMF_DISPLAYABLE, g.window->RPort->BitMap);
        if (!g.bitmap)
            return 0;
        g.nbuffers = 1;
        return 1;
    }
    if (mode == (ULONG)INVALID_ID || mode == MGL_SM_BESTMODE) {
        struct TagItem best[] = {{W3D_BMI_WIDTH, width}, {W3D_BMI_HEIGHT, height}, {W3D_BMI_DEPTH, g.depth},
                                 {TAG_DONE, 0}};

        mode = W3D_BestModeID(best);
        if (mode == (ULONG)INVALID_ID)
            return 0;
    }
    g.screen = OpenScreenTags(0, SA_DisplayID, mode, SA_Width, width, SA_Height, height, SA_Depth, g.depth,
                              SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Draggable, FALSE,
                              SA_Exclusive, TRUE, TAG_DONE);
    if (!g.screen)
        return 0;
    g.window = OpenWindowTags(0, WA_CustomScreen, (ULONG)g.screen, WA_Left, 0, WA_Top, 0, WA_Width, width,
                              WA_Height, height, WA_Borderless, TRUE, WA_Backdrop, TRUE, WA_Activate, TRUE,
                              WA_RMBTrap, TRUE, TAG_DONE);
    if (!g.window)
        return 0;
    g.nbuffers = 1;
    if (g.buffers > 1) {
        int n = g.buffers > 3 ? 3 : g.buffers, ok = 1;

        g.buffer[0] = AllocScreenBuffer(g.screen, 0, SB_SCREEN_BITMAP);
        for (int i = 1; i < n; ++i)
            g.buffer[i] = AllocScreenBuffer(g.screen, 0, 0);
        for (int i = 0; i < n; ++i)
            ok = ok && g.buffer[i];
        if (ok) {
            g.nbuffers = n;
            g.back = 1;
        } else {
            for (int i = 0; i < n; ++i)
                if (g.buffer[i])
                    FreeScreenBuffer(g.screen, g.buffer[i]), g.buffer[i] = 0;
        }
    }
    return 1;
}

static void *make_context(ULONG mode, int width, int height)
{
    ULONG result = 0;

    if (!Warp3DBase || g.w3d)
        return 0;
    if (!open_display(mode, width, height)) {
        close_display();
        return 0;
    }
    {
        struct TagItem tags[] = {{W3D_CC_BITMAP, (ULONG)draw_bitmap()}, {W3D_CC_YOFFSET, 0},
                                 {W3D_CC_DRIVERTYPE, W3D_DRIVER_BEST}, {TAG_DONE, 0}};

        g.w3d = W3D_CreateContext(&result, tags);
    }
    if (!g.w3d) {
        close_display();
        return 0;
    }
    W3D_AllocZBuffer(g.w3d);
    g.names = AllocVec(sizeof(*g.names) * (ULONG)g.texture_names, MEMF_PUBLIC | MEMF_CLEAR);
    g.vb_size = g.vertex_buffer > 4 ? g.vertex_buffer : 4;
    g.vb = AllocVec(sizeof(vertex) * (ULONG)g.vb_size, MEMF_PUBLIC);
    g.wb_size = g.vb_size + CLIP_MAX;
    g.wb = AllocVec(sizeof(W3D_Vertex) * (ULONG)g.wb_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!g.names || !g.vb || !g.wb) {
        mglDeleteContext();
        return 0;
    }
    g.next_name = 1;
    g.vp_x = g.vp_y = 0, g.vp_w = width, g.vp_h = height;
    g.sc_x = g.sc_y = 0, g.sc_w = width, g.sc_h = height;
    send_all();
    return g.w3d;
}

void MGLInit(void)
{
    if (!Warp3DBase)
        Warp3DBase = OpenLibrary("Warp3D.library", 3);
    for (int i = 0; i < 3; ++i) {
        identity(&g.stack[i][0]);
        g.depth_of[i] = 0;
    }
    g.mode = 0;
    g.mvp_dirty = 1, g.texture_identity = 1;
    g.color[0] = g.color[1] = g.color[2] = g.color[3] = 1.0f;
    g.depth_near = 0.0, g.depth_far = 1.0;
    g.depth_mask = GL_TRUE, g.dither = GL_TRUE;
    g.cull_face = GL_BACK, g.front_face = GL_CCW, g.shade = GL_SMOOTH;
    g.polygon_front = g.polygon_back = GL_FILL;
    g.depth_func = GL_LESS, g.alpha_func = GL_ALWAYS, g.blend_s = GL_ONE, g.blend_d = GL_ZERO;
    g.fog_mode = GL_EXP;
    g.fog_params.fog_start = 0.0f, g.fog_params.fog_end = 1.0f, g.fog_params.fog_density = 1.0f;
    g.clear_depth = 1.0;
    g.env_mode = GL_MODULATE;
    g.unpack_alignment = g.pack_alignment = 4;
}

void MGLTerm(void)
{
    mglDeleteContext();
    if (Warp3DBase)
        CloseLibrary(Warp3DBase);
    Warp3DBase = 0;
}

void *mglCreateContext(int offx, int offy, int w, int h)
{
    (void)offx, (void)offy;
    return make_context(MGL_SM_BESTMODE, w, h);
}

void *mglCreateContextFromID(GLint id, GLint *w, GLint *h)
{
    int width = 640, height = 480;

    if ((ULONG)id == MGL_SM_WINDOWMODE) {
        g.window_mode = GL_TRUE;
    } else if ((ULONG)id != MGL_SM_BESTMODE) {
        struct DimensionInfo dims;

        if (GetDisplayInfoData(0, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, (ULONG)id)) {
            width = dims.Nominal.MaxX - dims.Nominal.MinX + 1;
            height = dims.Nominal.MaxY - dims.Nominal.MinY + 1;
        }
    }
    if (w)
        *w = width;
    if (h)
        *h = height;
    return make_context((ULONG)id, width, height);
}

static void texture_free(struct texture *t)
{
    if (t->w3d) {
        W3D_FreeTexObj(g.w3d, t->w3d);
        t->w3d = 0;
    }
    if (t->image) {
        FreeVec(t->image);
        g.tex_bytes -= t->bytes;
        t->image = 0;
    }
}

void mglDeleteContext(void)
{
    if (g.w3d) {
        unlock();
        W3D_WaitIdle(g.w3d);
    }
    if (g.names) {
        for (int i = 0; i < g.texture_names; ++i)
            if (g.names[i]) {
                texture_free(g.names[i]);
                FreeVec(g.names[i]);
            }
        FreeVec(g.names);
        g.names = 0;
    }
    if (g.w3d) {
        W3D_DestroyContext(g.w3d);
        g.w3d = 0;
    }
    close_display();
    if (g.vb)
        FreeVec(g.vb), g.vb = 0;
    if (g.wb)
        FreeVec(g.wb), g.wb = 0;
}

void mglResizeContext(GLsizei width, GLsizei height)
{
    ULONG mode = MGL_SM_BESTMODE;

    if (!g.w3d || g.window_mode)
        return;
    unlock();
    W3D_WaitIdle(g.w3d);
    close_display();
    if (!open_display(mode, width, height))
        return;
    W3D_SetDrawRegion(g.w3d, draw_bitmap(), 0, 0);
    g.vp_x = g.vp_y = 0, g.vp_w = width, g.vp_h = height;
    send_scissor();
}

void mglEnableSync(GLboolean enable) { g.sync = enable; }
void mglLockMode(GLenum mode) { g.lock_mode = mode; }
void mglChooseWindowMode(GLboolean window_mode) { g.window_mode = window_mode; }
void mglChooseVertexBufferSize(GLint size) { g.vertex_buffer = size; }
void mglChooseNumberOfBuffers(GLint buffers) { g.buffers = buffers; }
void mglChoosePixelDepth(GLint depth) { g.depth = depth; }
void mglChooseTextureBufferSize(GLint size) { if (size > 0) g.texture_names = size; }
void *mglGetWindowHandle(void) { return g.window; }

void mglSwitchDisplay(void)
{
    if (!g.w3d)
        return;
    unlock();
    if (g.bitmap) {
        W3D_WaitIdle(g.w3d);
        if (g.sync)
            WaitTOF();
        BltBitMapRastPort(g.bitmap, 0, 0, g.window->RPort, g.window->BorderLeft, g.window->BorderTop, g.width,
                          g.height, 0xc0);
        return;
    }
    if (g.nbuffers < 2) {
        W3D_WaitIdle(g.w3d);
        return;
    }
    W3D_WaitIdle(g.w3d);
    if (g.sync)
        WaitTOF();
    while (!ChangeScreenBuffer(g.screen, g.buffer[g.back]))
        WaitTOF();
    g.back = (g.back + 1) % g.nbuffers;
    W3D_SetDrawRegion(g.w3d, draw_bitmap(), 0, 0);
    send_scissor();
}

GLboolean mglLockDisplay(void)
{
    if (!g.w3d)
        return GL_FALSE;
    lock();
    return GL_TRUE;
}

void mglUnlockDisplay(void)
{
    unlock();
}

GLboolean mglLockBack(MGLLockInfo *info)
{
    if (!g.w3d || !info)
        return GL_FALSE;
    lock();
    W3D_WaitIdle(g.w3d);
    info->base_address = g.w3d->drawmem;
    info->bytes_per_row = (GLuint)g.w3d->bprow;
    info->width = (GLuint)g.width;
    info->height = (GLuint)g.height;
    info->pixel_format = g.w3d->format;
    return GL_TRUE;
}

GLint mglGetSupportedScreenModes(MGLScreenModeCallback callback)
{
    W3D_ScreenMode *list, *m;
    GLint chosen = (GLint)MGL_SM_BESTMODE;

    if (!Warp3DBase || !callback)
        return chosen;
    list = W3D_GetScreenmodeList();
    for (m = list; m; m = m->Next) {
        MGLScreenMode mode;

        mode.id = (GLint)m->ModeID;
        mode.width = (GLint)m->Width;
        mode.height = (GLint)m->Height;
        mode.bit_depth = (GLint)m->Depth;
        strncpy(mode.mode_name, m->DisplayName, MGL_MAX_MODE - 1);
        mode.mode_name[MGL_MAX_MODE - 1] = 0;
        if (callback(&mode)) {
            chosen = mode.id;
            break;
        }
    }
    W3D_FreeScreenmodeList(list);
    return chosen;
}

/* ---- the main loop ---------------------------------------------------------------------- */

void mglIdleFunc(IdleFn *idle) { g.idle = idle; }
void mglKeyFunc(KeyHandlerFn key) { g.key = key; }
void mglMouseFunc(MouseHandlerFn mouse) { g.mouse = mouse; }
void mglSpecialFunc(SpecialHandlerFn special) { g.special = special; }
void mglExit(void) { g.running = 0; }

void mglMainLoop(void)
{
    struct Window *w = g.window;

    if (!w)
        return;
    ModifyIDCMP(w, IDCMP_VANILLAKEY | IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_CLOSEWINDOW);
    ReportMouse(TRUE, w);
    g.running = 1;
    while (g.running) {
        struct IntuiMessage *m;

        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG class = m->Class;
            UWORD code = m->Code;
            WORD x = m->MouseX - w->BorderLeft, y = m->MouseY - w->BorderTop;

            ReplyMsg(&m->ExecMessage);
            switch (class) {
            case IDCMP_CLOSEWINDOW:
                mglExit();
                break;
            case IDCMP_VANILLAKEY:
                if (g.key)
                    g.key((char)code);
                break;
            case IDCMP_RAWKEY:
                if (g.special && code < 0x80) {
                    MGLspecial k = MGL_UNKNOWN_KEY;

                    if (code >= 0x50 && code <= 0x59)
                        k = (MGLspecial)(MGL_F1 + (code - 0x50));
                    else if (code == 0x4c)
                        k = MGL_UP;
                    else if (code == 0x4d)
                        k = MGL_DOWN;
                    else if (code == 0x4e)
                        k = MGL_RIGHT;
                    else if (code == 0x4f)
                        k = MGL_LEFT;
                    else if (code == 0x5f)
                        k = MGL_HELP;
                    g.special(k);
                }
                break;
            case IDCMP_MOUSEBUTTONS:
                if (code == SELECTDOWN) g.buttons |= 1;
                if (code == SELECTUP) g.buttons &= ~1u;
                if (code == MENUDOWN) g.buttons |= 2;
                if (code == MENUUP) g.buttons &= ~2u;
                if (code == MIDDLEDOWN) g.buttons |= 4;
                if (code == MIDDLEUP) g.buttons &= ~4u;
                /* fall through */
            case IDCMP_MOUSEMOVE:
                if (g.mouse)
                    g.mouse(x, y, g.buttons);
                break;
            }
        }
        if (!g.running)
            break;
        if (g.idle)
            g.idle();
        else
            WaitPort(w->UserPort);
    }
    ModifyIDCMP(w, 0);
}

/* ---- textures ----------------------------------------------------------------------------- */

void mglTexMemStat(GLint *current, GLint *peak)
{
    if (current)
        *current = g.tex_bytes;
    if (peak)
        *peak = g.tex_peak;
}

static struct texture *texture(GLuint name, int make)
{
    if (!g.names || name >= (GLuint)g.texture_names)
        return 0;
    if (!g.names[name] && make) {
        struct texture *t = AllocVec(sizeof(*t), MEMF_PUBLIC | MEMF_CLEAR);

        if (!t)
            return 0;
        t->min = GL_NEAREST_MIPMAP_LINEAR, t->mag = GL_LINEAR, t->wrap_s = t->wrap_t = GL_REPEAT;
        g.names[name] = t;
    }
    return g.names[name];
}

void glGenTextures(GLsizei n, GLuint *textures)
{
    for (GLsizei i = 0; i < n; ++i) {
        GLuint tried = 0;

        while (tried < (GLuint)g.texture_names &&
               (g.next_name == 0 || g.next_name >= (GLuint)g.texture_names || (g.names && g.names[g.next_name] &&
                                                                               g.names[g.next_name]->used))) {
            g.next_name = g.next_name + 1 >= (GLuint)g.texture_names ? 1 : g.next_name + 1;
            tried++;
        }
        {
            struct texture *t = texture(g.next_name, 1);

            if (!t) {
                error(GL_OUT_OF_MEMORY);
                textures[i] = 0;
                continue;
            }
            t->used = 1;
            textures[i] = g.next_name;
        }
    }
}

void glDeleteTextures(GLsizei n, const GLuint *textures)
{
    if (g.w3d)
        W3D_WaitIdle(g.w3d);
    for (GLsizei i = 0; i < n; ++i) {
        struct texture *t = textures[i] ? texture(textures[i], 0) : 0;

        if (!t)
            continue;
        texture_free(t);
        FreeVec(t);
        g.names[textures[i]] = 0;
        if (g.bound == textures[i])
            g.bound = 0;
    }
}

void glBindTexture(GLenum target, GLuint name)
{
    struct texture *t;

    if (target != GL_TEXTURE_2D) {
        error(GL_INVALID_ENUM);
        return;
    }
    t = texture(name, 1);
    if (!t) {
        error(name >= (GLuint)g.texture_names ? GL_INVALID_VALUE : GL_OUT_OF_MEMORY);
        return;
    }
    t->used = 1;
    g.bound = name;
}

static ULONG w3d_filter(GLenum f)
{
    switch (f) {
    case GL_NEAREST: return W3D_NEAREST;
    case GL_LINEAR: return W3D_LINEAR;
    case GL_NEAREST_MIPMAP_NEAREST: return W3D_NEAREST_MIP_NEAREST;
    /* Warp3D names the filter in the level first, then between the levels */
    case GL_LINEAR_MIPMAP_NEAREST: return W3D_NEAREST_MIP_LINEAR;
    case GL_NEAREST_MIPMAP_LINEAR: return W3D_LINEAR_MIP_NEAREST;
    case GL_LINEAR_MIPMAP_LINEAR: return W3D_LINEAR_MIP_LINEAR;
    default: return W3D_LINEAR;
    }
}

static void texture_params(struct texture *t)
{
    if (!t->w3d)
        return;
    W3D_SetFilter(g.w3d, t->w3d, w3d_filter(t->min), w3d_filter(t->mag));
    W3D_SetWrapMode(g.w3d, t->w3d, t->wrap_s == GL_REPEAT ? W3D_REPEAT : W3D_CLAMP,
                    t->wrap_t == GL_REPEAT ? W3D_REPEAT : W3D_CLAMP, 0);
}

void glTexParameteri(GLenum target, GLenum pname, GLint param)
{
    struct texture *t = texture(g.bound, 1);

    if (target != GL_TEXTURE_2D || !t) {
        error(GL_INVALID_ENUM);
        return;
    }
    switch (pname) {
    case GL_TEXTURE_MIN_FILTER: t->min = (GLenum)param; break;
    case GL_TEXTURE_MAG_FILTER: t->mag = (GLenum)param; break;
    case GL_TEXTURE_WRAP_S: t->wrap_s = (GLenum)param; break;
    case GL_TEXTURE_WRAP_T: t->wrap_t = (GLenum)param; break;
    default: error(GL_INVALID_ENUM); return;
    }
    texture_params(t);
}

void glTexParameterf(GLenum target, GLenum pname, GLfloat param) { glTexParameteri(target, pname, (GLint)param); }
void glTexParameteriv(GLenum target, GLenum pname, const GLint *p) { glTexParameteri(target, pname, *p); }
void glTexParameterfv(GLenum target, GLenum pname, const GLfloat *p) { glTexParameteri(target, pname, (GLint)*p); }

void glTexEnvi(GLenum target, GLenum pname, GLint param)
{
    if (target != GL_TEXTURE_ENV || pname != GL_TEXTURE_ENV_MODE) {
        error(GL_INVALID_ENUM);
        return;
    }
    g.env_mode = (GLenum)param;
    g.env_serial++;
}

void glTexEnvf(GLenum target, GLenum pname, GLfloat param) { glTexEnvi(target, pname, (GLint)param); }
void glTexEnviv(GLenum target, GLenum pname, const GLint *params) { glTexEnvi(target, pname, *params); }

void glTexEnvfv(GLenum target, GLenum pname, const GLfloat *params)
{
    if (target == GL_TEXTURE_ENV && pname == GL_TEXTURE_ENV_COLOR) {
        g.env_color.r = params[0], g.env_color.g = params[1], g.env_color.b = params[2], g.env_color.a = params[3];
        g.env_serial++;
    } else {
        glTexEnvi(target, pname, (GLint)*params);
    }
}

void glTexGeni(GLenum coord, GLenum pname, GLint param)
{
    (void)coord, (void)pname, (void)param;   /* texture coordinate generation: not done */
}

void glColorTable(GLenum target, GLenum internalformat, GLsizei width, GLenum format, GLenum type, const GLvoid *data)
{
    const GLubyte *p = data;
    int n = format == GL_RGBA ? 4 : 3;

    (void)target, (void)internalformat;
    if (type != GL_UNSIGNED_BYTE || !p) {
        error(GL_INVALID_ENUM);
        return;
    }
    for (GLsizei i = 0; i < width && i < 256; ++i, p += n)
        g.palette[i] = (n == 4 ? (ULONG)p[3] << 24 : 0xff000000u) | (ULONG)p[0] << 16 | (ULONG)p[1] << 8 | p[2];
}

void glPixelStorei(GLenum pname, GLint param)
{
    switch (pname) {
    case GL_UNPACK_ALIGNMENT: g.unpack_alignment = param; break;
    case GL_UNPACK_ROW_LENGTH: g.unpack_row_length = param; break;
    case GL_PACK_ALIGNMENT: g.pack_alignment = param; break;
    default: break;
    }
}

void glPixelStoref(GLenum pname, GLfloat param) { glPixelStorei(pname, (GLint)param); }

/* Bytes of one source pixel; 0 for what is not taken. */
static int source_bytes(GLenum format, GLenum type)
{
    if (type == GL_UNSIGNED_SHORT_5_6_5 || type == GL_UNSIGNED_SHORT_4_4_4_4 || type == GL_UNSIGNED_SHORT_5_5_5_1)
        return 2;
    if (type != GL_UNSIGNED_BYTE)
        return 0;
    switch (format) {
    case GL_RGBA: return 4;
    case GL_RGB: return 3;
    case GL_LUMINANCE_ALPHA: return 2;
    case GL_LUMINANCE: case GL_ALPHA: case GL_INTENSITY: case GL_COLOR_INDEX: return 1;
    default: return 0;
    }
}

static void fetch(const GLubyte *p, GLenum format, GLenum type, GLubyte c[4])
{
    if (type == GL_UNSIGNED_SHORT_5_6_5) {
        UWORD v = (UWORD)(p[0] << 8 | p[1]);

        c[0] = (GLubyte)((v >> 11) * 255 / 31), c[1] = (GLubyte)(((v >> 5) & 63) * 255 / 63);
        c[2] = (GLubyte)((v & 31) * 255 / 31), c[3] = 255;
        return;
    }
    if (type == GL_UNSIGNED_SHORT_4_4_4_4) {
        UWORD v = (UWORD)(p[0] << 8 | p[1]);

        c[0] = (GLubyte)((v >> 12) * 17), c[1] = (GLubyte)(((v >> 8) & 15) * 17);
        c[2] = (GLubyte)(((v >> 4) & 15) * 17), c[3] = (GLubyte)((v & 15) * 17);
        return;
    }
    if (type == GL_UNSIGNED_SHORT_5_5_5_1) {
        UWORD v = (UWORD)(p[0] << 8 | p[1]);

        c[0] = (GLubyte)((v >> 11) * 255 / 31), c[1] = (GLubyte)(((v >> 6) & 31) * 255 / 31);
        c[2] = (GLubyte)(((v >> 1) & 31) * 255 / 31), c[3] = (v & 1) ? 255 : 0;
        return;
    }
    switch (format) {
    case GL_RGBA: c[0] = p[0], c[1] = p[1], c[2] = p[2], c[3] = p[3]; break;
    case GL_RGB: c[0] = p[0], c[1] = p[1], c[2] = p[2], c[3] = 255; break;
    case GL_LUMINANCE_ALPHA: c[0] = c[1] = c[2] = p[0], c[3] = p[1]; break;
    case GL_LUMINANCE: c[0] = c[1] = c[2] = p[0], c[3] = 255; break;
    case GL_INTENSITY: c[0] = c[1] = c[2] = c[3] = p[0]; break;
    case GL_ALPHA: c[0] = c[1] = c[2] = 255, c[3] = p[0]; break;
    case GL_COLOR_INDEX: {
        ULONG v = g.palette[p[0]];

        c[0] = (GLubyte)(v >> 16), c[1] = (GLubyte)(v >> 8), c[2] = (GLubyte)v, c[3] = (GLubyte)(v >> 24);
        break;
    }
    default: c[0] = c[1] = c[2] = c[3] = 255; break;
    }
}

/* The Warp3D format for a GL internal format, and its bytes per texel. */
static ULONG texture_format(GLint internal, int *bytes)
{
    switch (internal) {
    case 3: case GL_RGB: case 0x8050 /* RGB5 */: case 0x8051 /* RGB8 */:
        *bytes = 3;
        return W3D_R8G8B8;
    case 1: case GL_LUMINANCE: case 0x8040 /* LUMINANCE8 */:
        *bytes = 1;
        return W3D_L8;
    case 2: case GL_LUMINANCE_ALPHA: case 0x8045 /* LUMINANCE8_ALPHA8 */:
        *bytes = 2;
        return W3D_L8A8;
    case GL_ALPHA: case 0x803C /* ALPHA8 */:
        *bytes = 1;
        return W3D_A8;
    case GL_INTENSITY: case 0x804B /* INTENSITY8 */:
        *bytes = 1;
        return W3D_I8;
    default:
        *bytes = 4;
        return W3D_A8R8G8B8;
    }
}

static void store(UBYTE *d, ULONG format, const GLubyte c[4])
{
    switch (format) {
    case W3D_R8G8B8: d[0] = c[0], d[1] = c[1], d[2] = c[2]; break;
    case W3D_L8: d[0] = c[0]; break;
    case W3D_L8A8: d[0] = c[0], d[1] = c[3]; break;
    case W3D_A8: d[0] = c[3]; break;
    case W3D_I8: d[0] = c[0]; break;
    default: d[0] = c[3], d[1] = c[0], d[2] = c[1], d[3] = c[2]; break;
    }
}

/* Converts a rectangle of the program's pixels into the texture's image. */
static void convert(struct texture *t, int x, int y, int w, int h, GLenum format, GLenum type, const GLubyte *pixels)
{
    int in = source_bytes(format, type), row_pixels = g.unpack_row_length > 0 ? g.unpack_row_length : w;
    int align = g.unpack_alignment > 0 ? g.unpack_alignment : 1;
    int stride = (row_pixels * in + align - 1) / align * align;

    for (int j = 0; j < h; ++j) {
        const GLubyte *s = pixels + j * stride;
        UBYTE *d = t->image + ((y + j) * t->width + x) * t->texel;

        for (int i = 0; i < w; ++i, s += in, d += t->texel) {
            GLubyte c[4];

            fetch(s, format, type, c);
            store(d, t->format, c);
        }
    }
}

void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei w, GLsizei h, GLint border,
                  GLenum format, GLenum type, const GLvoid *pixels)
{
    struct texture *t = texture(g.bound, 1);
    int texel;
    ULONG w3dformat = texture_format(internalformat, &texel), result = 0;

    (void)border;
    if (target != GL_TEXTURE_2D || !t || !g.w3d) {
        error(GL_INVALID_ENUM);
        return;
    }
    if (level > 0)
        return;     /* Warp3D makes the smaller levels itself */
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048 || !source_bytes(format, type)) {
        error(GL_INVALID_VALUE);
        return;
    }
    /* the card may still have to read the old picture */
    W3D_WaitIdle(g.w3d);
    if (!t->image || t->width != w || t->height != h || t->format != w3dformat) {
        texture_free(t);
        t->width = w, t->height = h, t->texel = texel, t->format = w3dformat;
        t->bytes = w * h * texel;
        t->image = AllocVec((ULONG)t->bytes, MEMF_PUBLIC | MEMF_CLEAR);
        if (!t->image) {
            error(GL_OUT_OF_MEMORY);
            return;
        }
        g.tex_bytes += t->bytes;
        if (g.tex_bytes > g.tex_peak)
            g.tex_peak = g.tex_bytes;
    }
    if (pixels)
        convert(t, 0, 0, w, h, format, type, pixels);
    if (t->w3d) {
        W3D_UpdateTexImage(g.w3d, t->w3d, t->image, 0, 0);
        return;
    }
    {
        struct TagItem tags[] = {{W3D_ATO_IMAGE, (ULONG)t->image}, {W3D_ATO_FORMAT, w3dformat},
                                 {W3D_ATO_WIDTH, (ULONG)w}, {W3D_ATO_HEIGHT, (ULONG)h}, {TAG_DONE, 0}};

        t->w3d = W3D_AllocTexObj(g.w3d, &result, tags);
    }
    if (!t->w3d) {
        error(GL_OUT_OF_MEMORY);
        return;
    }
    t->env_serial = 0;
    texture_params(t);
}

void glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                     const GLvoid *pixels)
{
    struct texture *t = texture(g.bound, 0);
    W3D_Scissor s;

    if (target != GL_TEXTURE_2D || !t || !t->w3d) {
        error(GL_INVALID_OPERATION);
        return;
    }
    if (level > 0)
        return;
    if (x < 0 || y < 0 || x + w > t->width || y + h > t->height || !source_bytes(format, type)) {
        error(GL_INVALID_VALUE);
        return;
    }
    W3D_WaitIdle(g.w3d);
    convert(t, x, y, w, h, format, type, pixels);
    s.left = x, s.top = y, s.width = w, s.height = h;
    W3D_UpdateTexSubImage(g.w3d, t->w3d, t->image + (y * t->width + x) * t->texel, 0, 0, &s,
                          (ULONG)(t->width * t->texel));
}

/* The texture to draw with now, its environment given to Warp3D. */
static struct texture *current_texture(void)
{
    struct texture *t = g.texture_2d && g.names ? g.names[g.bound] : 0;

    if (t && !t->w3d)
        t = 0;
    if (!!t != g.w3d_texmapping) {
        state(W3D_TEXMAPPING, !!t);
        g.w3d_texmapping = !!t;
    }
    if (t && t->env_serial != g.env_serial) {
        ULONG env = g.env_mode == GL_REPLACE ? W3D_REPLACE : g.env_mode == GL_DECAL ? W3D_DECAL :
                    g.env_mode == GL_BLEND ? (W3D_BLEND | AMITHLON_TEXENV) : W3D_MODULATE;

        W3D_SetTexEnv(g.w3d, t->w3d, env, &g.env_color);
        t->env_serial = g.env_serial;
    }
    return t;
}

/* ---- geometry -------------------------------------------------------------------------- */

static void update_mvp(void)
{
    if (g.mvp_dirty) {
        multiply(&g.mvp, &g.stack[1][g.depth_of[1]], &g.stack[0][g.depth_of[0]]);
        g.mvp_dirty = 0;
    }
}

void glBegin(GLenum mode)
{
    if (g.inside || mode > GL_POLYGON) {
        error(g.inside ? GL_INVALID_OPERATION : GL_INVALID_ENUM);
        return;
    }
    update_mvp();
    g.primitive = mode;
    g.vb_count = 0;
    g.inside = 1;
}

static int grow(void)
{
    int size = g.vb_size * 2;
    vertex *vb = AllocVec(sizeof(vertex) * (ULONG)size, MEMF_PUBLIC);
    W3D_Vertex *wb = AllocVec(sizeof(W3D_Vertex) * (ULONG)(size + CLIP_MAX), MEMF_PUBLIC | MEMF_CLEAR);

    if (!vb || !wb) {
        if (vb)
            FreeVec(vb);
        if (wb)
            FreeVec(wb);
        return 0;
    }
    memcpy(vb, g.vb, sizeof(vertex) * (ULONG)g.vb_count);
    FreeVec(g.vb);
    FreeVec(g.wb);
    g.vb = vb, g.wb = wb, g.vb_size = size, g.wb_size = size + CLIP_MAX;
    return 1;
}

void glVertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    const GLfloat *m = g.mvp.m;
    vertex *v;

    if (!g.inside || !g.vb)
        return;
    if (g.vb_count == g.vb_size && !grow()) {
        error(GL_OUT_OF_MEMORY);
        return;
    }
    v = &g.vb[g.vb_count++];
    v->x = m[0] * x + m[4] * y + m[8] * z + m[12] * w;
    v->y = m[1] * x + m[5] * y + m[9] * z + m[13] * w;
    v->z = m[2] * x + m[6] * y + m[10] * z + m[14] * w;
    v->w = m[3] * x + m[7] * y + m[11] * z + m[15] * w;
    v->r = g.color[0], v->g = g.color[1], v->b = g.color[2], v->a = g.color[3];
    if (g.texture_identity) {
        v->s = g.tex[0], v->t = g.tex[1];
    } else {
        const GLfloat *t = g.stack[2][g.depth_of[2]].m;
        GLfloat q = t[3] * g.tex[0] + t[7] * g.tex[1] + t[15];

        v->s = t[0] * g.tex[0] + t[4] * g.tex[1] + t[12];
        v->t = t[1] * g.tex[0] + t[5] * g.tex[1] + t[13];
        if (q != 0.0f && q != 1.0f)
            v->s /= q, v->t /= q;
    }
}

void glVertex2f(GLfloat x, GLfloat y) { glVertex4f(x, y, 0.0f, 1.0f); }
void glVertex2i(GLint x, GLint y) { glVertex4f((GLfloat)x, (GLfloat)y, 0.0f, 1.0f); }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) { glVertex4f(x, y, z, 1.0f); }
void glVertex3fv(const GLfloat *v) { glVertex4f(v[0], v[1], v[2], 1.0f); }

void glColor4f(GLfloat r, GLfloat g_, GLfloat b, GLfloat a)
{
    g.color[0] = r, g.color[1] = g_, g.color[2] = b, g.color[3] = a;
}

void glColor3f(GLfloat r, GLfloat g_, GLfloat b) { glColor4f(r, g_, b, 1.0f); }
void glColor3fv(const GLfloat *v) { glColor4f(v[0], v[1], v[2], 1.0f); }
void glColor4fv(const GLfloat *v) { glColor4f(v[0], v[1], v[2], v[3]); }
void glColor4ub(GLubyte r, GLubyte g_, GLubyte b, GLubyte a)
{
    glColor4f(r / 255.0f, g_ / 255.0f, b / 255.0f, a / 255.0f);
}
void glColor3ub(GLubyte r, GLubyte g_, GLubyte b) { glColor4ub(r, g_, b, 255); }
void glColor3ubv(const GLubyte *v) { glColor4ub(v[0], v[1], v[2], 255); }
void glColor4ubv(const GLubyte *v) { glColor4ub(v[0], v[1], v[2], v[3]); }
void glTexCoord2f(GLfloat s, GLfloat t) { g.tex[0] = s, g.tex[1] = t; }
void glTexCoord2fv(const GLfloat *v) { g.tex[0] = v[0], g.tex[1] = v[1]; }
void glNormal3f(GLfloat x, GLfloat y, GLfloat z) { (void)x, (void)y, (void)z; /* no lighting */ }

/* Distance to plane p of the view volume (inside when >= 0). */
static GLfloat distance(const vertex *v, int p)
{
    switch (p) {
    case 0: return v->w + v->x;
    case 1: return v->w - v->x;
    case 2: return v->w + v->y;
    case 3: return v->w - v->y;
    case 4: return v->w + v->z;
    default: return v->w - v->z;
    }
}

static unsigned outcode(const vertex *v)
{
    unsigned code = 0;

    for (int p = 0; p < 6; ++p)
        if (distance(v, p) < 0.0f)
            code |= 1u << p;
    return code;
}

static void between(vertex *r, const vertex *a, const vertex *b, GLfloat t)
{
    r->x = a->x + (b->x - a->x) * t, r->y = a->y + (b->y - a->y) * t;
    r->z = a->z + (b->z - a->z) * t, r->w = a->w + (b->w - a->w) * t;
    r->r = a->r + (b->r - a->r) * t, r->g = a->g + (b->g - a->g) * t;
    r->b = a->b + (b->b - a->b) * t, r->a = a->a + (b->a - a->a) * t;
    r->s = a->s + (b->s - a->s) * t, r->t = a->t + (b->t - a->t) * t;
}

static GLfloat clamp(GLfloat v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static void project(const vertex *in, W3D_Vertex *out, const struct texture *t)
{
    GLfloat iw = 1.0f / in->w;
    GLdouble z = (in->z * iw + 1.0) * 0.5 * (g.depth_far - g.depth_near) + g.depth_near;

    out->x = g.vp_x + (in->x * iw + 1.0f) * 0.5f * g.vp_w;
    out->y = g.height - (g.vp_y + (in->y * iw + 1.0f) * 0.5f * g.vp_h);
    out->z = z < 0.0 ? 0.0 : z > 1.0 ? 1.0 : z;
    out->w = iw;
    out->u = t ? in->s * t->width : 0.0f;
    out->v = t ? in->t * t->height : 0.0f;
    out->color.r = clamp(in->r), out->color.g = clamp(in->g);
    out->color.b = clamp(in->b), out->color.a = clamp(in->a);
}

static void edge_lines(W3D_Vertex *w, int n, const struct texture *t, int loop)
{
    W3D_Line line;

    memset(&line, 0, sizeof(line));
    line.tex = (W3D_Texture *)(t ? t->w3d : 0);
    line.linewidth = 1.0f;
    for (int i = 0; i + 1 < n + (loop ? 1 : 0); ++i) {
        line.v1 = w[i];
        line.v2 = w[(i + 1) % n];
        W3D_DrawLine(g.w3d, &line);
    }
}

/* A convex polygon of n vertices (pointers into the buffer): clip, cull, draw. */
static void polygon(vertex **in, int n, int provoking, const struct texture *t)
{
    vertex buffer[2][CLIP_MAX], *list = 0;
    vertex *source[CLIP_MAX];
    unsigned all = 0, any = 0;
    int count = n;
    W3D_Vertex *w = g.wb;
    GLfloat area = 0.0f;
    GLenum mode;

    if (n < 3)
        return;
    all = 0x3f;
    for (int i = 0; i < n; ++i) {
        unsigned c = outcode(in[i]);

        all &= c, any |= c;
    }
    if (all)
        return;     /* all outside one plane */
    for (int i = 0; i < n; ++i)
        source[i] = in[i];
    if (any) {
        int which = 0;

        if (n > CLIP_MAX - 8) {
            /* too many to clip at once: as a fan of triangles */
            for (int i = 1; i + 1 < n; ++i) {
                vertex *tri[3] = {in[0], in[i], in[i + 1]};

                polygon(tri, 3, provoking == 0 ? 0 : 2, t);
            }
            return;
        }
        for (int i = 0; i < n; ++i)
            buffer[0][i] = *in[i];
        list = buffer[0];
        for (int p = 0; p < 6; ++p) {
            vertex *out = buffer[which ^ 1];
            int m = 0;

            if (!(any & (1u << p)))
                continue;
            for (int i = 0; i < count; ++i) {
                const vertex *a = &list[i], *b = &list[(i + 1) % count];
                GLfloat da = distance(a, p), db = distance(b, p);

                if (da >= 0.0f)
                    out[m++] = *a;
                if ((da >= 0.0f) != (db >= 0.0f) && m < CLIP_MAX)
                    between(&out[m++], a, b, da / (da - db));
            }
            which ^= 1;
            list = out;
            count = m;
            if (count < 3)
                return;
        }
        for (int i = 0; i < count; ++i)
            source[i] = &list[i];
    }
    for (int i = 0; i < count; ++i)
        project(source[i], &w[i], t);
    if (g.shade == GL_FLAT) {
        const vertex *p = in[provoking];

        for (int i = 0; i < count; ++i)
            w[i].color.r = clamp(p->r), w[i].color.g = clamp(p->g), w[i].color.b = clamp(p->b),
            w[i].color.a = clamp(p->a);
    }
    for (int i = 0; i < count; ++i) {
        const W3D_Vertex *a = &w[i], *b = &w[(i + 1) % count];

        area += a->x * b->y - b->x * a->y;
    }
    /* Warp3D's y goes down: a positive area here is clockwise in GL */
    {
        int front = g.front_face == GL_CCW ? area < 0.0f : area > 0.0f;

        if (g.cull && (g.cull_face == GL_FRONT_AND_BACK || (g.cull_face == GL_FRONT) == front))
            return;
        mode = front ? g.polygon_front : g.polygon_back;
    }
    if (mode == GL_LINE) {
        edge_lines(w, count, t, 1);
    } else if (mode == GL_POINT) {
        W3D_Point point;

        memset(&point, 0, sizeof(point));
        point.tex = (W3D_Texture *)(t ? t->w3d : 0);
        point.pointsize = 1.0f;
        for (int i = 0; i < count; ++i) {
            point.v1 = w[i];
            W3D_DrawPoint(g.w3d, &point);
        }
    } else if (count == 3) {
        W3D_Triangle tri;

        tri.v1 = w[0], tri.v2 = w[1], tri.v3 = w[2];
        tri.tex = (W3D_Texture *)(t ? t->w3d : 0);
        tri.st_pattern = 0;
        W3D_DrawTriangle(g.w3d, &tri);
    } else {
        W3D_Triangles fan;

        fan.vertexcount = count;
        fan.v = w;
        fan.tex = (W3D_Texture *)(t ? t->w3d : 0);
        fan.st_pattern = 0;
        W3D_DrawTriFan(g.w3d, &fan);
    }
}

static void line(const vertex *a, const vertex *b, const struct texture *t)
{
    GLfloat t0 = 0.0f, t1 = 1.0f;
    vertex p, q;
    W3D_Vertex w[2];

    for (int plane = 0; plane < 6; ++plane) {
        GLfloat da = distance(a, plane), db = distance(b, plane);

        if (da < 0.0f && db < 0.0f)
            return;
        if (da < 0.0f) {
            GLfloat s = da / (da - db);

            if (s > t0)
                t0 = s;
        } else if (db < 0.0f) {
            GLfloat s = da / (da - db);

            if (s < t1)
                t1 = s;
        }
    }
    if (t0 > t1)
        return;
    between(&p, a, b, t0);
    between(&q, a, b, t1);
    project(&p, &w[0], t);
    project(&q, &w[1], t);
    if (g.shade == GL_FLAT)
        w[0].color = w[1].color;
    edge_lines(w, 2, t, 0);
}

static void point(const vertex *v, const struct texture *t)
{
    W3D_Point p;

    if (outcode(v))
        return;
    memset(&p, 0, sizeof(p));
    project(v, &p.v1, t);
    p.tex = (W3D_Texture *)(t ? t->w3d : 0);
    p.pointsize = 1.0f;
    W3D_DrawPoint(g.w3d, &p);
}

/* Strips and fans that need no clipping or culling go to Warp3D whole. */
static int whole(int n, const struct texture *t)
{
    W3D_Triangles list;

    if (g.cull || g.polygon_front != GL_FILL || g.polygon_back != GL_FILL || g.shade == GL_FLAT || n < 3)
        return 0;
    for (int i = 0; i < n; ++i)
        if (outcode(&g.vb[i]))
            return 0;
    for (int i = 0; i < n; ++i)
        project(&g.vb[i], &g.wb[i], t);
    list.vertexcount = n;
    list.v = g.wb;
    list.tex = (W3D_Texture *)(t ? t->w3d : 0);
    list.st_pattern = 0;
    if (g.primitive == GL_TRIANGLE_STRIP)
        W3D_DrawTriStrip(g.w3d, &list);
    else
        W3D_DrawTriFan(g.w3d, &list);
    return 1;
}

void glEnd(void)
{
    vertex *v = g.vb;
    int n = g.vb_count;
    struct texture *t;

    if (!g.inside) {
        error(GL_INVALID_OPERATION);
        return;
    }
    g.inside = 0;
    if (!g.w3d || !n)
        return;
    lock();
    t = current_texture();
    switch (g.primitive) {
    case GL_POINTS:
        for (int i = 0; i < n; ++i)
            point(&v[i], t);
        break;
    case GL_LINES:
        for (int i = 0; i + 1 < n; i += 2)
            line(&v[i], &v[i + 1], t);
        break;
    case GL_LINE_STRIP:
    case GL_LINE_LOOP:
        for (int i = 0; i + 1 < n; ++i)
            line(&v[i], &v[i + 1], t);
        if (g.primitive == GL_LINE_LOOP && n > 2)
            line(&v[n - 1], &v[0], t);
        break;
    case GL_TRIANGLES:
        for (int i = 0; i + 2 < n; i += 3) {
            vertex *tri[3] = {&v[i], &v[i + 1], &v[i + 2]};

            polygon(tri, 3, 2, t);
        }
        break;
    case GL_TRIANGLE_STRIP:
        if (whole(n, t))
            break;
        for (int i = 2; i < n; ++i) {
            vertex *tri[3] = {&v[i - 2], &v[i - 1], &v[i]};

            if (i & 1)
                tri[0] = &v[i - 1], tri[1] = &v[i - 2];
            polygon(tri, 3, 2, t);
        }
        break;
    case GL_TRIANGLE_FAN:
        if (whole(n, t))
            break;
        for (int i = 2; i < n; ++i) {
            vertex *tri[3] = {&v[0], &v[i - 1], &v[i]};

            polygon(tri, 3, 2, t);
        }
        break;
    case GL_QUADS:
        for (int i = 0; i + 3 < n; i += 4) {
            vertex *quad[4] = {&v[i], &v[i + 1], &v[i + 2], &v[i + 3]};

            polygon(quad, 4, 3, t);
        }
        break;
    case GL_QUAD_STRIP:
        for (int i = 3; i < n; i += 2) {
            vertex *quad[4] = {&v[i - 3], &v[i - 2], &v[i], &v[i - 1]};

            polygon(quad, 4, 2, t);
        }
        break;
    case GL_POLYGON: {
        vertex *list[CLIP_MAX];

        if (n <= CLIP_MAX - 8) {
            for (int i = 0; i < n; ++i)
                list[i] = &v[i];
            polygon(list, n, 0, t);
        } else {
            for (int i = 1; i + 1 < n; ++i) {
                vertex *tri[3] = {&v[0], &v[i], &v[i + 1]};

                polygon(tri, 3, 0, t);
            }
        }
        break;
    }
    }
    drawn();
}

/* ---- the rest of the state ------------------------------------------------------------------ */

static GLboolean *flag(GLenum cap)
{
    switch (cap) {
    case GL_CULL_FACE: return &g.cull;
    case GL_DEPTH_TEST: return &g.depth_test;
    case GL_TEXTURE_2D: return &g.texture_2d;
    case GL_BLEND: return &g.blend;
    case GL_ALPHA_TEST: return &g.alpha_test;
    case GL_FOG: return &g.fog;
    case GL_SCISSOR_TEST: return &g.scissor_test;
    case GL_DITHER: return &g.dither;
    default: return 0;
    }
}

static void set(GLenum cap, GLboolean on)
{
    GLboolean *f = flag(cap);

    if (!f) {
        if (cap != GL_LIGHTING && cap != GL_TEXTURE_GEN_S && cap != GL_TEXTURE_GEN_T)
            error(GL_INVALID_ENUM);
        return;
    }
    if (*f == on)
        return;
    *f = on;
    switch (cap) {
    case GL_DEPTH_TEST:
        state(W3D_ZBUFFER, on);
        state(W3D_ZBUFFERUPDATE, on && g.depth_mask);
        break;
    case GL_BLEND: state(W3D_BLENDING, on); break;
    case GL_ALPHA_TEST: state(W3D_ALPHATEST, on); break;
    case GL_FOG: state(W3D_FOGGING, on); break;
    case GL_SCISSOR_TEST: send_scissor(); break;
    default: break;
    }
}

void glEnable(GLenum cap) { set(cap, GL_TRUE); }
void glDisable(GLenum cap) { set(cap, GL_FALSE); }

GLboolean glIsEnabled(GLenum cap)
{
    GLboolean *f = flag(cap);

    return f ? *f : GL_FALSE;
}

void glAlphaFunc(GLenum func, GLclampf ref)
{
    W3D_Float r = ref;

    g.alpha_func = func, g.alpha_ref = ref;
    if (g.w3d)
        W3D_SetAlphaMode(g.w3d, compare(func), &r);
}

void glBlendFunc(GLenum s, GLenum d)
{
    g.blend_s = s, g.blend_d = d;
    if (g.w3d)
        W3D_SetBlendMode(g.w3d, factor(s), factor(d));
}

void glDepthFunc(GLenum func)
{
    g.depth_func = func;
    if (g.w3d)
        W3D_SetZCompareMode(g.w3d, compare(func));
}

void glDepthMask(GLboolean mask)
{
    g.depth_mask = mask;
    state(W3D_ZBUFFERUPDATE, g.depth_test && mask);
}

void glDepthRange(GLclampd n, GLclampd f)
{
    g.depth_near = n < 0 ? 0 : n > 1 ? 1 : n;
    g.depth_far = f < 0 ? 0 : f > 1 ? 1 : f;
}

void glCullFace(GLenum mode) { g.cull_face = mode; }
void glFrontFace(GLenum mode) { g.front_face = mode; }
void glDrawBuffer(GLenum mode) { (void)mode; }
void glHint(GLenum target, GLenum mode) { (void)target, (void)mode; }

void glShadeModel(GLenum mode)
{
    g.shade = mode;
    state(W3D_GOURAUD, mode == GL_SMOOTH);
}

void glPolygonMode(GLenum face, GLenum mode)
{
    if (face == GL_FRONT || face == GL_FRONT_AND_BACK)
        g.polygon_front = mode;
    if (face == GL_BACK || face == GL_FRONT_AND_BACK)
        g.polygon_back = mode;
}

void glFogf(GLenum pname, GLfloat param)
{
    switch (pname) {
    case GL_FOG_MODE: g.fog_mode = (GLenum)param; break;
    case GL_FOG_DENSITY: g.fog_params.fog_density = param; break;
    case GL_FOG_START: g.fog_params.fog_start = param; break;
    case GL_FOG_END: g.fog_params.fog_end = param; break;
    default: error(GL_INVALID_ENUM); return;
    }
    send_fog();
}

void glFogi(GLenum pname, GLint param) { glFogf(pname, (GLfloat)param); }

void glFogfv(GLenum pname, const GLfloat *params)
{
    if (pname == GL_FOG_COLOR) {
        g.fog_params.fog_color.r = params[0], g.fog_params.fog_color.g = params[1];
        g.fog_params.fog_color.b = params[2];
        send_fog();
    } else {
        glFogf(pname, *params);
    }
}

void glViewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    g.vp_x = x, g.vp_y = y, g.vp_w = w, g.vp_h = h;
}

void glScissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    g.sc_x = x, g.sc_y = y, g.sc_w = w, g.sc_h = h;
    if (g.scissor_test)
        send_scissor();
}

void glClearColor(GLclampf r, GLclampf g_, GLclampf b, GLclampf a)
{
    g.clear_color[0] = clamp(r), g.clear_color[1] = clamp(g_), g.clear_color[2] = clamp(b);
    g.clear_color[3] = clamp(a);
}

void glClearDepth(GLclampd depth)
{
    g.clear_depth = depth < 0 ? 0 : depth > 1 ? 1 : depth;
}

void glClear(GLbitfield mask)
{
    if (!g.w3d)
        return;
    lock();
    if (mask & GL_COLOR_BUFFER_BIT) {
        ULONG argb = (ULONG)(g.clear_color[3] * 255.0f + 0.5f) << 24 |
                     (ULONG)(g.clear_color[0] * 255.0f + 0.5f) << 16 |
                     (ULONG)(g.clear_color[1] * 255.0f + 0.5f) << 8 | (ULONG)(g.clear_color[2] * 255.0f + 0.5f);

        W3D_ClearDrawRegion(g.w3d, argb);
    }
    if (mask & GL_DEPTH_BUFFER_BIT) {
        W3D_Double z = g.clear_depth;

        W3D_ClearZBuffer(g.w3d, &z);
    }
    drawn();
}

void glFlush(void)
{
    if (g.w3d)
        W3D_Flush(g.w3d);
}

void glFinish(void)
{
    if (g.w3d)
        W3D_WaitIdle(g.w3d);
}

GLenum glGetError(void)
{
    GLenum e = g.error;

    g.error = GL_NO_ERROR;
    return e;
}

const GLubyte *glGetString(GLenum name)
{
    switch (name) {
    case GL_VENDOR: return (const GLubyte *)"Amithlon";
    case GL_RENDERER: return (const GLubyte *)"MiniGL on Warp3D (OpenGL ES through Mesa)";
    case GL_VERSION: return (const GLubyte *)"1.1 MiniGL";
    case GL_EXTENSIONS: return (const GLubyte *)"GL_EXT_paletted_texture";
    default: error(GL_INVALID_ENUM); return 0;
    }
}

void glGetFloatv(GLenum pname, GLfloat *params)
{
    switch (pname) {
    case GL_MODELVIEW_MATRIX: memcpy(params, g.stack[0][g.depth_of[0]].m, 16 * sizeof(GLfloat)); break;
    case GL_PROJECTION_MATRIX: memcpy(params, g.stack[1][g.depth_of[1]].m, 16 * sizeof(GLfloat)); break;
    case GL_DEPTH_RANGE: params[0] = (GLfloat)g.depth_near, params[1] = (GLfloat)g.depth_far; break;
    default: {
        GLint i[4] = {0, 0, 0, 0};

        glGetIntegerv(pname, i);
        params[0] = (GLfloat)i[0];
        if (pname == GL_VIEWPORT)
            params[1] = (GLfloat)i[1], params[2] = (GLfloat)i[2], params[3] = (GLfloat)i[3];
    }
    }
}

void glGetIntegerv(GLenum pname, GLint *params)
{
    switch (pname) {
    case GL_VIEWPORT: params[0] = g.vp_x, params[1] = g.vp_y, params[2] = g.vp_w, params[3] = g.vp_h; break;
    case GL_MAX_TEXTURE_SIZE: params[0] = 2048; break;
    case GL_MATRIX_MODE: params[0] = (GLint)(GL_MODELVIEW + g.mode); break;
    default: error(GL_INVALID_ENUM); break;
    }
}

/* ---- reading pixels ---------------------------------------------------------------------------- */

/* A pixel of a bitmap in format W3D_FMT_* as 0xRRGGBB. */
static ULONG read_pixel(const UBYTE *row, int x, ULONG format)
{
    const UBYTE *p;
    ULONG v;

    if (format & (W3D_FMT_R5G6B5PC | W3D_FMT_B5G6R5PC | W3D_FMT_R5G5B5PC | W3D_FMT_B5G5R5PC |
                  W3D_FMT_R5G6B5 | W3D_FMT_B5G6R5 | W3D_FMT_R5G5B5 | W3D_FMT_B5G5R5)) {
        int pc = !!(format & (W3D_FMT_R5G6B5PC | W3D_FMT_B5G6R5PC | W3D_FMT_R5G5B5PC | W3D_FMT_B5G5R5PC));
        int six = !!(format & (W3D_FMT_R5G6B5PC | W3D_FMT_B5G6R5PC | W3D_FMT_R5G6B5 | W3D_FMT_B5G6R5));
        int bgr = !!(format & (W3D_FMT_B5G6R5PC | W3D_FMT_B5G5R5PC | W3D_FMT_B5G6R5 | W3D_FMT_B5G5R5));
        ULONG a, gr, b;

        p = row + 2 * x;
        v = pc ? (ULONG)(p[0] | p[1] << 8) : (ULONG)(p[0] << 8 | p[1]);
        if (six)
            a = v >> 11 & 31, gr = (v >> 5 & 63) << 2, b = v & 31;
        else
            a = v >> 10 & 31, gr = (v >> 5 & 31) << 3, b = v & 31;
        a <<= 3, b <<= 3;
        return bgr ? b << 16 | gr << 8 | a : a << 16 | gr << 8 | b;
    }
    if (format & (W3D_FMT_R8G8B8 | W3D_FMT_B8G8R8)) {
        p = row + 3 * x;
        return format & W3D_FMT_R8G8B8 ? (ULONG)p[0] << 16 | p[1] << 8 | p[2] : (ULONG)p[2] << 16 | p[1] << 8 | p[0];
    }
    p = row + 4 * x;
    if (format & W3D_FMT_A8R8G8B8)
        return (ULONG)p[1] << 16 | p[2] << 8 | p[3];
    if (format & W3D_FMT_A8B8G8R8)
        return (ULONG)p[3] << 16 | p[2] << 8 | p[1];
    if (format & W3D_FMT_R8G8B8A8)
        return (ULONG)p[0] << 16 | p[1] << 8 | p[2];
    return (ULONG)p[2] << 16 | p[1] << 8 | p[0];  /* B8G8R8A8 */
}

void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid *pixels)
{
    int n = format == GL_RGBA ? 4 : format == GL_RGB ? 3 : 0;
    int align = g.pack_alignment > 0 ? g.pack_alignment : 1, stride = (w * n + align - 1) / align * align;
    UBYTE *out = pixels;

    if (!g.w3d || !n || type != GL_UNSIGNED_BYTE) {
        error(GL_INVALID_ENUM);
        return;
    }
    lock();
    W3D_WaitIdle(g.w3d);
    for (int j = 0; j < h; ++j) {
        int row = g.height - 1 - (y + j);
        UBYTE *d = out + j * stride;

        for (int i = 0; i < w; ++i, d += n) {
            ULONG c = 0;

            if (row >= 0 && row < g.height && x + i >= 0 && x + i < g.width)
                c = read_pixel((const UBYTE *)g.w3d->drawmem + row * g.w3d->bprow, x + i, g.w3d->format);
            d[0] = (UBYTE)(c >> 16), d[1] = (UBYTE)(c >> 8), d[2] = (UBYTE)c;
            if (n == 4)
                d[3] = 255;
        }
    }
    drawn();
}

void mglWriteShotPPM(char *filename)
{
    BPTR file;
    UBYTE *line;
    char header[32];
    int length;

    if (!g.w3d || !(line = AllocVec((ULONG)g.width * 3, MEMF_ANY)))
        return;
    file = Open((STRPTR)filename, MODE_NEWFILE);
    if (file) {
        length = 0;
        {
            /* "P6\n<w> <h>\n255\n" */
            char *p = header;
            int v[2] = {g.width, g.height};

            *p++ = 'P', *p++ = '6', *p++ = '\n';
            for (int k = 0; k < 2; ++k) {
                char digits[12];
                int d = 0, value = v[k];

                do
                    digits[d++] = (char)('0' + value % 10), value /= 10;
                while (value);
                while (d)
                    *p++ = digits[--d];
                *p++ = k ? '\n' : ' ';
            }
            *p++ = '2', *p++ = '5', *p++ = '5', *p++ = '\n';
            length = (int)(p - header);
        }
        Write(file, header, length);
        for (int y = g.height - 1; y >= 0; --y) {
            glReadPixels(0, y, g.width, 1, GL_RGB, GL_UNSIGNED_BYTE, line);
            Write(file, line, g.width * 3);
        }
        Close(file);
    }
    FreeVec(line);
}
