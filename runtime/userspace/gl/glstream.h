/* SPDX-License-Identifier: GPL-2.0-only */
/* OpenGL from the Amiga's GL libraries: the R3D_GL_* commands of
 * include/amithlon_gl_ring.h, executed on EGL contexts of their own (a
 * desktop OpenGL compatibility profile for agl and MiniGL, OpenGL ES for
 * ogles2/ogles3). render3d.c hands them over. */
#ifndef GLSTREAM_H
#define GLSTREAM_H

#include <stddef.h>
#include <stdint.h>
#include <EGL/egl.h>

#include "render3d.h"

struct glstream;

/* "home": the context to make current again after the GL commands (the
 * Warp3D renderer's). */
struct glstream *glstream_new(EGLDisplay display, EGLContext home);
void glstream_free(struct glstream *gs);
/* all contexts go: the emulator started anew */
void glstream_reset(struct glstream *gs);
/* One command (header and body); 0 on success. */
int glstream_execute(struct glstream *gs, const struct r3d_memory *memory, uint16_t op, const uint8_t *body,
                     size_t bytes);
/* Makes "home" current again if a GL context is. */
void glstream_leave(struct glstream *gs);
/* Whether one is, instead of "home". */
int glstream_away(const struct glstream *gs);

#endif
